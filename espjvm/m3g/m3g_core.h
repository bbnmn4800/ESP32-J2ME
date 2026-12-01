#pragma once
/*
 * Software renderer behind javax.microedition.m3g (JSR-184): vertex transform, lighting, clipping and triangle
 * rasterization into a 16-bit colour buffer (pix565.h format) with a 16-bit depth buffer. No dependency on the
 * VM or the RTOS: tools/m3g/test.sh runs it on the PC against a reference rasterizer.
 */
#include <stdint.h>

namespace m3g {

/* Texture.fmt. 565K: one value (key) means transparent; 565A: alpha << 24 | alpha (0..32) << 16 | 565 */
enum { TEX_PAL8, TEX_565, TEX_8888, TEX_565K, TEX_565A };
enum { CLS_A, CLS_L, CLS_LA, CLS_RGB, CLS_RGBA };                  /* Texture.cls: which components it has */
enum { FUNC_ADD, FUNC_BLEND, FUNC_DECAL, FUNC_MODULATE, FUNC_REPLACE };
enum { BLEND_ALPHA, BLEND_ADD, BLEND_MODULATE, BLEND_MODULATE_X2, BLEND_REPLACE };
enum { LIGHT_AMBIENT, LIGHT_DIRECTIONAL, LIGHT_OMNI, LIGHT_SPOT };
enum { FOG_NONE, FOG_LINEAR, FOG_EXP };

struct Texture {
    const void *px;             /* w * h texels: 8-bit palette indexes, pix565 halfwords or ARGB words */
    const uint32_t *pal;        /* ARGB, for TEX_PAL8 */
    int palSize;
    uint8_t fmt, cls, ws, hs;   /* size = 1 << ws, 1 << hs */
    uint8_t clampS, clampT, func;
    uint8_t tiled;              /* texels are in block order, see tile() */
    uint8_t binary;             /* alpha is 0 or 255 everywhere */
    uint16_t key;
    uint32_t color;             /* blend colour of FUNC_BLEND */
    float m[8];                 /* (array x, y, z, 1) -> s, t */
    const void *tc;             /* texture coordinates */
    int tcSize, tcComps;        /* 1 / 2 bytes, 2 / 3 components (stored without padding) */
};

struct Light {
    int type;
    float r, g, b;              /* colour * intensity, 0..1 */
    float pos[3], dir[3];       /* eye space; dir = unit vector towards a directional light / of a spot's axis */
    float att[3], spotCos, spotExp;
};

struct Draw {
    const void *pos; int posSize, nVerts;       /* 1, 2 (signed integers) or 4 (float); 3 components */
    const void *nrm; int nrmSize;               /* NULL: no normals */
    const uint8_t *col; int colComps;           /* NULL: defColor */
    uint32_t defColor;                          /* ARGB */
    const float *modelview, *proj;              /* row-major 4x4; modelview includes the position scale and bias */
    const float *normalMat;                     /* 3x3 for normals */
    const float *bbox;                          /* min x, y, z, max x, y, z in array units, or NULL */
    const uint16_t *idx; int first;             /* strips of indices, or first, first + 1, ... if idx is NULL */
    const int32_t *strips; int nStrips;
    int minIdx, maxIdx;
    Texture tex[2]; int nTex;                   /* (compacted: unit 0 first) */
    bool cullFront, cullBack, cw, flat, twoSided, localView, persp;
    bool depthTest, depthWrite, colorWrite;
    uint8_t blend, alphaThr;
    float depthFactor, depthUnits;
    uint8_t fog; uint32_t fogColor; float fogNear, fogFar, fogDensity;
    bool lit, track;                            /* lighting; vertex colours replace ambient and diffuse */
    uint32_t ambient, diffuse, emissive, specular; float shininess;     /* alpha of `diffuse` = the fragment alpha */
    float alpha;                                /* node alpha factor */
    const Light *lights; int nLights;
};

/* Colour buffer of w x h pixels; everything is clipped to [cx0, cx1) x [cy0, cy1). */
void target(uint16_t *color, bool depth, int w, int h, int cx0, int cy0, int cx1, int cy1);
void viewport(int x, int y, int w, int h, float zNear, float zFar);     /* in buffer coordinates */
void clear(int x0, int y0, int x1, int y1, bool color, uint32_t rgb, bool depth);
/* Returns the number of triangles that reached the rasterizer. */
int draw(const Draw &d);
/* Screen-aligned textured rectangle (sprites, background images): window coordinates, constant depth 0..1,
 * texels [u0, u1] x [v0, v1] of tex[0]. */
void rect(const Draw &state, float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1);
/* Draws everything that was stored: the end of a frame. Textures and palettes must stay as they are until then;
 * before one changes, call sync(), which draws too, but keeps the depth buffer. */
void finish(void);
void sync(void);
/* Runs fn(0) on this core and fn(1) on the other one at the same time, returns when both are done (NULL: one core). */
extern void (*parallel)(void (*fn)(int core));

/* Row order -> block order; fmt, ws and hs of t are used, t.tiled must be set. */
void tile(const Texture &t, const void *src, void *dst);

/* 4x4 row-major matrices */
void mul(float *dst, const float *a, const float *b);
bool invert(float *dst, const float *m);

struct Stats { uint32_t frames, draws, verts, tris, spans, pixels, slow /* pixels of spanAny */; uint32_t cycles, worst; uint32_t frame; uint32_t draw; };
extern Stats stats;

}
