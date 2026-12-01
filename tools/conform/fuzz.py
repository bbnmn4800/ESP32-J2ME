#!/usr/bin/env python3
"""Random-program test of the JIT: generate Java classes, run them on the PC's JDK and on the board, compare.

    python3 tools/conform/fuzz.py gen SEED [CLASSES]     write files/test/fuzz.jar + the expected output
                                                         (then rebuild and flash: the jar is in the storage image)
    python3 tools/conform/fuzz.py run [THRESHOLD ...]    run it on the board (JIT thresholds; 0 = interpreter) and compare
    python3 tools/conform/fuzz.py show CLASS             print a generated class

The programs are deterministic and always finish (loops are bounded). They are built to mix what the JIT
optimizes: many locals (more than it can pin), copies between them, nested loops, values left on the
operand stack across branches, array accesses with and without constant indexes, static fields,
long / float arithmetic, small calls, exceptions thrown and caught in loops.
"""
import os
import random
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
WORK = os.path.join(HERE, "out", "fuzz")
JDK = next((c for c in (os.environ.get("JAVA_HOME", "/none") + "/bin",
                        os.path.expanduser("~/.minecraft/runtime/java-runtime-delta/linux/java-runtime-delta/bin"))
            if os.path.exists(c + "/javac")), "")
SLICE = 8                       # classes per run on the board (its code memory is small)


