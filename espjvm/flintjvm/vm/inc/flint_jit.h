
#ifndef __FLINT_JIT_H
#define __FLINT_JIT_H

#include <stdint.h>

/* Template JIT for RISC-V (rv32imafc, ilp32f). Compiles hot methods to machine code; everything rare
 * (unresolved references, exceptions, class initialization, contended monitors) leaves the compiled
 * code and continues in the interpreter at the same bytecode. See flint_jit.cpp for the design. */
class FJit {
public:
    enum Exit : uint32_t {
        EXIT_INTERPRET = 0,     /* continue in the interpreter at exec->pc */
        EXIT_EXCEPTION = 1,     /* exec->excp is pending */
        EXIT_CALL = 2,          /* a frame for a method without compiled code was pushed (pc 0) */
        EXIT_ENTRY = 4,         /* method entry: safepoint requested or stack overflow */
        EXIT_MISS = 3,          /* unresolved / unexpected case: interpret, recompile if it keeps happening */
    };
    static constexpr uint32_t THRESHOLD = 1500;
    static uint16_t threshold;  /* calls + loop iterations before a method is compiled */
    static bool enabled;

    /* Compile `method` (VM lock taken inside). True if it has compiled code afterwards. */
    static bool compile(class Flint *flint, class FExec *ctx, class MethodInfo *method);
    static bool reclaim(class Flint *flint);
    static bool hasEntry(const class MethodInfo *method, uint32_t pc);
    static uint32_t enter(class FExec *exec, uint32_t pc);
    /* Diagnostics: compile only methods whose name hash (0..255) is in range and that match no skip text. */
    static void filter(uint32_t lo, uint32_t hi);
    static void skip(const char *what);
    static void printStats(void);
    static void printCode(const char *what, void (*line)(const char *));    /* machine code of the first match */
    static void printMap(void (*line)(const char *));   /* "[jitmap] start end class.method" for every compiled method */
};

#endif /* __FLINT_JIT_H */
