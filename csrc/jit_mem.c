#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#if defined(__APPLE__)
#include <pthread.h>
#include <libkern/OSCacheControl.h>
#elif defined(__linux__) && defined(__aarch64__)
#include <sys/auxv.h>
#endif
#endif

// Returns host JIT target architecture / calling convention:
//   0 = unsupported
//   1 = aarch64 (macOS / Linux ARM64)
//   2 = x86_64 System V AMD64 ABI (Linux / macOS x86_64)
//   3 = x86_64 Windows x64 ABI (Win64)
uint32_t aorta_jit_arch(void) {
#if defined(__aarch64__) && !defined(_WIN32)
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

// Returns 1 if host ARM64 CPU supports ARMv8.3-A FEAT_JSCVT (`FJCVTZS`), 0 otherwise.
uint32_t aorta_jit_arm64_has_jscvt(void) {
#if defined(__APPLE__) && defined(__aarch64__)
    return 1;
#elif defined(__linux__) && defined(__aarch64__)
    // Linux ARM64 HWCAP_JSCVT = (1UL << 13)
    return (getauxval(AT_HWCAP) & (1UL << 13)) ? 1 : 0;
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

typedef uint64_t (*bjs_osr_bytes_fn_t)(
    uint64_t *regs, size_t regs_len,
    uint8_t *buf, size_t elem_len,
    uint64_t *slots, size_t slots_len
);

uint64_t aorta_jit_call_osr(
    uint64_t fn_addr,
    uint64_t *regs, size_t regs_len,
    uint64_t *arr, size_t arr_len,
    uint64_t *slots, size_t slots_len
) {
    if (fn_addr == 0) {
        return 0xFFFFFFFFFFFFFFFFULL;
    }
    return ((bjs_osr_fn_t)(uintptr_t)fn_addr)(regs, regs_len, arr, arr_len, slots, slots_len);
}

uint64_t aorta_jit_call_osr_vals(
    uint64_t fn_addr,
    uint64_t *regs, size_t regs_len,
    uint64_t regs_base,
    uint64_t *arr, size_t arr_len,
    uint64_t *slots, size_t slots_len
) {
    if (fn_addr == 0 || regs_base > regs_len || (regs == NULL && regs_len > 0)) {
        return 0xFFFFFFFFFFFFFFFFULL;
    }
    uint64_t *regs_ptr = (regs != NULL) ? (regs + regs_base) : NULL;
    return ((bjs_osr_fn_t)(uintptr_t)fn_addr)(
        regs_ptr, regs_len - regs_base,
        arr, arr_len,
        slots, slots_len
    );
}

uint64_t aorta_jit_call_osr_bytes(
    uint64_t fn_addr,
    uint64_t *regs, size_t regs_len,
    uint64_t regs_base,
    uint8_t *buf, size_t buf_len,
    uint64_t byte_offset,
    uint64_t elem_len,
    uint64_t elem_size,
    uint64_t *slots, size_t slots_len
) {
    if (fn_addr == 0
        || regs_base > regs_len
        || byte_offset > buf_len
        || elem_size == 0
        || elem_len > (buf_len - byte_offset) / elem_size
        || (regs == NULL && regs_len > 0)
        || (buf == NULL && (buf_len > 0 || elem_len > 0))) {
        return 0xFFFFFFFFFFFFFFFFULL;
    }
    uint64_t *regs_ptr = (regs != NULL) ? (regs + regs_base) : NULL;
    uint8_t *buf_ptr = (buf != NULL) ? (buf + byte_offset) : NULL;
    return ((bjs_osr_bytes_fn_t)(uintptr_t)fn_addr)(
        regs_ptr, regs_len - regs_base,
        buf_ptr, (size_t)elem_len,
        slots, slots_len
    );
}

// ES2024-compliant libm wrappers callable directly from ARM64 & x86_64 JIT code.
static double aorta_jit_math_sin(double x) { return sin(x); }
static double aorta_jit_math_cos(double x) { return cos(x); }
static double aorta_jit_math_tan(double x) { return tan(x); }
static double aorta_jit_math_exp(double x) { return exp(x); }
static double aorta_jit_math_log(double x) { return log(x); }
static double aorta_jit_math_pow(double a, double b) {
    if (isnan(b)) return (double)NAN;
    if (b == 0.0) return 1.0;
    if (isnan(a)) return (double)NAN;
    if (fabs(a) == 1.0 && isinf(b)) return (double)NAN;
    return pow(a, b);
}

uint64_t aorta_jit_math_fn_addr(uint32_t tag) {
    switch (tag) {
        case 11: return (uint64_t)(uintptr_t)&aorta_jit_math_sin;
        case 12: return (uint64_t)(uintptr_t)&aorta_jit_math_cos;
        case 13: return (uint64_t)(uintptr_t)&aorta_jit_math_tan;
        case 14: return (uint64_t)(uintptr_t)&aorta_jit_math_exp;
        case 15: return (uint64_t)(uintptr_t)&aorta_jit_math_log;
        case 16: return (uint64_t)(uintptr_t)&aorta_jit_math_pow;
        default: return 0;
    }
}

// ============================================================================
// BaselineVal Tier-0 JIT: Safe Flat-Slice Pointers & Trampoline
// ============================================================================

#if defined(_MSC_VER)
#include <intrin.h>
#define AORTA_NOINLINE __declspec(noinline)
#define AORTA_MEM_BARRIER() _ReadWriteBarrier()
#else
#define AORTA_NOINLINE __attribute__((noinline))
#define AORTA_MEM_BARRIER() __asm__ volatile("" ::: "memory")
#endif

AORTA_NOINLINE uint64_t aorta_jit_val_slice_ptr(const uint64_t *ptr, size_t len) {
    (void)len;
    return (uint64_t)(uintptr_t)ptr;
}

AORTA_NOINLINE uint64_t aorta_jit_raw_slice_ptr(const void *ptr, size_t len) {
    (void)len;
    return (uint64_t)(uintptr_t)ptr;
}

typedef uint64_t (*bjs_baseline_fn_t)(void *ctx);

AORTA_NOINLINE uint64_t aorta_jit_call_baseline(uint64_t fn_addr, void *ctx, size_t ctx_len) {
    if (fn_addr == 0 || ctx == NULL || ctx_len < 1) {
        return 1ULL;
    }
    AORTA_MEM_BARRIER();
    uint64_t rc = ((bjs_baseline_fn_t)(uintptr_t)fn_addr)(ctx);
    AORTA_MEM_BARRIER();
    return rc;
}

AORTA_NOINLINE void aorta_jit_read_u64_into(uint64_t *dst, size_t dst_len, uint64_t src_addr, uint64_t count) {
    if (count > 0 && dst != NULL && src_addr != 0 && count <= dst_len) {
        AORTA_MEM_BARRIER();
        memcpy(dst, (const void *)(uintptr_t)src_addr, (size_t)count * sizeof(uint64_t));
        AORTA_MEM_BARRIER();
    }
}