class Gen:
    def __init__(self, rnd):
        self.r = rnd

    def pick(self, *a):
        return self.r.choice(a)

    def const(self):
        r = self.r
        k = r.random()
        if k < .45:
            return str(r.randint(-6, 9))
        if k < .65:
            return str(r.randint(-129, 260))
        if k < .85:
            return str(r.choice([1024, 4096, 255, 256, 0xFFFF, 0xFF0000, -1024, 2047, 2048, -2048, -2049, 32767, -32768]))
        return f"({r.randint(-2**31, 2**31 - 1)})"

    def iv(self):
        return self.r.choice(self.ints + self.loopv)

    def expr(self, n):
        """an int expression"""
        r = self.r
        if n <= 0:
            k = r.random()
            if k < .06:                                       # old value stays on the operand stack while the local changes
                return f"({self.pick('{0}++', '{0}--', '++{0}', '--{0}').format(r.choice(self.ints))})"
            if k < .62:
                return self.iv()
            if k < .80:
                return self.const()
            if k < .88:
                return self.pick("s0", "s1", "s2")
            if k < .94:
                return "this.f0" if not self.static and r.random() < .5 else "s1"
            return f"{self.arr()}.length"
        k = r.random()
        if k < .04:
            return f"({r.choice(self.ints)} = {self.expr(n-1)})"
        if k < .34:
            return f"({self.expr(n-1)} {self.pick('+', '-', '+', '-', '*', '&', '|', '^')} {self.expr(n-1)})"
        if k < .44:
            return f"({self.expr(n-1)} {self.pick('<<', '>>', '>>>')} {self.pick(self.expr(0), str(r.randint(0, 33)), '12', '8')})"
        if k < .54:
            return f"({self.expr(n-1)} {self.pick('/', '%')} {self.pick(self.const(), self.const(), self.expr(0), '1024', '10')})".replace("/ 0)", "/ 3)").replace("% 0)", "% 7)")
        if k < .70:
            return self.load(n - 1)
        if k < .78:
            return f"({self.cond(n-1)} ? {self.expr(n-1)} : {self.expr(n-1)})"
        if k < .82:
            return f"Math.{self.pick('min', 'max')}({self.expr(n-1)}, {self.expr(n-1)})"
        if k < .84:
            return f"Math.abs({self.expr(n-1)})"
        if k < .88 and self.callees:
            c = r.choice(self.callees)
            return f"{c}({', '.join(self.expr(n-2) for _ in range(3))})"
        if k < .92:
            return f"(int)({self.lexpr(n-1)} {self.pick('>>', '>>>')} {r.randint(0, 40)})"
        if k < .94:
            return f"({self.pick('byte', 'short', 'char')})({self.expr(n-1)})"
        if k < .97 and self.floats:
            return f"(int)({self.fexpr(n-1)})"
        return f"(-({self.expr(n-1)}))"

    def lexpr(self, n):
        r = self.r
        if n <= 0:
            return r.choice(self.longs) if self.longs and r.random() < .7 else f"(long){self.iv()}"
        k = r.random()
        if k < .7:
            return f"({self.lexpr(n-1)} {self.pick('+', '-', '*', '&', '|', '^')} {self.lexpr(n-1)})"
        if k < .85:
            return f"({self.lexpr(n-1)} {self.pick('<<', '>>', '>>>')} {self.pick(str(r.randint(0, 66)), self.iv())})"
        return f"({self.lexpr(n-1)} {self.pick('/', '%')} {r.choice([3, 10, 1000, -7, 4096])}L)"

    def fexpr(self, n):
        r = self.r
        if n <= 0:
            return r.choice(self.floats) if self.floats and r.random() < .7 else f"(float){self.iv()}"
        return f"({self.fexpr(n-1)} {self.pick('+', '-', '*', '/')} {self.fexpr(n-1)})"

    def cond(self, n):
        r = self.r
        k = r.random()
        if k < .12:
            return f"({self.cond(n-1)} {self.pick('&&', '||')} {self.cond(n-1)})" if n > 0 else f"({self.iv()} > 0)"
        if k < .2 and self.longs:
            return f"({r.choice(self.longs)} {self.pick('<', '>', '==')} {self.lexpr(0)})"
        if k < .26 and self.floats:
            return f"({r.choice(self.floats)} {self.pick('<', '>', '<=', '>=')} {self.fexpr(0)})"
        if k < .4:
            return f"(({self.expr(n-1)} & {1 << r.randint(0, 4)}) {self.pick('==', '!=')} 0)"
        return f"({self.expr(n-1)} {self.pick('<', '>', '<=', '>=', '==', '!=')} {self.pick(self.expr(0), self.const())})"

    def arr(self, kind="any"):
        pool = {"i": ["ia", "ib"], "b": ["ba"], "s": ["sa"], "c": ["ca"]}
        if kind == "any":
            return self.r.choice(["ia", "ib", "ba", "sa", "ca", "SA"])
        return self.r.choice(pool[kind])

    def index(self, n):
        r = self.r
        k = r.random()
        if k < .4:
            return str(r.randint(0, 11))
        if k < .5 and self.loopv:
            return r.choice(self.loopv)
        if k < .97:
            return f"({self.expr(min(n, 1))}) & {self.pick(7, 15, 15)}"
        return self.iv()                                  # may be out of bounds: caught somewhere

    def load(self, n):
        return f"{self.arr()}[{self.index(n)}]"

    def stmt(self, n, ind):
        r = self.r
        p = "    " * ind
        k = r.random()
        if n <= 0 or k < .50:
            q = r.random()
            if q < .26:                                   # copies: aliases of registers
                return f"{p}{r.choice(self.ints)} = {self.iv()};\n"
            if q < .56:
                return f"{p}{r.choice(self.ints)} {self.pick('=', '=', '+=', '-=', '^=', '=')} {self.expr(r.randint(1, 3))};\n"
            if q < .62:
                return f"{p}{r.choice(self.ints)}{self.pick('++', '--', ' += 5', ' -= 100', ' += 1000')};\n"
            if q < .78:
                a = self.arr()
                cast = {"ba": "(byte)", "sa": "(short)", "ca": "(char)", "SA": ""}.get(a, "")
                if r.random() < .25:
                    return f"{p}{a}[{self.index(1)}] {self.pick('+=', '^=', '-=')} {self.expr(1)};\n"
                return f"{p}{a}[{self.index(1)}] = {cast}({self.expr(2)});\n"
            if q < .86:
                return f"{p}{self.pick('s0', 's1', 's2')} {self.pick('=', '+=', '^=')} {self.expr(2)};\n"
            if q < .90 and self.longs:
                return f"{p}{r.choice(self.longs)} {self.pick('=', '+=', '^=')} {self.lexpr(2)};\n"
            if q < .94 and self.floats:
                return f"{p}{r.choice(self.floats)} = {self.fexpr(2)};\n"
            if q < .97:
                return f"{p}put({self.expr(1)});\n"
            return f"{p}{r.choice(self.ints)} = {r.choice(self.ints)} = {self.expr(1)};\n"
        if k < .72:
            s = f"{p}if ({self.cond(2)}) {{\n{self.block(n-1, ind+1)}{p}}}\n"
            if r.random() < .5:
                s = s[:-1] + f" else {{\n{self.block(n-1, ind+1)}{p}}}\n"
            return s
        if k < .86 and self.depth < 3:
            v = f"i{self.nv}"
            self.nv += 1
            self.depth += 1
            kind = r.random()
            body_vars = list(self.loopv)
            self.loopv.append(v)
            body = self.dense(ind + 1) if r.random() < .5 else self.block(n - 1, ind + 1)
            if r.random() < .3:
                body += f"{p}    if ({self.cond(1)}) {self.pick('continue', 'break')};\n"
            self.loopv = body_vars
            self.depth -= 1
            lim = r.randint(1, 9)
            if kind < .6:
                return f"{p}for (int {v} = 0; {v} < {lim}; {v}++) {{\n{body}{p}}}\n"
            if kind < .8:
                return f"{p}for (int {v} = {lim}; --{v} >= 0; ) {{\n{body}{p}}}\n"
            if kind < .9:
                body = body.replace("continue;", "break;")
                return f"{p}{{ int {v} = 0; do {{\n{body}{p}    {v} += {r.randint(1, 3)};\n{p}}} while ({v} < {lim} && --fuel > 0); }}\n"
            body = body.replace("continue;", "break;")
            return f"{p}for (int {v} = 0; {v} < {self.pick('ia', 'ba', 'sa')}.length; {v} += {r.randint(1, 3)}) {{\n{body}{p}    if (--fuel < 0) break;\n{p}}}\n"
        if k < .91:
            s = f"{p}switch (({self.expr(1)}) & 7) {{\n"
            for c in sorted(r.sample(range(8), r.randint(2, 5))):
                s += f"{p}    case {c if r.random() < .8 or c else 0}:\n{self.block(0, ind+2, 2)}" + (f"{p}        break;\n" if r.random() < .7 else "")
            return s + f"{p}    default:\n{self.block(0, ind+2, 1)}{p}}}\n"
        if k < .96:
            return (f"{p}try {{\n{self.block(n-1, ind+1)}{p}}} catch ({self.pick('RuntimeException', 'ArithmeticException', 'ArrayIndexOutOfBoundsException')} e{self.nv}) {{\n"
                    f"{self.block(0, ind+1, 2)}{p}}}\n")
        return f"{p}{r.choice(self.ints)} = {self.expr(3)};\n"

    def dense(self, ind):
        """long straight-line code over many locals: copies whose source changes before the copy is used"""
        r = self.r
        p = "    " * ind
        s = ""
        plain = r.random() < .6                               # (no calls: more locals get registers)
        hot = r.sample(self.ints, min(len(self.ints), r.randint(2, 5)))      # used much more than the others
        var = lambda: r.choice(hot) if r.random() < .6 else r.choice(self.ints)
        for _ in range(r.randint(6, 24)):
            k = r.random()
            x, y, z = var(), r.choice(self.ints), var()
            if k < .30:
                s += f"{p}{y} = {x};\n{p}{x} {self.pick('=', '+=', '-=')} {self.pick(z, z + ' + ' + self.const(), self.load(0), 's1', '(' + z + ' >> 3) - ' + y)};\n"
                if r.random() < .6:
                    s += f"{p}{var()} = {y} {self.pick('+', '-', '^', '*')} {self.pick(x, z, self.const())};\n"
            elif k < .38:
                s += f"{p}{y} = {x}; {x} = {z}; {z} = {y};\n"
            elif k < .46:
                s += f"{p}{y} = {x}{self.pick('++', '--')} {self.pick('+', '-', '^')} {self.pick(x, z)};\n"
            elif k < .54:
                s += f"{p}{x}{self.pick('++', '--', ' += 3', ' += 4000')};\n"
            elif k < .66:
                a = self.arr()
                cast = {"ba": "(byte)", "sa": "(short)", "ca": "(char)"}.get(a, "")
                s += f"{p}{a}[{self.pick(str(r.randint(0, 15)), x + ' & 15')}] = {cast}({self.pick(y, z + ' + ' + y, y + ' * 3')});\n"
            elif k < .74:
                s += f"{p}{y} = ({self.cond(0)} ? {x} : {z}) {self.pick('+', '^')} {self.pick(x, y, '1')};\n"
            elif k < .80 and not plain:
                s += f"{p}put({y});\n" if r.random() < .5 or not self.callees else f"{p}{x} = {r.choice(self.callees)}({x}, {y}, {z});\n"
            elif k < .84:
                s += f"{p}if ({self.cond(0)}) {{ {y} = {x}; {x} = {z}; }}\n"
            elif k < .88 and self.longs:
                s += f"{p}{r.choice(self.longs)} += (long){x} * {y};\n"
            elif k < .91 and self.floats:
                s += f"{p}{r.choice(self.floats)} = {x} * 0.5f; {y} = (int)({r.choice(self.floats)} + {z});\n"
            else:
                s += f"{p}{x} = {self.expr(2)};\n"
        return s

    def block(self, n, ind, k=None):
        return "".join(self.stmt(n, ind) for _ in range(k or self.r.randint(1, 4)))

    def method(self, name, static, big):
        r = self.r
        self.static = static
        self.nv = 0
        self.depth = 0
        self.loopv = []
        nl = r.choice([3, 5, 8, 12, 16, 20]) if big else r.choice([1, 2, 4])
        self.ints = ["a", "b", "c"] + [f"x{k}" for k in range(nl)]
        self.longs = [f"l{k}" for k in range(r.choice([0, 0, 1, 2]))]
        self.floats = [f"g{k}" for k in range(r.choice([0, 0, 1, 2]))]
        s = f"    {'static ' if static else ''}int {name}(int a, int b, int c) {{\n"
        s += "        int[] ia = IA, ib = IB; byte[] ba = BA; short[] sa = SA_; char[] ca = CA;\n"
        for k, x in enumerate(self.ints[3:]):
            s += f"        int {x} = {r.choice(['a', 'b', 'c', str(r.randint(-9, 9))] + self.ints[3:3+k])};\n"
        for x in self.longs:
            s += f"        long {x} = a * {r.randint(-99999, 99999)}L;\n"
        for x in self.floats:
            s += f"        float {x} = b * 0.{r.randint(1, 9)}f;\n"
        if big:                                           # one hot outer loop around most of it
            self.loopv = ["o"]
            body = self.dense(3) if r.random() < .5 else self.block(3, 3, r.randint(2, 6))
            s += f"        for (int o = 0; o < {r.randint(2, 7)}; o++) {{\n{body}        }}\n"
            self.loopv = []
            s += self.block(2, 2, r.randint(0, 2) or 1)
        else:
            s += self.block(1, 2, r.randint(1, 3))
        h = " ^ ".join(f"({x} * {3 + 2 * k})" for k, x in enumerate(self.ints))
        for x in self.longs:
            h += f" ^ (int){x} ^ (int)({x} >>> 32)"
        for x in self.floats:
            h += f" ^ Float.floatToIntBits({x})"
        return s + f"        return {h};\n    }}\n"

    def cls(self, name):
        self.callees = []
        ms = ""
        for k in range(self.r.randint(0, 2)):
            n = f"h{k}"
            ms += self.method(n, True, False)
            self.callees.append(n)
        mains = []
        for k in range(self.r.randint(1, 3)):
            n = f"m{k}"
            st = self.r.random() < .6
            ms += self.method(n, st, True)
            mains.append((n, st))
        calls = ""
        for n, st in mains:
            calls += (f"            try {{ put({'' if st else 'o.'}{n}(p * {self.r.randint(1, 99)} - {self.r.randint(0, 999)}, p & 31, q)); }}"
                      " catch (RuntimeException e) { put(e.getClass().getName().length()); }\n")
        return f"""package fz;
public class {name} implements Runnable {{
    static int s0, s1, s2, fuel, h;
    int f0 = 5;
    static int[] IA, IB, SA; static byte[] BA; static short[] SA_; static char[] CA;
    static void put(int v) {{ h = h * 31 + v; }}
{ms}    static void fill(int n) {{
        s0 = n; s1 = n * 7 - 3; s2 = -n; fuel = 60;
        for (int k = 0; k < 16; k++) {{ IA[k] = k * n - 5; IB[k] = k ^ n; SA[k] = (k - 8) * n; BA[k] = (byte)(k * n); SA_[k] = (short)(k * 999 - n); CA[k] = (char)(k * 4000 + n); }}
    }}
    public void run() {{
        IA = new int[16]; IB = new int[16]; SA = new int[16]; BA = new byte[16]; SA_ = new short[16]; CA = new char[16];
        {name} o = new {name}();
        for (int r = 0; r < Main.ROUNDS; r++) {{
            h = 0;
            for (int p = 0; p < Main.CALLS; p++) {{
                int q = r * 1000003 + p * 7919;
                fill(p + r);
                o.f0 = p * 3 - r;
{calls}                put(s0 + s1 * 3 + s2 * 5);
                for (int k = 0; k < 16; k++) put(IA[k] ^ IB[k] * 3 ^ SA[k] * 5 ^ BA[k] * 7 ^ SA_[k] * 11 ^ CA[k] * 13);
            }}
            System.out.println("[conf] {name}." + r + " " + Integer.toHexString(h));
        }}
    }}
}}
"""


