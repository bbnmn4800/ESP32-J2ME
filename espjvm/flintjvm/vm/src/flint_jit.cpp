/*
 * Template JIT compiler: Java bytecode -> RISC-V rv32imf machine code.
 *
 * Compiled code uses exactly the interpreter's Java frames (caller method / pc / return pc / startSp,
 * then locals, then the operand stack) and no native stack of its own, so compiled and interpreted
 * code can hand frames to each other at any call, return, loop header or exception:
 *
 *  - Locals are write-through: the frame in memory is always current. Registers only cache them
 *    within a basic block.
 *  - The operand stack is virtual within a block (registers / constants) and written to its frame
 *    slots ("flushed") at block boundaries, calls, allocations and wherever a collection can happen.
 *  - Every rare case leaves through an exit stub that flushes the operand stack and returns to
 *    FExec::exec(), which continues interpreting at the same bytecode. Nothing in compiled code ever
 *    throws by itself.
 *  - Safepoints: method entry compares the new frame with exec->jitLimit (stack overflow check), backward
 *    branches test it for NULL; the collector (and stop / terminate requests) set it to NULL.
 *  - A frame pushed by compiled code holds a native return address in the return-pc slot (values >= 64K;
 *    the interpreter then derives the return pc from the call pc). The callee returns there with s0
 *    still pointing to its own locals; the code after the call moves it back.
 *
 * Registers: s0 = locals of the current frame, s1 = FExec*. Allocatable:
 * s2..s11 (they survive C calls) and a2..a7, t3..t6 (they do not: beforeCall() empties them). t0..t2, a0, a1
 * and ra are scratch within one bytecode.
 */
#include "flint_jit.h"

#if defined(FLINT_JIT) && defined(__riscv)

#include <math.h>
#include <stddef.h>
#include <string.h>
#include <vector>
#include "flint.h"
#include "flint_opcodes.h"
#include "flint_execution.h"
#include "flint_array_object.h"
#include "flint_fields_data.h"
#include "flint_system_api.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_cache.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_private/freertos_debug.h"

#pragma GCC diagnostic ignored "-Winvalid-offsetof"

uint16_t FJit::threshold = FJit::THRESHOLD;
bool FJit::enabled = true;
static constexpr uint32_t MAX_TRIES = 8;        /* compilations per method (it is recompiled when code it had not seen becomes hot) */

/* ---- entering and leaving compiled code ------------------------------------------------------ */
__asm__(
    ".section .iram1.flint_jit_enter,\"ax\"\n"
    ".align 2\n"
    ".global flint_jit_enter\n"
    "flint_jit_enter:\n"                /* (exec, code, locals) -> FJit::Exit */
    "  addi sp, sp, -64\n"
    "  sw ra, 60(sp)\n"
    "  sw s0, 56(sp)\n  sw s1, 52(sp)\n  sw s2, 48(sp)\n  sw s3, 44(sp)\n  sw s4, 40(sp)\n  sw s5, 36(sp)\n"
    "  sw s6, 32(sp)\n  sw s7, 28(sp)\n  sw s8, 24(sp)\n  sw s9, 20(sp)\n  sw s10, 16(sp)\n  sw s11, 12(sp)\n"
    "  mv s1, a0\n  mv s0, a2\n"
    "  jr a1\n"
    ".global flint_jit_leave\n"
    "flint_jit_leave:\n"                /* a0 = FJit::Exit */
    "  lw ra, 60(sp)\n"
    "  lw s0, 56(sp)\n  lw s1, 52(sp)\n  lw s2, 48(sp)\n  lw s3, 44(sp)\n  lw s4, 40(sp)\n  lw s5, 36(sp)\n"
    "  lw s6, 32(sp)\n  lw s7, 28(sp)\n  lw s8, 24(sp)\n  lw s9, 20(sp)\n  lw s10, 16(sp)\n  lw s11, 12(sp)\n"
    "  addi sp, sp, 64\n"
    "  ret\n"
    ".text\n");
extern "C" uint32_t flint_jit_enter(FExec *exec, void *code, int32_t *locals);
extern "C" void flint_jit_leave(void);

enum { ZERO = 0, RA = 1, SP = 2, T0 = 5, T1 = 6, T2 = 7, S0 = 8, S1 = 9, A0 = 10, A1, A2, A3, A4, A5, A6, A7, S2 = 18, S3 = 19, S11 = 27, T3 = 28, T4, T5, T6 };
#define RLV S0
#define REX S1

/* ---- code memory ------------------------------------------------------------------------------ */
/* Internal RAM, taken in chunks as code is generated, down to a reserve for everything else. */
#define JIT_CHUNK    (64u * 1024u)
#define JIT_RESERVE  (32u * 1024u)
#define JIT_CAPS     (MALLOC_CAP_EXEC | MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)   /* (DMA: not the low-power RAM) */
/* Free code memory: the unused ends of chunks, and what reclaim() got back. */
#define JIT_HOLES 96
#define JIT_HOLE_MIN 32                     /* words: smaller ones are not worth keeping */
static struct { uint32_t *start, *end; } jitHole[JIT_HOLES];
static uint32_t jitHoles;
static bool jitStubsReady;
static uint32_t jitTotal, jitUsed;
static void *jitCallStub, *jitRetStub, *jitExcStub, *jitReturn, *jitExit, *jitMiss, *jitSync, *jitEntryExit;
/* Allocation of objects of up to JIT_NEW_MAX bytes, per kind: a1 = class -> a0 = object, or 0 if the slow
 * path (jitNewSlow) must be taken. Uses t0, t2. */
#define JIT_NEW_MAX 128u
static uint32_t *jitNew[ObjHeap::KINDS];
/* The same for arrays, per log2 of the element size and for references: a0 = count, a1 = class. Uses t0-t2. */
static uint32_t *jitNewArr[5];
static uint32_t jitNewTab[2][JIT_NEW_MAX / 8 + 1];      /* [references][size / 8]: offset of the Run in FExec | cell size << 16 */
static void *jitNewSlow, *jitSaveCall;
/* Monitors: a1 = object. jitLock returns a0 = 0 if somebody else has it. They use t0-t2. */
static void *jitLock, *jitUnlock;
/* The code of one compilation, and the methods whose entry points it contains. */
struct JitRange { uint32_t *start, *end; MethodInfo *method; JitRange *next; uint32_t *table; bool live, done; uint16_t callees; MethodInfo *callee[]; };
static JitRange *jitRanges;
static uint32_t jitMethods, jitFailed, jitFull, jitBytecodes, jitRecompiled, jitReclaims, jitReclaimed;

static void jitAddHole(uint32_t *start, uint32_t *end) {
    for(uint32_t k = 0; k < jitHoles; k++) {                        /* join neighbours */
        if(jitHole[k].end == start || jitHole[k].start == end) {
            if(jitHole[k].end == start) start = jitHole[k].start;
            else end = jitHole[k].end;
            jitHole[k] = jitHole[--jitHoles];
            k = (uint32_t)-1;
        }
    }
    if(end - start < JIT_HOLE_MIN) return;
    if(jitHoles == JIT_HOLES) {                                     /* forget the smallest one */
        uint32_t small = 0;
        for(uint32_t k = 1; k < jitHoles; k++) if(jitHole[k].end - jitHole[k].start < jitHole[small].end - jitHole[small].start) small = k;
        if(end - start <= jitHole[small].end - jitHole[small].start) return;
        jitHole[small] = jitHole[--jitHoles];
    }
    jitHole[jitHoles].start = start;
    jitHole[jitHoles++].end = end;
}

static uint32_t jitLargest(void) {
    uint32_t best = 0;
    for(uint32_t k = 1; k < jitHoles; k++) if(jitHole[k].end - jitHole[k].start > jitHole[best].end - jitHole[best].start) best = k;
    return best;
}

static bool jitNewChunk(void) {
#ifdef FLINT_JIT_SMALL                          /* test build: hardly any code memory, reclaimed all the time */
    if(jitTotal >= 80 * 1024) return false;
#endif
    for(uint32_t size = JIT_CHUNK; size >= 8 * 1024; size -= 8 * 1024) {
        if(heap_caps_get_free_size(JIT_CAPS) < size + JIT_RESERVE) continue;
        /* whole cache lines: invalidating generated code must never touch a neighbour's data */
        uint32_t *p = (uint32_t *)heap_caps_aligned_alloc(128, size, MALLOC_CAP_EXEC | MALLOC_CAP_INTERNAL);
        if(p == NULL) continue;
        if(!esp_ptr_in_dram(p)) { heap_caps_free(p); continue; }    /* low-power RAM: out of jump range */
        jitAddHole(p, p + size / 4);
        jitTotal += size;
        return true;
    }
    return false;
}

static void syncCode(uint32_t *from, uint32_t *to) {
    /* Through ESP-IDF, never with cache_ll_* directly: there is one cache-sync unit for both cores and
     * the LCD driver uses it all the time. An interleaved operation would hit the wrong cache and lose
     * dirty data. */
    uintptr_t a = (uintptr_t)from & ~(uintptr_t)127, b = ((uintptr_t)to + 127) & ~(uintptr_t)127;
    esp_cache_msync((void *)a, b - a, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA);
    esp_cache_msync((void *)a, b - a, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST);
    __asm__ volatile("fence rw, rw\n fence.i");
}

/* ---- helpers called from compiled code --------------------------------------------------------- */
extern "C" {
int64_t __divdi3(int64_t, int64_t);
int64_t __moddi3(int64_t, int64_t);
int64_t __muldi3(int64_t, int64_t);
int64_t __ashldi3(int64_t, int);
int64_t __ashrdi3(int64_t, int);
int64_t __lshrdi3(int64_t, int);
double __adddf3(double, double);
double __subdf3(double, double);
double __muldf3(double, double);
double __divdf3(double, double);
double __floatsidf(int);
double __floatdidf(int64_t);
}

class JitHelp {
public:
    static int32_t fbits(float f) { return __builtin_bit_cast(int32_t, f); }
    static float bitsf(int32_t i) { return __builtin_bit_cast(float, i); }
    static int32_t frem(int32_t a, int32_t b) { return fbits(fmodf(bitsf(a), bitsf(b))); }
    static double drem(double a, double b) { return fmod(a, b); }
    static int64_t f2l(int32_t a) {
        float v = bitsf(a);
        if(v != v) return 0;
        if(v >= 9223372036854775808.0f) return INT64_MAX;
        if(v <= -9223372036854775808.0f) return INT64_MIN;
        return (int64_t)v;
    }
    static double f2d(int32_t a) { return (double)bitsf(a); }
    static int32_t l2f(int64_t a) { return fbits((float)a); }
    static int32_t d2f(double a) { return fbits((float)a); }
    static int32_t d2i(double v) {
        if(v != v) return 0;
        if(v >= 2147483647.0) return INT32_MAX;
        if(v <= -2147483648.0) return INT32_MIN;
        return (int32_t)v;
    }
    static int64_t d2l(double v) {
        if(v != v) return 0;
        if(v >= 9223372036854775808.0) return INT64_MAX;
        if(v <= -9223372036854775808.0) return INT64_MIN;
        return (int64_t)v;
    }
    static int32_t dcmpl(double a, double b) { return (a > b) ? 1 : (a == b) ? 0 : -1; }
    static int32_t dcmpg(double a, double b) { return (a < b) ? -1 : (a == b) ? 0 : 1; }
};

class JitHelpVm {
public:
    static JObject *newSlow(FExec *e, JClass *cls, int32_t count) {
        Flint *flint = e->getFlint();
        if(cls->gcKind() == JClass::GC_OBJECT) return flint->newObject(e, cls, Flint::ALLOC_JAVA);
        if(count < 0) {
            e->throwNew(flint->findClass(e, "java/lang/NegativeArraySizeException"), "Size of the array is a negative number");
            return NULL;
        }
        JObject *o = flint->newArray(e, cls, (uint32_t)count, Flint::ALLOC_JAVA);
        if(o != NULL) o->clearData();
        return o;
    }
};

/* ---- compiler ----------------------------------------------------------------------------------- */
class JitCompiler {
public:
    JitCompiler(Flint *flint, FExec *ctx, MethodInfo *m) : flint(flint), ctx(ctx), m(m), ld(m->loader) {
        CodeAttribute *ca = (CodeAttribute *)m->code;
        bc = (const uint8_t *)&((ExceptionTable *)ca->data)[ca->exceptionLength];
        len = ca->codeLength;
        maxLocals = ca->maxLocals;
        maxStack = ca->maxStack;
        nExc = ca->exceptionLength;
    }

    static bool initStubs(void);
    static void throwOverflow(FExec *e) { e->throwNew(e->getFlint()->findClass(e, "java/lang/StackOverflowError")); }
    static bool fastStore(FExec *e, JObject *array, JObject *value);
    static uint32_t instanceOf(FExec *e, JObject *obj, JClass *type);
    static MethodInfo *dispatch(ConstMethod *c, JObject *obj);
    static void leaveFixup(FExec *e) {
        e->code = e->method->getCode();
        e->locals = &e->stack[e->startSp + 1];
    }
    static uint32_t pcOf(FExec *e) { return e->pc; }
    static int32_t *localsOf(FExec *e) { return e->locals; }
    static MethodInfo *methodOf(FExec *e) { return e->method; }
    static void clearException(FExec *e) { e->excp = NULL; }
    static int32_t *limitOf(FExec *e) { return e->jitLimit; }

    bool run(bool longBranches);
    uint32_t *start;            /* code start (method entry) */
    std::vector<uint32_t> table;
    std::vector<MethodInfo *> callees;
    uint32_t words(void) const { return (uint32_t)(out - base); }
    uint32_t bytecodes(void) const { return len; }
    uint32_t *limit;
    uint32_t *base;
    bool tooFar;
    bool outOfSpace;

private:
    Flint *flint;
    FExec *ctx;
    MethodInfo *m;
    ClassLoader *ld;
    const uint8_t *bc;
    uint32_t len, maxLocals, maxStack, nExc;

    uint32_t *out;
    bool fail;
    bool thisFixed;             /* instance method that never assigns local 0: `this` is never null */
    bool longBr;
    uint32_t pc, oplen;

    struct Ent { uint8_t kind; uint8_t reg; bool inMem; int32_t k; };
    enum { MEM = 0, REG = 1, CONST = 2 };
    std::vector<Ent> st;
    uint32_t d;
    struct Reg { int16_t refs; int16_t local; uint32_t stamp; bool pin; bool nonNull; bool fixed; uint8_t len; uint16_t minLen; uint32_t hi; uint8_t f; };      /* f: FP register with the same bits + 1, or 0 */
    uint8_t fOwner[32];         /* FP register -> the integer register it mirrors, or 0 */
    uint32_t fNext;
    Reg rg[32];
    std::vector<uint8_t> localReg;
    uint32_t clock;

    std::vector<int16_t> depth;     /* operand stack depth at each bytecode, -1 = unreachable */
    std::vector<uint8_t> flags;     /* LEADER / LOOP per bytecode */
    enum { LEADER = 1, LOOP = 2, COLD = 4, START = 8 };
    void dropCold(void);
    std::vector<uint32_t *> label;

    /* Innermost loops with their hottest locals pinned to registers for the whole loop. Entered only
     * through the head (after a preheader that loads the registers) or through table entries, which
     * load them too. Integer locals are written back when the loop is left (exit stubs, edges, calls);
     * references stay write-through, the collector must see them. */
    struct Loop {
        uint32_t head, end;             /* bytecode [head, end) */
        uint32_t n;
        uint16_t loc[10];
        uint8_t reg[10];
        uint8_t len[10];                /* register with the length of this array (0 if null), or 0 */
        bool mod[10], ref[10], nn[10];  /* assigned in the loop; reference; null-checked in the preheader */
        uint32_t nk;                    /* constants in registers */
        int32_t kval[3];
        uint8_t kreg[3];
        uint32_t *pre;                  /* preheader (entry from outside) */
    };
    std::vector<Loop> loops;
    std::vector<int16_t> loopAt;        /* per bytecode: index of the loop it is in, or -1 */
    std::vector<uint8_t> pinOf;         /* per local: pinned register in the current loop, 0 = none */
    int32_t cur;                        /* loop being generated, or -1 */
    bool hoist;

    enum { FIX_B, FIX_J, FIX_ABS };
    struct Fix { uint32_t *at; uint32_t target; uint8_t type; bool outer; };
    std::vector<Fix> fixes;
    enum { EXIT_EDGE = 100, EXIT_ENTRY = 101 };           /* ExitStub.why: leave the loop towards bytecode `pc` */
    struct ExitStub { uint32_t pc; uint32_t d; uint8_t why; int32_t loop; std::vector<Ent> st; std::vector<Fix> uses; };
    std::vector<ExitStub> exits;
    uint32_t *firstPending;
    uint32_t *dataAt;
    uint32_t *syncAt, *exitAt, *missAt, *callAt, *newAt;    /* per-method thunks into the shared routines */

    /* --- encoders --- */
    void w(uint32_t insn) { if(out >= limit) { fail = true; outOfSpace = true; return; } *out++ = insn; }
    void r(uint32_t op, uint32_t f3, uint32_t f7, uint32_t rd, uint32_t a, uint32_t b) { w(op | rd << 7 | f3 << 12 | a << 15 | b << 20 | f7 << 25); }
    void i(uint32_t op, uint32_t f3, uint32_t rd, uint32_t a, int32_t imm) {
        if(imm < -2048 || imm > 2047) { fail = true; return; }
        w(op | rd << 7 | f3 << 12 | a << 15 | ((uint32_t)imm & 0xFFF) << 20);
    }
    void add(uint32_t rd, uint32_t a, uint32_t b) { r(0x33, 0, 0, rd, a, b); }
    void sub(uint32_t rd, uint32_t a, uint32_t b) { r(0x33, 0, 0x20, rd, a, b); }
    void addi(uint32_t rd, uint32_t a, int32_t imm) { i(0x13, 0, rd, a, imm); }
    void mv(uint32_t rd, uint32_t a) { if(rd != a) addi(rd, a, 0); }
    void andi(uint32_t rd, uint32_t a, int32_t imm) { i(0x13, 7, rd, a, imm); }
    void slli(uint32_t rd, uint32_t a, uint32_t s) { r(0x13, 1, 0, rd, a, s & 31); }
    void srli(uint32_t rd, uint32_t a, uint32_t s) { r(0x13, 5, 0, rd, a, s & 31); }
    void srai(uint32_t rd, uint32_t a, uint32_t s) { r(0x13, 5, 0x20, rd, a, s & 31); }
    void load(uint32_t f3, uint32_t rd, uint32_t a, int32_t off) { i(0x03, f3, rd, a, off); }
    void lw(uint32_t rd, uint32_t a, int32_t off) { load(2, rd, a, off); }
    void store(uint32_t f3, uint32_t v, uint32_t a, int32_t off) {
        if(off < -2048 || off > 2047) { fail = true; return; }
        uint32_t o = (uint32_t)off & 0xFFF;
        w(0x23 | (o & 31) << 7 | f3 << 12 | a << 15 | v << 20 | (o >> 5) << 25);
    }
    void sw(uint32_t v, uint32_t a, int32_t off) { store(2, v, a, off); }
    void li(uint32_t rd, int32_t v) {
        if(v >= -2048 && v <= 2047) { addi(rd, ZERO, v); return; }
        uint32_t hi = ((uint32_t)v + 0x800) >> 12;
        w(0x37 | rd << 7 | hi << 12);
        int32_t lo = (int32_t)((uint32_t)v << 20) >> 20;
        if(lo) addi(rd, rd, lo);
    }
    void lp(uint32_t rd, const void *p) { li(rd, (int32_t)p); }
    void addImm(uint32_t rd, uint32_t a, int32_t imm) {
        if(imm >= -2048 && imm <= 2047) addi(rd, a, imm);
        else { li(T2, imm); add(rd, a, T2); }
    }
    static uint32_t encB(uint32_t f3, uint32_t a, uint32_t b, int32_t off) {
        uint32_t o = (uint32_t)off;
        return 0x63 | ((o >> 11) & 1) << 7 | ((o >> 1) & 15) << 8 | f3 << 12 | a << 15 | b << 20 | ((o >> 5) & 63) << 25 | ((o >> 12) & 1) << 31;
    }
public:
    static uint32_t encJ(uint32_t rd, int32_t off) {
        uint32_t o = (uint32_t)off;
        return 0x6F | rd << 7 | ((o >> 12) & 255) << 12 | ((o >> 11) & 1) << 20 | ((o >> 1) & 1023) << 21 | ((o >> 20) & 1) << 31;
    }
private:
    void j(const void *target) {            /* anywhere in the code buffer (+-1 MiB) */
        int32_t off = (int32_t)((intptr_t)target - (intptr_t)out);
        w(encJ(ZERO, off));
    }
    void jal(const void *target) { int32_t off = (int32_t)((intptr_t)target - (intptr_t)out); w(encJ(RA, off)); }
    void jr(uint32_t a) { w(0x67 | a << 15); }
    void callC(const void *fn) {
        uint32_t v = (uint32_t)fn;
        uint32_t hi = (v + 0x800) >> 12;
        w(0x37 | T0 << 7 | hi << 12);
        w(0x67 | RA << 7 | T0 << 15 | (v & 0xFFF) << 20);
    }
    void patch(const Fix &f, uint32_t *target) {
        if(f.type == FIX_ABS) { *f.at = (uint32_t)target; return; }
        int32_t off = (int32_t)((intptr_t)target - (intptr_t)f.at);
        if(f.type == FIX_B) {
            if(off < -4096 || off > 4094) { tooFar = true; return; }
            uint32_t v = *f.at;
            *f.at = encB((v >> 12) & 7, (v >> 15) & 31, (v >> 20) & 31, off);
        }
        else *f.at = encJ((*f.at >> 7) & 31, off);
    }
    /* forward skip inside one bytecode */
    uint32_t *bcond(uint32_t f3, uint32_t a, uint32_t b) { uint32_t *at = out; w(encB(f3, a, b, 0)); return at; }
    void here(uint32_t *at) { if(!fail) { Fix f = { at, 0, FIX_B, false }; patch(f, out); } }
    enum { BEQ = 0, BNE = 1, BLT = 4, BGE = 5, BLTU = 6, BGEU = 7 };

