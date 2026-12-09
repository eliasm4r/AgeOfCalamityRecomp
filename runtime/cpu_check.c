// The game is built for x86-64-v3 (AVX2, FMA, BMI2). On an older CPU (Sandy/Ivy Bridge, AMD FX...) the
// first such instruction ends the process with STATUS_ILLEGAL_INSTRUCTION and no message. This file is compiled for
// plain x86-64 (tools/build.py) and its constructor runs before every other one, so it can still say why.
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define CPU_MSG "Your CPU does not support AVX2, FMA and BMI2 (x86-64-v3), which AgeOfCalamityRecomp needs.\n" \
                "Intel Haswell (4th gen Core, 2013) or newer, or AMD Ryzen or newer, is required."

__attribute__((constructor(101))) static void cpu_check(void) {
    __builtin_cpu_init();
    if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __builtin_cpu_supports("bmi2")) return;
    fprintf(stderr, "%s\n", CPU_MSG);
#ifdef _WIN32
    MessageBoxA(NULL, CPU_MSG, "AgeOfCalamityRecomp", MB_OK | MB_ICONERROR);
#endif
    exit(1);
}