MAIN = """package fz;
public class Main {
    static final int ROUNDS = 4, CALLS = 100;
    static void run(int from, int to) {
        System.out.println("[conf] start");
        for (int k = from; k < to; k++) {
            try { ((Runnable) Class.forName("fz.F" + k).newInstance()).run(); }
            catch (Throwable t) { System.out.println("[conf] F" + k + ".THREW " + t.getClass().getName()); }
        }
        System.out.println("[conf] end");
        try { Thread.sleep(500); } catch (InterruptedException e) { }
    }
    public static void main(String[] a) { run(0, %d); }
}
"""


def gen(seed, n):
    shutil.rmtree(WORK, ignore_errors=True)
    src, out = WORK + "/src/fz", WORK + "/bin"
    os.makedirs(src)
    os.makedirs(out)
    k = bad = 0
    while k < n:
        seed += 1
        open(f"{src}/F{k}.java", "w").write(Gen(random.Random(seed)).cls(f"F{k}"))
        k += 1
    parts = (n + SLICE - 1) // SLICE
    open(src + "/Main.java", "w").write(MAIN % n)
    for p in range(parts):
        open(f"{src}/P{p}.java", "w").write(f"package fz;\npublic class P{p} {{ public static void main(String[] a) {{ Main.run({p*SLICE}, {min(n, (p+1)*SLICE)}); }} }}\n")
    r = subprocess.run([JDK + "/javac", "-nowarn", "-Xmaxerrs", "20", "-XDstringConcat=inline", "--release", "17", "-d", out] +
                       [f"{src}/{f}" for f in os.listdir(src)], capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[:3000])
        sys.exit(1)
    r = subprocess.run([JDK + "/java", "-cp", out, "fz.Main"], capture_output=True, text=True, timeout=300)
    open(WORK + "/expected.txt", "w").write(r.stdout)
    open(WORK + "/parts", "w").write(str(parts))
    subprocess.check_call([JDK + "/jar", "c0f", ROOT + "/files/test/fuzz.jar", "-C", out, "."])
    vals = re.findall(r"\[conf\] (F\S+) (\S+)", r.stdout)
    print(f"{n} classes, {len(vals)} results, {os.path.getsize(ROOT + '/files/test/fuzz.jar') // 1024} KB, {parts} slices"
          + ("" if "[conf] end" in r.stdout else "  !! reference did not finish\n" + r.stderr[-800:]))
    print("threw:", [v for v in vals if "THREW" in v[0]][:5])