    /* --- FPU registers ---
     * Values live in integer registers (and in frame slots); FP registers only mirror some of them, so that
     * a float that was just computed or used need not be moved over again. */
    void unbindF(uint32_t k) { if(rg[k].f) { fOwner[rg[k].f - 1] = 0; rg[k].f = 0; } }
    void dropF(void) { for(uint32_t k = 0; k < 32; k++) { rg[k].f = 0; fOwner[k] = 0; } }
    void bindF(uint32_t k, uint32_t f) {
        unbindF(k);
        if(fOwner[f]) rg[fOwner[f]].f = 0;
        fOwner[f] = (uint8_t)k;
        rg[k].f = (uint8_t)(f + 1);
    }
    uint32_t newF(uint32_t not1 = 99, uint32_t not2 = 99) {
        static const uint8_t POOL[] = { 0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17 };     /* ft0-ft7, fa0-fa7 */
        uint32_t f;
        do { f = POOL[fNext++ & 15]; } while(f == not1 || f == not2);
        if(fOwner[f]) { rg[fOwner[f]].f = 0; fOwner[f] = 0; }
        return f;
    }
    uint32_t inF(uint32_t k, uint32_t keep = 99) {
        if(k != ZERO && rg[k].f) return rg[k].f - 1u;
        uint32_t f = newF(keep);
        toF(f, k);
        if(k != ZERO) bindF(k, f);
        return f;
    }
    void pushF(uint32_t f) {
        uint32_t q = alloc();
        fromF(q, f);
        bindF(q, f);
        pushDef(q);
    }

    /* A register with the upper part of an address (kept for the rest of the block: static fields of one
     * class lie next to each other); *lo = the rest, for a load / store. */
    uint32_t base20(const void *p, int32_t *lo) {
        uint32_t v = (uint32_t)p, hi = (v + 0x800) >> 12;
        *lo = (int32_t)(v << 20) >> 20;
        for(uint32_t k = 1; k < 32; k++) if(rg[k].hi == hi) { rg[k].stamp = ++clock; rg[k].pin = true; return k; }
        uint32_t q = alloc();
        w(0x37 | q << 7 | hi << 12);
        rg[q].hi = hi;
        return q;
    }

    /* --- frame slots --- */
    int32_t slotOff(uint32_t idx) const { return (int32_t)(maxLocals + idx) * 4; }

    /* --- registers --- */
    void resetState(uint32_t dep) {
        for(uint32_t k = 0; k < 32; k++) { rg[k].refs = 0; rg[k].local = -1; rg[k].pin = false; rg[k].stamp = 0; rg[k].nonNull = false; rg[k].minLen = 0; rg[k].hi = 0; }
        dropF();
        if(cur >= 0) for(uint32_t k = 0; k < loops[cur].n; k++) rg[loops[cur].reg[k]].nonNull = loops[cur].nn[k];
        for(uint32_t k = 0; k < localReg.size(); k++) localReg[k] = 0;
        d = dep;
        for(uint32_t k = 0; k < d; k++) { st[k].kind = MEM; st[k].inMem = true; }
    }
    void unpin(void) { for(uint32_t k = 0; k < 32; k++) rg[k].pin = false; }
    void dropLocal(uint32_t n) { uint8_t q = localReg[n]; if(q) { rg[q].local = -1; localReg[n] = 0; } }
    /* Allocation order: in code without C calls ahead the caller-saved registers come first (they are
     * free), otherwise the ones that survive a call. sOnly: inside an operation that calls C. */
    bool sOnly, preferS;
    bool allocatable(uint32_t k) const { return !rg[k].pin && !rg[k].fixed && !(sOnly && !(k >= S2 && k <= S11)); }
    uint32_t alloc(void) {
        static const uint8_t T_FIRST[] = { 28, 29, 30, 31, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27 };
        static const uint8_t S_FIRST[] = { 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 12, 13, 14, 15, 16, 17 };
        const uint8_t *pool = preferS ? S_FIRST : T_FIRST;
        uint32_t best = 0;
        for(uint32_t q = 0; q < sizeof(T_FIRST); q++) {
            uint32_t k = pool[q];
            if(!rg[k].refs && rg[k].local < 0 && rg[k].hi == 0 && allocatable(k)) { best = k; break; }
        }
        if(!best) for(uint32_t q = 0; q < sizeof(T_FIRST); q++) {
            uint32_t k = pool[q];
            if(!rg[k].refs && allocatable(k) && (!best || rg[k].stamp < rg[best].stamp)) best = k;
        }
        if(!best) for(uint32_t q = 0; q < d && !best; q++)
            if(st[q].kind == REG && allocatable(st[q].reg)) { best = st[q].reg; spillReg(best); }
        if(!best) { fail = true; return S3; }
        if(rg[best].local >= 0) dropLocal(rg[best].local);
        rg[best].pin = true;
        rg[best].stamp = ++clock;
        rg[best].nonNull = false;
        rg[best].minLen = 0;
        rg[best].hi = 0;
        unbindF(best);
        return best;
    }
    /* A C function is about to be called: nothing may stay in a caller-saved register, and whatever
     * this operation loads from now on goes to ones that survive. */
    void beforeCall(void) {
        for(uint32_t k = 0; k < 32; k++) {
            if(k >= S2 && k <= S11) continue;
            if(rg[k].refs) spillReg(k);
            if(rg[k].local >= 0) dropLocal(rg[k].local);
            rg[k].hi = 0;
        }
        dropF();
        sOnly = true;
    }
    void spillReg(uint32_t q) {
        for(uint32_t k = 0; k < d; k++) if(st[k].kind == REG && st[k].reg == q) {
            if(!st[k].inMem) sw(q, RLV, slotOff(k));
            st[k].kind = MEM; st[k].inMem = true;
        }
        rg[q].refs = 0;
    }
    uint32_t use(uint32_t idx) {            /* operand stack entry -> register (x0 for the constant 0) */
        Ent &e = st[idx];
        if(e.kind == REG) { rg[e.reg].pin = true; rg[e.reg].stamp = ++clock; return e.reg; }
        if(e.kind == CONST && e.k == 0) return ZERO;
        if(e.kind == CONST && cur >= 0) for(uint32_t k = 0; k < loops[cur].nk; k++) if(loops[cur].kval[k] == e.k) {
            e.kind = REG; e.reg = loops[cur].kreg[k];
            rg[e.reg].refs++;
            return e.reg;
        }
        uint32_t q = alloc();
        if(e.kind == CONST) { li(q, e.k); }
        else lw(q, RLV, slotOff(idx));
        bool im = (e.kind == MEM) || e.inMem;
        e.kind = REG; e.reg = (uint8_t)q; e.inMem = im;
        rg[q].refs++;
        return q;
    }
    uint32_t top(uint32_t k) { return use(d - 1 - k); }
    bool isConst(uint32_t k, int32_t *v) const { const Ent &e = st[d - 1 - k]; if(e.kind != CONST) return false; *v = e.k; return true; }
    void drop(uint32_t n) {
        while(n--) { Ent &e = st[--d]; if(e.kind == REG) rg[e.reg].refs--; }
    }
    uint32_t *lastDefEnd;       /* the instruction before this point computed lastDefReg and nothing else */
    uint32_t lastDefReg;
    void pushDef(uint32_t q) { pushReg(q); lastDefEnd = out; lastDefReg = q; }
    void pushReg(uint32_t q) { if(d >= st.size()) { fail = true; return; } Ent &e = st[d++]; e.kind = REG; e.reg = (uint8_t)q; e.inMem = false; rg[q].refs++; }
    void pushConst(int32_t v) { if(d >= st.size()) { fail = true; return; } Ent &e = st[d++]; e.kind = CONST; e.k = v; e.inMem = false; }
    void pushEnt(Ent e) { if(d >= st.size()) { fail = true; return; } e.inMem = false; st[d++] = e; if(e.kind == REG) rg[e.reg].refs++; }
    void toReg(uint32_t idx) { if(st[idx].kind == MEM) use(idx); }
    void flush(uint32_t upTo) {             /* write entries [0, upTo) to their slots; registers stay valid */
        for(uint32_t k = 0; k < upTo; k++) {
            Ent &e = st[k];
            if(e.kind == REG && !e.inMem) { sw(e.reg, RLV, slotOff(k)); e.inMem = true; }
            else if(e.kind == CONST && !e.inMem) {
                uint32_t q = ZERO;
                if(e.k != 0) { li(T0, e.k); q = T0; }
                sw(q, RLV, slotOff(k));
                e.inMem = true;
            }
        }
    }
    uint32_t local(uint32_t n) {
        if(pinOf[n]) return pinOf[n];
        uint8_t q = localReg[n];
        if(q) { rg[q].pin = true; rg[q].stamp = ++clock; return q; }
        uint32_t a = alloc();
        lw(a, RLV, (int32_t)n * 4);
        localReg[n] = (uint8_t)a; rg[a].local = (int16_t)n;
        if(n == 0 && thisFixed) rg[a].nonNull = true;
        return a;
    }
    bool writeBack(uint32_t n) const {
        const Loop &l = loops[cur];
        for(uint32_t k = 0; k < l.n; k++) if(l.loc[k] == n) return !l.ref[k];
        return false;
    }
    /* The pinned register of local n is about to change: operand entries that still mean its old value
     * get a copy. `except` is about to be dropped. */
    bool detach(uint32_t pin, uint32_t except) {
        uint32_t copy = 0;
        for(uint32_t k = 0; k < d; k++) if(k != except && st[k].kind == REG && st[k].reg == pin) {
            if(!copy) { copy = alloc(); mv(copy, pin); rg[copy].nonNull = rg[pin].nonNull; rg[copy].minLen = rg[pin].minLen; }
            st[k].reg = (uint8_t)copy;
            rg[copy].refs++;
            rg[pin].refs--;
        }
        return copy != 0;
    }
    void storeLocal(uint32_t n, uint32_t idx) {      /* local n = operand entry idx (which is then dropped) */
        if(pinOf[n]) {
            uint32_t pin = pinOf[n];
            const Ent &e = st[idx];
            uint32_t *before = out;
            bool copied = detach(pin, idx);
            if(e.kind == CONST) li(pin, e.k);
            else if(e.kind == MEM) lw(pin, RLV, slotOff(idx));
            else if(!copied && before == lastDefEnd && e.reg == lastDefReg && rg[e.reg].refs == 1 && rg[e.reg].local < 0 && !rg[e.reg].fixed)
                out[-1] = (out[-1] & ~(31u << 7)) | pin << 7;       /* compute into the pinned register directly */
            else mv(pin, e.reg);
            rg[pin].nonNull = (e.kind == REG) && rg[e.reg].nonNull;
            rg[pin].minLen = (e.kind == REG) ? rg[e.reg].minLen : 0;
            if(e.kind == REG && e.reg != pin && rg[e.reg].f) bindF(pin, rg[e.reg].f - 1u);
            else if(e.kind != REG || e.reg != pin) unbindF(pin);
            if(!writeBack(n)) sw(pin, RLV, (int32_t)n * 4);
            return;
        }
        uint32_t q = use(idx);
        sw(q, RLV, (int32_t)n * 4);
        dropLocal(n);
        /* (not a pinned register: it changes with the local it belongs to, and this one does not) */
        if(q != ZERO && rg[q].local < 0 && !rg[q].fixed) { localReg[n] = (uint8_t)q; rg[q].local = (int16_t)n; }
    }

    /* --- exits --- */
    void storeBack(int32_t loop) {          /* written-back locals of the loop -> memory */
        if(loop < 0) return;
        const Loop &l = loops[loop];
        for(uint32_t k = 0; k < l.n; k++) if(l.mod[k] && !l.ref[k]) sw(l.reg[k], RLV, (int32_t)l.loc[k] * 4);
    }
    bool hasBack(int32_t loop) const {
        if(loop < 0) return false;
        const Loop &l = loops[loop];
        for(uint32_t k = 0; k < l.n; k++) if(l.mod[k] && !l.ref[k]) return true;
        return false;
    }
    void loadPinned(int32_t loop) {
        const Loop &l = loops[loop];
        for(uint32_t k = 0; k < l.n; k++) {
            lw(l.reg[k], RLV, (int32_t)l.loc[k] * 4);
            if(l.len[k]) {                          /* a null array behaves like an empty one: every access exits */
                li(l.len[k], 0);
                uint32_t *null = bcond(BEQ, l.reg[k], ZERO);
                lw(l.len[k], l.reg[k], (int32_t)offsetof(JObject, size));
                here(null);
            }
        }
        for(uint32_t k = 0; k < l.nk; k++) li(l.kreg[k], l.kval[k]);
    }
    /* Switch the allocator between loops; emits nothing. */
    void enterLoop(int32_t loop) {
        if(cur >= 0) for(uint32_t k = 0; k < loops[cur].n; k++) {
            pinOf[loops[cur].loc[k]] = 0;
            rg[loops[cur].reg[k]].fixed = false;
            rg[loops[cur].reg[k]].len = 0;
            rg[loops[cur].len[k]].fixed = false;
        }
        if(cur >= 0) for(uint32_t k = 0; k < loops[cur].nk; k++) rg[loops[cur].kreg[k]].fixed = false;
        cur = loop;
        if(cur >= 0) for(uint32_t k = 0; k < loops[cur].n; k++) {
            pinOf[loops[cur].loc[k]] = loops[cur].reg[k];
            rg[loops[cur].reg[k]].fixed = true;
            rg[loops[cur].reg[k]].len = loops[cur].len[k];
            if(loops[cur].len[k]) rg[loops[cur].len[k]].fixed = true;
        }
        if(cur >= 0) for(uint32_t k = 0; k < loops[cur].nk; k++) rg[loops[cur].kreg[k]].fixed = true;
    }
    uint32_t newExit(uint8_t why) {
        if(!exits.empty()) {
            ExitStub &x = exits.back();
            if(x.pc == pc && x.d == d && x.why == why && x.loop == cur && x.st.size() == d) {
                bool same = true;
                for(uint32_t k = 0; k < d && same; k++) {
                    const Ent &a = x.st[k], &b = st[k];
                    if(a.kind != b.kind || a.inMem != b.inMem || (a.kind == REG && a.reg != b.reg) || (a.kind == CONST && a.k != b.k)) same = false;
                }
                if(same) return exits.size() - 1;
            }
        }
        ExitStub x;
        x.pc = pc; x.d = d; x.why = why; x.loop = cur;
        x.st.assign(st.begin(), st.begin() + d);
        exits.push_back(x);
        return exits.size() - 1;
    }
    void exitIf(uint32_t f3, uint32_t a, uint32_t b, uint8_t why = FJit::EXIT_INTERPRET) {
        uint32_t x = newExit(why);
        if(firstPending == NULL) firstPending = out;
        Fix f = { out, 0, FIX_B, false };
        w(encB(f3, a, b, 0));
        exits[x].uses.push_back(f);
    }
    void exitNow(uint8_t why) {
        uint32_t x = newExit(why);
        if(firstPending == NULL) firstPending = out;
        Fix f = { out, 0, FIX_J, false };
        w(encJ(ZERO, 0));
        exits[x].uses.push_back(f);
    }
    void emitExits(void) {
        for(uint32_t k = 0; k < exits.size() && !fail; k++) {
            ExitStub &x = exits[k];
            for(uint32_t q = 0; q < x.uses.size(); q++) patch(x.uses[q], out);
            for(uint32_t q = 0; q < x.d && x.why != FJit::EXIT_EXCEPTION && x.why != EXIT_EDGE; q++) {
                const Ent &e = x.st[q];
                if(e.inMem) continue;
                if(e.kind == REG) sw(e.reg, RLV, slotOff(q));
                else if(e.kind == CONST) { uint32_t v = ZERO; if(e.k) { li(T0, e.k); v = T0; } sw(v, RLV, slotOff(q)); }
            }
            storeBack(x.loop);
            if(x.why == FJit::EXIT_EXCEPTION) j(jitExcStub);
            else if(x.why == EXIT_EDGE) { int32_t in = cur; cur = -1; jumpTo(x.pc); cur = in; }
            else {
                if(x.why == EXIT_ENTRY) { lp(T3, dataAt); jal(jitEntryExit); }
                else jal(x.why == FJit::EXIT_MISS ? missAt : exitAt);
                w(x.pc | x.d << 16);
            }
        }
        exits.clear();
        firstPending = NULL;
    }
    /* Exit stubs must stay within conditional-branch range of their uses. */
    void maybeIsland(bool dead) {
        if(firstPending == NULL) return;
        uint32_t pendingWords = 0;
        for(uint32_t k = 0; k < exits.size(); k++) pendingWords += 2 + 2 * exits[k].d + (exits[k].loop >= 0 ? 5 : 0);
        uint32_t dist = (uint32_t)(out - firstPending) + pendingWords;
        if(dist < 600 && !(dead && dist > 300)) return;
        if(dead) { emitExits(); return; }
        uint32_t *over = out;
        w(encJ(ZERO, 0));
        emitExits();
        Fix f = { over, 0, FIX_J, false };
        if(!fail) patch(f, out);
    }

    void forceIsland(void) {
        if(firstPending == NULL) return;
        uint32_t *over = out;
        w(encJ(ZERO, 0));
        emitExits();
        Fix f = { over, 0, FIX_J, false };
        if(!fail) patch(f, out);
    }

    /* Leave if q is null; remembered, so a reference is checked once per block (`this` never). */
    void nullCheck(uint32_t q) {
        if(q != ZERO && rg[q].nonNull) return;
        exitIf(BEQ, q, ZERO);
        if(q != ZERO) rg[q].nonNull = true;
    }

    /* --- labels --- */
    /* Native address of a bytecode target as seen from the current loop: a loop is entered from outside
     * through its preheader. */
    uint32_t *labelFor(uint32_t target, bool *outer) const {
        int32_t l = loopAt[target];
        *outer = (l >= 0 && l != cur && loops[l].head == target);
        return *outer ? loops[l].pre : label[target];
    }
    void branchTo(uint32_t f3, uint32_t a, uint32_t b, uint32_t target) {
        if(cur >= 0 && loopAt[target] != cur && hasBack(cur)) {     /* leaves the loop: write back on the way */
            ExitStub x;
            x.pc = target; x.d = 0; x.why = EXIT_EDGE; x.loop = cur;
            if(firstPending == NULL) firstPending = out;
            Fix f = { out, 0, FIX_B, false };
            w(encB(f3, a, b, 0));
            x.uses.push_back(f);
            exits.push_back(x);
            return;
        }
        bool outer;
        uint32_t *l = labelFor(target, &outer);
        if(l != NULL) {
            int32_t off = (int32_t)((intptr_t)l - (intptr_t)out);
            if(off >= -4096) { w(encB(f3, a, b, off)); return; }
            w(encB(f3 ^ 1, a, b, 8));
            j(l);
            return;
        }
        if(longBr || (target > pc && target - pc > 150)) {
            w(encB(f3 ^ 1, a, b, 8));
            jumpTo(target);
            return;
        }
        Fix f = { out, target, FIX_B, outer };
        fixes.push_back(f);
        w(encB(f3, a, b, 0));
    }
    void plainBranch(uint32_t f3, uint32_t a, uint32_t b, uint32_t target) {     /* already written back */
        bool outer;
        labelFor(target, &outer);
        w(encB(f3 ^ 1, a, b, 8));
        jumpTo(target);
    }
    void jumpTo(uint32_t target) {          /* (the caller has written back if this leaves a loop) */
        bool outer;
        uint32_t *l = labelFor(target, &outer);
        if(l != NULL) { j(l); return; }
        Fix f = { out, target, FIX_J, outer };
        fixes.push_back(f);
        w(encJ(ZERO, 0));
    }
    void leaveCheck(uint32_t target) { if(cur >= 0 && loopAt[target] != cur) storeBack(cur); }

    /* --- analysis --- */
    uint32_t u2(uint32_t at) const { return (uint32_t)(bc[at] << 8) | bc[at + 1]; }
    int32_t s2(uint32_t at) const { return (int16_t)u2(at); }
    int32_t s4(uint32_t at) const { return (int32_t)((uint32_t)bc[at] << 24 | (uint32_t)bc[at + 1] << 16 | (uint32_t)bc[at + 2] << 8 | bc[at + 3]); }
    static uint32_t descSize(char c) { return (c == 'V') ? 0 : (c == 'J' || c == 'D') ? 2 : 1; }
    static char retChar(const char *desc) { while(*desc != ')') desc++; return desc[1]; }
    uint32_t insnLen(uint32_t at) const;
    bool effect(uint32_t at, int32_t *delta);
    bool analyze(void);
    void findLoops(void);
    bool blockCalls(uint32_t at) {        /* any C call before the next join point? */
        do { if(callsC(at)) return true; at += insnLen(at); } while(at < len && !(flags[at] & LEADER) && depth[at] >= 0);
        return false;
    }
    bool callsC(uint32_t at);
    std::vector<std::pair<uint32_t, uint32_t>> edges;       /* branch (from, to) */

