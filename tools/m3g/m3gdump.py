#!/usr/bin/env python3
"""Print what is inside .m3g files (JSR-184 file format): m3gdump.py [-v] FILE..."""
import collections
import struct
import sys
import zlib

NAMES = {0: "Header", 1: "AnimationController", 2: "AnimationTrack", 3: "Appearance", 4: "Background", 5: "Camera",
         6: "CompositingMode", 7: "Fog", 8: "PolygonMode", 9: "Group", 10: "Image2D", 11: "TriangleStripArray", 12: "Light",
         13: "Material", 14: "Mesh", 15: "MorphingMesh", 16: "SkinnedMesh", 17: "Texture2D", 18: "Sprite3D",
         19: "KeyframeSequence", 20: "VertexArray", 21: "VertexBuffer", 22: "World", 255: "ExternalReference"}


class R:
    def __init__(self, b):
        self.b, self.p = b, 0

    def get(self, f):
        n = struct.calcsize("<" + f)
        v = struct.unpack_from("<" + f, self.b, self.p)
        self.p += n
        return v[0] if len(v) == 1 else v

    def u8(self): return self.get("B")
    def u32(self): return self.get("I")
    def f32(self): return round(self.get("f"), 4)
    def rgb(self): return self.get("3B")
    def rgba(self): return self.get("4B")
    def v3(self): return tuple(self.f32() for _ in range(3))
    def raw(self, n): self.p += n; return self.b[self.p - n:self.p]
    def refs(self): return [self.u32() for _ in range(self.u32())]


def object3d(r, o):
    o["id"] = r.u32()
    o["tracks"] = r.refs()
    n = r.u32()
    o["params"] = {r.u32(): r.raw(r.u32()) for _ in range(n)}


def transformable(r, o):
    object3d(r, o)
    if r.u8():
        o["trs"] = r.v3(), r.v3(), r.f32(), r.v3()
    if r.u8():
        o["matrix"] = [r.f32() for _ in range(16)]


def node(r, o):
    transformable(r, o)
    o["render"], o["pick"], o["alpha"], o["scope"] = r.u8(), r.u8(), r.u8(), r.u32()
    if r.u8():
        o["align"] = r.get("BB"), r.u32(), r.u32()


def mesh(r, o):
    node(r, o)
    o["vb"] = r.u32()
    o["subs"] = [(r.u32(), r.u32()) for _ in range(r.u32())]


