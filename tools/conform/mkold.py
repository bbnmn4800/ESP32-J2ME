#!/usr/bin/env python3
"""Assemble conf/Old.class: bytecode that today's javac never emits but pre-2005 compilers and
obfuscators do (jsr/ret, swap, dup2_x2, reused local 0 in synchronized methods, wide, goto_w...).
Class version 46 (JDK 1.2): no stack maps, so the JDK uses its old verifier and accepts jsr/ret.

    mkold.py OUTDIR        -> writes OUTDIR/conf/Old.class
"""
import os
import struct
import sys


class CF:
    def __init__(self, name):
        self.pool, self.idx = [], {}
        self.name = name
        self.methods = []
        self.fields = []

    def add(self, key, data, wide=False):
        if key not in self.idx:
            self.pool.append(data)
            self.idx[key] = len(self.pool)
            if wide:
                self.pool.append(None)
        return self.idx[key]

    def utf(self, s):
        b = s.encode()
        return self.add(("u", s), b"\x01" + struct.pack(">H", len(b)) + b)

    def cls(self, s):
        return self.add(("c", s), b"\x07" + struct.pack(">H", self.utf(s)))

    def int(self, v):
        return self.add(("i", v), b"\x03" + struct.pack(">i", v))

    def long(self, v):
        return self.add(("l", v), b"\x05" + struct.pack(">q", v), True)

    def nat(self, n, d):
        return self.add(("n", n, d), b"\x0c" + struct.pack(">HH", self.utf(n), self.utf(d)))

    def ref(self, tag, c, n, d):
        return self.add((tag, c, n, d), bytes([tag]) + struct.pack(">HH", self.cls(c), self.nat(n, d)))

    def method(self, flags, name, desc, stack, locals_, code, exc=()):
        self.methods.append((flags, self.utf(name), self.utf(desc), stack, locals_, code, exc))

    def build(self):
        this, sup, codeattr = self.cls(self.name), self.cls("java/lang/Object"), self.utf("Code")
        flds = [(f, self.utf(n), self.utf(d)) for f, n, d in self.fields]
        ms = b""
        for flags, n, d, st, lo, code, exc in self.methods:
            e = b"".join(struct.pack(">HHHH", *x) for x in exc)
            body = struct.pack(">HHI", st, lo, len(code)) + code + struct.pack(">H", len(exc)) + e + b"\0\0"
            ms += struct.pack(">HHHH", flags, n, d, 1) + struct.pack(">HI", codeattr, len(body)) + body
        out = struct.pack(">IHHH", 0xCAFEBABE, 0, 46, len(self.pool) + 1) + b"".join(p for p in self.pool if p)
        out += struct.pack(">HHHH", 0x21, this, sup, 0) + struct.pack(">H", len(flds))
        out += b"".join(struct.pack(">HHHH", f, n, d, 0) for f, n, d in flds)
        return out + struct.pack(">H", len(self.methods)) + ms + b"\0\0"


OPS = dict(nop=0, aconst_null=1, iconst_m1=2, iconst_0=3, iconst_1=4, iconst_2=5, iconst_3=6, iconst_4=7, iconst_5=8,
           iload_0=26, iload_1=27, iload_2=28, iload_3=29, lload_0=30, lload_1=31, aload_0=42, aload_1=43, aload_2=44,
           istore_0=59, istore_1=60, istore_2=61, istore_3=62, astore_0=75, astore_1=76, astore_2=77, astore_3=78,
           pop=87, pop2=88, dup=89, dup_x1=90, dup_x2=91, dup2=92, dup2_x1=93, dup2_x2=94, swap=95, iadd=96, ladd=97, isub=100, lsub=101,
           imul=104, lmul=105, idiv=108, ishl=120, ixor=130, i2l=133, l2i=136, fcmpl=149, fcmpg=150, ireturn=172, lreturn=173, areturn=176,
           return_=177, arraylength=190, athrow=191, aaload=50, iaload=46)