    /* --- code generation --- */
    void prologue(void);
    bool gen(void);
    /* Allocation by the VM: a1 = class, a0 = element count of an array -> a0 = object. The operand stack must
     * be in memory; all registers but a0, a1, t0-t2 survive. */
    void newSlow(void) {
        dropF();
        jal(newAt);
        w(pc | d << 16);
        excIfZero(A0);
    }
    /* C helper fn(exec, a0, a1) -> a0 that cannot be a safepoint: keeps the same registers. */
    void callHelper(const void *fn) { dropF(); lp(T2, fn); jal(jitSaveCall); }
    void poll(void) { lw(T0, REX, offsetof(FExec, jitLimit)); exitIf(BEQ, T0, ZERO); }
    void syncState(uint32_t extra = 0) { jal(syncAt); w(pc | (d + extra) << 16); }
    void excIf(uint32_t f3, uint32_t q) {           /* an exception is pending: just leave */
        for(uint32_t k = 0; k < exits.size(); k++) if(exits[k].why == FJit::EXIT_EXCEPTION && exits[k].loop == cur) {
            Fix f = { out, 0, FIX_B, false };
            w(encB(f3, q, ZERO, 0));
            exits[k].uses.push_back(f);
            return;
        }
        ExitStub x;
        x.pc = pc; x.d = 0; x.why = FJit::EXIT_EXCEPTION; x.loop = cur;
        exits.push_back(x);
        if(firstPending == NULL) firstPending = out;
        Fix f = { out, 0, FIX_B, false };
        w(encB(f3, q, ZERO, 0));
        exits.back().uses.push_back(f);
    }
    void excIfZero(uint32_t q) { excIf(BEQ, q); }
    ConstField *instanceField(uint16_t idx);
    ConstField *staticField(uint16_t idx);
    JClass *classConst(uint16_t idx);
    MethodInfo *staticCallee(ConstMethod *c);
    void resume(uint32_t at, uint32_t dep) {
        table[at] = (uint32_t)out;
        resetState(dep);
        if(cur >= 0) loadPinned(cur);       /* the callee used these registers */
        preferS = at < len && blockCalls(at);
    }
    void callJava(MethodInfo *callee, uint32_t argc, uint32_t oplen, bool dynamic, JObject *staticMonitor);
    void callNative(MethodInfo *callee, uint32_t argc);
    void genInvoke(uint8_t op);
    void genReturn(uint32_t n);
    void binI(uint32_t f3, uint32_t f7);
    bool divConst(int32_t k, bool rem);
    void call2d(const void *fn, uint32_t argWords, uint32_t retWords);
    void arrayLoad(uint32_t f3, uint32_t shift, bool wide);
    void boundsConst(uint32_t arr, int32_t k);
    void arrayStore(uint32_t f3, uint32_t shift, uint32_t vwords, bool ref);
    void fieldGet(uint8_t op, ConstField *f);
    void fieldPut(uint8_t op, ConstField *f);
    enum Inline : uint8_t { IN_NO, IN_NOTHING, IN_GETFIELD, IN_PUTFIELD, IN_GETSTATIC, IN_CONST, IN_CHARAT, IN_LENGTH, IN_ABS, IN_MIN, IN_MAX };
    Inline inlineKind(MethodInfo *mi, uint32_t argc) const;
    MethodInfo *knownCallee(uint32_t at, uint32_t *argc);
    bool inlined(uint32_t at);
    bool tryInline(MethodInfo *mi, uint32_t argc);
    void cmpBranch(uint32_t f3, uint32_t a, uint32_t b, uint32_t nDrop, uint32_t target);
    uint32_t dupFrom;           /* != 0: generating a copy of the loop head in place of the goto here */
    bool canRotate(uint32_t head);
    void push64(uint32_t lo, uint32_t hi) { pushReg(lo); pushReg(hi); }
    void fcmp(bool isG);
    void toF(uint32_t f, uint32_t q) { w(0xF0000053u | f << 7 | q << 15); }     /* fmv.w.x */
    void fromF(uint32_t q, uint32_t f) { w(0xE0000053u | q << 7 | f << 15); }   /* fmv.x.w */
};

bool JitCompiler::fastStore(FExec *e, JObject *array, JObject *value) {
    if(array->type == e->objectArrayCls) return true;
    JClass *vt = value->type;
    if(vt == NULL || e->tcache == NULL) return false;
    const FExec::TCEntry *t = &e->tcache[(((uint32_t)vt >> 3) ^ ((uint32_t)array->type >> 5) ^ 1) & (FExec::TC_SIZE - 1)];
    return t->from == vt && t->to == (JClass *)((uint32_t)array->type | 1) && t->result;
}

/* 0 / 1, or 2 = not known yet (the interpreter finds out and caches it) */
uint32_t JitCompiler::instanceOf(FExec *e, JObject *obj, JClass *type) {
    JClass *from = obj->type;
    if(from == type) return 1;
    if(from == NULL || e->tcache == NULL) return 2;
    const FExec::TCEntry *t = &e->tcache[(((uint32_t)from >> 3) ^ ((uint32_t)type >> 5)) & (FExec::TC_SIZE - 1)];
    return (t->from == from && t->to == type) ? t->result : 2;
}

/* The plain Java method a virtual call site invokes for this receiver, or NULL: the interpreter takes
 * over (first call for this class, native or synchronized method). */
MethodInfo *JitCompiler::dispatch(ConstMethod *c, JObject *obj) {
    if(obj->type == NULL) return NULL;
    MethodInfo *mi = c->icFind(obj->type);
    if(mi == NULL || (mi->accessFlag & (METHOD_NATIVE | METHOD_SYNCHRONIZED | METHOD_CLINIT | METHOD_ABSTRACT | METHOD_UNLOADED))) return NULL;
    if(mi->jitEntry == NULL) mi->jitEntry = jitCallStub;
    return mi;
}

/* ---- references: resolved at compile time when the class is loaded (and, where it matters, initialized)
 * already; compiling never loads or initializes a class. NULL = not now. */
ConstField *JitCompiler::instanceField(uint16_t idx) {
    ConstField *f = ld->getConstField(ctx, idx);
    if(f == NULL) return NULL;
    if(f->isResolved()) return f;
    ClassLoader *owner = flint->loadedClass(f->className);
    if(owner == NULL || !owner->instReady) return NULL;
    const FieldInfo *decl = NULL;
    for(ClassLoader *c = owner; c != NULL && decl == NULL; ) {
        for(uint16_t k = 0; k < c->getFieldsCount(); k++) {
            const FieldInfo *fi = c->getFieldInfo(k);
            if(!(fi->accessFlag & FIELD_STATIC) && fi->hash == f->nameAndType->hash &&
               strcmp(fi->name, f->nameAndType->name) == 0 && strcmp(fi->desc, f->nameAndType->desc) == 0) { decl = fi; break; }
        }
        c = (c->getSuperClassName() != NULL) ? flint->loadedClass(c->getSuperClassName()) : NULL;
    }
    if(decl == NULL) return NULL;
    for(uint16_t k = 0; k < owner->instCount; k++)
        if(owner->instFields[k] == decl) { f->fieldIndex = k | 0x80000000; return f; }
    return NULL;
}

ConstField *JitCompiler::staticField(uint16_t idx) {
    ConstField *f = ld->getConstField(ctx, idx);
    if(f == NULL) return NULL;
    if(f->staticValue != NULL) return f;
    ClassLoader *owner = f->loader;
    if(owner == NULL) {
        ClassLoader *named = flint->loadedClass(f->className);
        if(named == NULL) return NULL;
        for(uint16_t k = 0; k < named->getFieldsCount(); k++) {      /* declared there itself (the usual case) */
            const FieldInfo *fi = named->getFieldInfo(k);
            if((fi->accessFlag & FIELD_STATIC) && fi->hash == f->nameAndType->hash &&
               strcmp(fi->name, f->nameAndType->name) == 0 && strcmp(fi->desc, f->nameAndType->desc) == 0) { owner = named; break; }
        }
        if(owner == NULL) return NULL;
    }
    if(owner->getStaticInitStatus() != INITIALIZED) return NULL;
    FieldValue *fv = owner->getStaticField(ctx, f);
    if(fv == NULL) return NULL;
    f->loader = owner;
    f->staticValue = fv;
    return f;
}

JClass *JitCompiler::classConst(uint16_t idx) {
    if(!ld->isConstResolved(idx)) {
        const char *name = ld->getConstClassName(idx);
        if(name[0] == '[' || flint->loadedClass(name) == NULL) return NULL;
        if(ld->getConstClass(ctx, idx) == NULL) return NULL;
    }
    return (JClass *)ld->constValue(idx);
}

MethodInfo *JitCompiler::staticCallee(ConstMethod *c) {
    if(c->methodInfo != NULL) return c->methodInfo;
    if(c->className[0] == '[') return NULL;
    ClassLoader *named = flint->loadedClass(c->className);
    if(named == NULL) return NULL;
    for(ClassLoader *s = named; s != NULL; ) {           /* the superclasses are loaded if the class is used */
        if(s->getSuperClassName() == NULL) break;
        s = flint->loadedClass(s->getSuperClassName());
        if(s == NULL) return NULL;
    }
    MethodInfo *mi = flint->findMethod(ctx, named->getThisClass(ctx), c->nameAndType);
    ctx->excp = NULL;
    if(mi == NULL || mi->loader->getStaticInitStatus() != INITIALIZED) return NULL;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    c->methodInfo = mi;
    return mi;
}

static const uint8_t OP_LEN[256] = {
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 2,3,2,3,3,2,2,2,2,2,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,2,2,2,2,2,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,3,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,3,3,3,3,3,3,3,
    3,3,3,3,3,3,3,3,3,2,0,0,1,1,1,1, 1,1,3,3,3,3,3,3,3,5,5,3,2,3,1,1,
    3,3,1,1,0,4,3,3,5,5,0,0, 3,3,3,3, 3,3,3,3,3,3,3,3,3,3,3,3, 0,0,0,0,
};

uint32_t JitCompiler::insnLen(uint32_t at) const {
    uint8_t op = bc[at];
    if(op == OP_TABLESWITCH) {
        uint32_t t = (at + 4) & ~3u;
        return t + 12 + 4 * (uint32_t)(s4(t + 8) - s4(t + 4) + 1) - at;
    }
    if(op == OP_LOOKUPSWITCH) {
        uint32_t t = (at + 4) & ~3u;
        return t + 8 + 8 * (uint32_t)s4(t + 4) - at;
    }
    if(op == OP_WIDE) return (bc[at + 1] == OP_IINC) ? 6 : 4;
    return OP_LEN[op];
}

/* Net effect of an instruction on the operand stack depth. */
bool JitCompiler::effect(uint32_t at, int32_t *delta) {
    static const int8_t FX[0xAC] = {
        0,1,1,1,1,1,1,1,1,2,2,1,1,1,2,2, 1,1,1,1,2,1,2,1,2,1,1,1,1,1,2,2,
        2,2,1,1,1,1,2,2,2,2,1,1,1,1,-1,0, -1,0,-1,-1,-1,-1,-1,-2,-1,-2,-1,-1,-1,-1,-1,-2,
        -2,-2,-2,-1,-1,-1,-1,-2,-2,-2,-2,-1,-1,-1,-1,-3, -4,-3,-4,-3,-3,-3,-3,-1,-2,1,1,1,2,2,2,0,
        -1,-2,-1,-2,-1,-2,-1,-2,-1,-2,-1,-2,-1,-2,-1,-2, -1,-2,-1,-2,0,0,0,0,-1,-1,-1,-1,-1,-1,-1,-2,
        -1,-2,-1,-2,0,1,0,1,-1,-1,0,0,1,1,-1,0, -1,0,0,0,-3,-1,-1,-3,-3,-1,-1,-1,-1,-1,-1,-2,
        -2,-2,-2,-2,-2,-2,-2,0,1,0,-1,-1,
    };
    uint8_t op = bc[at];
    switch(op) {
        case OP_GETSTATIC: case OP_PUTSTATIC: case OP_GETFIELD: case OP_PUTFIELD: {
            ConstField *f = ld->getConstField(ctx, (uint16_t)u2(at + 1));
            if(f == NULL) return false;
            int32_t n = (int32_t)descSize(f->nameAndType->desc[0]);
            *delta = (op == OP_GETSTATIC) ? n : (op == OP_PUTSTATIC) ? -n : (op == OP_GETFIELD) ? n - 1 : -n - 1;
            return true;
        }
        case OP_INVOKEVIRTUAL: case OP_INVOKESPECIAL: case OP_INVOKESTATIC: case OP_INVOKEINTERFACE: {
            ConstMethod *c = (op == OP_INVOKEINTERFACE) ? (ConstMethod *)ld->getConstInterfaceMethod(ctx, (uint16_t)u2(at + 1)) : ld->getConstMethod(ctx, (uint16_t)u2(at + 1));
            if(c == NULL) return false;
            *delta = (int32_t)descSize(retChar(c->nameAndType->desc)) - (int32_t)c->argc - (op == OP_INVOKESTATIC ? 0 : 1);
            return true;
        }
        case OP_NEW: *delta = 1; return true;
        case OP_NEWARRAY: case OP_ANEWARRAY: case OP_ARRAYLENGTH: case OP_CHECKCAST: case OP_INSTANCEOF: *delta = 0; return true;
        case OP_MONITORENTER: case OP_MONITOREXIT: *delta = -1; return true;
        case OP_MULTIANEWARRAY: *delta = 1 - (int32_t)bc[at + 3]; return true;
        case OP_IFNULL_PTR: case OP_IFNONNULL_PTR: *delta = -1; return true;
        case OP_GOTO_W: *delta = 0; return true;
        case OP_WIDE: {
            uint8_t o2 = bc[at + 1];
            if(o2 == OP_IINC) { *delta = 0; return true; }
            if(o2 >= OP_ILOAD && o2 <= OP_ASTORE) { *delta = FX[o2]; return true; }
            return false;
        }
        case OP_GETFIELD_Q32: case OP_GETFIELD_QA: *delta = 0; return true;
        case OP_GETFIELD_Q64: *delta = 1; return true;
        case OP_PUTFIELD_Q32: case OP_PUTFIELD_QB: case OP_PUTFIELD_QC: case OP_PUTFIELD_QS: *delta = -2; return true;
        case OP_PUTFIELD_Q64: *delta = -3; return true;
        case OP_GETSTATIC_Q32: case OP_GETSTATIC_QA: *delta = 1; return true;
        case OP_GETSTATIC_Q64: *delta = 2; return true;
        case OP_PUTSTATIC_Q32: case OP_PUTSTATIC_QB: case OP_PUTSTATIC_QC: case OP_PUTSTATIC_QS: *delta = -1; return true;
        case OP_PUTSTATIC_Q64: *delta = -2; return true;
        case OP_JSR: case OP_JSRW: case OP_RET: case OP_INVOKEDYNAMIC: case OP_BREAKPOINT: case OP_BREAKPOINT_DUMMY: return false;
        default:
            if(op < 0xAC) { *delta = FX[op]; return true; }
            if(op >= OP_IRETURN && op <= OP_RETURN) { *delta = 0; return true; }
            if(op == OP_ATHROW) { *delta = 0; return true; }
            return false;
    }
}

bool JitCompiler::analyze(void) {
    depth.assign(len, -1);
    flags.assign(len, 0);
    edges.clear();
    std::vector<uint32_t> work;
    auto reach = [&](uint32_t at, int32_t dep, uint32_t from) -> bool {
        if(at >= len || dep < 0 || dep > (int32_t)maxStack) return false;
        if(depth[at] >= 0) return depth[at] == dep;
        depth[at] = (int16_t)dep;
        work.push_back(at);
        (void)from;
        return true;
    };
    auto target = [&](uint32_t from, int32_t off, int32_t dep) -> bool {
        uint32_t t = from + off;
        if(t >= len) return false;
        edges.push_back(std::make_pair(from, t));
        flags[t] |= LEADER;
        if(t <= from) flags[t] |= LOOP;
        return reach(t, dep, from);
    };
    if(!reach(0, 0, 0)) return false;
    for(uint32_t k = 0; k < nExc; k++) {
        ExceptionTable *x = m->getException((uint16_t)k);
        if(x->handlerPc >= len) return false;
        flags[x->handlerPc] |= LEADER | LOOP;           /* the interpreter may hand over here */
        if(!reach(x->handlerPc, 1, 0)) return false;
    }
    while(!work.empty()) {
        uint32_t at = work.back();
        work.pop_back();
        uint8_t op = bc[at];
        int32_t dep = depth[at], fx;
        if(!effect(at, &fx)) return false;
        uint32_t n = insnLen(at);
        if(n == 0 || at + n > len) return false;
        int32_t after = dep + fx;
        switch(op) {
            case OP_GOTO: if(!target(at, s2(at + 1), after)) return false; continue;
            case OP_GOTO_W: if(!target(at, s4(at + 1), after)) return false; continue;
            case OP_IRETURN: case OP_LRETURN: case OP_FRETURN: case OP_DRETURN: case OP_ARETURN: case OP_RETURN: case OP_ATHROW: continue;
            case OP_TABLESWITCH: {
                uint32_t t = (at + 4) & ~3u;
                int32_t cnt = s4(t + 8) - s4(t + 4) + 1;
                if(cnt < 0 || cnt > 4096) return false;
                if(!target(at, s4(t), after)) return false;
                for(int32_t k = 0; k < cnt; k++) if(!target(at, s4(t + 12 + 4 * k), after)) return false;
                continue;
            }
            case OP_LOOKUPSWITCH: {
                uint32_t t = (at + 4) & ~3u;
                int32_t cnt = s4(t + 4);
                if(cnt < 0 || cnt > 4096) return false;
                if(!target(at, s4(t), after)) return false;
                for(int32_t k = 0; k < cnt; k++) if(!target(at, s4(t + 12 + 8 * k), after)) return false;
                continue;
            }
            default: break;
        }
        if((op >= OP_IFEQ && op <= OP_IF_ACMPNE) || op == OP_IFNULL_PTR || op == OP_IFNONNULL_PTR)
            if(!target(at, s2(at + 1), after)) return false;
        if(!reach(at + n, after, at)) return false;
    }
    return true;
}

/* The interpreter quickens a field instruction when it executes it. A block with one that has not been
 * quickened has therefore never run: leave it (and what can only be reached through it) to the
 * interpreter. If it does run often after all, the method gets compiled again. */
void JitCompiler::dropCold(void) {
    if(FJit::threshold < 100 || m->jitTries > 2) return;
    flags[0] |= START;
    for(uint32_t at = 0; at < len; ) {
        uint32_t n = insnLen(at);
        if(n == 0) return;
        if(depth[at] >= 0) {
            uint8_t op = bc[at];
            if(flags[at] & LEADER) flags[at] |= START;
            if(((op >= OP_IFEQ && op <= OP_IF_ACMPNE) || op == OP_IFNULL_PTR || op == OP_IFNONNULL_PTR) && at + n < len) flags[at + n] |= START;
        }
        at += n;
    }
    uint32_t start = 0;
    for(uint32_t at = 0; at < len; at += insnLen(at)) {
        if(flags[at] & START) start = at;
        if(depth[at] >= 0 && (bc[at] == OP_GETFIELD || bc[at] == OP_PUTFIELD || bc[at] == OP_GETSTATIC || bc[at] == OP_PUTSTATIC)) flags[start] |= COLD;
    }
    /* what can still be reached */
    std::vector<uint8_t> live(len, 0);
    std::vector<uint32_t> work;
    auto visit = [&](uint32_t at) { if(at < len && !live[at]) { live[at] = 1; work.push_back(at); } };
    visit(0);
    for(uint32_t k = 0; k < nExc; k++) visit(m->getException((uint16_t)k)->handlerPc);
    while(!work.empty()) {
        uint32_t at = work.back();
        work.pop_back();
        if(flags[at] & COLD) continue;
        for(uint32_t k = 0; k < edges.size(); k++) if(edges[k].first == at) visit(edges[k].second);
        uint8_t op = bc[at];
        if(op == OP_GOTO || op == OP_GOTO_W || op == OP_TABLESWITCH || op == OP_LOOKUPSWITCH || op == OP_ATHROW || (op >= OP_IRETURN && op <= OP_RETURN)) continue;
        visit(at + insnLen(at));
    }
    for(uint32_t at = 0; at < len; at++) if(!live[at]) { depth[at] = -1; flags[at] = 0; }
    uint32_t n = 0;
    for(uint32_t k = 0; k < edges.size(); k++) if(depth[edges[k].first] >= 0 && !(flags[edges[k].first] & COLD)) edges[n++] = edges[k];
    edges.resize(n);
}

/* Does the code for this instruction call a C function (or a Java method)? */
bool JitCompiler::callsC(uint32_t at) {
    switch(bc[at]) {
        case OP_LDIV: case OP_LREM: case OP_LSHL: case OP_LSHR: case OP_LUSHR:
        case OP_FREM: case OP_DADD: case OP_DSUB: case OP_DMUL: case OP_DDIV: case OP_DREM:
        case OP_I2D: case OP_L2F: case OP_L2D: case OP_F2L: case OP_F2D: case OP_D2I: case OP_D2L: case OP_D2F:
        case OP_DCMPL: case OP_DCMPG:
            return true;
        case OP_INVOKEVIRTUAL: case OP_INVOKESPECIAL: case OP_INVOKESTATIC: case OP_INVOKEINTERFACE:
            return !inlined(at);
        default: return false;
    }
}