def board(thresholds):
    exp = dict(re.findall(r"\[conf\] (F\S+) (\S+)", open(WORK + "/expected.txt").read()))
    parts = int(open(WORK + "/parts").read())
    total = 0
    for thr in thresholds:
        act, notes = {}, []
        for p in range(parts):
            log = WORK + "/board.log"
            open(log, "w").close()
            subprocess.run([sys.executable, ROOT + "/tools/console.py", f"run /test/fuzz.jar fz/P{p} {thr}",
                            r"until \[conf\] end|Guru Meditation|abort\(\) was called 240", "wait 1", "--log", log, "--grep", "NEVER"], capture_output=True)
            raw = open(log, "rb").read().decode("utf8", "replace")
            raw = raw[max(0, raw.find("[conf] start")):]
            act.update(re.findall(r"\[conf\] (F\S+) ([^\s]+)", raw))
            if "[conf] end" not in raw:
                notes.append(f"P{p} did not finish" + (" (crash)" if "Guru" in raw else ""))
                shutil.copy(log, WORK + f"/crash_{thr}_{p}.log")
        bad = [k for k in exp if act.get(k) != exp[k]]
        total += len(bad)
        print(f"threshold {thr}: {len(exp) - len(bad)} of {len(exp)} match", " ".join(notes), sorted({k.split('.')[0] for k in bad if k in act}), flush=True)
    return total


if __name__ == "__main__":
    os.makedirs(os.path.join(HERE, "out"), exist_ok=True)
    if sys.argv[1:2] == ["gen"]:
        gen(int(sys.argv[2]) * 100000, int(sys.argv[3]) if len(sys.argv) > 3 else 64)
    elif sys.argv[1:2] == ["run"]:
        sys.exit(1 if board(sys.argv[2:] or ["0", "1", "100", "1500"]) else 0)
    elif sys.argv[1:2] == ["show"]:
        print(open(f"{WORK}/src/fz/{sys.argv[2]}.java").read())
    else:
        print(__doc__)