def parse(t, d):
    r = R(d)
    o = {"type": t}
    if t == 0:
        o["version"] = r.get("BB"); o["external"] = r.u8(); o["size"] = r.u32(); o["approx"] = r.u32()
        return o
    if t == 255:
        o["uri"] = d.rstrip(b"\0")
        return o
    if t in (9, 22): node(r, o); o["children"] = r.refs()
    elif t in (14, 15, 16): mesh(r, o)
    elif t in (5, 12, 18): node(r, o)
    elif t == 17: transformable(r, o)
    else: object3d(r, o)
    if t == 1: o.update(speed=r.f32(), weight=r.f32(), interval=(r.u32(), r.u32()), ref=(r.f32(), r.u32()))
    elif t == 2: o.update(seq=r.u32(), ctl=r.u32(), prop=r.u32())
    elif t == 3: o.update(layer=r.u8(), comp=r.u32(), fog=r.u32(), poly=r.u32(), mat=r.u32(), tex=r.refs())
    elif t == 4: o.update(color=r.rgba(), image=r.u32(), mode=r.get("BB"), crop=r.get("4i"), depthClear=r.u8(), colorClear=r.u8())
    elif t == 5:
        o["proj"] = r.u8()
        o["p"] = [r.f32() for _ in range(16 if o["proj"] == 48 else 4)]
    elif t == 6: o.update(dtest=r.u8(), dwrite=r.u8(), cwrite=r.u8(), awrite=r.u8(), blend=r.u8(), athresh=r.u8(), doff=r.f32(), dunits=r.f32())
    elif t == 7:
        o.update(color=r.rgb(), mode=r.u8())
        o["p"] = r.f32() if o["mode"] == 80 else (r.f32(), r.f32())
    elif t == 8: o.update(cull=r.u8(), shade=r.u8(), wind=r.u8(), two=r.u8(), local=r.u8(), persp=r.u8())
    elif t == 10:
        o.update(fmt=r.u8(), mutable=r.u8(), w=r.u32(), h=r.u32())
        if not o["mutable"]: o["pal"] = len(r.raw(r.u32())); o["pixels"] = len(r.raw(r.u32()))
    elif t == 11:
        e = o["enc"] = r.u8()
        if e < 128: o["start"] = r.get({0: "I", 1: "B", 2: "H"}[e])
        else: o["idx"] = [r.get({128: "I", 129: "B", 130: "H"}[e]) for _ in range(r.u32())]
        o["strips"] = r.refs()
    elif t == 12: o.update(att=r.v3(), color=r.rgb(), mode=r.u8(), inten=r.f32(), spot=(r.f32(), r.f32()))
    elif t == 13: o.update(amb=r.rgb(), dif=r.rgba(), emi=r.rgb(), spec=r.rgb(), shin=r.f32(), vct=r.u8())
    elif t == 15:
        o["targets"] = [(r.u32(), r.f32()) for _ in range(r.u32())]
    elif t == 16:
        o["skel"] = r.u32(); o["bones"] = [(r.u32(), r.u32(), r.u32(), r.get("i")) for _ in range(r.u32())]
    elif t == 17: o.update(image=r.u32(), bcol=r.rgb(), blend=r.u8(), ws=r.u8(), wt=r.u8(), lf=r.u8(), imf=r.u8())
    elif t == 18: o.update(image=r.u32(), app=r.u32(), scaled=r.u8(), crop=r.get("4i"))
    elif t == 19:
        o.update(interp=r.u8(), rep=r.u8(), enc=r.u8(), dur=r.u32(), valid=(r.u32(), r.u32()), comps=r.u32(), keys=r.u32())
    elif t == 20:
        o.update(size=r.u8(), comps=r.u8(), enc=r.u8()); o["n"] = r.get("H")
    elif t == 21:
        o.update(color=r.rgba(), pos=r.u32(), bias=r.v3(), scale=r.f32(), nrm=r.u32(), col=r.u32())
        o["tc"] = [(r.u32(), r.v3(), r.f32()) for _ in range(r.u32())]
    elif t == 22: o.update(cam=r.u32(), bg=r.u32())
    return o


def load(b):
    assert b[:12] == bytes([0xAB]) + b"JSR184\xBB\r\n\x1a\n", "not an m3g file"
    p, objs = 12, [None]
    while p < len(b):
        comp, total, un = b[p], *struct.unpack_from("<II", b, p + 1)
        d = b[p + 9:p + total - 4]
        if comp: d = zlib.decompress(d)
        assert len(d) == un
        q = 0
        while q < len(d):
            t, n = d[q], struct.unpack_from("<I", d, q + 1)[0]
            objs.append(parse(t, d[q + 5:q + 5 + n]))
            q += 5 + n
        p += total
    return objs


if __name__ == "__main__":
    files = [f for f in sys.argv[1:] if f != "-v"]
    total = collections.Counter()
    for f in files:
        objs = load(open(f, "rb").read())
        c = collections.Counter(NAMES[o["type"]] for o in objs[1:])
        total.update(c)
        print(f, dict(c))
        if "-v" in sys.argv:
            for i, o in enumerate(objs[1:], 1):
                print("  ", i, NAMES[o["type"]], {k: (v if len(str(v)) < 160 else str(v)[:160] + "...") for k, v in o.items() if k not in ("type",) and v not in ([], {}, 0)})
    if len(files) > 1:
        print("TOTAL", dict(total))