/* Pick the innermost loops and the locals to keep in registers there. */
void JitCompiler::findLoops(void) {
    loops.clear();
    loopAt.assign(len, -1);
    std::vector<std::pair<uint32_t, uint32_t>> cand;        /* head, end */
    for(uint32_t k = 0; k < edges.size(); k++) {
        uint32_t from = edges[k].first, to = edges[k].second;
        if(to > from) continue;
        uint32_t end = from + insnLen(from);
        bool seen = false;
        for(uint32_t q = 0; q < cand.size(); q++) if(cand[q].first == to) { if(cand[q].second < end) cand[q].second = end; seen = true; }
        if(!seen) cand.push_back(std::make_pair(to, end));
    }
    for(uint32_t k = 0; k < cand.size(); k++) {
        uint32_t head = cand[k].first, end = cand[k].second;
        bool ok = (end - head) <= 2000 && head != 0;        /* (pc 0 is the method entry) */
        for(uint32_t q = 0; q < cand.size() && ok; q++)     /* innermost, no overlap */
            if(q != k && cand[q].first < end && cand[q].second > head && !(cand[q].first <= head && cand[q].second >= end)) ok = false;
        for(uint32_t q = 0; q < edges.size() && ok; q++) {  /* entered through the head only */
            uint32_t from = edges[q].first, to = edges[q].second;
            if(to > head && to < end && (from < head || from >= end)) ok = false;
        }
        if(!ok) continue;
        /* usage of each local */
        std::vector<uint16_t> score(maxLocals + 1, 0);
        std::vector<uint8_t> kind(maxLocals + 1, 0);        /* 1 = int/float use, 2 = reference use, 4 = assigned, 8 = 64-bit, 16 = array */
        std::vector<int16_t> base;                          /* operand stack, roughly: the local an entry was loaded from, or -1 */
        uint32_t calls = 0, sites = 0;
        bool c = false;
        for(uint32_t at = head; at < end; ) {
            uint32_t n = insnLen(at);
            if(n == 0) { ok = false; break; }
            uint8_t op = bc[at];
            uint32_t idx = 0;
            int what = 0;       /* 1 load, 2 store, 3 iinc */
            int type = 0;       /* 0 int, 1 long, 2 float, 3 double, 4 ref */
            if(op == OP_WIDE) { idx = u2(at + 2); op = bc[at + 1]; }
            else if((op >= OP_ILOAD && op <= OP_ALOAD) || (op >= OP_ISTORE && op <= OP_ASTORE) || op == OP_IINC) idx = bc[at + 1];
            if(op >= OP_ILOAD && op <= OP_ALOAD) { what = 1; type = op - OP_ILOAD; }
            else if(op >= OP_ILOAD_0 && op <= OP_ALOAD_3) { what = 1; type = (op - OP_ILOAD_0) >> 2; idx = (op - OP_ILOAD_0) & 3; }
            else if(op >= OP_ISTORE && op <= OP_ASTORE) { what = 2; type = op - OP_ISTORE; }
            else if(op >= OP_ISTORE_0 && op <= OP_ASTORE_3) { what = 2; type = (op - OP_ISTORE_0) >> 2; idx = (op - OP_ISTORE_0) & 3; }
            else if(op == OP_IINC) what = 3;
            if(what && depth[at] >= 0) {
                if(type == 1 || type == 3) { kind[idx] |= 8; if(idx + 1 <= maxLocals) kind[idx + 1] |= 8; }
                else {
                    kind[idx] |= (type == 4) ? 2 : 1;
                    if(what != 1) kind[idx] |= 4;
                    score[idx] += (what == 3) ? 3 : 2;
                    sites++;
                }
            }
            int32_t fx;
            if(depth[at] >= 0 && effect(at, &fx)) {
                if((flags[at] & LEADER) || (int32_t)base.size() != depth[at]) base.assign((uint32_t)depth[at], -1);
                int32_t b = (op >= OP_IALOAD && op <= OP_SALOAD) ? 2 :
                            (op == OP_LASTORE || op == OP_DASTORE) ? 4 : (op >= OP_IASTORE && op <= OP_SASTORE) ? 3 : (op == OP_ARRAYLENGTH) ? 1 : 0;
                if(b != 0 && (int32_t)base.size() >= b && base[base.size() - b] >= 0) kind[base[base.size() - b]] |= 16;
                base.resize((uint32_t)(depth[at] + fx), -1);
                if(!base.empty()) base.back() = (what == 1 && type == 4) ? (int16_t)idx : -1;
            }
            if(depth[at] >= 0 && op >= OP_INVOKEVIRTUAL && op <= OP_INVOKEINTERFACE && !inlined(at)) calls++;
            if(at != head && (flags[at] & LOOP)) calls++;       /* exception handler: entered from the interpreter, too */
            if(depth[at] >= 0 && callsC(at)) c = true;
            at += n;
        }
        if(!ok || sites == 0) continue;
        Loop l;
        l.head = head; l.end = end; l.n = 0; l.pre = NULL; l.nk = 0;
        /* Operations that call C need s registers themselves. */
        uint32_t most = c ? 4 : 10, used = 0;
        while(used < most) {
            uint32_t best = ~0u;
            for(uint32_t q = 0; q < maxLocals; q++) {
                if((kind[q] & 8) || (kind[q] & 3) == 3) continue;       /* 64-bit, or used both as int and reference */
                uint32_t s = score[q];
                uint32_t cost = (calls == 0) ? (c ? 2 : 1) : 2 + calls * 2;             /* reload after every call */
                if((kind[q] & 16) && s) s++;
                if(s <= cost) continue;
                if(best == ~0u || s > score[best]) best = q;
            }
            if(best == ~0u) break;
            l.loc[l.n] = (uint16_t)best;
            l.reg[l.n] = (uint8_t)(S11 - used++);
            l.len[l.n] = 0;
            l.ref[l.n] = (kind[best] & 2) != 0;
            l.mod[l.n] = (kind[best] & 4) != 0;
            /* (after a call the interpreter may continue here in the middle of the loop: no hoisting then) */
            l.nn[l.n] = l.ref[l.n] && !l.mod[l.n] && ((hoist && calls == 0) || (best == 0 && thisFixed));
            score[best] = 0;
            l.n++;
        }
        for(uint32_t q = 0; q < l.n && calls == 0 && !c && used < most; q++)
            if(l.ref[q] && !l.mod[q] && (kind[l.loc[q]] & 16)) l.len[q] = (uint8_t)(S11 - used++);
        /* constants that their instruction cannot hold */
        if(calls == 0 && !c) for(uint32_t at = head, prev = head; at < end; prev = at, at += insnLen(at)) {
            uint8_t op = bc[at], p = bc[prev];
            bool needs = (op >= OP_IF_ICMPEQ && op <= OP_IF_ICMPLE) || op == OP_IMUL || (op >= OP_IASTORE && op <= OP_SASTORE && op != OP_AASTORE);
            if(!needs || prev == at || depth[at] < 0) continue;
            int32_t v = 0;
            if(p == OP_BIPUSH) v = (int8_t)bc[prev + 1];
            else if(p == OP_SIPUSH) v = s2(prev + 1);
            else if(p >= OP_ICONST_M1 && p <= OP_ICONST_5) v = (int32_t)p - OP_ICONST_0;
            else if(p == OP_LDC && ld->constTag(bc[prev + 1]) == CONST_INTEGER) v = (int32_t)ld->constValue(bc[prev + 1]);
            if(v == 0) continue;
            bool have = false;
            for(uint32_t q = 0; q < l.nk; q++) if(l.kval[q] == v) have = true;
            if(have || l.nk == 3 || used >= most) continue;
            l.kval[l.nk] = v;
            l.kreg[l.nk++] = (uint8_t)(S11 - used++);
        }
        if(l.n == 0) continue;
        loops.push_back(l);
        for(uint32_t at = head; at < end; at++) loopAt[at] = (int16_t)(loops.size() - 1);
        /* the body behind the loop condition needs a label (see canRotate) */
        for(uint32_t at = head, n = 0; n < 5; n++) {
            uint8_t op = bc[at];
            at += insnLen(at);
            if(at >= end) break;
            if((op >= OP_IFEQ && op <= OP_IF_ACMPNE) || op == OP_IFNULL_PTR || op == OP_IFNONNULL_PTR) { flags[at] |= LEADER; break; }
        }
    }
}

bool JitCompiler::run(bool longBranches) {
    longBr = longBranches;
    fail = false; tooFar = false; outOfSpace = false;
    firstPending = NULL;
    clock = 0;
    out = base;
    if(slotOff(maxStack) + 64 > 2047 || len > 16000) return false;
    if(!analyze()) return false;
    dropCold();
    thisFixed = !(m->accessFlag & METHOD_STATIC);
    for(uint32_t at = 0; at < len && thisFixed; ) {
        uint8_t op = bc[at];
        if(op == OP_ISTORE_0 || op == OP_LSTORE_0 || op == OP_FSTORE_0 || op == OP_DSTORE_0 || op == OP_ASTORE_0 ||
           (op >= OP_ISTORE && op <= OP_ASTORE && bc[at + 1] == 0) ||
           (op == OP_WIDE && bc[at + 1] >= OP_ISTORE && bc[at + 1] <= OP_ASTORE && u2(at + 2) == 0)) thisFixed = false;
        uint32_t n = insnLen(at);
        if(n == 0) return false;
        at += n;
    }
    st.resize(maxStack + 4);
    localReg.assign(maxLocals + 1, 0);
    pinOf.assign(maxLocals + 1, 0);
    for(uint32_t k = 0; k < 32; k++) { rg[k].fixed = false; rg[k].len = 0; rg[k].minLen = 0; rg[k].hi = 0; }
    cur = -1;
    lastDefEnd = NULL;
    sOnly = false;
    preferS = true;
    hoist = (m->jitTries <= 1);             /* a preheader null check that fails repeatedly gets the method recompiled without */
    findLoops();
    callees.clear();
    fNext = 0;
    label.assign(len, NULL);
    table.assign(len + 1, (uint32_t)jitRetStub);
    fixes.clear();
    exits.clear();
    resetState(0);
    prologue();
    preferS = blockCalls(0);
    if(!gen()) return false;
    emitExits();
    if(fail) return false;
    for(uint32_t k = 0; k < fixes.size(); k++) {
        uint32_t *l = fixes[k].outer ? loops[loopAt[fixes[k].target]].pre : label[fixes[k].target];
        if(l == NULL) return false;
        patch(fixes[k], l);
    }
    return !fail && !tooFar;
}

#define STACK_OFF ((int32_t)offsetof(FExec, stack))

/* Per-method data and thunks into the shared routines (t3 = data; a word after the jal describes the
 * call site: see initStubs). Then the method entry. */
void JitCompiler::prologue(void) {
    uint32_t *data = out;
    dataAt = out;
    w((uint32_t)m);
    w((uint32_t)bc);
    w(maxLocals);
    auto thunk = [&](const void *shared) -> uint32_t * {
        uint32_t *at = out;
        int32_t off = (int32_t)((intptr_t)data - (intptr_t)out);
        w(0x17 | T3 << 7);                  /* auipc t3, 0 */
        addi(T3, T3, off);
        j(shared);
        return at;
    };
    syncAt = thunk(jitSync);
    exitAt = thunk(jitExit);
    missAt = thunk(jitMiss);
    newAt = out;
    addi(SP, SP, -48);
    sw(T3, SP, 40);
    w(0x17 | T3 << 7);
    addi(T3, T3, (int32_t)((intptr_t)data - (intptr_t)out) + 4);
    j(jitNewSlow);
    /* calls: a5 = the callee's locals (arguments stored), t1 = call pc, t2 = native entry of the callee,
     * ra = native return address */
    callAt = out;
    lp(T0, m);
    sw(T0, A5, -16);
    sw(T1, A5, -12);
    sw(RA, A5, -8);
    sub(T0, RLV, REX);
    addi(T0, T0, -(STACK_OFF + 4));
    srai(T0, T0, 2);
    sw(T0, A5, -4);
    mv(RLV, A5);
    jr(T2);
    start = out;
    pc = 0;
    table[0] = (uint32_t)out;
    addImm(T0, RLV, (int32_t)(maxLocals + maxStack + 2) * 4);
    lw(T1, REX, offsetof(FExec, jitLimit));
    exitIf(BGEU, T0, T1, EXIT_ENTRY);
}

/* Division by a constant without dividing (Hacker's Delight, 10-1). */
bool JitCompiler::divConst(int32_t k, bool rem) {
    if(k == INT32_MIN || k == 1 || k == -1) return false;
    uint32_t ak = (k < 0) ? 0u - (uint32_t)k : (uint32_t)k;
    uint32_t a = top(1);
    if(a == ZERO) return false;
    drop(1);
    uint32_t q = alloc();
    if((ak & (ak - 1)) == 0) {
        uint32_t s = (uint32_t)__builtin_ctz(ak);
        srai(T0, a, 31);
        srli(T0, T0, 32 - s);
        add(T0, a, T0);                                             /* rounds towards zero */
        if(rem) {
            if(s <= 11) andi(T0, T0, -(int32_t)ak);
            else { srai(T0, T0, s); slli(T0, T0, s); }
            sub(q, a, T0);
        }
        else {
            srai(q, T0, s);
            if(k < 0) sub(q, ZERO, q);
        }
    }
    else {
        const uint32_t two31 = 0x80000000u;
        uint32_t t = two31 + ((uint32_t)k >> 31), anc = t - 1 - t % ak, p = 31;
        uint32_t q1 = two31 / anc, r1 = two31 - q1 * anc, q2 = two31 / ak, r2 = two31 - q2 * ak, delta;
        do {
            p++;
            q1 *= 2; r1 *= 2;
            if(r1 >= anc) { q1++; r1 -= anc; }
            q2 *= 2; r2 *= 2;
            if(r2 >= ak) { q2++; r2 -= ak; }
            delta = ak - r2;
        } while(q1 < delta || (q1 == delta && r1 == 0));
        int32_t magic = (int32_t)(q2 + 1);
        if(k < 0) magic = -magic;
        uint32_t s = p - 32;
        li(T0, magic);
        r(0x33, 1, 1, T0, a, T0);                                   /* mulh */
        if(k > 0 && magic < 0) add(T0, T0, a);
        else if(k < 0 && magic > 0) sub(T0, T0, a);
        if(s) srai(T0, T0, s);
        srli(T1, T0, 31);
        if(rem) {
            add(T0, T0, T1);
            li(T1, k);
            r(0x33, 0, 1, T0, T0, T1);                              /* mul */
            sub(q, a, T0);
        }
        else add(q, T0, T1);
    }
    drop(1);
    pushDef(q);
    return true;
}

void JitCompiler::binI(uint32_t f3, uint32_t f7) {
    int32_t k;
    bool imm = false;
    if(isConst(0, &k) && f7 != 1) {                         /* f7 == 1: M extension, no immediates */
        if(f3 == 1 || f3 == 5) { k &= 31; imm = true; }
        else if(f7 == 0x20) { if(k > -2048 && k <= 2048) { k = -k; imm = true; } }   /* sub -> addi */
        else imm = (k >= -2048 && k <= 2047);
    }
    if(imm) {
        uint32_t a = top(1);
        drop(2);
        uint32_t q = alloc();
        if(f3 == 1 || f3 == 5) r(0x13, f3, f7, q, a, (uint32_t)k);
        else i(0x13, f3, q, a, k);
        pushDef(q);
        return;
    }
    uint32_t a = top(1), b = top(0);
    drop(2);
    uint32_t q = alloc();
    r(0x33, f3, f7, q, a, b);
    pushDef(q);
}

/* C call with argWords operand words in a0.. and retWords result words; no frame state needed. */
void JitCompiler::call2d(const void *fn, uint32_t argWords, uint32_t retWords) {
    beforeCall();
    for(uint32_t k = 0; k < argWords; k++) {
        const Ent &e = st[d - argWords + k];
        if(e.kind == REG) mv(A0 + k, e.reg);
        else if(e.kind == CONST) li(A0 + k, e.k);
        else lw(A0 + k, RLV, slotOff(d - argWords + k));
    }
    callC(fn);
    drop(argWords);
    unpin();
    uint32_t lo = 0, hi = 0;
    if(retWords >= 1) { lo = alloc(); mv(lo, A0); }
    if(retWords >= 2) { hi = alloc(); mv(hi, A1); }
    if(retWords >= 1) pushReg(lo);
    if(retWords >= 2) pushReg(hi);
}

#define OBJ_SIZE    ((int32_t)offsetof(JObject, size))         /* arrays: element count */
#define OBJ_TYPE    ((int32_t)offsetof(JObject, type))
#define OBJ_DATA    ((int32_t)offsetof(JObject, data))
#define FIELD_VALUE(slot) (OBJ_DATA + (int32_t)(slot) * (int32_t)sizeof(FieldValue))

/* Element k exists? Known after a check of the same or a higher index of the same array. */
void JitCompiler::boundsConst(uint32_t arr, int32_t k) {
    if(k < (int32_t)rg[arr].minLen) return;
    uint32_t lenReg = rg[arr].len;
    if(!lenReg) {
        nullCheck(arr);
        lw(T0, arr, OBJ_SIZE);
        lenReg = T0;
    }
    if(k == 0) exitIf(BEQ, lenReg, ZERO);
    else { li(T1, k); exitIf(BGEU, T1, lenReg); }
    rg[arr].minLen = (uint16_t)(k + 1);
}

void JitCompiler::arrayLoad(uint32_t f3, uint32_t shift, bool wide) {
    uint32_t arr = top(1), idx;
    int32_t k;
    bool konst = isConst(0, &k);
    uint32_t lenReg = rg[arr].len;
    if(konst && k >= 0 && k < 200) {
        boundsConst(arr, k);
        drop(2);
        int32_t off = OBJ_DATA + (k << shift);
        if(wide) { uint32_t lo = alloc(), hi = alloc(); lw(lo, arr, off); lw(hi, arr, off + 4); push64(lo, hi); }
        else { uint32_t q = alloc(); load(f3, q, arr, off); pushDef(q); }
        return;
    }
    idx = top(0);
    if(!lenReg) {
        nullCheck(arr);
        lw(T0, arr, OBJ_SIZE);
        lenReg = T0;
    }
    exitIf(BGEU, idx, lenReg);
    if(shift) { slli(T0, idx, shift); add(T0, T0, arr); }
    else add(T0, arr, idx);
    drop(2);
    if(wide) { uint32_t lo = alloc(), hi = alloc(); lw(lo, T0, OBJ_DATA); lw(hi, T0, OBJ_DATA + 4); push64(lo, hi); }
    else { uint32_t q = alloc(); load(f3, q, T0, OBJ_DATA); pushDef(q); }
}

void JitCompiler::arrayStore(uint32_t f3, uint32_t shift, uint32_t vwords, bool ref) {
    if(ref) {
        const Ent &e = st[d - 1];
        if(e.kind == CONST && e.k == 0) ref = false;        /* storing null needs no check */
    }
    uint32_t arr = top(vwords + 1), idx = 0;
    int32_t k;
    bool konst = isConst(vwords, &k) && k >= 0 && k < 200;
    if(!konst) idx = top(vwords);
    uint32_t v = top(vwords - 1), v2 = (vwords == 2) ? top(0) : 0;
    if(konst) boundsConst(arr, k);
    else {
        uint32_t lenReg = rg[arr].len;
        if(!lenReg) {
            nullCheck(arr);
            lw(T0, arr, OBJ_SIZE);
            lenReg = T0;
        }
        exitIf(BGEU, idx, lenReg);
    }
    if(ref && v != ZERO) {
        /* skip the check for null and for Object[]; otherwise ask the cache, or let the interpreter decide */
        uint32_t *skip1 = bcond(BEQ, v, ZERO);
        lw(T0, arr, OBJ_TYPE);
        lw(T1, REX, offsetof(FExec, objectArrayCls));
        uint32_t *skip2 = bcond(BEQ, T0, T1);
        mv(A0, arr); mv(A1, v);
        callHelper((const void *)&JitCompiler::fastStore);
        exitIf(BEQ, A0, ZERO);
        here(skip1);
        here(skip2);
    }
    if(konst) {
        store(f3, v, arr, OBJ_DATA + (k << shift));
        if(vwords == 2) store(2, v2, arr, OBJ_DATA + (k << shift) + 4);
    }
    else {
        if(shift) { slli(T0, idx, shift); add(T0, T0, arr); }
        else add(T0, arr, idx);
        store(f3, v, T0, OBJ_DATA);
        if(vwords == 2) store(2, v2, T0, OBJ_DATA + 4);
    }
    drop(vwords + 2);
}

void JitCompiler::fieldGet(uint8_t op, ConstField *f) {
    uint32_t obj = top(0);
    nullCheck(obj);
    uint32_t src = obj;
    int32_t off = FIELD_VALUE(f->slot());
    if(off + (int32_t)sizeof(FieldValue) > 2047) { exitNow(FJit::EXIT_INTERPRET); drop(1); pushConst(0); if(op == OP_GETFIELD_Q64) pushConst(0); return; }
    if(op == OP_GETFIELD_Q64) {
        uint32_t lo = alloc(), hi = alloc();
        lw(lo, src, off);
        lw(hi, src, off + (int32_t)sizeof(FieldValue));
        drop(1);
        push64(lo, hi);
    }
    else {
        drop(1);
        uint32_t q = alloc();
        lw(q, src, off);
        pushDef(q);
    }
}

void JitCompiler::fieldPut(uint8_t op, ConstField *f) {
    uint32_t vw = (op == OP_PUTFIELD_Q64) ? 2 : 1;
    uint32_t obj = top(vw);
    uint32_t v = top(vw - 1), v2 = (vw == 2) ? top(0) : 0;
    nullCheck(obj);
    uint32_t dst = obj;
    int32_t off = FIELD_VALUE(f->slot());
    if(off + (int32_t)sizeof(FieldValue) > 2047) { exitNow(FJit::EXIT_INTERPRET); drop(vw + 1); return; }
    if(op == OP_PUTFIELD_QB) { slli(T0, v, 24); srai(T0, T0, 24); v = T0; }
    else if(op == OP_PUTFIELD_QC) { slli(T0, v, 16); srli(T0, T0, 16); v = T0; }
    else if(op == OP_PUTFIELD_QS) { slli(T0, v, 16); srai(T0, T0, 16); v = T0; }
    sw(v, dst, off);
    if(vw == 2) sw(v2, dst, off + (int32_t)sizeof(FieldValue));
    drop(vw + 1);
}

