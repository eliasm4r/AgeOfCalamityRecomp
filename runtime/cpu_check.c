// The game is built for x86-64-v3 (AVX2, FMA, BMI2), or v2 (SSE4.2, POPCNT) with tools/build.py --cpu v2. On an
// older CPU the first such instruction ends the process with STATUS_ILLEGAL_INSTRUCTION and no message. This file is
// compiled for plain x86-64 (tools/build.py) and its constructor runs before every other one, so it can still say why.
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

#if defined(RT_CPU_LEVEL) && RT_CPU_LEVEL == 2
#define CPU_OK() (__builtin_cpu_supports("sse4.2") && __builtin_cpu_supports("popcnt"))
#define CPU_MSG "Your CPU does not support SSE4.2 and POPCNT (x86-64-v2), which AgeOfCalamityRecomp needs."
#else
#define CPU_OK() (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __builtin_cpu_supports("bmi2"))
#define CPU_MSG "Your CPU does not support AVX2, FMA and BMI2 (x86-64-v3), which this build of AgeOfCalamityRecomp\n" \
                "needs. It was built on another PC: build the game again on this one, the setup then makes an\n" \
                "x86-64-v2 build for older CPUs (Intel Sandy/Ivy Bridge, AMD FX)."
#endif

__attribute__((constructor(101))) static void cpu_check(void) {
    __builtin_cpu_init();
    if (CPU_OK()) return;
    fprintf(stderr, "%s\n", CPU_MSG);
#ifdef _WIN32
    MessageBoxA(NULL, CPU_MSG, "AgeOfCalamityRecomp", MB_OK | MB_ICONERROR);
#endif
    exit(1);
}

#ifdef _WIN32   // vulkan-1.dll is delay-loaded (tools/build.py vulkan_delay_lib): without it, say so before any call (#57)
#define VK_MSG "Vulkan was not found on this PC (vulkan-1.dll), and AgeOfCalamityRecomp needs it.\n" \
               "Install the latest driver for your graphics card from NVIDIA, AMD or Intel, then start the game again."
// The game stopped and started this process only to say why (win32.c plat_show_error).
__attribute__((constructor(102))) static void show_error(void) {
    static char text[4096];
    DWORD n = GetEnvironmentVariableA("ACR_SHOW_ERROR", text, sizeof text);
    if (!n || n >= sizeof text) return;
    MessageBoxA(NULL, text, "AgeOfCalamityRecomp", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    ExitProcess(0);
}

__attribute__((constructor(103))) static void vulkan_check(void) {
    if (LoadLibraryA("vulkan-1.dll")) return;
    fprintf(stderr, "FATAL: %s\n", VK_MSG);
    MessageBoxA(NULL, VK_MSG, "AgeOfCalamityRecomp", MB_OK | MB_ICONERROR);
    exit(1);
}
#endif