def asm(text):
    """Two-pass assembler. "name:" labels; operands #n = byte, $n = short, @label = 16-bit, @@label = 32-bit branch."""
    toks, pos, labels = [], 0, {}
    for line in text.replace(";", "\n").splitlines():
        p = line.split()
        while p and p[0].endswith(":"):
            labels[p.pop(0)[:-1]] = pos
        if not p:
            continue
        op = OPS[p[0]] if p[0] in OPS else int(p[0], 0)
        toks.append((pos, op, p[1:]))
        pos += 1 + sum(1 if a[0] == "#" else 4 if a.startswith("@@") else 2 for a in p[1:])
    out = b""
    for start, op, args in toks:
        out += bytes([op])
        for a in args:
            if a[0] == "#":
                out += struct.pack(">B", int(a[1:], 0) & 0xFF)
            elif a[0] == "$":
                out += struct.pack(">H", int(a[1:], 0) & 0xFFFF)
            elif a.startswith("@@"):
                out += struct.pack(">i", labels[a[2:]] - start)
            else:
                out += struct.pack(">h", labels[a[1:]] - start)
    return out, labels


def main():
    c = CF("conf/Old")
    obj_init = c.ref(10, "java/lang/Object", "<init>", "()V")
    getcls = c.ref(10, "java/lang/Object", "getClass", "()Ljava/lang/Class;")
    getname = c.ref(10, "java/lang/Class", "getName", "()Ljava/lang/String;")
    log = c.ref(9, "conf/Old", "log", "I")
    c.fields.append((9, "log", "I"))
    P, S = 1, 9

    def m(flags, name, desc, st, lo, text, exc=()):
        code, lab = asm(text)
        c.method(flags, name, desc, st, lo, code, [(lab[a], lab[b], lab[h], t) for a, b, h, t in exc])

    m(P, "<init>", "()V", 1, 1, f"aload_0; 0xb7 ${obj_init}; return_")
    # try { r = a*2 } finally { log += a } written the JDK 1.3 way: one shared jsr subroutine, two callers
    m(S, "jsr1", "(I)I", 4, 4, f"""
        iload_0; iconst_2; imul; istore_1; 0xa8 @sub
        iload_1; iconst_1; iadd; istore_1; 0xa8 @sub; iload_1; ireturn
        sub: astore_2; 0xb2 ${log}; iload_0; iadd; 0xb3 ${log}; 0xa9 #2""")
    # nested subroutines, and a loop inside one
    m(S, "jsr2", "(I)I", 4, 6, """
        iconst_0; istore_1; 0xa8 @outer; 0xa8 @outer; iload_1; ireturn
        outer: astore_2; 0xa8 @inner; 0x84 #1 #100; 0xa8 @inner; 0xa9 #2
        inner: astore_3; iload_0; 0x36 #4
        lp: 0x84 #1 #1; 0x84 #4 #-1; 0x15 #4; 0x9d @lp; 0xa9 #3""")
    # a/b with a finally subroutine that also runs when the division throws
    m(S, "jsr3", "(II)I", 4, 6, f"""
        t0: iload_0; iload_1; idiv; istore_2; t1: 0xa8 @fin; iload_2; ireturn
        any: astore_3; 0xa8 @fin; 0x19 #3; athrow
        fin: 0x3a #4; 0xb2 ${log}; 0x11 $7; iadd; 0xb3 ${log}; 0xa9 #4""", [("t0", "t1", "any", 0)])
    m(S, "jsrw", "(I)I", 4, 3, "0xc9 @@sub; iload_0; ireturn; sub: astore_1; 0x84 #0 #5; 0xa9 #1")
    m(S, "wideret", "(I)I", 4, 300, "0xa8 @sub; iload_0; ireturn; sub: 0xc4 #58 $280; 0xc4 #132 $0 $1000; 0xc4 #169 $280")
    m(S, "gotow", "(I)I", 4, 2, "iload_0; 0x9e @neg; 0xc8 @@pos; neg: iconst_m1; ireturn; pos: 0x84 #0 #7; iload_0; ireturn")
    m(S, "swap", "(II)I", 4, 2, "iload_0; iload_1; swap; isub; ireturn")
    m(S, "dupx1", "(II)I", 6, 2, "iload_0; iload_1; dup_x1; isub; imul; ireturn")
    m(S, "dupx2", "(III)I", 6, 3, "iload_0; iload_1; iload_2; dup_x2; isub; imul; iadd; ireturn")
    m(S, "dupx2l", "(JI)I", 8, 3, "lload_0; iload_2; dup_x2; i2l; lmul; l2i; ixor; ireturn")
    m(S, "dup2", "(II)I", 6, 2, "iload_0; iload_1; dup2; isub; imul; iadd; ireturn")
    m(S, "dup2l", "(J)J", 8, 2, "lload_0; dup2; lmul; lreturn")
    m(S, "dup2x1", "(III)I", 8, 3, "iload_0; iload_1; iload_2; dup2_x1; isub; imul; isub; iadd; ireturn")
    m(S, "dup2x1l", "(IJ)I", 8, 3, "iload_0; lload_1; dup2_x1; l2i; isub; istore_0; l2i; iload_0; ixor; ireturn")
    m(S, "dup2x2", "(IIII)I", 10, 4, "iload_0; iload_1; iload_2; iload_3; dup2_x2; isub; imul; isub; imul; iadd; ireturn")
    m(S, "dup2x2l", "(JJ)J", 12, 4, "lload_0; 0x16 #2; dup2_x2; lsub; lmul; lreturn")
    m(S, "pop2", "(IJ)I", 8, 3, "iload_0; lload_1; pop2; iload_0; iload_0; pop2; iconst_3; iload_0; swap; pop; iadd; ireturn")
    m(S, "reuse0", "(I)I", 4, 1, "iload_0; iconst_2; imul; istore_0; iload_0; iconst_3; iadd; istore_0; iload_0; ireturn")
    # synchronized instance methods whose local 0 is overwritten (ProGuard-style slot reuse)
    m(P | 0x20, "sync0", "(Ljava/lang/Object;)Ljava/lang/Object;", 2, 2, "aload_1; astore_0; aload_0; areturn")
    m(P | 0x20, "sync0i", "(I)I", 2, 2, "iload_1; istore_0; iload_0; iconst_1; iadd; ireturn")
    m(P | 0x20, "sync0t", "(Ljava/lang/RuntimeException;)V", 2, 2, "aload_1; astore_0; aload_0; athrow")
    m(S, "arrcls", "([I)Ljava/lang/String;", 2, 1, f"aload_0; 0xb6 ${getcls}; 0xb6 ${getname}; areturn")
    m(S, "fcmp", "(FF)I", 6, 2, "0x22; 0x23; fcmpl; iconst_3; ishl; 0x22; 0x23; fcmpg; iadd; ireturn")
    m(S, "multi", "(II)I", 4, 3, f"iload_0; iload_1; 0xc5 ${c.cls('[[[I')} #2; astore_2; aload_2; arraylength; aload_2; iconst_0; aaload; arraylength; iadd; ireturn")
    m(S, "ldcs", "()J", 6, 2, f"0x14 ${c.long(-(1 << 45) - 3)}; 0x13 ${c.int(123456789)}; i2l; ladd; 0x12 #{c.int(77)}; i2l; lmul; lreturn")
    # backward jump to offset 0, and a handler placed before its try block
    m(S, "back0", "(I)I", 4, 2, "top: 0x84 #0 #-3; iload_0; 0x9d @top; iload_0; ireturn")
    m(S, "handler", "(I)I", 4, 2, "0xa7 @t; h: pop; iconst_m1; ireturn; t: t0: iconst_5; iload_0; idiv; ireturn; t1: nop; iconst_0; ireturn",
      [("t0", "t1", "h", c.cls("java/lang/ArithmeticException"))])
    out = os.path.join(sys.argv[1], "conf")
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, "Old.class"), "wb").write(c.build())


if __name__ == "__main__":
    main()