/* Compare-and-branch: the remaining stack must be in memory at the target. */
void JitCompiler::cmpBranch(uint32_t f3, uint32_t a, uint32_t b, uint32_t nDrop, uint32_t target) {
    drop(nDrop);
    flush(d);
    if(dupFrom) {                                   /* copy of the loop condition at the end of the loop */
        branchTo(f3 ^ 1, a, b, pc + oplen);
        leaveCheck(target);
        jumpTo(target);
        return;
    }
    branchTo(f3, a, b, target);
}

void JitCompiler::fcmp(bool isG) {
    uint32_t a = top(1), b = top(0);
    uint32_t fa = inF(a), fb = inF(b, fa);
    drop(2);
    uint32_t q = alloc();
    /* flt.s = 0xA0001053, fle.s = 0xA0000053 (rd = x, rs1, rs2 = f) */
    if(!isG) {                          /* (b < a) + (b <= a) - 1 : NaN -> -1 */
        w(0xA0001053u | T0 << 7 | fb << 15 | fa << 20);
        w(0xA0000053u | T1 << 7 | fb << 15 | fa << 20);
        add(T0, T0, T1);
        addi(q, T0, -1);
    }
    else {                              /* 1 - (a < b) - (a <= b) : NaN -> 1 */
        w(0xA0001053u | T0 << 7 | fa << 15 | fb << 20);
        w(0xA0000053u | T1 << 7 | fa << 15 | fb << 20);
        add(T0, T0, T1);
        li(T1, 1);
        sub(q, T1, T0);
    }
    pushReg(q);
}

void JitCompiler::genReturn(uint32_t n) {
    uint32_t v = 0, v2 = 0;
    if(m->accessFlag & METHOD_SYNCHRONIZED) {
        lw(A1, RLV, (int32_t)(maxLocals - 1) * 4);
        jal(jitUnlock);
    }
    if(n >= 1) v = top(n - 1);
    if(n == 2) v2 = top(0);
    lw(A1, RLV, -8);                    /* return address: native, or a bytecode pc */
    srli(T0, A1, 16);
    uint32_t *interpreted = bcond(BEQ, T0, ZERO);
    if(n >= 1) sw(v, RLV, -16);
    if(n == 2) sw(v2, RLV, -12);
    jr(A1);
    here(interpreted);
    lw(A0, RLV, -16);                   /* caller method; then the value overwrites it */
    if(n >= 1) sw(v, RLV, -16);
    if(n == 2) sw(v2, RLV, -12);
    li(T0, (int32_t)n);
    j(jitReturn);
}

/* Push a frame for `callee` and jump to it. The receiver/arguments are the top argc entries. With
 * dynamic, the MethodInfo* is in a4 (not a constant) and its frame size is read at run time. */
void JitCompiler::callJava(MethodInfo *callee, uint32_t argc, uint32_t oplen, bool dynamic, JObject *staticMonitor) {
    uint32_t k = d - argc;
    int32_t newLv = slotOff(k + 4);
    bool sync = !dynamic && (callee->accessFlag & METHOD_SYNCHRONIZED);
    flush(k);
    storeBack(cur);
    if(sync) {
        flush(d);
        if(staticMonitor != NULL) lp(A1, staticMonitor);
        else lw(A1, RLV, slotOff(k));
        jal(jitLock);
        exitIf(BEQ, A0, ZERO);
    }
    /* arguments, highest first (the destination is 4 slots above the source) */
    for(int32_t q = (int32_t)argc - 1; q >= 0; q--) {
        const Ent &e = st[k + q];
        uint32_t s = T0;
        if(e.kind == REG) s = e.reg;
        else if(e.kind == CONST) { if(e.k == 0) s = ZERO; else li(T0, e.k); }
        else lw(T0, RLV, slotOff(k + q));
        sw(s, RLV, newLv + 4 * q);
    }
    if(sync) {
        CodeAttribute *ca = (CodeAttribute *)callee->code;
        if(staticMonitor != NULL) lp(T0, staticMonitor);
        else lw(T0, RLV, newLv);
        sw(T0, RLV, newLv + (int32_t)(ca->maxLocals - 1) * 4);
    }
    if(dynamic) { mv(A0, A4); lw(T2, A0, (int32_t)offsetof(MethodInfo, jitEntry)); }
    else if(callee == m) lp(T2, start);
    else if(callee->jitTable != NULL) {     /* its code stays where it is at least as long as this code (see reclaim()) */
        lp(T2, callee->jitEntry);
        bool known = false;
        for(uint32_t k = 0; k < callees.size(); k++) if(callees[k] == callee) known = true;
        if(!known) callees.push_back(callee);
    }
    else { lp(A0, callee); lw(T2, A0, (int32_t)offsetof(MethodInfo, jitEntry)); }
    addi(A5, RLV, newLv);
    li(T1, (int32_t)pc);
    jal(callAt);
    addi(RLV, RLV, -newLv);             /* returned here by compiled code (others enter at the table address) */
}

void JitCompiler::callNative(MethodInfo *callee, uint32_t argc) {
    char ret = retChar(callee->desc);
    uint32_t k = d - argc;
    beforeCall();
    flush(d);
    syncState();
    uint32_t extra = (argc > 7) ? ((argc - 7) * 4 + 15) & ~15u : 0;
    if(extra) {
        addi(SP, SP, -(int32_t)extra);
        for(uint32_t q = 7; q < argc; q++) {
            lw(T0, RLV, slotOff(k + q));
            sw(T0, SP, (int32_t)(q - 7) * 4);
        }
    }
    for(uint32_t q = 0; q < argc && q < 7; q++) {
        const Ent &e = st[k + q];
        if(e.kind == REG) mv(A1 + q, e.reg);
        else if(e.kind == CONST) li(A1 + q, e.k);
        else lw(A1 + q, RLV, slotOff(k + q));
    }
    mv(A0, REX);
    callC(callee->getCode());
    if(extra) addi(SP, SP, (int32_t)extra);
    lw(T0, REX, offsetof(FExec, excp));
    excIf(BNE, T0);
    lw(T0, REX, offsetof(FExec, refBase));                  /* drop the references it created (see FExec::addRef) */
    sw(T0, REX, offsetof(FExec, refTop));
    drop(argc);
    unpin();
    if(ret == 'V') return;
    if(ret == 'J' || ret == 'D') {
        uint32_t lo = alloc(), hi = alloc();
        mv(lo, A0); mv(hi, A1);
        push64(lo, hi);
        return;
    }
    uint32_t q = alloc();
    mv(q, A0);
    pushReg(q);
}

/* Methods that are simpler than a call: empty constructors, accessors, constants, a few library functions. */
JitCompiler::Inline JitCompiler::inlineKind(MethodInfo *mi, uint32_t argc) const {
    const char *cls = mi->loader->getName();
    if(strcmp(cls, "java/lang/String") == 0) {
        if(argc == 2 && strcmp(mi->name, "charAt") == 0) return IN_CHARAT;
        if(argc == 1 && strcmp(mi->name, "length") == 0) return IN_LENGTH;
    }
    if(mi->accessFlag & (METHOD_NATIVE | METHOD_SYNCHRONIZED | METHOD_ABSTRACT | METHOD_UNLOADED | METHOD_CLINIT)) return IN_NO;
    bool isStatic = (mi->accessFlag & METHOD_STATIC) != 0;
    if(isStatic && strcmp(cls, "java/lang/Math") == 0) {
        if(strcmp(mi->desc, "(I)I") == 0 && strcmp(mi->name, "abs") == 0) return IN_ABS;
        if(strcmp(mi->desc, "(II)I") == 0 && strcmp(mi->name, "min") == 0) return IN_MIN;
        if(strcmp(mi->desc, "(II)I") == 0 && strcmp(mi->name, "max") == 0) return IN_MAX;
    }
    CodeAttribute *ca = (CodeAttribute *)mi->code;
    if(ca->exceptionLength != 0) return IN_NO;
    const uint8_t *b = (const uint8_t *)ca->data;
    uint32_t n = ca->codeLength;
    auto ret = [](uint8_t op) { return op >= OP_IRETURN && op <= OP_ARETURN; };
    if(n == 1 && b[0] == OP_RETURN) return IN_NOTHING;
    if(!isStatic && argc == 1 && n == 5 && b[0] == OP_ALOAD_0 && ret(b[4]) &&
       (b[1] == OP_GETFIELD_Q32 || b[1] == OP_GETFIELD_QA || b[1] == OP_GETFIELD_Q64)) return IN_GETFIELD;
    if(!isStatic && argc == 2 && n == 6 && b[0] == OP_ALOAD_0 && b[5] == OP_RETURN &&
       (b[1] == OP_ILOAD_1 || b[1] == OP_FLOAD_1 || b[1] == OP_ALOAD_1) &&
       (b[2] == OP_PUTFIELD_Q32 || b[2] == OP_PUTFIELD_QB || b[2] == OP_PUTFIELD_QC || b[2] == OP_PUTFIELD_QS)) return IN_PUTFIELD;
    if(argc == (isStatic ? 0u : 1u)) {
        if(n == 4 && ret(b[3]) && (b[0] == OP_GETSTATIC_Q32 || b[0] == OP_GETSTATIC_QA)) return IN_GETSTATIC;
        if(n == 2 && b[1] == OP_IRETURN && b[0] >= OP_ICONST_M1 && b[0] <= OP_ICONST_5) return IN_CONST;
        if(n == 3 && b[2] == OP_IRETURN && b[0] == OP_BIPUSH) return IN_CONST;
        if(n == 4 && b[3] == OP_IRETURN && b[0] == OP_SIPUSH) return IN_CONST;
    }
    return IN_NO;
}

/* The method an invoke instruction is going to call, if that is known for sure (virtual: after a class check). */
MethodInfo *JitCompiler::knownCallee(uint32_t at, uint32_t *argc) {
    uint8_t op = bc[at];
    uint16_t idx = (uint16_t)u2(at + 1);
    ConstMethod *c = (op == OP_INVOKEINTERFACE) ? (ConstMethod *)ld->getConstInterfaceMethod(ctx, idx) : ld->getConstMethod(ctx, idx);
    if(c == NULL) return NULL;
    *argc = c->argc + (op == OP_INVOKESTATIC ? 0 : 1);
    if(op == OP_INVOKESTATIC || op == OP_INVOKESPECIAL) return staticCallee(c);
    return (c->icClass != NULL && c->icMore == NULL) ? c->icMethod : NULL;
}

bool JitCompiler::inlined(uint32_t at) {
    uint32_t argc;
    MethodInfo *mi = knownCallee(at, &argc);
    return mi != NULL && inlineKind(mi, argc) != IN_NO;
}

bool JitCompiler::tryInline(MethodInfo *mi, uint32_t argc) {
    Inline kind = inlineKind(mi, argc);
    if(kind == IN_NO) return false;
    const uint8_t *b = (mi->accessFlag & METHOD_NATIVE) ? NULL : (const uint8_t *)((CodeAttribute *)mi->code)->data;
    switch(kind) {
        case IN_NOTHING: drop(argc); break;
        case IN_GETFIELD: fieldGet(b[1], mi->loader->quickConstField((uint16_t)(b[2] << 8 | b[3]))); break;
        case IN_PUTFIELD: fieldPut(b[2], mi->loader->quickConstField((uint16_t)(b[3] << 8 | b[4]))); break;
        case IN_GETSTATIC: {
            drop(argc);
            int32_t lo;
            uint32_t base = base20(&mi->loader->quickConstField((uint16_t)(b[1] << 8 | b[2]))->staticValue->value, &lo);
            uint32_t q = alloc();
            lw(q, base, lo);
            pushReg(q);
            break;
        }
        case IN_CONST:
            drop(argc);
            pushConst(b[0] == OP_BIPUSH ? (int8_t)b[1] : b[0] == OP_SIPUSH ? (int16_t)(b[1] << 8 | b[2]) : (int32_t)b[0] - OP_ICONST_0);
            break;
        case IN_LENGTH: {                                           /* String: value, coder (1 = two bytes per character) */
            uint32_t s = top(0);
            lw(T0, s, FIELD_VALUE(0));
            lw(T1, s, FIELD_VALUE(1));
            drop(1);
            uint32_t q = alloc();
            lw(q, T0, OBJ_SIZE);
            r(0x33, 5, 0, q, q, T1);                                /* srl */
            pushReg(q);
            break;
        }
        case IN_CHARAT: {
            uint32_t s = top(1), idx = top(0);
            lw(T0, s, FIELD_VALUE(0));
            lw(T1, s, FIELD_VALUE(1));
            lw(T2, T0, OBJ_SIZE);
            r(0x33, 5, 0, T2, T2, T1);                              /* srl */
            exitIf(BGEU, idx, T2);
            r(0x33, 1, 0, T2, idx, T1);                             /* sll */
            add(T0, T0, T2);
            drop(2);
            uint32_t q = alloc();
            load(4, q, T0, OBJ_DATA);                               /* lbu */
            uint32_t *narrow = bcond(BEQ, T1, ZERO);
            load(5, q, T0, OBJ_DATA);                               /* lhu */
            here(narrow);
            pushReg(q);
            break;
        }
        case IN_ABS: {
            uint32_t a = top(0);
            drop(1);
            uint32_t q = alloc();
            srai(T0, a, 31);
            r(0x33, 4, 0, q, a, T0);                                /* xor */
            sub(q, q, T0);
            pushReg(q);
            break;
        }
        default: {                                                  /* min, max */
            uint32_t a = top(1), v = top(0);
            drop(2);
            uint32_t q = alloc();
            if(q == v) { uint32_t x = a; a = v; v = x; }            /* (the result may share a register with one operand) */
            mv(q, a);
            uint32_t *done = (kind == IN_MIN) ? bcond(BGE, v, q) : bcond(BGE, q, v);
            mv(q, v);
            here(done);
            pushReg(q);
            break;
        }
    }
    return true;
}

void JitCompiler::genInvoke(uint8_t op) {
    uint16_t idx = (uint16_t)u2(pc + 1);
    ConstMethod *c = (op == OP_INVOKEINTERFACE) ? (ConstMethod *)ld->getConstInterfaceMethod(ctx, idx) : ld->getConstMethod(ctx, idx);
    if(c == NULL) { fail = true; return; }
    uint32_t argc = c->argc + (op == OP_INVOKESTATIC ? 0 : 1);
    uint32_t nret = descSize(retChar(c->nameAndType->desc));
    uint32_t after = d - argc + nret;
    const uint16_t SKIP = METHOD_CLINIT | METHOD_ABSTRACT | METHOD_UNLOADED;

    if(op == OP_INVOKESTATIC || op == OP_INVOKESPECIAL) {
        MethodInfo *mi = staticCallee(c);
        if(mi == NULL || (mi->accessFlag & METHOD_CLINIT) || (mi->accessFlag & METHOD_ABSTRACT) ||
           (!(mi->accessFlag & METHOD_NATIVE) && (mi->accessFlag & METHOD_UNLOADED))) {
            exitNow(FJit::EXIT_MISS);
            resume(pc + oplen, after);
            return;
        }
        if(op == OP_INVOKESPECIAL) nullCheck(top(argc - 1));
        if(tryInline(mi, argc)) return;
        if(mi->accessFlag & METHOD_NATIVE) {
            if((mi->accessFlag & METHOD_SYNCHRONIZED) || argc > 17 || mi->getCode() == NULL) { exitNow(FJit::EXIT_INTERPRET); resume(pc + oplen, after); return; }
            callNative(mi, argc);
            return;
        }
        JObject *mon = NULL;
        if((mi->accessFlag & METHOD_SYNCHRONIZED) && (mi->accessFlag & METHOD_STATIC)) {
            mon = mi->loader->getThisClass(ctx);
            if(mon == NULL) { fail = true; return; }
        }
        if(mi->jitEntry == NULL) mi->jitEntry = jitCallStub;
        callJava(mi, argc, oplen, false, mon);
        resume(pc + oplen, after);
        return;
    }

    /* virtual / interface: dispatch on the receiver classes seen so far at this call site */
    bool inl = c->icClass != NULL && c->icMore == NULL && inlineKind(c->icMethod, argc) != IN_NO;
    if(!inl && (c->icClass == NULL || c->icMore != NULL || (c->icMethod->accessFlag & (METHOD_NATIVE | SKIP)))) beforeCall();
    uint32_t obj = top(argc - 1);
    if(obj == ZERO) { exitNow(FJit::EXIT_INTERPRET); resume(pc + oplen, after); return; }
    nullCheck(obj);
    if(c->icClass == NULL) {                /* nothing known about this call site yet */
        lp(A0, c);
        mv(A1, obj);
        callC((const void *)&JitCompiler::dispatch);
        exitIf(BEQ, A0, ZERO, FJit::EXIT_MISS);
        mv(A4, A0);
        callJava(NULL, argc, oplen, true, NULL);
        resume(pc + oplen, after);
        return;
    }
    MethodInfo *first = c->icMethod;
    bool mono = (c->icMore == NULL);
    if(mono && !(first->accessFlag & METHOD_CLINIT) && !(first->accessFlag & METHOD_ABSTRACT)) {
        lw(T0, obj, OBJ_TYPE);
        lp(T1, c->icClass);
        exitIf(BNE, T0, T1, FJit::EXIT_MISS);
        if(inl && tryInline(first, argc)) return;
        if(first->accessFlag & METHOD_NATIVE) {
            if((first->accessFlag & METHOD_SYNCHRONIZED) || argc > 17 || first->getCode() == NULL) { exitNow(FJit::EXIT_INTERPRET); resume(pc + oplen, after); return; }
            callNative(first, argc);
            return;
        }
        if(first->accessFlag & METHOD_UNLOADED) { exitNow(FJit::EXIT_MISS); resume(pc + oplen, after); return; }
        if(first->jitEntry == NULL) first->jitEntry = jitCallStub;
        callJava(first, argc, oplen, false, NULL);
        resume(pc + oplen, after);
        return;
    }
    /* polymorphic: a4 = the method of the receiver's class (plain Java methods only) */
    lw(T0, obj, OBJ_TYPE);
    std::vector<uint32_t *> found;
    uint32_t n = 0;
    bool simple = true;
    auto one = [&](JClass *cls, MethodInfo *mi) {
        if((mi->accessFlag & (SKIP | METHOD_NATIVE | METHOD_SYNCHRONIZED))) { simple = false; return; }
        if(mi->jitEntry == NULL) mi->jitEntry = jitCallStub;
        lp(T1, cls);
        lp(A4, mi);
        found.push_back(bcond(BEQ, T0, T1));
        n++;
    };
    one(c->icClass, c->icMethod);
    for(ConstMethod::ICEntry *e = c->icMore; e != NULL && n < 3; e = e->next) one(e->cls, e->method);
    (void)simple;
    lp(A0, c);                              /* any other class: ask at run time */
    mv(A1, obj);
    callC((const void *)&JitCompiler::dispatch);
    exitIf(BEQ, A0, ZERO);
    mv(A4, A0);
    for(uint32_t q = 0; q < found.size(); q++) here(found[q]);
    callJava(NULL, argc, oplen, true, NULL);
    resume(pc + oplen, after);
}

/* A loop that starts with its condition: a few simple instructions, then a conditional branch out of it.
 * The jump back to the head is replaced by a copy of the condition that branches to the body. */
bool JitCompiler::canRotate(uint32_t head) {
    if(cur < 0 || loops[cur].head != head || depth[head] != 0) return false;
    for(uint32_t at = head, n = 0; n < 5; n++) {
        uint8_t op = bc[at];
        if((flags[at] & COLD) || (at != head && (flags[at] & LEADER))) return false;
        if((op >= OP_IFEQ && op <= OP_IF_ACMPNE) || op == OP_IFNULL_PTR || op == OP_IFNONNULL_PTR) {
            uint32_t t = at + s2(at + 1), f = at + insnLen(at);
            return t > at && loopAt[t] != cur && loopAt[f] == cur && label[f] != NULL;
        }
        bool simple = (op >= OP_ICONST_M1 && op <= OP_ICONST_5) || op == OP_BIPUSH || op == OP_SIPUSH || op == OP_ILOAD || op == OP_ALOAD ||
                      (op >= OP_ILOAD_0 && op <= OP_ILOAD_3) || (op >= OP_ALOAD_0 && op <= OP_ALOAD_3) || op == OP_ARRAYLENGTH ||
                      op == OP_IINC || op == OP_DUP ||
                      op == OP_GETFIELD_Q32 || op == OP_GETSTATIC_Q32 || op == OP_IAND || op == OP_IADD || op == OP_ISUB;
        if(!simple) return false;
        at += insnLen(at);
    }
    return false;
}

