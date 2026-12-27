#include <stdint.h>
#include <stddef.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#if defined(__APPLE__)
#include <pthread.h>
#include <libkern/OSCacheControl.h>
#endif
#endif

// Returns host JIT target architecture / calling convention:
//   0 = unsupported
//   1 = aarch64 (macOS / Linux ARM64)
//   2 = x86_64 System V AMD64 ABI (Linux / macOS x86_64)
//   3 = x86_64 Windows x64 ABI (Win64)
uint32_t aorta_jit_arch(void) {
#if defined(__aarch64__) || defined(_M_ARM64)
    return 1;
#elif defined(__x86_64__) || defined(_M_X64)
#if defined(_WIN32)
    return 3;
#else
    return 2;
#endif
#else
    return 0;
#endif
}

// Allocate an executable RWX/MAP_JIT page region for Blood-emitted ARM64/x86_64 code.
uint64_t aorta_jit_alloc(uint64_t size) {
    if (size == 0) return 0;
#if defined(_WIN32)
    void *p = VirtualAlloc(NULL, (SIZE_T)size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (p == NULL) return 0;
    return (uint64_t)(uintptr_t)p;
#else
    int flags = MAP_PRIVATE | MAP_ANON;
#if defined(__APPLE__) && defined(MAP_JIT)
    flags |= MAP_JIT;
#endif
    void *p = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE | PROT_EXEC, flags, -1, 0);
    if (p == MAP_FAILED) return 0;
    return (uint64_t)(uintptr_t)p;
#endif
}

void aorta_jit_free(uint64_t addr, uint64_t size) {
    if (addr == 0 || size == 0) return;
#if defined(_WIN32)
    (void)size;
    VirtualFree((LPVOID)(uintptr_t)addr, 0, MEM_RELEASE);
#else
    munmap((void *)(uintptr_t)addr, (size_t)size);
#endif
}

// Copy machine-code bytes into a MAP_JIT buffer at `dst_addr + offset`, handling W^X & icache.
int32_t aorta_jit_write(uint64_t dst_addr, uint64_t offset, const uint8_t *src, size_t len) {
    if (dst_addr == 0 || (len > 0 && src == NULL)) return -1;
    uint8_t *dst = (uint8_t *)(uintptr_t)(dst_addr + offset);
#if defined(_WIN32)
    if (len > 0) {
        memcpy(dst, src, len);
        FlushInstructionCache(GetCurrentProcess(), dst, (SIZE_T)len);
    }
#else
#if defined(__APPLE__) && defined(__aarch64__)
    pthread_jit_write_protect_np(0);
#endif
    if (len > 0) {
        memcpy(dst, src, len);
    }
#if defined(__APPLE__) && defined(__aarch64__)
    pthread_jit_write_protect_np(1);
    sys_icache_invalidate(dst, len);
#elif defined(__GNUC__)
    __builtin___clear_cache((char *)dst, (char *)(dst + len));
#endif
#endif
    return 0;
}

// Direct C-ABI trampolines into Blood-generated JIT entry points.
typedef uint64_t (*bjs_fn0_t)(void);
typedef uint64_t (*bjs_fn1_t)(uint64_t);
typedef uint64_t (*bjs_fn2_t)(uint64_t, uint64_t);
typedef uint64_t (*bjs_fn3_t)(uint64_t, uint64_t, uint64_t);
typedef uint64_t (*bjs_fn4_t)(uint64_t, uint64_t, uint64_t, uint64_t);
typedef uint64_t (*bjs_fn5_t)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
typedef uint64_t (*bjs_fn6_t)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

uint64_t aorta_jit_call0(uint64_t fn_addr) {
    return ((bjs_fn0_t)(uintptr_t)fn_addr)();
}
uint64_t aorta_jit_call1(uint64_t fn_addr, uint64_t a0) {
    return ((bjs_fn1_t)(uintptr_t)fn_addr)(a0);
}
uint64_t aorta_jit_call2(uint64_t fn_addr, uint64_t a0, uint64_t a1) {
    return ((bjs_fn2_t)(uintptr_t)fn_addr)(a0, a1);
}
uint64_t aorta_jit_call3(uint64_t fn_addr, uint64_t a0, uint64_t a1, uint64_t a2) {
    return ((bjs_fn3_t)(uintptr_t)fn_addr)(a0, a1, a2);
}
uint64_t aorta_jit_call4(uint64_t fn_addr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    return ((bjs_fn4_t)(uintptr_t)fn_addr)(a0, a1, a2, a3);
}
uint64_t aorta_jit_call5(uint64_t fn_addr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    return ((bjs_fn5_t)(uintptr_t)fn_addr)(a0, a1, a2, a3, a4);
}
uint64_t aorta_jit_call6(uint64_t fn_addr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    return ((bjs_fn6_t)(uintptr_t)fn_addr)(a0, a1, a2, a3, a4, a5);
}

typedef uint64_t (*bjs_osr_fn_t)(
    uint64_t *regs, size_t regs_len,
    uint64_t *arr, size_t arr_len,
    uint64_t *slots, size_t slots_len
);

uint64_t aorta_jit_call_osr(
    uint64_t fn_addr,
    uint64_t *regs, size_t regs_len,
    uint64_t *arr, size_t arr_len,
    uint64_t *slots, size_t slots_len
) {
    return ((bjs_osr_fn_t)(uintptr_t)fn_addr)(regs, regs_len, arr, arr_len, slots, slots_len);
}

uint64_t aorta_jit_call_osr_vals(
    uint64_t fn_addr,
    uint64_t *regs, size_t regs_len,
    uint64_t regs_base,
    uint64_t *arr, size_t arr_len,
    uint64_t *slots, size_t slots_len
) {
    if (regs_base > regs_len) {
        return 0x8000000000000000ULL;
    }
    return ((bjs_osr_fn_t)(uintptr_t)fn_addr)(
        regs + regs_base, regs_len - regs_base,
        arr, arr_len,
        slots, slots_len
    );
}