bool JitCompiler::gen(void) {
    bool dead = false;
    dupFrom = 0;
    /* instruction starts in address order */
    for(pc = 0; pc < len && !fail; pc += oplen) {
        if(dupFrom != 0 && dead) {              /* the copy is complete */
            pc = dupFrom;
            dupFrom = 0;
            oplen = insnLen(pc);
            continue;
        }
        oplen = insnLen(pc);
        if(oplen == 0) return false;
        if(dupFrom != 0) goto generate;
        if(depth[pc] < 0) { dead = true; if(oplen == 0) return false; continue; }
        if(cur >= 0 && loopAt[pc] != cur && !dead) storeBack(cur);         /* falls out of the loop */
        if(flags[pc] & LEADER) {
            if(!dead) flush(d);
            maybeIsland(dead);
            int32_t lp_ = loopAt[pc];
            if(lp_ >= 0 && loops[lp_].head == pc) {                         /* preheader */
                enterLoop(-1);
                resetState((uint32_t)depth[pc]);
                loops[lp_].pre = out;
                table[pc] = (uint32_t)out;
                loadPinned(lp_);
                enterLoop(lp_);
                for(uint32_t k = 0; k < loops[lp_].n; k++)
                    if(loops[lp_].nn[k] && !(loops[lp_].loc[k] == 0 && thisFixed)) exitIf(BEQ, loops[lp_].reg[k], ZERO, FJit::EXIT_MISS);
            }
            else {
                if(lp_ != cur) enterLoop(lp_);
                if((flags[pc] & LOOP) && pc != 0) {
                    if(cur >= 0) {                                          /* entry from the interpreter inside a loop */
                        uint32_t *over = out;
                        w(encJ(ZERO, 0));
                        table[pc] = (uint32_t)out;
                        loadPinned(cur);
                        if(!fail) { Fix f = { over, 0, FIX_J, false }; patch(f, out); }
                        /* (hoisted null checks do not hold for such an entry) */
                        for(uint32_t k = 0; k < loops[cur].n; k++) if(!(loops[cur].loc[k] == 0 && thisFixed)) loops[cur].nn[k] = false;
                    }
                    else table[pc] = (uint32_t)out;
                }
            }
            resetState((uint32_t)depth[pc]);
            label[pc] = out;
            dead = false;
            preferS = blockCalls(pc);
        }
        else if(dead) continue;
        else { if(loopAt[pc] != cur) enterLoop(loopAt[pc]); maybeIsland(false); }
    generate:
        if(d != (uint32_t)depth[pc]) return false;
        if(flags[pc] & COLD) {
            exitNow(FJit::EXIT_MISS);
            dead = true;
            continue;
        }
        unpin();
        sOnly = false;
        uint8_t op = bc[pc];
        if(op == OP_GETSTATIC || op == OP_PUTSTATIC || op == OP_GETFIELD || op == OP_PUTFIELD) {
            /* not executed yet: use the form the interpreter would quicken it to */
            bool inst = (op == OP_GETFIELD || op == OP_PUTFIELD);
            ConstField *f = inst ? instanceField((uint16_t)u2(pc + 1)) : staticField((uint16_t)u2(pc + 1));
            if(f == NULL) {
                exitNow(FJit::EXIT_MISS);
                dead = true;
                continue;
            }
            char c = f->nameAndType->desc[0];
            bool w64 = (c == 'J' || c == 'D');
            switch(op) {
                case OP_GETFIELD: op = w64 ? OP_GETFIELD_Q64 : OP_GETFIELD_Q32; break;
                case OP_PUTFIELD: op = w64 ? OP_PUTFIELD_Q64 : (c == 'Z' || c == 'B') ? OP_PUTFIELD_QB : (c == 'C') ? OP_PUTFIELD_QC : (c == 'S') ? OP_PUTFIELD_QS : OP_PUTFIELD_Q32; break;
                case OP_GETSTATIC: op = w64 ? OP_GETSTATIC_Q64 : OP_GETSTATIC_Q32; break;
                default: op = w64 ? OP_PUTSTATIC_Q64 : (c == 'Z' || c == 'B') ? OP_PUTSTATIC_QB : (c == 'C') ? OP_PUTSTATIC_QC : (c == 'S') ? OP_PUTSTATIC_QS : OP_PUTSTATIC_Q32; break;
            }
        }
        switch(op) {
            case OP_NOP: break;
            case OP_ACONST_NULL_PTR: pushConst(0); break;
            case OP_ICONST_M1: case OP_ICONST_0: case OP_ICONST_1: case OP_ICONST_2: case OP_ICONST_3: case OP_ICONST_4: case OP_ICONST_5:
                pushConst((int32_t)op - OP_ICONST_0); break;
            case OP_LCONST_0: case OP_DCONST_0: pushConst(0); pushConst(0); break;
            case OP_LCONST_1: pushConst(1); pushConst(0); break;
            case OP_FCONST_0: pushConst(0); break;
            case OP_FCONST_1: pushConst(0x3F800000); break;
            case OP_FCONST_2: pushConst(0x40000000); break;
            case OP_DCONST_1: pushConst(0); pushConst(0x3FF00000); break;
            case OP_BIPUSH: pushConst((int8_t)bc[pc + 1]); break;
            case OP_SIPUSH: pushConst(s2(pc + 1)); break;
            case OP_LDC: case OP_LDC_W: {
                uint16_t idx = (op == OP_LDC) ? bc[pc + 1] : (uint16_t)u2(pc + 1);
                ConstPoolTag t = ld->constTag(idx);
                if(t == CONST_INTEGER || t == CONST_FLOAT || t == CONST_STRING || t == CONST_CLASS) pushConst((int32_t)ld->constValue(idx));
                else if((t & 0x7F) == CONST_STRING) {
                    JString *str = ld->getConstString(ctx, idx);
                    if(str == NULL) return false;
                    pushConst((int32_t)str);
                }
                else if((t & 0x7F) == CONST_CLASS && classConst(idx) != NULL) pushConst((int32_t)classConst(idx));
                else { exitNow(FJit::EXIT_MISS); dead = true; pushConst(0); }
                break;
            }
            case OP_LDC2_W: { uint16_t idx = (uint16_t)u2(pc + 1); pushConst((int32_t)ld->constValue(idx)); pushConst((int32_t)ld->constValue(idx + 1)); break; }
            case OP_ILOAD: case OP_FLOAD: case OP_ALOAD: pushReg(local(bc[pc + 1])); break;
            case OP_LLOAD: case OP_DLOAD: { uint32_t n = bc[pc + 1]; uint32_t a = local(n), b = local(n + 1); push64(a, b); break; }
            case OP_ILOAD_0: case OP_ILOAD_1: case OP_ILOAD_2: case OP_ILOAD_3: pushReg(local(op - OP_ILOAD_0)); break;
            case OP_LLOAD_0: case OP_LLOAD_1: case OP_LLOAD_2: case OP_LLOAD_3: { uint32_t n = op - OP_LLOAD_0; uint32_t a = local(n), b = local(n + 1); push64(a, b); break; }
            case OP_FLOAD_0: case OP_FLOAD_1: case OP_FLOAD_2: case OP_FLOAD_3: pushReg(local(op - OP_FLOAD_0)); break;
            case OP_DLOAD_0: case OP_DLOAD_1: case OP_DLOAD_2: case OP_DLOAD_3: { uint32_t n = op - OP_DLOAD_0; uint32_t a = local(n), b = local(n + 1); push64(a, b); break; }
            case OP_ALOAD_0: case OP_ALOAD_1: case OP_ALOAD_2: case OP_ALOAD_3: pushReg(local(op - OP_ALOAD_0)); break;
            case OP_IALOAD: case OP_FALOAD: case OP_AALOAD: arrayLoad(2, 2, false); break;
            case OP_LALOAD: case OP_DALOAD: arrayLoad(2, 3, true); break;
            case OP_BALOAD: arrayLoad(0, 0, false); break;
            case OP_CALOAD: arrayLoad(5, 1, false); break;
            case OP_SALOAD: arrayLoad(1, 1, false); break;
            case OP_ISTORE: case OP_FSTORE: case OP_ASTORE: storeLocal(bc[pc + 1], d - 1); drop(1); break;
            case OP_LSTORE: case OP_DSTORE: { uint32_t n = bc[pc + 1]; storeLocal(n, d - 2); storeLocal(n + 1, d - 1); drop(2); break; }
            case OP_ISTORE_0: case OP_ISTORE_1: case OP_ISTORE_2: case OP_ISTORE_3: storeLocal(op - OP_ISTORE_0, d - 1); drop(1); break;
            case OP_LSTORE_0: case OP_LSTORE_1: case OP_LSTORE_2: case OP_LSTORE_3: { uint32_t n = op - OP_LSTORE_0; storeLocal(n, d - 2); storeLocal(n + 1, d - 1); drop(2); break; }
            case OP_FSTORE_0: case OP_FSTORE_1: case OP_FSTORE_2: case OP_FSTORE_3: storeLocal(op - OP_FSTORE_0, d - 1); drop(1); break;
            case OP_DSTORE_0: case OP_DSTORE_1: case OP_DSTORE_2: case OP_DSTORE_3: { uint32_t n = op - OP_DSTORE_0; storeLocal(n, d - 2); storeLocal(n + 1, d - 1); drop(2); break; }
            case OP_ASTORE_0: case OP_ASTORE_1: case OP_ASTORE_2: case OP_ASTORE_3: storeLocal(op - OP_ASTORE_0, d - 1); drop(1); break;
            case OP_IASTORE: case OP_FASTORE: arrayStore(2, 2, 1, false); break;
            case OP_LASTORE: case OP_DASTORE: arrayStore(2, 3, 2, false); break;
            case OP_AASTORE: arrayStore(2, 2, 1, true); break;
            case OP_BASTORE: arrayStore(0, 0, 1, false); break;
            case OP_CASTORE: case OP_SASTORE: arrayStore(1, 1, 1, false); break;
            case OP_POP: drop(1); break;
            case OP_POP2: drop(2); break;
            case OP_DUP: toReg(d - 1); pushEnt(st[d - 1]); break;
            case OP_DUP_X1: case OP_DUP_X2: case OP_DUP2_X1: case OP_DUP2_X2: case OP_SWAP: {
                uint32_t n = (op == OP_DUP_X1 || op == OP_SWAP) ? 2 : (op == OP_DUP2_X2) ? 4 : 3;
                for(uint32_t k = 0; k < n; k++) toReg(d - 1 - k);
                Ent v1 = st[d - 1], v2 = st[d - 2], v3 = {}, v4 = {};
                if(n >= 3) v3 = st[d - 3];
                if(n >= 4) v4 = st[d - 4];
                drop(n);
                if(op == OP_SWAP) { pushEnt(v1); pushEnt(v2); }
                else if(op == OP_DUP_X1) { pushEnt(v1); pushEnt(v2); pushEnt(v1); }
                else if(op == OP_DUP_X2) { pushEnt(v1); pushEnt(v3); pushEnt(v2); pushEnt(v1); }
                else if(op == OP_DUP2_X1) { pushEnt(v2); pushEnt(v1); pushEnt(v3); pushEnt(v2); pushEnt(v1); }
                else { pushEnt(v2); pushEnt(v1); pushEnt(v4); pushEnt(v3); pushEnt(v2); pushEnt(v1); }
                break;
            }
            case OP_DUP2: toReg(d - 1); toReg(d - 2); { Ent a = st[d - 2], b = st[d - 1]; pushEnt(a); pushEnt(b); } break;
            case OP_IADD: {
                /* constant on the left: swap (addition commutes) */
                binI(0, 0);
                break;
            }
            case OP_ISUB: binI(0, 0x20); break;
            case OP_IMUL: {
                int32_t k;
                if(!isConst(0, &k) && isConst(1, &k)) { toReg(d - 1); Ent x = st[d - 1]; st[d - 1] = st[d - 2]; st[d - 2] = x; st[d - 1].inMem = st[d - 2].inMem = false; }
                if(isConst(0, &k) && k > 0 && (k & (k - 1)) == 0) {
                    uint32_t s = (uint32_t)__builtin_ctz((uint32_t)k);
                    drop(1);
                    if(s) { uint32_t a = top(0); drop(1); uint32_t q = alloc(); slli(q, a, s); pushDef(q); }
                }
                else binI(0, 1);
                break;
            }
            case OP_IAND: binI(7, 0); break;
            case OP_IOR: binI(6, 0); break;
            case OP_IXOR: binI(4, 0); break;
            case OP_ISHL: binI(1, 0); break;
            case OP_ISHR: binI(5, 0x20); break;
            case OP_IUSHR: binI(5, 0); break;
            case OP_IDIV: case OP_IREM: {
                int32_t k;
                if(!isConst(0, &k)) exitIf(BEQ, top(0), ZERO);
                else if(k == 0) { exitNow(FJit::EXIT_INTERPRET); drop(2); pushConst(0); dead = true; break; }
                else if(divConst(k, op == OP_IREM)) break;
                binI(op == OP_IDIV ? 4 : 6, 1);
                break;
            }
            case OP_INEG: { uint32_t a = top(0); drop(1); uint32_t q = alloc(); sub(q, ZERO, a); pushDef(q); break; }
            case OP_LADD: {
                uint32_t al = top(3), ah = top(2), bl = top(1), bh = top(0);
                uint32_t lo = alloc(), hi = alloc();
                add(lo, al, bl);
                r(0x33, 3, 0, T0, lo, bl);          /* sltu carry */
                add(hi, ah, bh);
                add(hi, hi, T0);
                drop(4); push64(lo, hi);
                break;
            }
            case OP_LSUB: {
                uint32_t al = top(3), ah = top(2), bl = top(1), bh = top(0);
                uint32_t lo = alloc(), hi = alloc();
                r(0x33, 3, 0, T0, al, bl);          /* borrow */
                sub(lo, al, bl);
                sub(hi, ah, bh);
                sub(hi, hi, T0);
                drop(4); push64(lo, hi);
                break;
            }
            case OP_LMUL: {
                uint32_t al = top(3), ah = top(2), bl = top(1), bh = top(0);
                uint32_t lo = alloc(), hi = alloc();
                r(0x33, 3, 1, hi, al, bl);          /* mulhu */
                r(0x33, 0, 1, T0, al, bh);
                add(hi, hi, T0);
                r(0x33, 0, 1, T0, ah, bl);
                add(hi, hi, T0);
                r(0x33, 0, 1, lo, al, bl);
                drop(4); push64(lo, hi);
                break;
            }
            case OP_LAND: case OP_LOR: case OP_LXOR: {
                uint32_t f3 = (op == OP_LAND) ? 7 : (op == OP_LOR) ? 6 : 4;
                uint32_t al = top(3), ah = top(2), bl = top(1), bh = top(0);
                uint32_t lo = alloc(), hi = alloc();
                r(0x33, f3, 0, lo, al, bl);
                r(0x33, f3, 0, hi, ah, bh);
                drop(4); push64(lo, hi);
                break;
            }
            case OP_LNEG: {
                uint32_t al = top(1), ah = top(0), lo = alloc(), hi = alloc();
                r(0x33, 3, 0, T0, ZERO, al);        /* al != 0 */
                sub(lo, ZERO, al);
                sub(hi, ZERO, ah);
                sub(hi, hi, T0);
                drop(2); push64(lo, hi);
                break;
            }
            case OP_LSHL: case OP_LSHR: case OP_LUSHR: {
                int32_t k;
                if(isConst(0, &k)) {
                    k &= 63;
                    drop(1);
                    uint32_t al = top(1), ah = top(0);
                    if(k == 0) break;
                    uint32_t lo = alloc(), hi = alloc();
                    if(op == OP_LSHL) {
                        if(k >= 32) { li(lo, 0); if(k == 32) mv(hi, al); else slli(hi, al, k - 32); }
                        else { slli(hi, ah, k); srli(T0, al, 32 - k); r(0x33, 6, 0, hi, hi, T0); slli(lo, al, k); }
                    }
                    else {
                        if(k >= 32) {
                            if(op == OP_LSHR) { if(k == 32) mv(lo, ah); else srai(lo, ah, k - 32); srai(hi, ah, 31); }
                            else { if(k == 32) mv(lo, ah); else srli(lo, ah, k - 32); li(hi, 0); }
                        }
                        else {
                            srli(lo, al, k); slli(T0, ah, 32 - k); r(0x33, 6, 0, lo, lo, T0);
                            if(op == OP_LSHR) srai(hi, ah, k); else srli(hi, ah, k);
                        }
                    }
                    drop(2); push64(lo, hi);
                    break;
                }
                beforeCall();
                uint32_t s = top(0);
                andi(T1, s, 63);
                drop(1);
                /* a0:a1 = value, a2 = shift */
                for(uint32_t q = 0; q < 2; q++) {
                    const Ent &e = st[d - 2 + q];
                    if(e.kind == REG) mv(A0 + q, e.reg); else if(e.kind == CONST) li(A0 + q, e.k); else lw(A0 + q, RLV, slotOff(d - 2 + q));
                }
                mv(A2, T1);
                callC(op == OP_LSHL ? (const void *)__ashldi3 : op == OP_LSHR ? (const void *)__ashrdi3 : (const void *)__lshrdi3);
                drop(2); unpin();
                { uint32_t lo = alloc(), hi = alloc(); mv(lo, A0); mv(hi, A1); push64(lo, hi); }
                break;
            }
            case OP_LDIV: case OP_LREM: {
                beforeCall();
                uint32_t bl = top(1), bh = top(0);
                r(0x33, 6, 0, T0, bl, bh);
                exitIf(BEQ, T0, ZERO);
                call2d(op == OP_LDIV ? (const void *)__divdi3 : (const void *)__moddi3, 4, 2);
                break;
            }
            case OP_FADD: case OP_FSUB: case OP_FMUL: case OP_FDIV: {
                uint32_t a = top(1), b = top(0);
                uint32_t fa = inF(a), fb = inF(b, fa), fr = newF(fa, fb);
                uint32_t f7 = (op == OP_FADD) ? 0x00 : (op == OP_FSUB) ? 0x04 : (op == OP_FMUL) ? 0x08 : 0x0C;
                w(0x53 | fr << 7 | 7 << 12 | fa << 15 | fb << 20 | f7 << 25);
                drop(2);
                pushF(fr);
                break;
            }
            case OP_FREM: call2d((const void *)&JitHelp::frem, 2, 1); break;
            case OP_FNEG: { uint32_t a = top(0); drop(1); uint32_t q = alloc(); w(0x37 | T0 << 7 | 0x80000u << 12); r(0x33, 4, 0, q, a, T0); pushReg(q); break; }
            case OP_DADD: call2d((const void *)__adddf3, 4, 2); break;
            case OP_DSUB: call2d((const void *)__subdf3, 4, 2); break;
            case OP_DMUL: call2d((const void *)__muldf3, 4, 2); break;
            case OP_DDIV: call2d((const void *)__divdf3, 4, 2); break;
            case OP_DREM: call2d((const void *)&JitHelp::drem, 4, 2); break;
            case OP_DNEG: { uint32_t ah = top(0); drop(1); uint32_t q = alloc(); w(0x37 | T0 << 7 | 0x80000u << 12); r(0x33, 4, 0, q, ah, T0); pushReg(q); break; }
            case OP_IINC: {
                uint32_t n = bc[pc + 1];
                if(pinOf[n]) {
                    detach(pinOf[n], ~0u);
                    addi(pinOf[n], pinOf[n], (int8_t)bc[pc + 2]);
                    if(!writeBack(n)) sw(pinOf[n], RLV, (int32_t)n * 4);
                    break;
                }
                uint32_t a = local(n);
                uint32_t q = alloc();
                addi(q, a, (int8_t)bc[pc + 2]);
                sw(q, RLV, (int32_t)n * 4);
                dropLocal(n);
                localReg[n] = (uint8_t)q; rg[q].local = (int16_t)n;
                break;
            }
            case OP_I2L: { uint32_t a = top(0); uint32_t hi = alloc(); srai(hi, a, 31); pushReg(hi); break; }
            case OP_I2F: { uint32_t a = top(0); uint32_t f = newF(); w(0xD0000053u | 7 << 12 | f << 7 | a << 15); drop(1); pushF(f); break; }
            case OP_I2D: call2d((const void *)__floatsidf, 1, 2); break;
            case OP_L2I: drop(1); break;
            case OP_L2F: call2d((const void *)&JitHelp::l2f, 2, 1); break;
            case OP_L2D: call2d((const void *)__floatdidf, 2, 2); break;
            case OP_F2I: {
                uint32_t a = top(0);
                uint32_t f = inF(a);
                drop(1);
                uint32_t q = alloc();
                w(0xA0002053u | T0 << 7 | f << 15 | f << 20);           /* feq.s t0, f, f (0 for NaN) */
                w(0xC0000053u | 1 << 12 | q << 7 | f << 15);            /* fcvt.w.s q, f, rtz (saturates) */
                sub(T0, ZERO, T0);
                r(0x33, 7, 0, q, q, T0);
                pushReg(q);
                break;
            }
            case OP_F2L: call2d((const void *)&JitHelp::f2l, 1, 2); break;
            case OP_F2D: call2d((const void *)&JitHelp::f2d, 1, 2); break;
            case OP_D2I: call2d((const void *)&JitHelp::d2i, 2, 1); break;
            case OP_D2L: call2d((const void *)&JitHelp::d2l, 2, 2); break;
            case OP_D2F: call2d((const void *)&JitHelp::d2f, 2, 1); break;
            case OP_I2B: { uint32_t a = top(0); drop(1); uint32_t q = alloc(); slli(q, a, 24); srai(q, q, 24); pushDef(q); break; }
            case OP_I2C: { uint32_t a = top(0); drop(1); uint32_t q = alloc(); slli(q, a, 16); srli(q, q, 16); pushDef(q); break; }
            case OP_I2S: { uint32_t a = top(0); drop(1); uint32_t q = alloc(); slli(q, a, 16); srai(q, q, 16); pushDef(q); break; }
            case OP_LCMP: {
                uint32_t al = top(3), ah = top(2), bl = top(1), bh = top(0);
                uint32_t q = alloc();
                /* high words differ: signed compare; else unsigned compare of the low words */
                r(0x33, 2, 0, T0, ah, bh);          /* slt */
                r(0x33, 2, 0, T1, bh, ah);
                sub(q, T1, T0);
                uint32_t *done = bcond(BNE, ah, bh);
                r(0x33, 3, 0, T0, al, bl);
                r(0x33, 3, 0, T1, bl, al);
                sub(q, T1, T0);
                here(done);
                drop(4); pushReg(q);
                break;
            }
            case OP_FCMPL: fcmp(false); break;
            case OP_FCMPG: fcmp(true); break;
            case OP_DCMPL: call2d((const void *)&JitHelp::dcmpl, 4, 1); break;
            case OP_DCMPG: call2d((const void *)&JitHelp::dcmpg, 4, 1); break;
            case OP_IFEQ: case OP_IFNE: case OP_IFLT: case OP_IFGE: case OP_IFGT: case OP_IFLE:
            case OP_IFNULL_PTR: case OP_IFNONNULL_PTR: {
                uint32_t t = pc + s2(pc + 1);
                if(t <= pc) poll();
                uint32_t a = top(0);
                switch(op) {
                    case OP_IFEQ: case OP_IFNULL_PTR: cmpBranch(BEQ, a, ZERO, 1, t); break;
                    case OP_IFNE: case OP_IFNONNULL_PTR: cmpBranch(BNE, a, ZERO, 1, t); break;
                    case OP_IFLT: cmpBranch(BLT, a, ZERO, 1, t); break;
                    case OP_IFGE: cmpBranch(BGE, a, ZERO, 1, t); break;
                    case OP_IFGT: cmpBranch(BLT, ZERO, a, 1, t); break;
                    default: cmpBranch(BGE, ZERO, a, 1, t); break;
                }
                if(dupFrom) dead = true;
                break;
            }
            case OP_IF_ICMPEQ: case OP_IF_ICMPNE: case OP_IF_ICMPLT: case OP_IF_ICMPGE: case OP_IF_ICMPGT: case OP_IF_ICMPLE:
            case OP_IF_ACMPEQ: case OP_IF_ACMPNE: {
                uint32_t t = pc + s2(pc + 1);
                if(t <= pc) poll();
                uint32_t a = top(1), b = top(0);
                switch(op) {
                    case OP_IF_ICMPEQ: case OP_IF_ACMPEQ: cmpBranch(BEQ, a, b, 2, t); break;
                    case OP_IF_ICMPNE: case OP_IF_ACMPNE: cmpBranch(BNE, a, b, 2, t); break;
                    case OP_IF_ICMPLT: cmpBranch(BLT, a, b, 2, t); break;
                    case OP_IF_ICMPGE: cmpBranch(BGE, a, b, 2, t); break;
                    case OP_IF_ICMPGT: cmpBranch(BLT, b, a, 2, t); break;
                    default: cmpBranch(BGE, b, a, 2, t); break;
                }
                if(dupFrom) dead = true;
                break;
            }
            case OP_GOTO: case OP_GOTO_W: {
                uint32_t t = pc + (op == OP_GOTO ? s2(pc + 1) : s4(pc + 1));
                if(t <= pc) poll();
                flush(d);
                if(t <= pc && canRotate(t)) {
                    resetState(0);
                    dupFrom = pc;
                    pc = t;
                    oplen = 0;
                    break;
                }
                leaveCheck(t);
                if(!(t == pc + oplen)) jumpTo(t);
                else { /* falls into its target */ }
                dead = !(t == pc + oplen);
                break;
            }
            case OP_TABLESWITCH: {
                uint32_t t = (pc + 4) & ~3u;
                int32_t lo = s4(t + 4), n = s4(t + 8) - lo + 1;
                if(n > 400) return false;               /* the table would separate branches from their stubs */
                forceIsland();
                bool back = (s4(t) <= 0);
                for(int32_t k = 0; k < n; k++) if(s4(t + 12 + 4 * k) <= 0) back = true;
                if(back) poll();
                uint32_t a = top(0);
                drop(1);
                flush(d);
                storeBack(cur);                                 /* some targets may be outside the loop */
                if(lo == 0) mv(T0, a);
                else if(lo > -2048 && lo <= 2048) addi(T0, a, -lo);
                else { li(T1, lo); sub(T0, a, T1); }
                li(T1, n);
                plainBranch(BGEU, T0, T1, pc + s4(t));
                slli(T0, T0, 2);
                uint32_t *hi = out;
                w(0x37 | T1 << 7);              /* lui t1, %hi(table) */
                w(0x03 | 2 << 12 | T0 << 7 | T0 << 15);   /* placeholder: add t0, t0, t1 */
                w(0);
                w(0);
                /* lui t1; add t0,t0,t1; lw t0, %lo(table)(t0); jr t0 */
                if(!fail) {
                    uint32_t tab = (uint32_t)out;
                    uint32_t h = (tab + 0x800) >> 12;
                    hi[0] = 0x37 | T1 << 7 | h << 12;
                    hi[1] = 0x33 | T0 << 7 | T0 << 15 | T1 << 20;
                    hi[2] = 0x03 | 2 << 12 | T0 << 7 | T0 << 15 | (tab & 0xFFF) << 20;
                    hi[3] = 0x67 | T0 << 15;
                }
                for(int32_t k = 0; k < n; k++) {
                    uint32_t tg = pc + s4(t + 12 + 4 * k);
                    bool outer;
                    labelFor(tg, &outer);
                    Fix f = { out, tg, FIX_ABS, outer };
                    fixes.push_back(f);
                    w(0);
                }
                dead = true;
                break;
            }
            case OP_LOOKUPSWITCH: {
                uint32_t t = (pc + 4) & ~3u;
                int32_t n = s4(t + 4);
                if(n > 120) return false;
                forceIsland();
                bool back = (s4(t) <= 0);
                for(int32_t k = 0; k < n; k++) if(s4(t + 12 + 8 * k) <= 0) back = true;
                if(back) poll();
                uint32_t a = top(0);
                drop(1);
                flush(d);
                storeBack(cur);
                /* binary search over the sorted keys */
                struct Range { int32_t lo, hi; uint32_t *from; };
                std::vector<Range> todo;
                todo.push_back({ 0, n, NULL });
                while(!todo.empty() && !fail) {
                    Range q = todo.back();
                    todo.pop_back();
                    if(q.from) { Fix f = { q.from, 0, FIX_J, false }; patch(f, out); }
                    if(q.hi - q.lo <= 4) {
                        for(int32_t k = q.lo; k < q.hi; k++) {
                            li(T0, s4(t + 8 + 8 * k));
                            w(encB(BNE, a, T0, 8));
                            jumpTo(pc + s4(t + 12 + 8 * k));
                        }
                        jumpTo(pc + s4(t));
                        continue;
                    }
                    int32_t mid = (q.lo + q.hi) / 2;
                    li(T0, s4(t + 8 + 8 * mid));
                    w(encB(BLT, a, T0, 8));         /* below: continue right here */
                    uint32_t *up = out;
                    w(encJ(ZERO, 0));
                    todo.push_back({ mid, q.hi, up });
                    todo.push_back({ q.lo, mid, NULL });
                }
                dead = true;
                break;
            }
            case OP_IRETURN: case OP_FRETURN: case OP_ARETURN: genReturn(1); dead = true; break;
            case OP_LRETURN: case OP_DRETURN: genReturn(2); dead = true; break;
            case OP_RETURN: genReturn(0); dead = true; break;
            case OP_GETSTATIC_Q32: case OP_GETSTATIC_QA: {
                ConstField *f = ld->quickConstField((uint16_t)u2(pc + 1));
                int32_t lo;
                uint32_t b = base20(&f->staticValue->value, &lo);
                uint32_t q = alloc();
                lw(q, b, lo);
                pushDef(q);
                break;
            }
            case OP_GETSTATIC_Q64: {
                ConstField *f = ld->quickConstField((uint16_t)u2(pc + 1));
                lp(T0, &f->staticValue->value);
                uint32_t lo = alloc(), hi = alloc();
                lw(lo, T0, 0);
                lw(hi, T0, sizeof(FieldValue));
                push64(lo, hi);
                break;
            }
            case OP_PUTSTATIC_Q32: case OP_PUTSTATIC_QB: case OP_PUTSTATIC_QC: case OP_PUTSTATIC_QS: {
                ConstField *f = ld->quickConstField((uint16_t)u2(pc + 1));
                uint32_t v = top(0);
                if(op == OP_PUTSTATIC_QB) { slli(T1, v, 24); srai(T1, T1, 24); v = T1; }
                else if(op == OP_PUTSTATIC_QC) { slli(T1, v, 16); srli(T1, T1, 16); v = T1; }
                else if(op == OP_PUTSTATIC_QS) { slli(T1, v, 16); srai(T1, T1, 16); v = T1; }
                int32_t lo;
                uint32_t b = base20(&f->staticValue->value, &lo);
                sw(v, b, lo);
                drop(1);
                break;
            }
            case OP_PUTSTATIC_Q64: {
                ConstField *f = ld->quickConstField((uint16_t)u2(pc + 1));
                uint32_t lo = top(1), hi = top(0);
                lp(T0, &f->staticValue->value);
                sw(lo, T0, 0);
                sw(hi, T0, sizeof(FieldValue));
                drop(2);
                break;
            }
            case OP_GETFIELD_Q32: case OP_GETFIELD_QA: case OP_GETFIELD_Q64: fieldGet(op, instanceField((uint16_t)u2(pc + 1))); break;
            case OP_PUTFIELD_Q32: case OP_PUTFIELD_QB: case OP_PUTFIELD_QC: case OP_PUTFIELD_QS: case OP_PUTFIELD_Q64: fieldPut(op, instanceField((uint16_t)u2(pc + 1))); break;
            case OP_INVOKEVIRTUAL: case OP_INVOKESPECIAL: case OP_INVOKESTATIC: case OP_INVOKEINTERFACE: genInvoke(op); break;
            case OP_NEW: {
                uint16_t idx = (uint16_t)u2(pc + 1);
                JClass *cls = classConst(idx);
                if(cls == NULL || cls->getClassLoader()->getStaticInitStatus() != INITIALIZED ||
                   (cls->getClassLoader()->getAccessFlag() & (CLASS_ABSTRACT | CLASS_INTERFACE))) {
                    exitNow(FJit::EXIT_MISS);
                    resume(pc + oplen, d + 1);
                    break;
                }
                flush(d);
                lp(A1, cls);
                ClassLoader *cl = cls->getClassLoader();
                uint32_t size = sizeof(JObject) + cl->instCount * sizeof(FieldValue);
                if(cl->instReady && size <= JIT_NEW_MAX) {
                    jal(jitNew[ObjHeap::kindOf(size, cl->instScan)]);
                    uint32_t *ok = bcond(BNE, A0, ZERO);
                    newSlow();
                    here(ok);
                }
                else newSlow();
                uint32_t q = alloc();
                mv(q, A0);
                rg[q].nonNull = true;
                pushReg(q);
                break;
            }
            case OP_NEWARRAY: case OP_ANEWARRAY: {
                JClass *cls = NULL;
                if(op == OP_NEWARRAY) {
                    static const char *const prim[] = { "[Z", "[C", "[F", "[D", "[B", "[S", "[I", "[J" };
                    cls = flint->findClass(ctx, prim[(bc[pc + 1] - 4) & 7]);
                }
                else {
                    uint16_t idx = (uint16_t)u2(pc + 1);
                    JClass *comp = classConst(idx);
                    if(comp != NULL) cls = flint->findClassOfArray(ctx, comp->getTypeName(), 1);
                }
                if(cls == NULL) { exitNow(FJit::EXIT_MISS); resume(pc + oplen, d); break; }
                uint32_t n = top(0);
                flush(d);
                lp(A1, cls);
                mv(A0, n);
                uint32_t shift = (cls->componentSize() == 1) ? 0 : (cls->componentSize() == 2) ? 1 : (cls->componentSize() == 4) ? 2 : 3;
                jal(jitNewArr[(cls->gcKind() == JClass::GC_REF_ARRAY) ? 4 : shift]);
                uint32_t *ok = bcond(BNE, A0, ZERO);
                mv(A0, n);
                newSlow();
                here(ok);
                drop(1);
                unpin();
                uint32_t q = alloc();
                mv(q, A0);
                rg[q].nonNull = true;
                pushReg(q);
                break;
            }
            case OP_ARRAYLENGTH: {
                uint32_t a = top(0);
                nullCheck(a);
                drop(1);
                if(rg[a].len) { pushReg(rg[a].len); break; }
                uint32_t q = alloc();
                lw(q, a, OBJ_SIZE);
                pushReg(q);
                break;
            }
            case OP_CHECKCAST: case OP_INSTANCEOF: {
                uint16_t idx = (uint16_t)u2(pc + 1);
                JClass *cls = classConst(idx);
                if(cls == NULL) { exitNow(FJit::EXIT_MISS); resume(pc + oplen, d); break; }
                uint32_t o = top(0);
                uint32_t q = (op == OP_INSTANCEOF) ? alloc() : 0;
                if(q) li(q, 0);
                uint32_t *isNull = bcond(BEQ, o, ZERO);
                lw(T0, o, OBJ_TYPE);
                lp(T1, cls);
                if(q) li(q, 1);
                uint32_t *same = bcond(BEQ, T0, T1);
                mv(A0, o);
                mv(A1, T1);
                callHelper((const void *)&JitCompiler::instanceOf);
                if(q) {
                    li(T0, 2);
                    exitIf(BEQ, A0, T0);
                    mv(q, A0);
                }
                else { li(T0, 1); exitIf(BNE, A0, T0); }
                here(isNull);
                here(same);
                if(q) { drop(1); pushReg(q); }
                break;
            }
            case OP_MONITORENTER: {
                uint32_t o = top(0);
                nullCheck(o);
                mv(A1, o);
                jal(jitLock);
                exitIf(BEQ, A0, ZERO);
                drop(1);
                break;
            }
            case OP_MONITOREXIT: {
                uint32_t o = top(0);
                mv(A1, o);
                jal(jitUnlock);
                drop(1);
                break;
            }
            case OP_WIDE: {
                uint32_t n = u2(pc + 2);
                switch(bc[pc + 1]) {
                    case OP_IINC: {
                        int32_t k = s2(pc + 4);
                        if(pinOf[n]) {
                            uint32_t pin = pinOf[n];
                            detach(pin, ~0u);
                            if(k >= -2048 && k <= 2047) addi(pin, pin, k);
                            else { li(T0, k); add(pin, pin, T0); }
                            if(!writeBack(n)) sw(pin, RLV, (int32_t)n * 4);
                            break;
                        }
                        uint32_t a = local(n);
                        uint32_t q = alloc();
                        if(k >= -2048 && k <= 2047) addi(q, a, k);
                        else { li(T0, k); add(q, a, T0); }
                        sw(q, RLV, (int32_t)n * 4);
                        dropLocal(n);
                        localReg[n] = (uint8_t)q; rg[q].local = (int16_t)n;
                        break;
                    }
                    case OP_ILOAD: case OP_FLOAD: case OP_ALOAD: pushReg(local(n)); break;
                    case OP_LLOAD: case OP_DLOAD: { uint32_t a = local(n), b = local(n + 1); push64(a, b); break; }
                    case OP_ISTORE: case OP_FSTORE: case OP_ASTORE: storeLocal(n, d - 1); drop(1); break;
                    case OP_LSTORE: case OP_DSTORE: storeLocal(n, d - 2); storeLocal(n + 1, d - 1); drop(2); break;
                    default: return false;
                }
                break;
            }
            case OP_ATHROW: exitNow(FJit::EXIT_INTERPRET); dead = true; break;
            case OP_MULTIANEWARRAY:
                exitNow(FJit::EXIT_INTERPRET);
                dead = true;
                break;
            default:
                return false;
        }
        unpin();
        /* After an unconditional exit the interpreter carries on; compiled code resumes at the next
         * leader or call return. */
    }
    return !fail;
}

/* ---- global stubs ------------------------------------------------------------------------------ */
bool JitCompiler::initStubs(void) {
    if(jitStubsReady) return true;
    if(!jitNewChunk()) return false;
    jitStubsReady = true;

    uint32_t hole = jitLargest();
    uint32_t *begin = jitHole[hole].start, *p = begin;
    auto w = [&](uint32_t v) { *p++ = v; };
    auto lw = [&](uint32_t rd, uint32_t a, int32_t off) { w(0x03 | 2 << 12 | rd << 7 | a << 15 | ((uint32_t)off & 0xFFF) << 20); };
    auto sw = [&](uint32_t v, uint32_t a, int32_t off) { uint32_t o = (uint32_t)off & 0xFFF; w(0x23 | 2 << 12 | (o & 31) << 7 | a << 15 | v << 20 | (o >> 5) << 25); };
    auto addi = [&](uint32_t rd, uint32_t a, int32_t imm) { w(0x13 | rd << 7 | a << 15 | ((uint32_t)imm & 0xFFF) << 20); };
    auto sub = [&](uint32_t rd, uint32_t a, uint32_t b) { w(0x33 | rd << 7 | a << 15 | b << 20 | 0x20u << 25); };
    auto add = [&](uint32_t rd, uint32_t a, uint32_t b) { w(0x33 | rd << 7 | a << 15 | b << 20); };
    auto srai = [&](uint32_t rd, uint32_t a, uint32_t s) { w(0x13 | 5 << 12 | rd << 7 | a << 15 | s << 20 | 0x20u << 25); };
    auto slli = [&](uint32_t rd, uint32_t a, uint32_t s) { w(0x13 | 1 << 12 | rd << 7 | a << 15 | s << 20); };
    auto leave = [&](uint32_t why) {
        addi(A0, ZERO, (int32_t)why);
        uint32_t v = (uint32_t)flint_jit_leave, hi = (v + 0x800) >> 12;
        w(0x37 | T0 << 7 | hi << 12);
        w(0x67 | T0 << 15 | (v & 0xFFF) << 20);
    };
    auto startSp = [&](void) {              /* t2 = startSp index of the frame in s0 */
        sub(T2, RLV, REX);
        addi(T2, T2, -(STACK_OFF + 4));
        srai(T2, T2, 2);
        sw(T2, REX, offsetof(FExec, startSp));
    };

    /* a0 = method without compiled code whose frame was just pushed (s0 = its locals) */
    jitCallStub = p;
    sw(A0, REX, offsetof(FExec, method));
    sw(ZERO, REX, offsetof(FExec, pc));
    startSp();
    lw(T0, A0, (int32_t)offsetof(MethodInfo, code));
    w(0x03 | 5 << 12 | T0 << 7 | T0 << 15 | (uint32_t)offsetof(CodeAttribute, maxLocals) << 20);    /* lhu */
    add(T2, T2, T0);
    sw(T2, REX, offsetof(FExec, sp));
    leave(FJit::EXIT_CALL);

    /* return into interpreted code: a0 = caller method, a1 = return pc, a3 = top-of-stack slot, s0 = locals */
    jitRetStub = p;
    sw(A0, REX, offsetof(FExec, method));
    sw(A1, REX, offsetof(FExec, pc));
    startSp();
    sub(T2, A3, REX);
    addi(T2, T2, -STACK_OFF);
    srai(T2, T2, 2);
    sw(T2, REX, offsetof(FExec, sp));
    sw(T2, REX, offsetof(FExec, peakSp));
    leave(FJit::EXIT_INTERPRET);

    jitExcStub = p;
    leave(FJit::EXIT_EXCEPTION);

    /* Shared routines, reached through the thunks of each method: t3 -> { method, bytecode, maxLocals },
     * ra -> the data word after the call site. state(): make exec's members describe the frame in s0;
     * the word is pc | operand depth << 16. */
    auto state = [&](void) {
        lw(T0, RA, 0);
        w(0x13 | 5 << 12 | T1 << 7 | T0 << 15 | 16u << 20);        /* srli t1, t0, 16 */
        slli(T0, T0, 16);
        w(0x13 | 5 << 12 | T0 << 7 | T0 << 15 | 16u << 20);        /* srli t0, t0, 16 */
        sw(T0, REX, offsetof(FExec, pc));
        sw(RLV, REX, offsetof(FExec, locals));
        startSp();
        lw(T0, T3, 8);
        add(T2, T2, T0);
        add(T2, T2, T1);
        sw(T2, REX, offsetof(FExec, sp));
        lw(T0, T3, 0);
        sw(T0, REX, offsetof(FExec, method));
        lw(T0, T3, 4);
        sw(T0, REX, offsetof(FExec, code));
    };
    jitSync = p;
    state();
    w(0x67 | RA << 15 | 4u << 20);                                  /* jr 4(ra) */
    jitExit = p;
    state();
    leave(FJit::EXIT_INTERPRET);
    jitMiss = p;
    state();
    leave(FJit::EXIT_MISS);

    /* method entry check failed: safepoint request, or no room for the frame (FJit::enter tells) */
    jitEntryExit = p;
    state();
    leave(FJit::EXIT_ENTRY);

    /* new: t3 has been saved and 48 bytes of stack are reserved */
    static const uint8_t saved[] = { A2, A3, A4, A5, A6, A7, T4, T5, T6, RA };
    jitNewSlow = p;
    state();
    for(uint32_t k = 0; k < sizeof(saved); k++) sw(saved[k], SP, (int32_t)k * 4);
    addi(A2, A0, 0);
    addi(A0, REX, 0);
    {
        uint32_t v = (uint32_t)&JitHelpVm::newSlow, hi = (v + 0x800) >> 12;
        w(0x37 | T0 << 7 | hi << 12);
        w(0x67 | RA << 7 | T0 << 15 | (v & 0xFFF) << 20);
    }
    for(uint32_t k = 0; k < sizeof(saved); k++) lw(saved[k], SP, (int32_t)k * 4);
    lw(T3, SP, 40);
    addi(SP, SP, 48);
    w(0x67 | RA << 15 | 4u << 20);                                  /* jr 4(ra) */

    jitSaveCall = p;
    addi(SP, SP, -48);
    for(uint32_t k = 0; k < sizeof(saved); k++) sw(saved[k], SP, (int32_t)k * 4);
    sw(T3, SP, 40);
    addi(A2, A1, 0);
    addi(A1, A0, 0);
    addi(A0, REX, 0);
    w(0x67 | RA << 7 | T2 << 15);                                   /* jalr t2 */
    for(uint32_t k = 0; k < sizeof(saved); k++) lw(saved[k], SP, (int32_t)k * 4);
    lw(T3, SP, 40);
    addi(SP, SP, 48);
    w(0x67 | RA << 15);

    /* bump allocation, then clear everything but the class pointer (one common tail) */
    uint32_t *clear = p;
    for(uint32_t at = JIT_NEW_MAX - 4; at >= 4; at -= 4) sw(ZERO, A0, (int32_t)at);
    w(0x67 | RA << 15);
    uint32_t *clearArr = p;
    for(uint32_t at = JIT_NEW_MAX - 4; at >= 8; at -= 4) sw(ZERO, A0, (int32_t)at);
    w(0x67 | RA << 15);
    uint32_t *clearArrNone = clearArr + (JIT_NEW_MAX - sizeof(JObject)) / 4;        /* header only */
    uint32_t *none = p;
    addi(A0, ZERO, 0);
    w(0x67 | RA << 15);
    for(uint32_t kind = 0; kind < ObjHeap::KINDS; kind++) {
        uint32_t cell = ObjHeap::cellOf(kind);
        if(cell > JIT_NEW_MAX) { jitNew[kind] = NULL; continue; }
        int32_t at = (int32_t)offsetof(FExec, heapCache) + (int32_t)kind * (int32_t)sizeof(ObjHeap::Run);
        jitNew[kind] = p;
        lw(A0, REX, at);
        lw(T0, REX, at + 4);
        addi(T2, A0, (int32_t)cell);
        { int32_t off = (int32_t)((intptr_t)none - (intptr_t)p); w(encB(BLTU, T0, T2, off)); }
        sw(T2, REX, at);
        sw(A1, A0, (int32_t)offsetof(JObject, type));
        { int32_t off = (int32_t)((intptr_t)(clear + (JIT_NEW_MAX - cell) / 4) - (intptr_t)p); w(JitCompiler::encJ(ZERO, off)); }
    }

    for(uint32_t s = 0; s <= JIT_NEW_MAX / 8; s++) for(uint32_t scan = 0; scan < 2; scan++) {
        uint32_t kind = ObjHeap::kindOf(s * 8, scan != 0);
        jitNewTab[scan][s] = (uint32_t)(offsetof(FExec, heapCache) + kind * sizeof(ObjHeap::Run)) | ObjHeap::cellOf(kind) << 16;
    }
    auto lui = [&](uint32_t rd, uint32_t v) -> int32_t { w(0x37 | rd << 7 | ((v + 0x800) >> 12) << 12); return (int32_t)(v << 20) >> 20; };
    auto srli = [&](uint32_t rd, uint32_t a, uint32_t s) { w(0x13 | 5 << 12 | rd << 7 | a << 15 | s << 20); };
    for(uint32_t k = 0; k < 5; k++) {
        uint32_t shift = (k == 4) ? 2 : k;
        auto entry = [&](void) {                                    /* t1 = runOffset | cell << 16 */
            if(shift) { slli(T0, A0, shift); addi(T0, T0, (int32_t)sizeof(JObject) + 7); }
            else addi(T0, A0, (int32_t)sizeof(JObject) + 7);
            srli(T0, T0, 3);
            slli(T0, T0, 2);
            int32_t lo = lui(T1, (uint32_t)&jitNewTab[k == 4][0]);
            add(T1, T1, T0);
            lw(T1, T1, lo);
        };
        jitNewArr[k] = p;
        addi(T0, ZERO, (int32_t)((JIT_NEW_MAX - sizeof(JObject)) >> shift));
        uint32_t *tooBig = p++;
        entry();
        srli(T2, T1, 16);
        slli(T1, T1, 16);
        srli(T1, T1, 16);
        add(T1, T1, REX);
        lw(T0, T1, 0);
        add(T2, T2, T0);
        sw(T2, T1, 0);                                              /* (taken back below if there was no room) */
        lw(T1, T1, 4);
        uint32_t *noRoom = p++;
        sw(A1, T0, (int32_t)offsetof(JObject, type));
        sw(A0, T0, (int32_t)offsetof(JObject, size));
        if(shift < 2) { if(shift) slli(T1, A0, shift); else addi(T1, A0, 0); addi(T1, T1, 3); w(0x13 | 7 << 12 | T1 << 7 | T1 << 15 | 0xFFCu << 20); }   /* andi -4 */
        else slli(T1, A0, shift);
        addi(A0, T0, 0);
        int32_t lo = lui(T2, (uint32_t)clearArrNone);
        sub(T2, T2, T1);
        w(0x67 | T2 << 15 | ((uint32_t)lo & 0xFFF) << 20);          /* jr lo(t2): clears the header and t1 bytes */
        *noRoom = encB(BLTU, T1, T2, (int32_t)((intptr_t)p - (intptr_t)noRoom));
        addi(T2, T0, 0);
        entry();
        slli(T1, T1, 16);
        srli(T1, T1, 16);
        add(T1, T1, REX);
        sw(T2, T1, 0);
        *tooBig = encB(BLTU, T0, A0, (int32_t)((intptr_t)p - (intptr_t)tooBig));
        addi(A0, ZERO, 0);
        w(0x67 | RA << 15);
    }

    {
        int32_t own = (int32_t)offsetof(JObject, ownId), cnt = (int32_t)offsetof(JObject, monitorCount);
        auto br = [&](uint32_t *at, uint32_t f3, uint32_t a, uint32_t b, uint32_t *to) { *at = encB(f3, a, b, (int32_t)((intptr_t)to - (intptr_t)at)); };
        jitLock = p;
        lw(T0, A1, own);
        uint32_t *mine = p++;
        addi(T1, A1, own);
        uint32_t *again = p;
        w(0x1400202Fu | T0 << 7 | T1 << 15);                        /* lr.w.aq t0, (t1) */
        uint32_t *taken = p++;
        w(0x1800202Fu | T2 << 7 | T1 << 15 | REX << 20);            /* sc.w t2, s1, (t1) */
        br(p, BNE, T2, ZERO, again); p++;
        addi(T0, ZERO, 1);
        sw(T0, A1, cnt);
        addi(A0, ZERO, 1);
        w(0x67 | RA << 15);
        br(mine, BEQ, T0, REX, p);
        lw(T0, A1, cnt);
        addi(T0, T0, 1);
        sw(T0, A1, cnt);
        addi(A0, ZERO, 1);
        w(0x67 | RA << 15);
        br(taken, BNE, T0, ZERO, p);
        addi(A0, ZERO, 0);
        w(0x67 | RA << 15);

        jitUnlock = p;
        uint32_t *null = p++;
        lw(T0, A1, own);
        uint32_t *other = p++;
        lw(T1, A1, cnt);
        uint32_t *zero = p++;
        addi(T1, T1, -1);
        sw(T1, A1, cnt);
        uint32_t *nested = p++;
        w(0x0310000F);                                              /* fence rw, w */
        sw(ZERO, A1, own);
        br(null, BEQ, A1, ZERO, p);
        br(other, BNE, T0, REX, p);
        br(zero, BEQ, T1, ZERO, p);
        br(nested, BNE, T1, ZERO, p);
        w(0x67 | RA << 15);
    }

    /* common return: a0 = caller method, a1 = return slot, t0 = words returned, s0 = locals of the returning frame */
    jitReturn = p;
    w(0x37 | T1 << 7 | 0x10u << 12);                                /* lui t1, 0x10 */
    w(encB(BLTU, A1, T1, 8));
    w(0x67 | A1 << 15);                                             /* the caller is compiled: jr a1 */
    slli(T0, T0, 2);                                                /* a3 = top-of-stack slot of the caller */
    addi(A3, RLV, -20);
    add(A3, A3, T0);
    lw(A2, RLV, -4);
    slli(A2, A2, 2);
    add(A2, A2, REX);
    addi(RLV, A2, STACK_OFF + 4);
    lw(T0, A0, (int32_t)offsetof(MethodInfo, jitTable));
    w(0x63 | 1 << 12 | T0 << 15 | ZERO << 20 | 8u << 7);            /* bne t0, x0, +8 */
    { int32_t off = (int32_t)((intptr_t)jitRetStub - (intptr_t)p); w(JitCompiler::encJ(ZERO, off)); }
    slli(T1, A1, 2);
    add(T0, T0, T1);
    lw(T0, T0, 0);
    w(0x67 | T0 << 15);

    jitUsed += (uint32_t)(p - begin) * 4;
    jitHole[hole].start = p;
    syncCode(begin, p);
    return true;
}

/* ---- reclaiming code memory ----
 * When it is full, everything that is not in use is thrown away: what is still needed gets compiled again
 * soon, and what belongs to a menu or a loading screen does not come back. In use is (conservatively) any
 * code whose address is found on a stack: return addresses on the Java stacks, and on the C stacks of
 * threads that are in a native method called from compiled code. Such code also keeps the methods it calls
 * directly (their entry addresses are part of it). */
static void jitMark(uint32_t word) {
    if(word & 3 || !esp_ptr_in_dram((void *)word)) return;
    for(JitRange *r = jitRanges; r != NULL; r = r->next)
        if((uint32_t *)word >= r->start && (uint32_t *)word <= r->end) r->live = true;       /* (== end: a call was its last instruction) */
}

bool FJit::reclaim(Flint *flint) {
    static int64_t next = 0;
    static int64_t pause = 3000;
    static int64_t last = 0;
    int64_t now = FlintAPI::System::getTimeMillis();
    if(now < next) return false;
    flint->stopWorld();
    for(JitRange *r = jitRanges; r != NULL; r = r->next) r->live = r->done = false;
    FExec *self = FExec::current();
    flint->forEachExec([self](FExec *exec) {
        int32_t top = ((exec->sp > exec->peakSp) ? exec->sp : exec->peakSp) + 512;
        if(top > (int32_t)exec->stackLength) top = (int32_t)exec->stackLength;
        for(int32_t k = 0; k < top; k++) jitMark((uint32_t)exec->stack[k]);
        TaskHandle_t task = (exec->ownerThread != NULL) ? (TaskHandle_t)exec->ownerThread->getHandle() : NULL;
        if(exec == self) task = xTaskGetCurrentTaskHandle();
        if(task == NULL) return;
        TaskSnapshot_t snap;
        if(vTaskGetSnapshot(task, &snap) != pdTRUE) { for(JitRange *r = jitRanges; r != NULL; r = r->next) r->live = true; return; }
        /* (the saved stack pointer of a task that happens to be running is not current) */
        uint32_t from = (exec == self) ? (uint32_t)__builtin_frame_address(0) - 512 : (uint32_t)snap.pxTopOfStack - 8192;
        uint32_t low = (uint32_t)pxTaskGetStackStart(task);
        if(from < low) from = low;
        for(uint32_t *q = (uint32_t *)(from & ~3u); q < (uint32_t *)snap.pxEndOfStack; q++) jitMark(*q);
    });
    for(bool more = true; more; ) {
        more = false;
        for(JitRange *r = jitRanges; r != NULL; r = r->next) {
            if(!r->live || r->done) continue;
            r->done = more = true;
            for(JitRange *q = jitRanges; q != NULL; q = q->next) {
                if(q->live) continue;
                if(q->method == r->method) { q->live = true; continue; }        /* newer or older code of the same method */
                for(uint32_t k = 0; k < r->callees; k++) if(r->callee[k] == q->method) { q->live = true; break; }
            }
        }
    }
    uint32_t freed = 0;
    for(JitRange **link = &jitRanges; *link != NULL; ) {
        JitRange *r = *link;
        if(r->live) { link = &r->next; continue; }
        *link = r->next;
        MethodInfo *m = r->method;
        if(m->jitTable == (const uint32_t *)r->table) {
            m->jitTable = NULL;
            m->jitEntry = jitCallStub;
            m->jitState = 0;
            m->jitMisses = 0;
            if(m->jitTries > 1) m->jitTries = 1;
            m->hot = threshold;
        }
        freed += (uint32_t)(r->end - r->start) * 4;
        jitAddHole(r->start, r->end);
        FlintAPI::System::free(r->table);
        FlintAPI::System::free(r);
    }
    jitUsed -= freed;
    jitReclaimed += freed;
    jitReclaims++;
    flint->resumeWorld();
    /* If it fills up again at once, the program simply needs more than there is: back off. */
    pause = (now - last < 4 * pause) ? ((pause < 150000) ? pause * 2 : pause) : 3000;
    last = now;
    next = now + pause;
#ifdef FLINT_JIT_SMALL
    next = now + 50;
#endif
    return freed >= 8192;
}

/* ---- diagnostics: which methods may be compiled (to find a miscompiled one by bisection) ---- */

static uint32_t jitLo = 0, jitHi = 255, jitSkips;
static char jitSkip[16][48];

static void jitName(MethodInfo *m, char *name, uint32_t size) {
    uint32_t n = 0;
    auto str = [&](const char *s) { while(*s && n < size - 1) name[n++] = *s++; };
    str(m->loader->getName()); str("."); str(m->name); str(m->desc);
    name[n] = 0;
}

static uint32_t jitHash(const char *s) {
    uint32_t h = 2166136261u;
    while(*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return (h ^ (h >> 8) ^ (h >> 16) ^ (h >> 24)) & 255;
}

static bool jitAllowed(MethodInfo *m) {
    if(jitLo == 0 && jitHi == 255 && jitSkips == 0) return true;
    char name[200];
    jitName(m, name, sizeof(name));
    uint32_t h = jitHash(name);
    if(h < jitLo || h > jitHi) return false;
    for(uint32_t k = 0; k < jitSkips; k++) if(strstr(name, jitSkip[k]) != NULL) return false;
    return true;
}

void FJit::filter(uint32_t lo, uint32_t hi) { jitLo = lo; jitHi = hi; }

void FJit::skip(const char *what) {
    if(what == NULL) { jitSkips = 0; return; }
    if(jitSkips < 16) { strncpy(jitSkip[jitSkips], what, 47); jitSkips++; }
}

bool FJit::compile(Flint *flint, FExec *ctx, MethodInfo *method) {
    if(!enabled) return false;
    if(!jitAllowed(method)) { method->jitState = (method->jitTable != NULL) ? 1 : 2; return method->jitTable != NULL; }
    flint->lock();
    bool again = (method->jitTable != NULL);
    if(method->jitState == 2 || (method->accessFlag & (METHOD_NATIVE | METHOD_ABSTRACT | METHOD_UNLOADED | METHOD_CLINIT)) ||
       !JitCompiler::initStubs() || method->jitTries >= MAX_TRIES) {
        method->jitState = (method->jitTable != NULL) ? 1 : 2;
        flint->unlock();
        return method->jitTable != NULL;
    }
    method->jitTries++;
    bool ok = false, full = false, reclaimed = false;
    while(!ok) {
        JitCompiler c(flint, ctx, method);
        uint32_t hole = jitLargest();
        bool room = jitHoles != 0 && (uint32_t)(jitHole[hole].end - jitHole[hole].start) >= 64 + method->getCodeLength() / 2;
        if(room) {
            c.base = jitHole[hole].start;
            c.limit = jitHole[hole].end;
            ok = c.run(false) || (c.tooFar && c.run(true));
            if(!ok && !c.outOfSpace) break;
        }
        if(!ok) {
            if(jitNewChunk()) continue;
            if(!reclaimed && reclaim(flint)) { reclaimed = true; again = (method->jitTable != NULL); continue; }
            full = true;
            break;
        }
        {
            uint32_t *table = (uint32_t *)FlintAPI::System::malloc((uint32_t)c.table.size() * sizeof(uint32_t));
            if(table == NULL) ok = false;
            else {
                memcpy(table, c.table.data(), c.table.size() * sizeof(uint32_t));
                jitUsed += c.words() * 4;
                jitHole[hole].start = c.base + c.words();
                syncCode(c.base, jitHole[hole].start);
                if(jitHole[hole].end - jitHole[hole].start < JIT_HOLE_MIN) jitHole[hole] = jitHole[--jitHoles];
                /* An older table may be in use by a thread that is just returning: leave it. */
                __atomic_thread_fence(__ATOMIC_SEQ_CST);
                if(again) {                                     /* direct callers of the old code end up in the new one */
                    uint32_t *old = (uint32_t *)method->jitEntry;
                    *old = JitCompiler::encJ(ZERO, (int32_t)((intptr_t)c.start - (intptr_t)old));
                    syncCode(old, old + 1);
                }
                method->jitEntry = c.start;
                method->jitTable = table;
                method->jitState = 1;
                method->jitMisses = 0;
                jitMethods++;
                JitRange *rg = (JitRange *)FlintAPI::System::malloc(sizeof(JitRange) + c.callees.size() * sizeof(MethodInfo *));
                if(rg != NULL) {
                    rg->start = c.base; rg->end = c.base + c.words(); rg->method = method; rg->table = table;
                    rg->callees = (uint16_t)c.callees.size();
                    for(uint32_t k = 0; k < c.callees.size(); k++) rg->callee[k] = c.callees[k];
                    rg->next = jitRanges;
                    jitRanges = rg;
                }
                if(again) jitRecompiled++;
                jitBytecodes += c.bytecodes();
            }
        }
    }
    if(full) {                                  /* no room now: there may be later */
        jitFull++;
        if(!again) { method->jitTries--; method->hot = 50000; }
    }
    else if(!ok && !again) { method->jitState = 2; jitFailed++; }
    if(ctx != NULL) JitCompiler::clearException(ctx);       /* a failed lookup while compiling is not an error */
    flint->unlock();
    return method->jitTable != NULL;
}

bool FJit::hasEntry(const MethodInfo *method, uint32_t pc) {
    return method->jitTable != NULL && method->jitTable[pc] != (uint32_t)jitRetStub;
}

uint32_t FJit::enter(FExec *exec, uint32_t pc) {
    MethodInfo *m = JitCompiler::methodOf(exec);
    uint32_t why = flint_jit_enter(exec, (void *)m->jitTable[pc], JitCompiler::localsOf(exec));
    JitCompiler::leaveFixup(exec);
    if(why == EXIT_ENTRY) {
        if(JitCompiler::limitOf(exec) == NULL) return EXIT_INTERPRET;       /* safepoint, at pc 0 */
        JitCompiler::throwOverflow(exec);
        return EXIT_EXCEPTION;
    }
    if(why == EXIT_MISS) {
        m = JitCompiler::methodOf(exec);
        if(++m->jitMisses >= (100u << m->jitTries) && m->jitTries < MAX_TRIES) {
            m->jitMisses = 0;
            compile(exec->getFlint(), exec, m);
        }
        why = EXIT_INTERPRET;
    }
    return why;
}

static void put(const char *s) { FlintAPI::System::consoleWrite((uint8_t *)s, (uint32_t)strlen(s)); }
static void putNum(uint32_t v) {
    char t[12], o[12];
    int n = 0, k = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while(v);
    while(n) o[k++] = t[--n];
    o[k] = 0;
    put(o);
}

void FJit::printCode(const char *what, void (*line)(const char *)) {
    static const char hex[] = "0123456789abcdef";
    for(JitRange *r = jitRanges; r != NULL; r = r->next) {
        char name[160];
        uint32_t n = 0;
        auto str = [&](const char *s) { while(*s && n < sizeof(name) - 1) name[n++] = *s++; };
        str(r->method->loader->getName()); str("."); str(r->method->name); str(r->method->desc);
        name[n] = 0;
        if(strstr(name, what) == NULL) continue;
        for(uint32_t *p = r->start; p < r->end; p += 8) {
            char b[100];
            char *o = b;
            *o++ = '#'; *o++ = 'J'; *o++ = ' ';
            for(int k = 28; k >= 0; k -= 4) *o++ = hex[((uint32_t)p >> k) & 15];
            *o++ = ' ';
            for(uint32_t q = 0; q < 8 && p + q < r->end; q++) for(int k = 28; k >= 0; k -= 4) *o++ = hex[(p[q] >> k) & 15];
            *o++ = '\n'; *o = 0;
            line(b);
        }
        line("#JEND\n");
        return;
    }
    line("#JEND (no such method)\n");
}

void FJit::printMap(void (*line)(const char *)) {
    static const char hex[] = "0123456789abcdef";
    for(JitRange *r = jitRanges; r != NULL; r = r->next) {
        char b[220];
        char *p = b, *e = b + sizeof(b) - 4;
        auto str = [&](const char *s) { while(*s && p < e) *p++ = *s++; };
        auto num = [&](uint32_t v) { for(int k = 28; k >= 0; k -= 4) *p++ = hex[(v >> k) & 15]; *p++ = ' '; };
        str("[jitmap] ");
        num((uint32_t)r->start); num((uint32_t)r->end);
        str(r->method->loader->getName()); str("."); str(r->method->name); str(r->method->desc);
        *p++ = '\n'; *p = 0;
        line(b);
    }
}

void FJit::printStats(void) {
    put("[jit] "); put(enabled ? "on" : "off");
    put(", methods "); putNum(jitMethods);
    put(" (recompiled "); putNum(jitRecompiled);
    put(", not compilable "); putNum(jitFailed); put(", no room "); putNum(jitFull); put(", reclaimed "); putNum(jitReclaims); put("x "); putNum(jitReclaimed); put(" B");
    put(", exec memory free "); putNum(heap_caps_get_free_size(JIT_CAPS));
    put(" largest "); putNum(heap_caps_get_largest_free_block(JIT_CAPS));
    put("), bytecode "); putNum(jitBytecodes);
    put(" B -> code "); putNum(jitUsed);
    put(" of "); putNum(jitTotal);
    put(" B\n");
}

#else   /* no JIT for this target */

#include "flint_method_info.h"
uint16_t FJit::threshold = 0xFFFF;
bool FJit::enabled = true;
bool FJit::compile(Flint *, FExec *, MethodInfo *) { return false; }
bool FJit::hasEntry(const MethodInfo *, uint32_t) { return false; }
uint32_t FJit::enter(FExec *, uint32_t) { return EXIT_INTERPRET; }
void FJit::printStats(void) { }
void FJit::filter(uint32_t, uint32_t) { }
void FJit::skip(const char *) { }
void FJit::printMap(void (*)(const char *)) { }
void FJit::printCode(const char *, void (*)(const char *)) { }

#endif
