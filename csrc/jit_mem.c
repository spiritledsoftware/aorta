#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#include <pthread.h>
#if defined(__APPLE__)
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

// Returns 1 when remaining Windows thread stack headroom drops below 128 KB
// (protecting Windows x64's 1 MB default stack from 0xC00000FD in debug builds);
// returns 0 on POSIX.
uint32_t aorta_jit_stack_low_headroom(void) {
#if defined(_WIN32)
    ULONG_PTR low = 0;
    ULONG_PTR high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    volatile char probe = 0;
    uintptr_t cur = (uintptr_t)&probe;
    if (low != 0 && cur > low && (cur - low) < (128U * 1024U)) {
        return 1;
    }
    return 0;
#else
    return 0;
#endif
}

// Returns the safe lower stack-pointer watermark for native-frame recursion overflow checks
// (`max(thread_stack_low + 64 KiB, cur_sp - 1 MiB)`), matching V8's ~984 KiB JS stack budget
// while guaranteeing >= 64 KiB guard above the OS thread stack bottom on macOS/Linux/Win64.
// Cache the OS thread stack bottom per thread (immutable for a thread's lifetime) so frequent
// VM->JIT re-entries avoid repeated pthread_get_stackaddr_np / pthread_getattr_np syscalls.
uint64_t aorta_jit_stack_limit(void) {
    volatile uintptr_t anchor = 0;
    uintptr_t cur_sp = (uintptr_t)&anchor;
    const uintptr_t js_budget = 1024ULL * 1024ULL;
    uintptr_t budget_limit = (cur_sp > js_budget) ? (cur_sp - js_budget) : 0;
#if defined(_MSC_VER)
    static __declspec(thread) uintptr_t tl_os_limit = 0;
    static __declspec(thread) int tl_os_limit_inited = 0;
#else
    static __thread uintptr_t tl_os_limit = 0;
    static __thread int tl_os_limit_inited = 0;
#endif
    if (!tl_os_limit_inited) {
        uintptr_t os_limit = 0;
#if defined(_WIN32)
        ULONG_PTR low = 0;
        ULONG_PTR high = 0;
        GetCurrentThreadStackLimits(&low, &high);
        if (low != 0 && high > low && (high - low) > (64ULL * 1024ULL)) {
            os_limit = (uintptr_t)(low + (64ULL * 1024ULL));
        }
#elif defined(__APPLE__)
        pthread_t self = pthread_self();
        uintptr_t high = (uintptr_t)pthread_get_stackaddr_np(self);
        size_t sz = pthread_get_stacksize_np(self);
        if (high > sz && sz > (64U * 1024U)) {
            os_limit = (uintptr_t)(high - sz + (64U * 1024U));
        }
#elif defined(__linux__)
        pthread_attr_t attr;
        if (pthread_getattr_np(pthread_self(), &attr) == 0) {
            void *addr = NULL;
            size_t sz = 0;
            int rc = pthread_attr_getstack(&attr, &addr, &sz);
            pthread_attr_destroy(&attr);
            if (rc == 0 && addr != NULL && sz > (64U * 1024U)) {
                os_limit = (uintptr_t)addr + (64U * 1024U);
            }
        }
#endif
        tl_os_limit = os_limit;
        tl_os_limit_inited = 1;
    }
    if (tl_os_limit == 0) {
        return 0ULL;
    }
    return (uint64_t)((budget_limit > tl_os_limit) ? budget_limit : tl_os_limit);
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
#define AORTA_ALWAYS_INLINE __forceinline
#define AORTA_MEM_BARRIER() _ReadWriteBarrier()
#else
#define AORTA_NOINLINE __attribute__((noinline))
#define AORTA_ALWAYS_INLINE __attribute__((always_inline)) inline
#define AORTA_MEM_BARRIER() __asm__ volatile("" ::: "memory")
#endif

uint64_t aorta_jit_val_slice_ptr(const uint64_t *ptr, size_t len) {
    (void)len;
    return (uint64_t)(uintptr_t)ptr;
}

uint64_t aorta_jit_raw_slice_ptr(const void *ptr, size_t len) {
    (void)len;
    return (uint64_t)(uintptr_t)ptr;
}

typedef uint64_t (*bjs_baseline_fn_t)(void *ctx);
typedef uint32_t (*bjs_slow_op_cb_t)(uint64_t ctx_ptr, uint32_t yield_pc, uint32_t op_tag, void *cb_ctx);

#define AORTA_CTX_OFF_VM_PTR      64U
#define AORTA_CTX_OFF_FN_SLOW_OP  72U
#define AORTA_CTX_OFF_SLOW_OP_CB  80U

static uint32_t aorta_jit_slow_op_c_tramp(uint64_t ctx_ptr, uint32_t yield_pc, uint32_t op_tag) {
    if (ctx_ptr == 0) {
        return 2U; // SLOW_OP_RET_UNWIND
    }
    const uint8_t *b = (const uint8_t *)(uintptr_t)ctx_ptr;
    uint64_t cb_ctx_raw = 0;
    uint64_t cb_raw = 0;
    memcpy(&cb_ctx_raw, b + AORTA_CTX_OFF_VM_PTR, sizeof(cb_ctx_raw));
    memcpy(&cb_raw, b + AORTA_CTX_OFF_SLOW_OP_CB, sizeof(cb_raw));
    if (cb_raw == 0) {
        return 2U;
    }
    bjs_slow_op_cb_t cb = (bjs_slow_op_cb_t)(uintptr_t)cb_raw;
    void *cb_ctx = (void *)(uintptr_t)cb_ctx_raw;
    return cb(ctx_ptr, yield_pc, op_tag, cb_ctx);
}

AORTA_NOINLINE uint64_t aorta_jit_call_baseline_cb(
    uint64_t fn_addr,
    void *ctx,
    size_t ctx_len,
    bjs_slow_op_cb_t cb,
    void *cb_ctx
) {
    if (fn_addr == 0 || ctx == NULL || ctx_len < 1) {
        return 1ULL;
    }
    uint8_t *b = (uint8_t *)ctx;
    uint64_t saved_vm_ptr = 0;
    uint64_t saved_fn_slow_op = 0;
    uint64_t saved_cb = 0;
    memcpy(&saved_vm_ptr, b + AORTA_CTX_OFF_VM_PTR, sizeof(saved_vm_ptr));
    memcpy(&saved_fn_slow_op, b + AORTA_CTX_OFF_FN_SLOW_OP, sizeof(saved_fn_slow_op));
    memcpy(&saved_cb, b + AORTA_CTX_OFF_SLOW_OP_CB, sizeof(saved_cb));

    uint64_t new_vm_ptr = (uint64_t)(uintptr_t)cb_ctx;
    uint64_t new_fn_slow_op = (cb != NULL) ? (uint64_t)(uintptr_t)&aorta_jit_slow_op_c_tramp : 0ULL;
    uint64_t new_cb = (uint64_t)(uintptr_t)cb;
    memcpy(b + AORTA_CTX_OFF_VM_PTR, &new_vm_ptr, sizeof(new_vm_ptr));
    memcpy(b + AORTA_CTX_OFF_FN_SLOW_OP, &new_fn_slow_op, sizeof(new_fn_slow_op));
    memcpy(b + AORTA_CTX_OFF_SLOW_OP_CB, &new_cb, sizeof(new_cb));
    AORTA_MEM_BARRIER();
    uint64_t rc = ((bjs_baseline_fn_t)(uintptr_t)fn_addr)(ctx);
    AORTA_MEM_BARRIER();
    memcpy(b + AORTA_CTX_OFF_VM_PTR, &saved_vm_ptr, sizeof(saved_vm_ptr));
    memcpy(b + AORTA_CTX_OFF_FN_SLOW_OP, &saved_fn_slow_op, sizeof(saved_fn_slow_op));
    memcpy(b + AORTA_CTX_OFF_SLOW_OP_CB, &saved_cb, sizeof(saved_cb));
    return rc;
}

AORTA_NOINLINE void aorta_jit_read_u64_into(uint64_t *dst, size_t dst_len, uint64_t src_addr, uint64_t count) {
    if (count > 0 && dst != NULL && src_addr != 0 && count <= dst_len) {
        AORTA_MEM_BARRIER();
        memcpy(dst, (const void *)(uintptr_t)src_addr, (size_t)count * sizeof(uint64_t));
        AORTA_MEM_BARRIER();
    }
}

AORTA_NOINLINE void aorta_jit_write_u64_from(uint64_t dst_addr, const uint64_t *src, size_t src_len, uint64_t count) {
    if (count > 0 && dst_addr != 0 && src != NULL && count <= src_len) {
        AORTA_MEM_BARRIER();
        memcpy((void *)(uintptr_t)dst_addr, src, (size_t)count * sizeof(uint64_t));
        AORTA_MEM_BARRIER();
    }
}

uint64_t aorta_jit_ctx_read_u64(uint64_t ctx_ptr, uint64_t off) {
    uint64_t v = 0;
    memcpy(&v, (const uint8_t *)(uintptr_t)(ctx_ptr + off), sizeof(v));
    return v;
}

uint32_t aorta_jit_ctx_read_u32(uint64_t ctx_ptr, uint64_t off) {
    uint32_t v = 0;
    memcpy(&v, (const uint8_t *)(uintptr_t)(ctx_ptr + off), sizeof(v));
    return v;
}

void aorta_jit_ctx_write_u64(uint64_t ctx_ptr, uint64_t off, uint64_t v) {
    memcpy((uint8_t *)(uintptr_t)(ctx_ptr + off), &v, sizeof(v));
}

void aorta_jit_ctx_write_u32(uint64_t ctx_ptr, uint64_t off, uint32_t v) {
    memcpy((uint8_t *)(uintptr_t)(ctx_ptr + off), &v, sizeof(v));
}

void aorta_jit_ctx_copy_from_raw(void *dst_ctx, size_t dst_len, uint64_t src_ptr, uint64_t byte_len) {
    if (dst_ctx != NULL && dst_len >= 1 && src_ptr != 0 && byte_len > 0) {
        memcpy(dst_ctx, (const void *)(uintptr_t)src_ptr, (size_t)byte_len);
    }
}

void aorta_jit_ctx_copy_to_raw(uint64_t dst_ptr, const void *src_ctx, size_t src_len, uint64_t byte_len) {
    if (dst_ptr != 0 && src_ctx != NULL && src_len >= 1 && byte_len > 0) {
        memcpy((void *)(uintptr_t)dst_ptr, src_ctx, (size_t)byte_len);
    }
}

// ============================================================================
// Wave 3A: Zero-Unwind C-ABI Fast Helpers (ARM64, x86_64 SysV & Win64)
// ============================================================================

#define AORTA_VAL_UNDEFINED 0xFFFA000000000000ULL
#define AORTA_VAL_NULL      0xFFFA000000000001ULL
#define AORTA_VAL_FALSE     0xFFFA000000000002ULL
#define AORTA_VAL_TRUE      0xFFFA000000000003ULL
#define AORTA_VAL_HOLE            0xFFFA000000000004ULL
#define AORTA_VAL_ITER_DONE       0xFFFA000000000005ULL
#define AORTA_TAG_INT32                0xFFF9000000000000ULL
#define AORTA_TAG_STRING               0xFFFB000000000000ULL
#define AORTA_TAG_OBJECT               0xFFFC000000000000ULL
#define AORTA_CANON_NAN                0x7FF8000000000000ULL
#define AORTA_NO_OBJ                   0xFFFFFFFFU
#define AORTA_NO_SHAPE                 0xFFFFFFFFU
#define AORTA_NO_STR                   0xFFFFFFFFU
#define AORTA_NO_BF                    0xFFFFFFFFU
#define AORTA_BF_LARGE_FLAG            0x80000000U
#define AORTA_BF_CHUNK_SHIFT           15U
#define AORTA_BF_SLAB_MAX_DATA_WORDS   256U

// Unified 5-bit `ObjCell.flags` kind discriminants (`bits 0..4`, mask `0x1F`) — matches `src/object.blood`.
#define AORTA_CELL_KIND_MASK           0x0000001FU
#define AORTA_CELL_KIND_PLAIN          0U
#define AORTA_CELL_KIND_ARRAY          1U
#define AORTA_CELL_KIND_FUNCTION       2U
#define AORTA_CELL_KIND_NATIVE_FN      3U
#define AORTA_CELL_KIND_BOUND_FN       4U
#define AORTA_CELL_KIND_PROXY          5U
#define AORTA_CELL_KIND_ARGUMENTS      6U
#define AORTA_CELL_KIND_MAP            7U
#define AORTA_CELL_KIND_SET            8U
#define AORTA_CELL_KIND_WEAKMAP        9U
#define AORTA_CELL_KIND_WEAKSET        10U
#define AORTA_CELL_KIND_REGEXP         11U
#define AORTA_CELL_KIND_DATE           12U
#define AORTA_CELL_KIND_PROMISE        13U
#define AORTA_CELL_KIND_TYPED_ARRAY    16U
#define AORTA_CELL_KIND_BOXED_STR      21U
#define AORTA_CELL_KIND_ITERATOR       24U
#define AORTA_CELL_KIND_FREE           31U

// Single-source-of-truth `ObjCell.flags` bit masks (`+8`) — matches `src/object.blood`.
#define AORTA_CELL_FLAG_EXTENSIBLE     0x00000020U
#define AORTA_CELL_FLAG_ALIVE          0x00000040U
#define AORTA_CELL_FLAG_MARKED         0x00000080U
#define AORTA_CELL_FLAG_OLD            0x00000100U
#define AORTA_CELL_FLAG_FORWARDED      0x00000400U
#define AORTA_CELL_FLAG_PROTO_WATCHED  0x00000800U
#define AORTA_CELL_FLAG_FAST_PROTO     0x00001000U
#define AORTA_CELL_FLAG_HAS_BF         0x00002000U
#define AORTA_CELL_FLAG_IS_CTOR        0x00004000U
#define AORTA_CELL_FLAG_NO_HAS_INSTANCE 0x00008000U
#define AORTA_CELL_ELEM_KIND_SHIFT     16U
#define AORTA_CELL_ELEM_KIND_MASK      0x00030000U
#define AORTA_CELL_ELEM_KIND_I32       0x00000000U
#define AORTA_CELL_ELEM_KIND_F64       0x00010000U
#define AORTA_CELL_ELEM_KIND_VAL       0x00020000U
#define AORTA_CELL_ELEM_KIND_HOLEY     0x00030000U
#define AORTA_CELL_FLAG_ZERO_UPVALS    0x00040000U
#define AORTA_CELL_INLINE_LEN_SHIFT    22U
#define AORTA_CELL_INLINE_LEN_MASK     0x01C00000U
#define AORTA_CELL_INLINE_OVERFLOW     5U
#define AORTA_CELL_FLAG_NURSERY_BF     0x02000000U
#define AORTA_CELL_ITER_KIND_SHIFT     26U
#define AORTA_CELL_ITER_KIND_MASK      0x1C000000U
#define AORTA_CELL_ITER_ARRAY_VALS     0U
#define AORTA_CELL_ITER_MAP_KEYS       1U
#define AORTA_CELL_ITER_MAP_VALS       2U
#define AORTA_CELL_ITER_SET_VALS       3U
#define AORTA_CELL_ITER_ARRAY_KEYS     4U
#define AORTA_CELL_ITER_ARRAY_ENTRIES  5U
#define AORTA_CELL_ITER_MAP_ENTRIES    6U
#define AORTA_CELL_ITER_SET_ENTRIES    7U

#define AORTA_STR_NURSERY_SLICE_ASCII  1U
#define AORTA_STR_NURSERY_SLICE_UTF16  2U
#define AORTA_STR_NURSERY_INLINE_ASCII 3U
#define AORTA_MAP_BUCKET_EMPTY         0xFFFFFFFFU
#define AORTA_MAP_BUCKET_TOMB          0xFFFFFFFEU

static AORTA_ALWAYS_INLINE uint32_t aorta_elem_kind_for_val_bits(uint64_t v) {
    int64_t tag = (int64_t)v >> 48;
    if (tag == -7) return 0U; // PACKED_I32
    if (tag < -7 || tag > -2) return 1U; // PACKED_F64
    if (v == AORTA_VAL_HOLE) return 3U; // HOLEY
    return 2U; // PACKED_VAL
}

static AORTA_ALWAYS_INLINE uint32_t aorta_widen_elem_kind_flags(uint32_t fl, uint64_t v) {
    uint32_t cur = (fl & AORTA_CELL_ELEM_KIND_MASK) >> AORTA_CELL_ELEM_KIND_SHIFT;
    if (cur == 3U) return fl;
    uint32_t vk = aorta_elem_kind_for_val_bits(v);
    if (vk > cur) {
        return (fl & ~AORTA_CELL_ELEM_KIND_MASK) | (vk << AORTA_CELL_ELEM_KIND_SHIFT);
    }
    return fl;
}
#define AORTA_CALL_TARGET_CAN_DIRECT   4U
#define AORTA_CALL_TARGET_CLASS_CTOR   16U
#define AORTA_CALL_TARGET_DERIVED_CTOR 32U
#define AORTA_FN_META_IS_CTOR          1U
#define AORTA_FN_META_ZERO_UPVALS      2U
#define AORTA_FN_META_IS_DERIVED       4U
#define AORTA_FN_META_FAST_UPVALS      8U

static inline uint64_t aorta_box_f64(double d) {
    if (isnan(d)) return AORTA_CANON_NAN;
    uint64_t bits = 0;
    memcpy(&bits, &d, sizeof(bits));
    if (d >= -2147483648.0 && d <= 2147483647.0) {
        int32_t iv = (int32_t)d;
        if ((double)iv == d && (iv != 0 || (bits >> 63) == 0)) {
            return AORTA_TAG_INT32 | (uint64_t)(uint32_t)iv;
        }
    }
    return bits;
}

static inline int aorta_val_as_num(uint64_t v, double *out) {
    int64_t tag = (int64_t)v >> 48;
    if (tag == -7) {
        *out = (double)(int32_t)(uint32_t)v;
        return 1;
    }
    if (tag < -7 || tag > -2) {
        memcpy(out, &v, sizeof(double));
        return 1;
    }
    return 0;
}

// Unified 64-byte `@repr(C)` `ObjCell` matching `src/object.blood` (Heap.objects, 1:1 by `oid << 6`).
typedef struct {
    uint32_t shape_id;   // +0
    uint32_t alloc_meta; // +4
    uint32_t flags;      // +8
    uint32_t aux;        // +12
    uint32_t fast_id;    // +16
    uint32_t bf_id;      // +20
    uint64_t bf_ptr;     // +24
    uint64_t s[4];       // +32..+56
} AortaObjCellC;

_Static_assert(sizeof(AortaObjCellC) == 64, "AortaObjCellC must be 64 bytes");
_Static_assert(offsetof(AortaObjCellC, shape_id) == 0, "ObjCell.shape_id offset");
_Static_assert(offsetof(AortaObjCellC, alloc_meta) == 4, "ObjCell.alloc_meta offset");
_Static_assert(offsetof(AortaObjCellC, flags) == 8, "ObjCell.flags offset");
_Static_assert(offsetof(AortaObjCellC, aux) == 12, "ObjCell.aux offset");
_Static_assert(offsetof(AortaObjCellC, fast_id) == 16, "ObjCell.fast_id offset");
_Static_assert(offsetof(AortaObjCellC, bf_id) == 20, "ObjCell.bf_id offset");
_Static_assert(offsetof(AortaObjCellC, bf_ptr) == 24, "ObjCell.bf_ptr offset");
_Static_assert(offsetof(AortaObjCellC, s) == 32, "ObjCell.s0 offset");

// 8-byte slab `ObjButterfly` header stored at `bf_ptr - 8`.
typedef struct {
    uint16_t slots_len;  // +0
    uint16_t slots_cap;  // +2
    uint16_t elems_len;  // +4
    uint16_t elems_cap;  // +6
} AortaButterflyHdrC;

_Static_assert(sizeof(AortaButterflyHdrC) == 8, "AortaButterflyHdrC must be 8 bytes");
_Static_assert(offsetof(AortaButterflyHdrC, slots_len) == 0, "ButterflyHdr.slots_len offset");
_Static_assert(offsetof(AortaButterflyHdrC, slots_cap) == 2, "ButterflyHdr.slots_cap offset");
_Static_assert(offsetof(AortaButterflyHdrC, elems_len) == 4, "ButterflyHdr.elems_len offset");
_Static_assert(offsetof(AortaButterflyHdrC, elems_cap) == 6, "ButterflyHdr.elems_cap offset");

// 32-byte `@repr(C)` `LargeBfHdr` matching `src/jit_ffi.blood` (indexed by `bf_id & 0x7FFFFFFF`).
typedef struct {
    uint64_t slots_ptr;  // +0
    uint64_t elems_ptr;  // +8
    uint32_t slots_len;  // +16
    uint32_t slots_cap;  // +20
    uint32_t elems_len;  // +24
    uint32_t elems_cap;  // +28
} AortaLargeBfHdrC;

_Static_assert(sizeof(AortaLargeBfHdrC) == 32, "AortaLargeBfHdrC must be 32 bytes");
_Static_assert(offsetof(AortaLargeBfHdrC, slots_ptr) == 0, "LargeBfHdr.slots_ptr offset");
_Static_assert(offsetof(AortaLargeBfHdrC, elems_ptr) == 8, "LargeBfHdr.elems_ptr offset");
_Static_assert(offsetof(AortaLargeBfHdrC, slots_len) == 16, "LargeBfHdr.slots_len offset");
_Static_assert(offsetof(AortaLargeBfHdrC, slots_cap) == 20, "LargeBfHdr.slots_cap offset");
_Static_assert(offsetof(AortaLargeBfHdrC, elems_len) == 24, "LargeBfHdr.elems_len offset");
_Static_assert(offsetof(AortaLargeBfHdrC, elems_cap) == 28, "LargeBfHdr.elems_cap offset");

// 32-byte `@repr(C)` `ClosureHot` matching `src/jit_ffi.blood` (indexed by `cell.aux`).
typedef struct {
    uint32_t uv_inline[4]; // +0
    uint64_t uv_ptr;       // +16
    uint32_t uv_len;       // +24
    uint32_t home_obj;     // +28
} AortaClosureHotC;

_Static_assert(sizeof(AortaClosureHotC) == 32, "AortaClosureHotC must be 32 bytes");
_Static_assert(offsetof(AortaClosureHotC, uv_inline) == 0, "ClosureHot.uv_inline offset");
_Static_assert(offsetof(AortaClosureHotC, uv_ptr) == 16, "ClosureHot.uv_ptr offset");
_Static_assert(offsetof(AortaClosureHotC, uv_len) == 24, "ClosureHot.uv_len offset");
_Static_assert(offsetof(AortaClosureHotC, home_obj) == 28, "ClosureHot.home_obj offset");

// 32-byte `@repr(C)` `MapHot` matching `src/jit_ffi.blood` (indexed by `cell.aux`).
typedef struct {
    uint64_t buckets_ptr;  // +0
    uint64_t entries_ptr;  // +8
    uint32_t mask;         // +16
    uint32_t entries_len;  // +20
    uint32_t entries_cap;  // +24
    uint32_t size;         // +28
} AortaMapHotC;

_Static_assert(sizeof(AortaMapHotC) == 32, "AortaMapHotC must be 32 bytes");
_Static_assert(offsetof(AortaMapHotC, buckets_ptr) == 0, "MapHot.buckets_ptr offset");
_Static_assert(offsetof(AortaMapHotC, entries_ptr) == 8, "MapHot.entries_ptr offset");
_Static_assert(offsetof(AortaMapHotC, mask) == 16, "MapHot.mask offset");
_Static_assert(offsetof(AortaMapHotC, entries_len) == 20, "MapHot.entries_len offset");
_Static_assert(offsetof(AortaMapHotC, entries_cap) == 24, "MapHot.entries_cap offset");
_Static_assert(offsetof(AortaMapHotC, size) == 28, "MapHot.size offset");

// 32-byte `@repr(C)` `SetHot` matching `src/jit_ffi.blood` (indexed by `cell.aux`).
typedef struct {
    uint64_t buckets_ptr;  // +0
    uint64_t entries_ptr;  // +8
    uint32_t mask;         // +16
    uint32_t entries_len;  // +20
    uint32_t entries_cap;  // +24
    uint32_t size;         // +28
} AortaSetHotC;

_Static_assert(sizeof(AortaSetHotC) == 32, "AortaSetHotC must be 32 bytes");
_Static_assert(offsetof(AortaSetHotC, buckets_ptr) == 0, "SetHot.buckets_ptr offset");
_Static_assert(offsetof(AortaSetHotC, entries_ptr) == 8, "SetHot.entries_ptr offset");
_Static_assert(offsetof(AortaSetHotC, mask) == 16, "SetHot.mask offset");
_Static_assert(offsetof(AortaSetHotC, entries_len) == 20, "SetHot.entries_len offset");
_Static_assert(offsetof(AortaSetHotC, entries_cap) == 24, "SetHot.entries_cap offset");
_Static_assert(offsetof(AortaSetHotC, size) == 28, "SetHot.size offset");

// 24-byte `@repr(C)` `RegExpHot` matching `src/jit_ffi.blood` (indexed by `cell.fast_id`).
typedef struct {
    uint64_t jit_fn;       // +0
    uint64_t pool_id;      // +8
    uint32_t pool_epoch;   // +16
    uint32_t rflags;       // +20
} AortaRegExpHotC;

_Static_assert(sizeof(AortaRegExpHotC) == 24, "AortaRegExpHotC must be 24 bytes");
_Static_assert(offsetof(AortaRegExpHotC, jit_fn) == 0, "RegExpHot.jit_fn offset");
_Static_assert(offsetof(AortaRegExpHotC, pool_id) == 8, "RegExpHot.pool_id offset");
_Static_assert(offsetof(AortaRegExpHotC, pool_epoch) == 16, "RegExpHot.pool_epoch offset");
_Static_assert(offsetof(AortaRegExpHotC, rflags) == 20, "RegExpHot.rflags offset");

static AORTA_ALWAYS_INLINE uint64_t aorta_bf_hdr_pack(
    uint32_t slots_len,
    uint32_t slots_cap,
    uint32_t elems_len,
    uint32_t elems_cap
) {
    return ((uint64_t)(slots_len & 0xFFFFU))
        | ((uint64_t)(slots_cap & 0xFFFFU) << 16)
        | ((uint64_t)(elems_len & 0xFFFFU) << 32)
        | ((uint64_t)(elems_cap & 0xFFFFU) << 48);
}

static AORTA_ALWAYS_INLINE uint32_t aorta_bf_hdr_slots_len(uint64_t h) { return (uint32_t)(h & 0xFFFFULL); }
static AORTA_ALWAYS_INLINE uint32_t aorta_bf_hdr_slots_cap(uint64_t h) { return (uint32_t)((h >> 16) & 0xFFFFULL); }
static AORTA_ALWAYS_INLINE uint32_t aorta_bf_hdr_elems_len(uint64_t h) { return (uint32_t)((h >> 32) & 0xFFFFULL); }
static AORTA_ALWAYS_INLINE uint32_t aorta_bf_hdr_elems_cap(uint64_t h) { return (uint32_t)((h >> 48) & 0xFFFFULL); }

typedef struct {
    uint64_t bytes_ptr;      // +0
    uint32_t utf16_len;      // +8
    uint32_t flags;          // +12 (bit 0: FLAT_ASCII, bit 1: FLAT_UTF16, bits 2..31: cached u30 hash)
} AortaStrHotC;

typedef struct {
    uint32_t sid;            // +0
    uint32_t parent_sid;     // +4
    uint32_t off;            // +8
    uint32_t len;            // +12
    uint8_t  kind;           // +16 (1=SLICE_ASCII, 2=SLICE_UTF16, 3=INLINE_ASCII)
    uint8_t  buf[31];        // +17..+47
} AortaStrNurseryEntryC;

typedef char aorta_str_nursery_size_check[(sizeof(AortaStrNurseryEntryC) == 48) ? 1 : -1];

typedef int64_t (*bjs_re_jit_fn_t)(const uint8_t *, uint64_t, uint64_t, int64_t *);

typedef struct {
    uint64_t key;            // +0
    uint64_t value;          // +8
    uint8_t deleted;         // +16
    uint8_t pad[7];          // +17..+23
} AortaMapEntryC;

typedef char aorta_map_entry_size_check[(sizeof(AortaMapEntryC) == 24) ? 1 : -1];

static inline uint32_t aorta_svz_mix_u64_to_u32(uint64_t bits) {
    uint64_t h = (bits ^ (bits >> 32)) * 0x9E3779B97F4A7C15ULL;
    return (uint32_t)(h ^ (h >> 32));
}

static inline uint32_t aorta_str_hash_to_u30(uint64_t h) {
    uint32_t x = (uint32_t)((h ^ (h >> 32)) & 0x3FFFFFFFULL);
    return x == 0U ? 1U : x;
}

static uint64_t aorta_str_hash_bytes(const uint8_t *b, uint64_t n) {
    uint64_t h = 0x9E3779B97F4A7C15ULL ^ n;
    uint64_t i = 0;
    while (i + 8ULL <= n) {
        uint64_t w = (uint64_t)b[i]
            | ((uint64_t)b[i + 1] << 8)
            | ((uint64_t)b[i + 2] << 16)
            | ((uint64_t)b[i + 3] << 24)
            | ((uint64_t)b[i + 4] << 32)
            | ((uint64_t)b[i + 5] << 40)
            | ((uint64_t)b[i + 6] << 48)
            | ((uint64_t)b[i + 7] << 56);
        h = (h ^ w) * 0xBF58476D1CE4E5B9ULL;
        h = h ^ (h >> 31);
        i += 8ULL;
    }
    while (i < n) {
        h = (h ^ (uint64_t)b[i]) * 0x94D049BB133111EBULL;
        i += 1ULL;
    }
    h = (h ^ (h >> 33)) * 0xFF51AFD7ED558CCDULL;
    h = h ^ (h >> 33);
    return h == 0ULL ? 1ULL : h;
}

static inline uint64_t aorta_svz_norm_key(uint64_t v) {
    int64_t tag = (int64_t)v >> 48;
    if (tag < -7 || tag > -2) {
        double d = 0.0;
        memcpy(&d, &v, sizeof(d));
        if (isnan(d)) return AORTA_CANON_NAN;
        if (d == 0.0) return AORTA_TAG_INT32;
        return aorta_box_f64(d);
    }
    return v;
}

typedef struct {
    uint32_t shape_id;       // +0
    uint32_t key_id;         // +4
    uint32_t aux_id;         // +8
    uint32_t epoch_and_slot; // +12
} AortaMegaEntryC;

typedef struct {
    uint32_t shape_id;       // +0
    uint32_t count;          // +4
} AortaJitObjLitTplC;

typedef struct {
    uint32_t flags;          // +0
    uint16_t param_count;    // +4
    uint16_t upval_count;    // +6
    uint16_t uv[8];          // +8..+23 (bit 15: is_local, bits 0..14: index)
} AortaJitFnMetaC;

_Static_assert(sizeof(AortaJitFnMetaC) == 24, "AortaJitFnMetaC must be 24 bytes");

typedef struct {
    uint32_t f0;             // +0
    uint32_t f1;             // +4
    uint32_t f2;             // +8
    uint32_t f3;             // +12
    uint32_t closure0;       // +16
    uint16_t n_targets;      // +20
    uint16_t flags;          // +22
} AortaCallPoly4RecordC;

_Static_assert(sizeof(AortaCallPoly4RecordC) == 24, "AortaCallPoly4RecordC must be 24 bytes");

typedef struct {
    uint32_t is_open;        // +0
    uint32_t stack_slot;     // +4
    uint64_t val;            // +8
} AortaUpvalueC;

_Static_assert(sizeof(AortaUpvalueC) == 16, "AortaUpvalueC must be 16 bytes");

// Non-moving 128-byte `@repr(C)` `NativeCodeBlock` matching `src/jit_ffi.blood` (Wave 1B+).
typedef struct {
    // Cache Line 0 (+0..+63)
    uint64_t bl_entry_addr;         // +0
    uint64_t pics_ptr;              // +8
    uint64_t esm_ptr;               // +16
    uint16_t param_count;           // +24
    uint16_t reg_count;             // +26
    uint32_t flags;                 // +28
    uint64_t fast_entry_addr;       // +32
    uint64_t call_ics_ptr;          // +40
    uint64_t exact_arity_entry;     // +48
    uint32_t func_idx;              // +56
    uint32_t bl_body_off;           // +60
    // Cache Line 1 (+64..+127)
    uint64_t bl_pc_offsets_ptr;     // +64
    uint64_t opt_deopt_descs_ptr;   // +72
    uint64_t opt_deopt_vlq_ptr;     // +80
    uint64_t opt_inline_frames_ptr; // +88
    uint32_t bl_pc_offsets_len;     // +96
    uint32_t bl_frame_bytes;        // +100
    uint32_t t2_frame_bytes;        // +104
    uint16_t t2_gc_slots;           // +108
    uint16_t t2_spill_slots;        // +110
    uint32_t t2_callee_save_mask;   // +112
    uint16_t bl_pin_count;          // +116
    uint16_t bl_pin_vreg0;          // +118
    uint64_t bl_osr_resume_addr;    // +120
} AortaNativeCodeBlockC;

_Static_assert(sizeof(AortaNativeCodeBlockC) == 128, "AortaNativeCodeBlockC must be 128 bytes");
_Static_assert(offsetof(AortaNativeCodeBlockC, bl_entry_addr) == 0, "cb.bl_entry_addr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, pics_ptr) == 8, "cb.pics_ptr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, esm_ptr) == 16, "cb.esm_ptr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, param_count) == 24, "cb.param_count offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, reg_count) == 26, "cb.reg_count offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, flags) == 28, "cb.flags offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, fast_entry_addr) == 32, "cb.fast_entry_addr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, call_ics_ptr) == 40, "cb.call_ics_ptr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, exact_arity_entry) == 48, "cb.exact_arity_entry offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, func_idx) == 56, "cb.func_idx offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, bl_body_off) == 60, "cb.bl_body_off offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, bl_pc_offsets_ptr) == 64, "cb.bl_pc_offsets_ptr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, opt_deopt_descs_ptr) == 72, "cb.opt_deopt_descs_ptr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, opt_deopt_vlq_ptr) == 80, "cb.opt_deopt_vlq_ptr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, opt_inline_frames_ptr) == 88, "cb.opt_inline_frames_ptr offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, bl_pc_offsets_len) == 96, "cb.bl_pc_offsets_len offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, bl_frame_bytes) == 100, "cb.bl_frame_bytes offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, t2_frame_bytes) == 104, "cb.t2_frame_bytes offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, t2_gc_slots) == 108, "cb.t2_gc_slots offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, t2_spill_slots) == 110, "cb.t2_spill_slots offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, t2_callee_save_mask) == 112, "cb.t2_callee_save_mask offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, bl_pin_count) == 116, "cb.bl_pin_count offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, bl_pin_vreg0) == 118, "cb.bl_pin_vreg0 offset");
_Static_assert(offsetof(AortaNativeCodeBlockC, bl_osr_resume_addr) == 120, "cb.bl_osr_resume_addr offset");

typedef struct {
    uint32_t callee_func_idx;  // +0
    uint32_t closure_oid;      // +4
    uint64_t fast_entry_addr;  // +8
    uint64_t pics_ptr;         // +16
    uint16_t param_count;      // +24
    uint16_t reg_count;        // +26
    uint16_t flags;            // +28
    uint16_t hit_count;        // +30
} AortaCallLinkInfoC;

typedef char aorta_call_link_info_size_check[(sizeof(AortaCallLinkInfoC) == 32) ? 1 : -1];

// Full view of shrunk JitBaselineCtx matching exact byte offsets in `src/jit_ffi.blood` (920 bytes).
typedef struct {
    // Cache Line 0 (+0..+63)
    uint64_t cells_ptr;          // +0
    uint64_t cells_len;          // +8
    uint64_t upvals_all_ptr;     // +16
    uint64_t top_js_fp;          // +24
    uint64_t stack_limit;        // +32
    uint64_t ret_val;            // +40
    uint32_t resume_off;         // +48
    uint32_t backedge_budget;    // +52
    uint32_t status;             // +56
    uint32_t global_wp_epoch;    // +60
    // Cache Line 1 (+64..+127)
    uint64_t vm_ptr;             // +64
    uint64_t fn_slow_op;         // +72
    uint64_t slow_op_cb;         // +80
    uint64_t entry_target;       // +88
    uint64_t entry_code_block;   // +96
    uint64_t entry_args_ptr;     // +104
    uint64_t entry_argc_flags;   // +112
    uint64_t entry_callee;       // +120
    // Cache Line 2 (+128..+191)
    uint64_t this_val;           // +128
    uint64_t deopt_sp;           // +136
    uint64_t deopt_regs_ptr;     // +144
    uint64_t deopt_plan_ptr;     // +152
    uint64_t stub_load_ic;       // +160
    uint64_t stub_store_ic;      // +168
    uint64_t stub_call_ic;       // +176
    uint64_t stub_new_ic;        // +184
    // Cache Line 3 (+192..+255)
    uint64_t stub_deopt_common;  // +192
    uint64_t fn_table_ptr;       // +200 (&vm.jit_code_block_ptrs[0], uint64_t array of NativeCodeBlock*)
    uint64_t fn_table_len;       // +208
    uint64_t typeof_undef;       // +216
    uint64_t typeof_bool;        // +224
    uint64_t typeof_num;         // +232
    uint64_t typeof_str;         // +240
    uint64_t typeof_sym;         // +248
    // Cache Line 4 (+256..+319)
    uint64_t typeof_bigint;      // +256
    uint64_t typeof_obj;         // +264
    uint64_t typeof_fn;          // +272
    uint64_t global_lex_ptr;     // +280
    uint64_t global_slots_ptr;   // +288
    uint64_t global_this_val;    // +296
    uint64_t str_hot_ptr;        // +304
    uint64_t str_hot_len;        // +312
    // Cache Line 5 (+320..+383)
    uint64_t bf_bump_ptr;        // +320
    uint64_t bf_retired_ptr;     // +328
    uint64_t bf_nursery_ptr;     // +336
    uint64_t large_bf_hdrs_ptr;  // +344
    uint64_t closure_hot_ptr;    // +352
    uint64_t card_table_ptr;     // +360
    uint64_t uv_card_table_ptr;  // +368
    uint64_t nursery_log_ptr;    // +376
    // Cache Line 6 (+384..+447)
    uint32_t nursery_oid_cur;          // +384
    uint32_t nursery_oid_end;          // +388
    uint32_t nursery_span_start;       // +392
    uint32_t jit_nursery_had_side_table; // +396
    uint32_t nursery_alloc_cap;        // +400
    uint32_t nursery_log_len;          // +404
    uint32_t nursery_gen_epoch;        // +408
    uint32_t bf_active_chunk;          // +412
    uint32_t bf_bump_word;             // +416
    uint32_t bf_bump_limit;            // +420
    uint32_t bf_retired_len;           // +424
    uint32_t bf_retired_cap;           // +428
    uint32_t bf_nursery_word;          // +432
    uint32_t bf_nursery_chunk;         // +436
    uint32_t large_bf_hdrs_len;        // +440
    uint32_t entry_args_pad_count;     // +444
    // Cache Line 7 (+448..+511)
    uint64_t mega_cache_ptr;     // +448
    uint64_t mega_victim_ptr;    // +456
    uint64_t mega_protos_ptr;    // +464
    uint64_t ascii_chars_ptr;    // +472
    uint64_t fn_mega_set;        // +480
    uint64_t fn_native_fast;     // +488
    uint64_t fn_mega_get_elem;   // +496
    uint64_t fn_instanceof;      // +504
    // Cache Line 8 (+512..+575)
    uint64_t fn_typeof_global;   // +512
    uint64_t fn_arr_iter_next;   // +520
    uint64_t fn_alloc_fast;      // +528
    uint64_t fn_new_alloc;       // +536
    uint64_t fn_alloc_args;      // +544
    uint64_t fn_meta_ptr;        // +552
    uint64_t fn_meta_len;        // +560
    uint64_t tpl_cache_ptr;      // +568
    // Cache Line 9 (+576..+639)
    uint64_t args_iter_val;      // +576
    uint32_t dict_epoch;         // +584
    uint32_t global_lex_epoch;   // +588
    uint32_t global_obj_shape;   // +592
    uint32_t global_slots_len;   // +596
    uint32_t global_lex_len;     // +600
    uint32_t mega_epoch;         // +604
    uint32_t mega_protos_len;    // +608
    uint32_t proto_shape_epoch;  // +612
    uint32_t arr_elem_clean;     // +616
    uint32_t object_proto_oid;   // +620
    uint32_t array_proto_oid;    // +624
    uint32_t function_proto_oid; // +628
    uint32_t string_proto_oid;   // +632
    uint32_t args_shape_strict;  // +636
    // Cache Line 10 (+640..+703)
    uint64_t small_int_strs_ptr;   // +640
    uint64_t str_nursery_free_ptr; // +648
    uint64_t str_nursery_log_ptr;  // +656
    uint64_t regexp_exec_val;      // +664
    uint64_t re_jit_pool_id;       // +672
    uint32_t args_shape_sloppy;    // +680
    uint32_t args_arr_proto_shape; // +684
    uint32_t args_iter_slot;       // +688
    uint32_t str_nursery_free_len; // +692
    uint32_t str_nursery_log_len;  // +696
    uint32_t str_nursery_log_cap;  // +700
    // Cache Line 11 (+704..+767)
    uint32_t iter_result_shape;      // +704
    uint32_t arr_iter_proto_oid;     // +708
    uint32_t map_iter_proto_oid;     // +712
    uint32_t set_iter_proto_oid;     // +716
    uint32_t regexp_proto_oid;       // +720
    uint32_t regexp_default_shape;   // +724
    uint32_t regexp_proto_shape;     // +728
    uint32_t regexp_exec_slot;       // +732
    uint32_t re_jit_pool_epoch;      // +736
    uint32_t re_last_match_sid;      // +740
    uint32_t re_last_match_start;    // +744
    uint32_t re_last_match_end;      // +748
    uint32_t re_last_match_eng_idx;  // +752
    uint32_t promise_proto_oid;      // +756
    uint32_t promise_ctor_oid;       // +760
    uint32_t promise_proto_shape;    // +764
    // Cache Line 12 (+768..+831)
    uint64_t map_hot_ptr;            // +768
    uint64_t set_hot_ptr;            // +776
    uint64_t regexp_hot_ptr;         // +784
    uint64_t dates_ptr;              // +792
    uint64_t bf_chunk_ptrs_ptr;      // +800
    uint64_t bf_free0_ptr;           // +808
    uint64_t bf_free1_ptr;           // +816
    uint64_t bf_free2_ptr;           // +824
    // Cache Line 13 (+832..+895)
    uint64_t bf_free3_ptr;           // +832
    uint64_t call_poly_ptr;          // +840
    uint64_t sunk_scratch_ptr;       // +848
    uint32_t promise_ctor_slot;      // +856
    uint32_t closure_hot_len;        // +860
    uint32_t map_hot_len;            // +864
    uint32_t set_hot_len;            // +868
    uint32_t regexp_hot_len;         // +872
    uint32_t dates_len;              // +876
    uint32_t bf_chunk_ptrs_len;      // +880
    uint32_t bf_free0_len;           // +884
    uint32_t bf_free1_len;           // +888
    uint32_t bf_free2_len;           // +892
    // Cache Line 14 (+896..+967)
    uint32_t bf_free3_len;           // +896
    uint32_t call_poly_len;          // +900
    uint32_t call_poly_cap;          // +904
    uint32_t data_desc_shape;        // +908
    uint32_t data_desc_slots;        // +912
    uint32_t data_desc_op_shape;     // +916
    uint64_t shape_protos_ptr;       // +920
    uint64_t shape_protos_len;       // +928
    uint32_t shape_root_object;      // +936
    uint32_t shape_root_array;       // +940
    uint32_t shape_root_function;    // +944
    uint32_t shape_root_arr_iter;    // +948
    uint32_t shape_root_map_iter;    // +952
    uint32_t shape_root_set_iter;    // +956
    uint32_t shape_root_promise;     // +960
    uint32_t shape_root_regexp;      // +964
} AortaBaselineCtxC;

_Static_assert(sizeof(AortaBaselineCtxC) == 968, "AortaBaselineCtxC must be 968 bytes");
_Static_assert(offsetof(AortaBaselineCtxC, shape_protos_ptr) == 920, "ctx.shape_protos_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_protos_len) == 928, "ctx.shape_protos_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_root_object) == 936, "ctx.shape_root_object offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_root_array) == 940, "ctx.shape_root_array offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_root_function) == 944, "ctx.shape_root_function offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_root_arr_iter) == 948, "ctx.shape_root_arr_iter offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_root_map_iter) == 952, "ctx.shape_root_map_iter offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_root_set_iter) == 956, "ctx.shape_root_set_iter offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_root_promise) == 960, "ctx.shape_root_promise offset");
_Static_assert(offsetof(AortaBaselineCtxC, shape_root_regexp) == 964, "ctx.shape_root_regexp offset");

static inline uint32_t aorta_cell_proto(const AortaBaselineCtxC *ctx, const AortaObjCellC *cell) {
    uint32_t sh = cell->shape_id;
    if (ctx->shape_protos_ptr == 0ULL || (uint64_t)sh >= ctx->shape_protos_len) {
        return AORTA_NO_OBJ;
    }
    return ((const uint32_t *)(uintptr_t)ctx->shape_protos_ptr)[sh];
}
_Static_assert(offsetof(AortaBaselineCtxC, cells_ptr) == 0, "ctx.cells_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, cells_len) == 8, "ctx.cells_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, upvals_all_ptr) == 16, "ctx.upvals_all_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, top_js_fp) == 24, "ctx.top_js_fp offset");
_Static_assert(offsetof(AortaBaselineCtxC, stack_limit) == 32, "ctx.stack_limit offset");
_Static_assert(offsetof(AortaBaselineCtxC, ret_val) == 40, "ctx.ret_val offset");
_Static_assert(offsetof(AortaBaselineCtxC, resume_off) == 48, "ctx.resume_off offset");
_Static_assert(offsetof(AortaBaselineCtxC, backedge_budget) == 52, "ctx.backedge_budget offset");
_Static_assert(offsetof(AortaBaselineCtxC, status) == 56, "ctx.status offset");
_Static_assert(offsetof(AortaBaselineCtxC, global_wp_epoch) == 60, "ctx.global_wp_epoch offset");
_Static_assert(offsetof(AortaBaselineCtxC, vm_ptr) == AORTA_CTX_OFF_VM_PTR, "ctx.vm_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, fn_slow_op) == AORTA_CTX_OFF_FN_SLOW_OP, "ctx.fn_slow_op offset");
_Static_assert(offsetof(AortaBaselineCtxC, slow_op_cb) == AORTA_CTX_OFF_SLOW_OP_CB, "ctx.slow_op_cb offset");
_Static_assert(offsetof(AortaBaselineCtxC, entry_target) == 88, "ctx.entry_target offset");
_Static_assert(offsetof(AortaBaselineCtxC, entry_code_block) == 96, "ctx.entry_code_block offset");
_Static_assert(offsetof(AortaBaselineCtxC, entry_args_ptr) == 104, "ctx.entry_args_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, entry_argc_flags) == 112, "ctx.entry_argc_flags offset");
_Static_assert(offsetof(AortaBaselineCtxC, entry_callee) == 120, "ctx.entry_callee offset");
_Static_assert(offsetof(AortaBaselineCtxC, this_val) == 128, "ctx.this_val offset");
_Static_assert(offsetof(AortaBaselineCtxC, deopt_sp) == 136, "ctx.deopt_sp offset");
_Static_assert(offsetof(AortaBaselineCtxC, deopt_regs_ptr) == 144, "ctx.deopt_regs_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, deopt_plan_ptr) == 152, "ctx.deopt_plan_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, stub_load_ic) == 160, "ctx.stub_load_ic offset");
_Static_assert(offsetof(AortaBaselineCtxC, stub_store_ic) == 168, "ctx.stub_store_ic offset");
_Static_assert(offsetof(AortaBaselineCtxC, stub_call_ic) == 176, "ctx.stub_call_ic offset");
_Static_assert(offsetof(AortaBaselineCtxC, stub_new_ic) == 184, "ctx.stub_new_ic offset");
_Static_assert(offsetof(AortaBaselineCtxC, stub_deopt_common) == 192, "ctx.stub_deopt_common offset");
_Static_assert(offsetof(AortaBaselineCtxC, fn_table_ptr) == 200, "ctx.fn_table_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, fn_table_len) == 208, "ctx.fn_table_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_bump_ptr) == 320, "ctx.bf_bump_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_retired_ptr) == 328, "ctx.bf_retired_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_nursery_ptr) == 336, "ctx.bf_nursery_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, large_bf_hdrs_ptr) == 344, "ctx.large_bf_hdrs_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, closure_hot_ptr) == 352, "ctx.closure_hot_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, card_table_ptr) == 360, "ctx.card_table_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, uv_card_table_ptr) == 368, "ctx.uv_card_table_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, nursery_log_ptr) == 376, "ctx.nursery_log_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, nursery_oid_cur) == 384, "ctx.nursery_oid_cur offset");
_Static_assert(offsetof(AortaBaselineCtxC, nursery_oid_end) == 388, "ctx.nursery_oid_end offset");
_Static_assert(offsetof(AortaBaselineCtxC, nursery_span_start) == 392, "ctx.nursery_span_start offset");
_Static_assert(offsetof(AortaBaselineCtxC, jit_nursery_had_side_table) == 396, "ctx.jit_nursery_had_side_table offset");
_Static_assert(offsetof(AortaBaselineCtxC, nursery_alloc_cap) == 400, "ctx.nursery_alloc_cap offset");
_Static_assert(offsetof(AortaBaselineCtxC, nursery_log_len) == 404, "ctx.nursery_log_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_active_chunk) == 412, "ctx.bf_active_chunk offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_bump_word) == 416, "ctx.bf_bump_word offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_bump_limit) == 420, "ctx.bf_bump_limit offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_retired_len) == 424, "ctx.bf_retired_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_retired_cap) == 428, "ctx.bf_retired_cap offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_nursery_word) == 432, "ctx.bf_nursery_word offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_nursery_chunk) == 436, "ctx.bf_nursery_chunk offset");
_Static_assert(offsetof(AortaBaselineCtxC, large_bf_hdrs_len) == 440, "ctx.large_bf_hdrs_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, entry_args_pad_count) == 444, "ctx.entry_args_pad_count offset");
_Static_assert(offsetof(AortaBaselineCtxC, args_shape_strict) == 636, "ctx.args_shape_strict offset");
_Static_assert(offsetof(AortaBaselineCtxC, map_hot_ptr) == 768, "ctx.map_hot_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, set_hot_ptr) == 776, "ctx.set_hot_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, regexp_hot_ptr) == 784, "ctx.regexp_hot_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, dates_ptr) == 792, "ctx.dates_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_chunk_ptrs_ptr) == 800, "ctx.bf_chunk_ptrs_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_free0_ptr) == 808, "ctx.bf_free0_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_free1_ptr) == 816, "ctx.bf_free1_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_free2_ptr) == 824, "ctx.bf_free2_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_free3_ptr) == 832, "ctx.bf_free3_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, call_poly_ptr) == 840, "ctx.call_poly_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, sunk_scratch_ptr) == 848, "ctx.sunk_scratch_ptr offset");
_Static_assert(offsetof(AortaBaselineCtxC, closure_hot_len) == 860, "ctx.closure_hot_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, map_hot_len) == 864, "ctx.map_hot_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, set_hot_len) == 868, "ctx.set_hot_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, regexp_hot_len) == 872, "ctx.regexp_hot_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, dates_len) == 876, "ctx.dates_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_chunk_ptrs_len) == 880, "ctx.bf_chunk_ptrs_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_free0_len) == 884, "ctx.bf_free0_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_free1_len) == 888, "ctx.bf_free1_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_free2_len) == 892, "ctx.bf_free2_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, bf_free3_len) == 896, "ctx.bf_free3_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, call_poly_len) == 900, "ctx.call_poly_len offset");
_Static_assert(offsetof(AortaBaselineCtxC, call_poly_cap) == 904, "ctx.call_poly_cap offset");
_Static_assert(offsetof(AortaBaselineCtxC, data_desc_shape) == 908, "ctx.data_desc_shape offset");
_Static_assert(offsetof(AortaBaselineCtxC, data_desc_slots) == 912, "ctx.data_desc_slots offset");
_Static_assert(offsetof(AortaBaselineCtxC, data_desc_op_shape) == 916, "ctx.data_desc_op_shape offset");

// Reads property slot `slot` from `cell`: slots `0..3` ALWAYS live in `cell->s[0..3]`
// (even when `inline_len == 5`), and slots `>= 4` live in overflow butterfly at `slot - 4`.
static AORTA_ALWAYS_INLINE int aorta_cell_slot_ro(
    const AortaBaselineCtxC *ctx,
    const AortaObjCellC *cell,
    uint32_t slot,
    uint64_t *out_val
) {
    uint32_t il = (cell->flags & AORTA_CELL_INLINE_LEN_MASK) >> AORTA_CELL_INLINE_LEN_SHIFT;
    if (slot < 4U) {
        // When `il == AORTA_CELL_INLINE_OVERFLOW (5)`, `slot < 4 < 5` is always true!
        if (slot >= il) return 0;
        *out_val = cell->s[slot];
        return 1;
    }
    if (il != AORTA_CELL_INLINE_OVERFLOW) return 0;
    uint32_t ov = slot - 4U;
    uint32_t bid = cell->bf_id;
    if (bid == AORTA_NO_BF) return 0;
    if ((bid & AORTA_BF_LARGE_FLAG) == 0U) {
        if (cell->bf_ptr == 0ULL) return 0;
        uint64_t hdr = *(const uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
        if (ov >= aorta_bf_hdr_slots_len(hdr)) return 0;
        *out_val = ((const uint64_t *)(uintptr_t)cell->bf_ptr)[ov];
        return 1;
    }
    uint32_t lidx = bid & 0x7FFFFFFFU;
    if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL) return 0;
    const AortaLargeBfHdrC *lh = &((const AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
    if (ov >= lh->slots_len || lh->slots_ptr == 0ULL) return 0;
    *out_val = ((const uint64_t *)(uintptr_t)lh->slots_ptr)[ov];
    return 1;
}

// Resolves a writable pointer to property slot `slot` on `cell` (0-yield even on LargeBfHdr).
static AORTA_ALWAYS_INLINE int aorta_cell_slot_ptr_rw(
    const AortaBaselineCtxC *ctx,
    AortaObjCellC *cell,
    uint32_t slot,
    uint64_t **out_ptr
) {
    uint32_t il = (cell->flags & AORTA_CELL_INLINE_LEN_MASK) >> AORTA_CELL_INLINE_LEN_SHIFT;
    if (slot < 4U) {
        if (slot >= il) return 0;
        *out_ptr = &cell->s[slot];
        return 1;
    }
    if (il != AORTA_CELL_INLINE_OVERFLOW) return 0;
    uint32_t ov = slot - 4U;
    uint32_t bid = cell->bf_id;
    if (bid == AORTA_NO_BF) return 0;
    if ((bid & AORTA_BF_LARGE_FLAG) == 0U) {
        if (cell->bf_ptr == 0ULL) return 0;
        uint64_t hdr = *(const uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
        if (ov >= aorta_bf_hdr_slots_len(hdr)) return 0;
        *out_ptr = &((uint64_t *)(uintptr_t)cell->bf_ptr)[ov];
        return 1;
    }
    uint32_t lidx = bid & 0x7FFFFFFFU;
    if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL) return 0;
    const AortaLargeBfHdrC *lh = &((const AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
    if (ov >= lh->slots_len || lh->slots_ptr == 0ULL) return 0;
    *out_ptr = &((uint64_t *)(uintptr_t)lh->slots_ptr)[ov];
    return 1;
}

// Resolves read-only dense elements base pointer & length for `cell` (NO_BF, slab, or LargeBfHdr).
static AORTA_ALWAYS_INLINE int aorta_cell_elems_ro(
    const AortaBaselineCtxC *ctx,
    const AortaObjCellC *cell,
    const uint64_t **out_ptr,
    uint32_t *out_len
) {
    uint32_t bid = cell->bf_id;
    if (bid == AORTA_NO_BF) {
        *out_ptr = NULL;
        *out_len = 0U;
        return 1;
    }
    if ((bid & AORTA_BF_LARGE_FLAG) == 0U) {
        if (cell->bf_ptr == 0ULL) return 0;
        uint64_t hdr = *(const uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
        *out_ptr = ((const uint64_t *)(uintptr_t)cell->bf_ptr) + aorta_bf_hdr_slots_cap(hdr);
        *out_len = aorta_bf_hdr_elems_len(hdr);
        return 1;
    }
    uint32_t lidx = bid & 0x7FFFFFFFU;
    if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL) return 0;
    const AortaLargeBfHdrC *lh = &((const AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
    *out_ptr = (const uint64_t *)(uintptr_t)lh->elems_ptr;
    *out_len = lh->elems_len;
    return 1;
}

// 10-class slab `ObjButterfly` lookup table matching `src/heap.blood` (`bf_size_class` / `bf_class_data_words`).
static const uint16_t AORTA_BF_CLASS_WORDS[10] = { 2U, 4U, 6U, 8U, 12U, 16U, 32U, 64U, 128U, 256U };

static AORTA_ALWAYS_INLINE uint32_t aorta_bf_size_class_c(uint32_t need_words) {
    if (need_words <= 2U) return 0U;
    if (need_words <= 4U) return 1U;
    if (need_words <= 6U) return 2U;
    if (need_words <= 8U) return 3U;
    if (need_words <= 12U) return 4U;
    if (need_words <= 16U) return 5U;
    if (need_words <= 32U) return 6U;
    if (need_words <= 64U) return 7U;
    if (need_words <= 128U) return 8U;
    return 9U;
}

// Allocates a slab `ObjButterfly` (classes 0..9: 2, 4, 6, 8, 12, 16, 32, 64, 128, 256 data words + 1 header word),
// popping recycled blocks from `bf_free_lists[0..3]` first before falling back to `ctx->bf_bump_ptr`.
// Returns data_words on success, 0 on failure (chunk full or >256 words).
static AORTA_ALWAYS_INLINE uint32_t aorta_bf_slab_alloc(
    AortaBaselineCtxC *ctx,
    uint32_t need_words,
    uint32_t slots_len,
    uint32_t slots_cap,
    uint32_t elems_len,
    uint32_t elems_cap,
    uint32_t *out_bf_id,
    uint64_t *out_bf_ptr
) {
    if (need_words > AORTA_BF_SLAB_MAX_DATA_WORDS) return 0U;
    uint32_t cls = aorta_bf_size_class_c(need_words);
    uint32_t data_words = (uint32_t)AORTA_BF_CLASS_WORDS[cls];
    uint32_t eff_scap = (slots_cap == 0xFFFFU) ? data_words : slots_cap;
    uint32_t eff_ecap = (elems_cap == 0xFFFFU) ? (data_words - eff_scap) : elems_cap;

    // Fast path: pop recycled block from hot free-lists (classes 0..3) before bumping!
    if (cls < 4U && ctx->bf_chunk_ptrs_ptr != 0ULL) {
        uint64_t fl_ptr = 0ULL;
        uint32_t *fl_len_p = NULL;
        switch (cls) {
            case 0U: fl_ptr = ctx->bf_free0_ptr; fl_len_p = &ctx->bf_free0_len; break;
            case 1U: fl_ptr = ctx->bf_free1_ptr; fl_len_p = &ctx->bf_free1_len; break;
            case 2U: fl_ptr = ctx->bf_free2_ptr; fl_len_p = &ctx->bf_free2_len; break;
            default: fl_ptr = ctx->bf_free3_ptr; fl_len_p = &ctx->bf_free3_len; break;
        }
        uint32_t fl_len = *fl_len_p;
        if (fl_len > 0U && fl_ptr != 0ULL) {
            uint32_t bf_id = ((const uint32_t *)(uintptr_t)fl_ptr)[fl_len - 1U];
            uint32_t chunk_idx = bf_id >> AORTA_BF_CHUNK_SHIFT;
            if (chunk_idx < ctx->bf_chunk_ptrs_len) {
                uint64_t cptr = ((const uint64_t *)(uintptr_t)ctx->bf_chunk_ptrs_ptr)[chunk_idx];
                if (cptr != 0ULL) {
                    *fl_len_p = fl_len - 1U;
                    uint32_t woff = bf_id & 0x7FFFU;
                    uint64_t *hdr_ptr = ((uint64_t *)(uintptr_t)cptr) + woff;
                    *hdr_ptr = aorta_bf_hdr_pack(slots_len, eff_scap, elems_len, eff_ecap);
                    *out_bf_id = bf_id;
                    *out_bf_ptr = (uint64_t)(uintptr_t)(hdr_ptr + 1);
                    return data_words;
                }
            }
        }
    }

    if (ctx->bf_bump_ptr == 0ULL) return 0U;
    uint32_t total = data_words + 1U;
    uint32_t woff = ctx->bf_bump_word;
    if ((uint64_t)woff + (uint64_t)total > (uint64_t)ctx->bf_bump_limit) return 0U;
    ctx->bf_bump_word = woff + total;
    uint64_t *hdr_ptr = ((uint64_t *)(uintptr_t)ctx->bf_bump_ptr) + woff;
    *hdr_ptr = aorta_bf_hdr_pack(slots_len, eff_scap, elems_len, eff_ecap);
    *out_bf_id = (ctx->bf_active_chunk << AORTA_BF_CHUNK_SHIFT) | woff;
    *out_bf_ptr = (uint64_t)(uintptr_t)(hdr_ptr + 1);
    return data_words;
}

// Bump-allocates a young slab `ObjButterfly` (classes 0..9) linearly inside `ctx->bf_nursery_ptr`
// (`CELL_FLAG_NURSERY_BF = 1`, zero free-list pop, O(1) dead reset on Minor GC!).
static AORTA_ALWAYS_INLINE uint32_t aorta_bf_slab_alloc_nursery(
    AortaBaselineCtxC *ctx,
    uint32_t need_words,
    uint32_t slots_len,
    uint32_t slots_cap,
    uint32_t elems_len,
    uint32_t elems_cap,
    uint32_t *out_bf_id,
    uint64_t *out_bf_ptr
) {
    if (need_words > AORTA_BF_SLAB_MAX_DATA_WORDS) return 0U;
    if (ctx->bf_nursery_ptr == 0ULL || ctx->bf_nursery_chunk == AORTA_NO_BF) return 0U;
    uint32_t cls = aorta_bf_size_class_c(need_words);
    uint32_t data_words = (uint32_t)AORTA_BF_CLASS_WORDS[cls];
    uint32_t eff_scap = (slots_cap == 0xFFFFU) ? data_words : slots_cap;
    uint32_t eff_ecap = (elems_cap == 0xFFFFU) ? (data_words - eff_scap) : elems_cap;
    uint32_t total = data_words + 1U;
    uint32_t woff = ctx->bf_nursery_word;
    if ((uint64_t)woff + (uint64_t)total > (uint64_t)ctx->bf_bump_limit) return 0U;
    ctx->bf_nursery_word = woff + total;
    uint64_t *hdr_ptr = ((uint64_t *)(uintptr_t)ctx->bf_nursery_ptr) + woff;
    *hdr_ptr = aorta_bf_hdr_pack(slots_len, eff_scap, elems_len, eff_ecap);
    *out_bf_id = (ctx->bf_nursery_chunk << AORTA_BF_CHUNK_SHIFT) | woff;
    *out_bf_ptr = (uint64_t)(uintptr_t)(hdr_ptr + 1);
    return data_words;
}

static AORTA_ALWAYS_INLINE void aorta_cell_init_inline_undef(AortaObjCellC *cell) {
    cell->s[0] = AORTA_VAL_UNDEFINED;
    cell->s[1] = AORTA_VAL_UNDEFINED;
    cell->s[2] = AORTA_VAL_UNDEFINED;
    cell->s[3] = AORTA_VAL_UNDEFINED;
}

static uint64_t aorta_jit_alloc_fast(AortaBaselineCtxC *ctx, uint64_t mode, uint64_t arg2, const uint64_t *src_regs);

static AORTA_NOINLINE uint64_t aorta_jit_str_nursery_slice_c(
    AortaBaselineCtxC *ctx,
    uint32_t parent_sid,
    const AortaStrHotC *sh,
    int64_t from,
    int64_t to
) {
    if (sh->bytes_ptr == 0ULL || (sh->flags & 3U) == 0U) return AORTA_VAL_HOLE;
    if (ctx->str_nursery_free_len == 0U || ctx->str_nursery_log_len >= ctx->str_nursery_log_cap
        || ctx->str_nursery_free_ptr == 0ULL || ctx->str_nursery_log_ptr == 0ULL
        || ctx->str_hot_ptr == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    int64_t plen = (int64_t)sh->utf16_len;
    int64_t slen = to - from;
    if (slen < 2 || slen > 0x7FFFFFFFLL) return AORTA_VAL_HOLE;
    int is_ascii = ((sh->flags & 1U) != 0U);
    int leak_guard = (plen >= 4096 && slen * 8 < plen);

    if (slen < 13 || leak_guard) {
        if (slen > 31) return AORTA_VAL_HOLE;
        uint8_t tmp[31];
        if (is_ascii) {
            memcpy(tmp, ((const uint8_t *)(uintptr_t)sh->bytes_ptr) + (uint32_t)from, (size_t)slen);
        } else {
            const uint16_t *u16 = ((const uint16_t *)(uintptr_t)sh->bytes_ptr) + (uint32_t)from;
            for (int64_t i = 0; i < slen; i++) {
                uint16_t cu = u16[i];
                if (cu >= 128U) return AORTA_VAL_HOLE;
                tmp[i] = (uint8_t)cu;
            }
        }
        uint32_t nsid = ((const uint32_t *)(uintptr_t)ctx->str_nursery_free_ptr)[ctx->str_nursery_free_len - 1U];
        if ((uint64_t)nsid >= ctx->str_hot_len) return AORTA_VAL_HOLE;
        ctx->str_nursery_free_len -= 1U;
        AortaStrNurseryEntryC *ent = &((AortaStrNurseryEntryC *)(uintptr_t)ctx->str_nursery_log_ptr)[ctx->str_nursery_log_len++];
        ent->sid = nsid;
        ent->parent_sid = 0U;
        ent->off = 0U;
        ent->len = (uint32_t)slen;
        ent->kind = AORTA_STR_NURSERY_INLINE_ASCII;
        memcpy(ent->buf, tmp, (size_t)slen);
        AortaStrHotC *nsh = &((AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[nsid];
        nsh->bytes_ptr = (uint64_t)(uintptr_t)&ent->buf[0];
        nsh->utf16_len = (uint32_t)slen;
        nsh->flags = 1U;
        return AORTA_TAG_STRING | (uint64_t)nsid;
    }

    uint32_t nsid = ((const uint32_t *)(uintptr_t)ctx->str_nursery_free_ptr)[ctx->str_nursery_free_len - 1U];
    if ((uint64_t)nsid >= ctx->str_hot_len) return AORTA_VAL_HOLE;
    ctx->str_nursery_free_len -= 1U;
    AortaStrNurseryEntryC *ent = &((AortaStrNurseryEntryC *)(uintptr_t)ctx->str_nursery_log_ptr)[ctx->str_nursery_log_len++];
    ent->sid = nsid;
    ent->parent_sid = parent_sid;
    ent->off = (uint32_t)from;
    ent->len = (uint32_t)slen;
    ent->kind = is_ascii ? AORTA_STR_NURSERY_SLICE_ASCII : AORTA_STR_NURSERY_SLICE_UTF16;
    AortaStrHotC *nsh = &((AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[nsid];
    nsh->bytes_ptr = sh->bytes_ptr + (is_ascii ? (uint64_t)from : ((uint64_t)from << 1));
    nsh->utf16_len = (uint32_t)slen;
    nsh->flags = is_ascii ? 1U : 2U;
    return AORTA_TAG_STRING | (uint64_t)nsid;
}

static AORTA_ALWAYS_INLINE uint64_t aorta_jit_alloc_pair_c(
    AortaBaselineCtxC *ctx,
    uint64_t v0,
    uint64_t v1
) {
    // Keep at least 1 nursery OID spare for the caller's `{ value, done }` result cell.
    if (ctx->nursery_oid_end <= ctx->nursery_oid_cur
        || (ctx->nursery_oid_end - ctx->nursery_oid_cur) < 2U
        || ctx->cells_ptr == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    uint32_t bid = AORTA_NO_BF;
    uint64_t bptr = 0ULL;
    if (aorta_bf_slab_alloc_nursery(ctx, 2U, 0U, 0U, 2U, 2U, &bid, &bptr) == 0U) {
        return AORTA_VAL_HOLE;
    }
    uint64_t *edst = (uint64_t *)(uintptr_t)bptr;
    edst[0] = v0;
    edst[1] = v1;
    uint32_t ek0 = aorta_elem_kind_for_val_bits(v0);
    uint32_t ek1 = aorta_elem_kind_for_val_bits(v1);
    uint32_t ek = (ek1 > ek0) ? ek1 : ek0;
    if (ctx->shape_root_array == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
    uint32_t oid = ctx->nursery_oid_cur++;
    AortaObjCellC *cell = &((AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
    cell->shape_id = ctx->shape_root_array;
    cell->alloc_meta = 0U;
    cell->flags = AORTA_CELL_KIND_ARRAY
        | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
        | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_HAS_BF
        | AORTA_CELL_FLAG_NURSERY_BF
        | AORTA_CELL_FLAG_NO_HAS_INSTANCE
        | (ek << AORTA_CELL_ELEM_KIND_SHIFT);
    cell->aux = 2U;
    cell->fast_id = 0U;
    cell->bf_id = bid;
    cell->bf_ptr = bptr;
    aorta_cell_init_inline_undef(cell);
    return AORTA_TAG_OBJECT | (uint64_t)oid;
}

static AORTA_NOINLINE int aorta_jit_iter_step_c(
    AortaBaselineCtxC *ctx,
    uint32_t ioid,
    uint64_t *out_val,
    int *out_done
) {
    if (ctx->cells_ptr == 0ULL || (uint64_t)ioid >= ctx->cells_len) return 0;
    AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    AortaObjCellC *icell = &cells[ioid];
    if ((icell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
        != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_ITERATOR)) {
        return 0;
    }
    uint32_t idx = icell->fast_id;
    if (idx == 0xFFFFFFFFU) {
        *out_val = AORTA_VAL_UNDEFINED;
        *out_done = 1;
        return 1;
    }
    uint32_t ikind = (icell->flags & AORTA_CELL_ITER_KIND_MASK) >> AORTA_CELL_ITER_KIND_SHIFT;
    uint32_t toid = icell->aux;
    if ((uint64_t)toid >= ctx->cells_len) return 0;
    const AortaObjCellC *tcell = &cells[toid];

    if (ikind == AORTA_CELL_ITER_ARRAY_VALS
        || ikind == AORTA_CELL_ITER_ARRAY_KEYS
        || ikind == AORTA_CELL_ITER_ARRAY_ENTRIES) {
        if ((ctx->arr_elem_clean & 1U) == 0U) return 0;
        if ((tcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_ARRAY)
            || aorta_cell_proto(ctx, tcell) != ctx->array_proto_oid) {
            return 0;
        }
        if (tcell->shape_id != ctx->shape_root_array) {
            if ((ctx->arr_elem_clean & 16U) == 0U
                || (tcell->flags & AORTA_CELL_ELEM_KIND_MASK) == AORTA_CELL_ELEM_KIND_MASK) {
                return 0;
            }
        }
        if (idx >= tcell->aux) {
            icell->fast_id = 0xFFFFFFFFU;
            *out_val = AORTA_VAL_UNDEFINED;
            *out_done = 1;
            return 1;
        }
        if (ikind == AORTA_CELL_ITER_ARRAY_KEYS) {
            if (idx > 0x7FFFFFFFU) return 0;
            icell->fast_id = idx + 1U;
            *out_val = AORTA_TAG_INT32 | (uint64_t)idx;
            *out_done = 0;
            return 1;
        }
        const uint64_t *elems = NULL;
        uint32_t elen = 0U;
        if (!aorta_cell_elems_ro(ctx, tcell, &elems, &elen) || idx >= elen || elems == NULL) return 0;
        uint64_t ev = elems[idx];
        if (ev == AORTA_VAL_HOLE) return 0;
        if (ikind == AORTA_CELL_ITER_ARRAY_ENTRIES) {
            if (idx > 0x7FFFFFFFU) return 0;
            uint64_t pair = aorta_jit_alloc_pair_c(ctx, AORTA_TAG_INT32 | (uint64_t)idx, ev);
            if (pair == AORTA_VAL_HOLE) return 0;
            icell->fast_id = idx + 1U;
            *out_val = pair;
            *out_done = 0;
            return 1;
        }
        icell->fast_id = idx + 1U;
        *out_val = ev;
        *out_done = 0;
        return 1;
    }

    if (ikind == AORTA_CELL_ITER_MAP_KEYS
        || ikind == AORTA_CELL_ITER_MAP_VALS
        || ikind == AORTA_CELL_ITER_MAP_ENTRIES) {
        if ((tcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MAP)) {
            return 0;
        }
        uint32_t mid = tcell->aux;
        if (mid >= ctx->map_hot_len || ctx->map_hot_ptr == 0ULL) return 0;
        const AortaMapHotC *mh = &((const AortaMapHotC *)(uintptr_t)ctx->map_hot_ptr)[mid];
        uint32_t elen = mh->entries_len;
        if (elen > 0U && mh->entries_ptr == 0ULL) return 0;
        const AortaMapEntryC *entries = (const AortaMapEntryC *)(uintptr_t)mh->entries_ptr;
        uint32_t cur = idx;
        while (cur < elen && entries[cur].deleted != 0U) cur++;
        if (cur >= elen) {
            icell->fast_id = 0xFFFFFFFFU;
            *out_val = AORTA_VAL_UNDEFINED;
            *out_done = 1;
            return 1;
        }
        if (ikind == AORTA_CELL_ITER_MAP_ENTRIES) {
            uint64_t pair = aorta_jit_alloc_pair_c(ctx, entries[cur].key, entries[cur].value);
            if (pair == AORTA_VAL_HOLE) return 0;
            icell->fast_id = cur + 1U;
            *out_val = pair;
            *out_done = 0;
            return 1;
        }
        icell->fast_id = cur + 1U;
        *out_val = (ikind == AORTA_CELL_ITER_MAP_KEYS) ? entries[cur].key : entries[cur].value;
        *out_done = 0;
        return 1;
    }

    if (ikind == AORTA_CELL_ITER_SET_VALS || ikind == AORTA_CELL_ITER_SET_ENTRIES) {
        if ((tcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_SET)) {
            return 0;
        }
        uint32_t sid = tcell->aux;
        if (sid >= ctx->set_hot_len || ctx->set_hot_ptr == 0ULL) return 0;
        const AortaSetHotC *sh = &((const AortaSetHotC *)(uintptr_t)ctx->set_hot_ptr)[sid];
        uint32_t elen = sh->entries_len;
        if (elen > 0U && sh->entries_ptr == 0ULL) return 0;
        const uint64_t *entries = (const uint64_t *)(uintptr_t)sh->entries_ptr;
        uint32_t cur = idx;
        while (cur < elen && entries[cur] == AORTA_VAL_HOLE) cur++;
        if (cur >= elen) {
            icell->fast_id = 0xFFFFFFFFU;
            *out_val = AORTA_VAL_UNDEFINED;
            *out_done = 1;
            return 1;
        }
        if (ikind == AORTA_CELL_ITER_SET_ENTRIES) {
            uint64_t sv = entries[cur];
            uint64_t pair = aorta_jit_alloc_pair_c(ctx, sv, sv);
            if (pair == AORTA_VAL_HOLE) return 0;
            icell->fast_id = cur + 1U;
            *out_val = pair;
            *out_done = 0;
            return 1;
        }
        icell->fast_id = cur + 1U;
        *out_val = entries[cur];
        *out_done = 0;
        return 1;
    }

    return 0;
}

// 2-level StubCache (4096 primary + 1024 victim) constants & hash helpers (Wave 3A Pillar 4).
// epoch_and_slot packing: bits 16..31 = mega_epoch (16b), bits 12..15 = tag (4b), bits 0..11 = slot (12b).
#define AORTA_MEGA_TAG_GET_OWN         0U
#define AORTA_MEGA_TAG_SET_OWN         1U
#define AORTA_MEGA_TAG_SET_TRANS_NULL  2U
#define AORTA_MEGA_TAG_SET_TRANS_OBJ   3U
#define AORTA_MEGA_TAG_SET_TRANS_PROTO 4U
#define AORTA_MEGA_TAG_PROTO1          5U
#define AORTA_MEGA_TAG_MISS            6U
#define AORTA_MEGA_TAG_GLOBAL_UNDEF    7U
#define AORTA_MEGA_TAG_GLOBAL_OBJ      8U
#define AORTA_MEGA_TAG_GLOBAL_LEX      9U
#define AORTA_MEGA_TAG_PROTO2          10U
#define AORTA_MEGA_TAG_DICT_GET        11U

static inline uint32_t aorta_mega_victim_hash(uint32_t shape, uint32_t key_id) {
    return (((shape * 0x85EBCA6BU) ^ (key_id * 0xC2B2AE35U)) * 0x27D4EB2DU) >> 22;
}

static AORTA_ALWAYS_INLINE const AortaMegaEntryC *aorta_mega_find_own(
    const AortaBaselineCtxC *ctx,
    uint32_t shape,
    uint32_t key_id,
    uint32_t max_tag
) {
    const AortaMegaEntryC *mega = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_cache_ptr;
    uint32_t idx = ((shape ^ key_id) * 0x9E3779B1U) >> 20;
    const AortaMegaEntryC *me = &mega[idx];
    if (me->shape_id == shape && me->key_id == key_id) {
        uint32_t es = me->epoch_and_slot;
        if ((es >> 16) == ctx->mega_epoch && ((es >> 12) & 0xFU) <= max_tag) {
            return me;
        }
    }
    if (ctx->mega_victim_ptr != 0) {
        const AortaMegaEntryC *victim = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_victim_ptr;
        const AortaMegaEntryC *ve = &victim[aorta_mega_victim_hash(shape, key_id)];
        if (ve->shape_id == shape && ve->key_id == key_id) {
            uint32_t ves = ve->epoch_and_slot;
            if ((ves >> 16) == ctx->mega_epoch && ((ves >> 12) & 0xFU) <= max_tag) {
                return ve;
            }
        }
    }
    return NULL;
}

static inline const AortaMegaEntryC *aorta_mega_find_own_get(
    const AortaBaselineCtxC *ctx,
    uint32_t shape,
    uint32_t key_id
) {
    const AortaMegaEntryC *mega = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_cache_ptr;
    uint32_t idx = ((shape ^ key_id) * 0x9E3779B1U) >> 20;
    const AortaMegaEntryC *me = &mega[idx];
    if (me->shape_id == shape && me->key_id == key_id) {
        uint32_t es = me->epoch_and_slot;
        if ((es >> 16) == ctx->mega_epoch) {
            uint32_t tag = (es >> 12) & 0xFU;
            if (tag <= AORTA_MEGA_TAG_SET_OWN
                || (tag == AORTA_MEGA_TAG_DICT_GET && me->aux_id == ctx->dict_epoch)) {
                return me;
            }
        }
    }
    if (ctx->mega_victim_ptr != 0) {
        const AortaMegaEntryC *victim = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_victim_ptr;
        const AortaMegaEntryC *ve = &victim[aorta_mega_victim_hash(shape, key_id)];
        if (ve->shape_id == shape && ve->key_id == key_id) {
            uint32_t ves = ve->epoch_and_slot;
            if ((ves >> 16) == ctx->mega_epoch) {
                uint32_t tag = (ves >> 12) & 0xFU;
                if (tag <= AORTA_MEGA_TAG_SET_OWN
                    || (tag == AORTA_MEGA_TAG_DICT_GET && ve->aux_id == ctx->dict_epoch)) {
                    return ve;
                }
            }
        }
    }
    return NULL;
}

static inline const AortaMegaEntryC *aorta_mega_find_set_own(
    const AortaBaselineCtxC *ctx,
    uint32_t shape,
    uint32_t key_id
) {
    const AortaMegaEntryC *mega = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_cache_ptr;
    uint32_t idx = ((shape ^ key_id) * 0x9E3779B1U) >> 20;
    const AortaMegaEntryC *me = &mega[idx];
    if (me->shape_id == shape && me->key_id == key_id) {
        uint32_t es = me->epoch_and_slot;
        if ((es >> 16) == ctx->mega_epoch && ((es >> 12) & 0xFU) == AORTA_MEGA_TAG_SET_OWN) {
            return me;
        }
    }
    if (ctx->mega_victim_ptr != 0) {
        const AortaMegaEntryC *victim = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_victim_ptr;
        const AortaMegaEntryC *ve = &victim[aorta_mega_victim_hash(shape, key_id)];
        if (ve->shape_id == shape && ve->key_id == key_id) {
            uint32_t ves = ve->epoch_and_slot;
            if ((ves >> 16) == ctx->mega_epoch && ((ves >> 12) & 0xFU) == AORTA_MEGA_TAG_SET_OWN) {
                return ve;
            }
        }
    }
    return NULL;
}

static AORTA_ALWAYS_INLINE const AortaMegaEntryC *aorta_mega_find_proto(
    const AortaBaselineCtxC *ctx,
    uint32_t shape,
    uint32_t key_id,
    uint32_t p
) {
    const AortaMegaEntryC *mega = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_cache_ptr;
    uint32_t pidx = ((shape ^ key_id ^ (p * 0xC2B2AE35U)) * 0x9E3779B1U) >> 20;
    const AortaMegaEntryC *pe = &mega[pidx];
    if (pe->shape_id == shape && pe->key_id == key_id && pe->aux_id == p) {
        uint32_t pes = pe->epoch_and_slot;
        if ((pes >> 16) == ctx->mega_epoch) {
            uint32_t pt = (pes >> 12) & 0xFU;
            if (pt == AORTA_MEGA_TAG_PROTO1 || pt == AORTA_MEGA_TAG_MISS || pt == AORTA_MEGA_TAG_PROTO2) {
                return pe;
            }
        }
    }
    if (ctx->mega_victim_ptr != 0) {
        const AortaMegaEntryC *victim = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_victim_ptr;
        const AortaMegaEntryC *ve = &victim[aorta_mega_victim_hash(shape, key_id)];
        if (ve->shape_id == shape && ve->key_id == key_id && ve->aux_id == p) {
            uint32_t ves = ve->epoch_and_slot;
            if ((ves >> 16) == ctx->mega_epoch) {
                uint32_t pt = (ves >> 12) & 0xFU;
                if (pt == AORTA_MEGA_TAG_PROTO1 || pt == AORTA_MEGA_TAG_MISS || pt == AORTA_MEGA_TAG_PROTO2) {
                    return ve;
                }
            }
        }
    }
    return NULL;
}

static inline int aorta_mega_trans_proto_ok(
    const AortaBaselineCtxC *ctx,
    uint32_t ttag,
    uint32_t aux_id,
    uint32_t p,
    uint32_t *out_target_shape
) {
    if (ttag == AORTA_MEGA_TAG_SET_TRANS_NULL) {
        if (p != AORTA_NO_OBJ) return 0;
        *out_target_shape = aux_id;
        return 1;
    }
    if (ttag == AORTA_MEGA_TAG_SET_TRANS_OBJ) {
        if (p != ctx->object_proto_oid) return 0;
        *out_target_shape = aux_id;
        return 1;
    }
    if (ttag == AORTA_MEGA_TAG_SET_TRANS_PROTO && ctx->mega_protos_ptr != 0) {
        uint32_t pslot = aux_id >> 22;
        if (pslot < ctx->mega_protos_len) {
            const uint32_t *mprotos = (const uint32_t *)(uintptr_t)ctx->mega_protos_ptr;
            uint32_t mp = mprotos[pslot];
            if (mp != AORTA_NO_OBJ && p == mp) {
                *out_target_shape = aux_id & 0x003FFFFFU;
                return 1;
            }
        }
    }
    return 0;
}

static AORTA_ALWAYS_INLINE void aorta_jit_wb_obj(AortaBaselineCtxC *ctx, AortaObjCellC *cell, uint32_t oid, uint64_t val) {
    // 5-tag heap-ref check: >= 0xFFFB (-5..-1: String/Object/Symbol/BigInt/UpvalBox)
    if ((uint64_t)(((int64_t)val >> 48) + 5) > 4ULL) return;
    if ((cell->flags & AORTA_CELL_FLAG_OLD) != 0U && ctx->card_table_ptr != 0ULL) {
        ((uint8_t *)(uintptr_t)ctx->card_table_ptr)[oid >> 4] = 1U;
    }
}

static inline int aorta_svz_hash_c(const AortaBaselineCtxC *ctx, uint64_t norm_key, uint32_t *out_h32) {
    int64_t tag = (int64_t)norm_key >> 48;
    if (tag == -2) return 0; // BigInt yields to Blood
    if (tag == -5) {
        uint32_t sid = (uint32_t)norm_key;
        if ((uint64_t)sid >= ctx->str_hot_len || ctx->str_hot_ptr == 0) return 0;
        AortaStrHotC *sh = &((AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
        if (sh->utf16_len == 0xFFFFFFFFU || (sh->flags & 3U) == 0U) return 0;
        uint32_t cached = sh->flags >> 2;
        if (cached != 0U) {
            *out_h32 = cached;
            return 1;
        }
        if ((sh->flags & 1U) == 0U) return 0; // unhashed UTF-16 yields to Blood for WTF-8 hash
        uint64_t h64 = 0ULL;
        if (sh->utf16_len == 0U) {
            h64 = aorta_str_hash_bytes(NULL, 0ULL);
        } else {
            if (sh->bytes_ptr == 0) return 0;
            h64 = aorta_str_hash_bytes((const uint8_t *)(uintptr_t)sh->bytes_ptr, (uint64_t)sh->utf16_len);
        }
        uint32_t h30 = aorta_str_hash_to_u30(h64);
        sh->flags = (sh->flags & 3U) | (h30 << 2);
        *out_h32 = h30;
        return 1;
    }
    *out_h32 = aorta_svz_mix_u64_to_u32(norm_key);
    return 1;
}

// Returns 1 if SameValueZero equal, 0 if not equal, -1 to yield to Blood.
static inline int aorta_svz_key_eq_c(const AortaBaselineCtxC *ctx, uint64_t ek, uint64_t norm_lk) {
    if (ek == norm_lk) return 1;
    if (((int64_t)ek >> 48) == -5 && ((int64_t)norm_lk >> 48) == -5) {
        uint32_t s1 = (uint32_t)ek;
        uint32_t s2 = (uint32_t)norm_lk;
        if ((uint64_t)s1 >= ctx->str_hot_len || (uint64_t)s2 >= ctx->str_hot_len || ctx->str_hot_ptr == 0) return -1;
        const AortaStrHotC *sh1 = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[s1];
        const AortaStrHotC *sh2 = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[s2];
        if (sh1->utf16_len == 0xFFFFFFFFU || sh2->utf16_len == 0xFFFFFFFFU) return -1;
        uint32_t f1 = sh1->flags & 3U;
        uint32_t f2 = sh2->flags & 3U;
        if (f1 == 0U || f2 == 0U) return -1;
        if (sh1->utf16_len != sh2->utf16_len) return 0;
        uint32_t h1 = sh1->flags >> 2;
        uint32_t h2 = sh2->flags >> 2;
        if (h1 != 0U && h2 != 0U && h1 != h2) return 0;
        uint32_t len = sh1->utf16_len;
        if (len == 0U) return 1;
        if (sh1->bytes_ptr == 0 || sh2->bytes_ptr == 0) return -1;
        if ((f1 & 1U) && (f2 & 1U)) {
            return memcmp((const void *)(uintptr_t)sh1->bytes_ptr, (const void *)(uintptr_t)sh2->bytes_ptr, (size_t)len) == 0 ? 1 : 0;
        }
        if ((f1 & 2U) && (f2 & 2U)) {
            return memcmp((const void *)(uintptr_t)sh1->bytes_ptr, (const void *)(uintptr_t)sh2->bytes_ptr, (size_t)len * 2U) == 0 ? 1 : 0;
        }
        const uint8_t *ab = (f1 & 1U) ? (const uint8_t *)(uintptr_t)sh1->bytes_ptr : (const uint8_t *)(uintptr_t)sh2->bytes_ptr;
        const uint16_t *ub = (f1 & 1U) ? (const uint16_t *)(uintptr_t)sh2->bytes_ptr : (const uint16_t *)(uintptr_t)sh1->bytes_ptr;
        for (uint32_t i = 0; i < len; i++) {
            if ((uint16_t)ab[i] != ub[i]) return 0;
        }
        return 1;
    }
    return 0;
}

// Megamorphic OP_SET_PROP / OP_SET_ELEM(str): existing writable slot store AND proto-salted
// in-place shape-transition store directly on canonical `ObjCell` + `bf_chunks` (ZERO flush!).
// Returns 1 on hit, 0 on miss (caller yields to fn_slow_op).
static uint64_t aorta_jit_mega_set_trans(
    AortaBaselineCtxC *ctx,
    uint32_t oid,
    uint32_t key_id,
    uint64_t val
) {
    if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL || ctx->mega_cache_ptr == 0ULL) return 0;
    int trans_only = (key_id & 0x80000000U) != 0U;
    key_id &= 0x7FFFFFFFU;
    AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    AortaObjCellC *cell = &cells[oid];
    uint32_t shape = cell->shape_id;
    if (shape == AORTA_NO_SHAPE) return 0;
    // Fast dense Array.prototype.length shrink (`arr.length = n` where `0 <= n <= arr.length`):
    // Requires clean `shape_id == 0` (guarantees writable `length` & no non-configurable index props),
    // `ALIVE | EXTENSIBLE | CELL_KIND_ARRAY` & NOT `PROTO_WATCHED`, and non-negative `TAG_INT32` `n <= cell->aux`.
    if (!trans_only && key_id == 1U && shape == ctx->shape_root_array) {
        uint32_t afl = cell->flags;
        if ((afl & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_PROTO_WATCHED | AORTA_CELL_KIND_MASK))
                == (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_ARRAY)
            && ((int64_t)val >> 48) == -7) {
            int32_t ni = (int32_t)(uint32_t)val;
            if (ni >= 0) {
                uint32_t n = (uint32_t)ni;
                if (n <= cell->aux) {
                    uint32_t bid = cell->bf_id;
                    if (bid == AORTA_NO_BF) {
                        cell->aux = n;
                        return 1;
                    }
                    if ((bid & AORTA_BF_LARGE_FLAG) == 0U) {
                        if (cell->bf_ptr != 0ULL) {
                            uint64_t *hdr_p = (uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
                            uint64_t hdr = *hdr_p;
                            uint32_t elen = aorta_bf_hdr_elems_len(hdr);
                            if (n < elen) {
                                *hdr_p = aorta_bf_hdr_pack(
                                    aorta_bf_hdr_slots_len(hdr),
                                    aorta_bf_hdr_slots_cap(hdr),
                                    n,
                                    aorta_bf_hdr_elems_cap(hdr)
                                );
                            }
                            cell->aux = n;
                            return 1;
                        }
                    } else {
                        uint32_t lidx = bid & ~AORTA_BF_LARGE_FLAG;
                        if (ctx->large_bf_hdrs_ptr != 0ULL && lidx < ctx->large_bf_hdrs_len) {
                            AortaLargeBfHdrC *lh = &((AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
                            if (n < lh->elems_len) {
                                if (ctx->nursery_log_ptr == 0ULL || ctx->nursery_log_len >= ctx->nursery_alloc_cap) {
                                    return 0;
                                }
                                lh->elems_len = n;
                                ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0xC0000000U | oid;
                            }
                            cell->aux = n;
                            return 1;
                        }
                    }
                }
            }
        }
        return 0;
    }
    if (!trans_only) {
        const AortaMegaEntryC *me = aorta_mega_find_set_own(ctx, shape, key_id);
        if (me != NULL) {
            uint32_t slot = me->epoch_and_slot & 0x0FFFU;
            uint64_t *sptr = NULL;
            if (aorta_cell_slot_ptr_rw(ctx, cell, slot, &sptr)) {
                *sptr = val;
                aorta_jit_wb_obj(ctx, cell, oid, val);
                return 1ULL | (1ULL << 31) | ((uint64_t)slot << 32);
            }
            return 0;
        }
    }
    if (oid < 64U) return 0;
    uint32_t fl = cell->flags;
    // Require extensible + alive + NOT proto_watched
    if ((fl & (AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_PROTO_WATCHED))
        != (AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE)) {
        return 0;
    }
    uint32_t kind = fl & AORTA_CELL_KIND_MASK;
    if (kind != AORTA_CELL_KIND_PLAIN && !(kind == AORTA_CELL_KIND_ARRAY && key_id != 1U)) return 0;
    uint32_t p = aorta_cell_proto(ctx, cell);
    const AortaMegaEntryC *mega = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_cache_ptr;
    uint32_t tidx = ((shape ^ key_id ^ (p * 0x85EBCA6BU)) * 0x9E3779B1U) >> 20;
    const AortaMegaEntryC *te = &mega[tidx];
    uint32_t target_shape = AORTA_NO_SHAPE;
    uint32_t tslot = 0U;
    int hit = 0;
    if (te->shape_id == shape && te->key_id == key_id) {
        uint32_t tes = te->epoch_and_slot;
        if ((tes >> 16) == ctx->mega_epoch) {
            uint32_t ttag = (tes >> 12) & 0xFU;
            tslot = tes & 0x0FFFU;
            if (aorta_mega_trans_proto_ok(ctx, ttag, te->aux_id, p, &target_shape)) {
                hit = 1;
            }
        }
    }
    if (!hit && ctx->mega_victim_ptr != 0ULL) {
        const AortaMegaEntryC *victim = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_victim_ptr;
        const AortaMegaEntryC *ve = &victim[aorta_mega_victim_hash(shape, key_id)];
        if (ve->shape_id == shape && ve->key_id == key_id) {
            uint32_t ves = ve->epoch_and_slot;
            if ((ves >> 16) == ctx->mega_epoch) {
                uint32_t ttag = (ves >> 12) & 0xFU;
                tslot = ves & 0x0FFFU;
                if (aorta_mega_trans_proto_ok(ctx, ttag, ve->aux_id, p, &target_shape)) {
                    hit = 1;
                }
            }
        }
    }
    if (!hit) return 0;

    uint32_t il = (fl & AORTA_CELL_INLINE_LEN_MASK) >> AORTA_CELL_INLINE_LEN_SHIFT;
    if (il != AORTA_CELL_INLINE_OVERFLOW) {
        if (il != tslot) return 0;
        if (tslot < 4U) {
            cell->s[tslot] = val;
            cell->shape_id = target_shape;
            cell->flags = (fl & ~AORTA_CELL_INLINE_LEN_MASK) | ((tslot + 1U) << AORTA_CELL_INLINE_LEN_SHIFT);
            aorta_jit_wb_obj(ctx, cell, oid, val);
            return 1;
        }
        // 4->5 property transition: allocate Class 0 (2 overflow slots = 3 words = 24 B) with ZERO copy of `s[0..3]`!
        if (kind != AORTA_CELL_KIND_PLAIN) return 0;
        if (cell->bf_id == AORTA_NO_BF) {
            uint32_t new_bid = AORTA_NO_BF;
            uint64_t new_bptr = 0ULL;
            int is_young = ((fl & AORTA_CELL_FLAG_OLD) == 0U);
            uint32_t ok_bf = is_young
                ? aorta_bf_slab_alloc_nursery(ctx, 2U, 1U, 0xFFFFU, 0U, 0U, &new_bid, &new_bptr)
                : aorta_bf_slab_alloc(ctx, 2U, 1U, 0xFFFFU, 0U, 0U, &new_bid, &new_bptr);
            if (ok_bf == 0U) return 0;
            ((uint64_t *)(uintptr_t)new_bptr)[0] = val;
            cell->bf_id = new_bid;
            cell->bf_ptr = new_bptr;
            cell->shape_id = target_shape;
            cell->flags = (fl & ~(AORTA_CELL_INLINE_LEN_MASK | AORTA_CELL_FLAG_NURSERY_BF))
                | (AORTA_CELL_INLINE_OVERFLOW << AORTA_CELL_INLINE_LEN_SHIFT)
                | AORTA_CELL_FLAG_HAS_BF
                | (is_young ? AORTA_CELL_FLAG_NURSERY_BF : 0U);
            aorta_jit_wb_obj(ctx, cell, oid, val);
            return 1;
        }
        // Pre-reserved slab butterfly (`reserve_slots(cap > 4)`): write overflow slot 0 in place!
        if ((cell->bf_id & AORTA_BF_LARGE_FLAG) != 0U || cell->bf_ptr == 0ULL) return 0;
        uint64_t *hdr_p = (uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
        uint64_t hdr = *hdr_p;
        if (aorta_bf_hdr_slots_len(hdr) != 0U || aorta_bf_hdr_slots_cap(hdr) < 1U) return 0;
        ((uint64_t *)(uintptr_t)cell->bf_ptr)[0] = val;
        *hdr_p = aorta_bf_hdr_pack(1U, aorta_bf_hdr_slots_cap(hdr), aorta_bf_hdr_elems_len(hdr), aorta_bf_hdr_elems_cap(hdr));
        cell->shape_id = target_shape;
        cell->flags = (fl & ~AORTA_CELL_INLINE_LEN_MASK)
            | (AORTA_CELL_INLINE_OVERFLOW << AORTA_CELL_INLINE_LEN_SHIFT);
        aorta_jit_wb_obj(ctx, cell, oid, val);
        return 1;
    }

    // Already overflowed (`il == 5`): overflow slot `ov_slot = tslot - 4` in slab butterfly.
    if (tslot < 4U) return 0;
    uint32_t ov_slot = tslot - 4U;
    uint32_t bid = cell->bf_id;
    if (bid == AORTA_NO_BF || (bid & AORTA_BF_LARGE_FLAG) != 0U || cell->bf_ptr == 0ULL) return 0;
    uint64_t *hdr_p = (uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
    uint64_t hdr = *hdr_p;
    uint32_t slen = aorta_bf_hdr_slots_len(hdr);
    uint32_t scap = aorta_bf_hdr_slots_cap(hdr);
    uint32_t elen = aorta_bf_hdr_elems_len(hdr);
    uint32_t ecap = aorta_bf_hdr_elems_cap(hdr);
    if (slen != ov_slot) return 0;
    if (ov_slot < scap) {
        ((uint64_t *)(uintptr_t)cell->bf_ptr)[ov_slot] = val;
        *hdr_p = aorta_bf_hdr_pack(ov_slot + 1U, scap, elen, ecap);
        cell->shape_id = target_shape;
        aorta_jit_wb_obj(ctx, cell, oid, val);
        return 1;
    }
    // Grow slab butterfly for Plain object with no dense elements along the 10-class ladder (2->4->6->8->12->16->32..).
    if (kind != AORTA_CELL_KIND_PLAIN || elen != 0U || ecap != 0U) return 0;
    uint32_t want_cap = (scap == 0U) ? 2U : (scap < 8U ? (scap + 2U) : (scap < 16U ? (scap + 4U) : (scap * 2U)));
    if (ov_slot + 1U > want_cap) want_cap = ov_slot + 1U;
    if (want_cap > AORTA_BF_SLAB_MAX_DATA_WORDS) return 0;
    int is_young = ((fl & AORTA_CELL_FLAG_OLD) == 0U);
    int old_in_nursery = ((fl & AORTA_CELL_FLAG_NURSERY_BF) != 0U);
    if (!old_in_nursery && (ctx->bf_retired_ptr == 0ULL || ctx->bf_retired_len >= ctx->bf_retired_cap)) return 0;
    uint32_t new_bid = AORTA_NO_BF;
    uint64_t new_bptr = 0ULL;
    uint32_t ok_bf = is_young
        ? aorta_bf_slab_alloc_nursery(ctx, want_cap, ov_slot + 1U, 0xFFFFU, 0U, 0U, &new_bid, &new_bptr)
        : aorta_bf_slab_alloc(ctx, want_cap, ov_slot + 1U, 0xFFFFU, 0U, 0U, &new_bid, &new_bptr);
    if (ok_bf == 0U) return 0;
    uint64_t *dst = (uint64_t *)(uintptr_t)new_bptr;
    if (ov_slot > 0U) {
        memcpy(dst, (const void *)(uintptr_t)cell->bf_ptr, (size_t)ov_slot * sizeof(uint64_t));
    }
    dst[ov_slot] = val;
    if (!old_in_nursery) {
        ((uint32_t *)(uintptr_t)ctx->bf_retired_ptr)[ctx->bf_retired_len++] = bid;
    }
    cell->bf_id = new_bid;
    cell->bf_ptr = new_bptr;
    cell->flags = (cell->flags & ~AORTA_CELL_FLAG_NURSERY_BF) | (is_young ? AORTA_CELL_FLAG_NURSERY_BF : 0U);
    cell->shape_id = target_shape;
    aorta_jit_wb_obj(ctx, cell, oid, val);
    return 1;
}

// Cold NOINLINE fast path for `Object.defineProperty(obj, key, { value, writable: true, enumerable: true, configurable: true })`
// on extensible plain non-watched objects (adds a brand-new `ATTR_DEFAULT` property via `aorta_jit_mega_set_trans`).
static AORTA_NOINLINE uint64_t aorta_jit_obj_define_prop_c(
    AortaBaselineCtxC *ctx,
    uint32_t argc,
    const uint64_t *args
) {
    if (argc < 3U) return AORTA_VAL_HOLE;
    if (((int64_t)args[0] >> 48) != -4
        || ((int64_t)args[1] >> 48) != -5
        || ((int64_t)args[2] >> 48) != -4) {
        return AORTA_VAL_HOLE;
    }
    if (ctx->data_desc_shape == AORTA_NO_SHAPE
        || ctx->data_desc_op_shape == AORTA_NO_SHAPE
        || ctx->object_proto_oid == AORTA_NO_OBJ
        || ctx->cells_ptr == 0ULL
        || (uint64_t)ctx->object_proto_oid >= ctx->cells_len) {
        return AORTA_VAL_HOLE;
    }
    uint32_t toid = (uint32_t)args[0];
    uint32_t key_id = (uint32_t)args[1];
    uint32_t doid = (uint32_t)args[2];
    if (toid < 64U || (uint64_t)toid >= ctx->cells_len || (uint64_t)doid >= ctx->cells_len) {
        return AORTA_VAL_HOLE;
    }
    const AortaObjCellC *cells = (const AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    const AortaObjCellC *op_cell = &cells[ctx->object_proto_oid];
    if (op_cell->shape_id != ctx->data_desc_op_shape || aorta_cell_proto(ctx, op_cell) != AORTA_NO_OBJ) {
        return AORTA_VAL_HOLE;
    }
    const AortaObjCellC *dcell = &cells[doid];
    if ((dcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_PLAIN)
        || dcell->shape_id != ctx->data_desc_shape
        || aorta_cell_proto(ctx, dcell) != ctx->object_proto_oid) {
        return AORTA_VAL_HOLE;
    }
    uint32_t packed = ctx->data_desc_slots;
    uint32_t s_val = packed & 0xFFU;
    uint32_t s_w = (packed >> 8) & 0xFFU;
    uint32_t s_e = (packed >> 16) & 0xFFU;
    uint32_t s_c = (packed >> 24) & 0xFFU;
    if (s_val >= 4U || s_w >= 4U || s_e >= 4U || s_c >= 4U) return AORTA_VAL_HOLE;
    if (dcell->s[s_w] != AORTA_VAL_TRUE
        || dcell->s[s_e] != AORTA_VAL_TRUE
        || dcell->s[s_c] != AORTA_VAL_TRUE) {
        return AORTA_VAL_HOLE;
    }
    const AortaObjCellC *tcell = &cells[toid];
    if ((tcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_PROTO_WATCHED | AORTA_CELL_KIND_MASK))
        != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_PLAIN)) {
        return AORTA_VAL_HOLE;
    }
    if (aorta_jit_mega_set_trans(ctx, toid, key_id | 0x80000000U, dcell->s[s_val]) == 1ULL) {
        return args[0];
    }
    return AORTA_VAL_HOLE;
}

// Megamorphic OP_GET_PROP / OP_GET_ELEM(str_key) (`mode == 0`), OP_IN (`mode == 1`),
// Plain[0..1023] (`mode == 2`), and non-i32/non-str key (`mode == 3`: Symbol.iterator on
// Array/Arguments, integer-valued f64 including -0.0 on Array/Arguments/Plain).
// Returns Val (or TRUE/FALSE for mode==1) on hit, AORTA_VAL_HOLE on miss.
typedef struct {
    uint32_t s[4];
    uint32_t v[4];
    uint32_t a[4];
    uint32_t m[4];
} AortaPic4C;

static inline void aorta_pic4_try_insert(
    AortaPic4C *pic,
    uint32_t shape,
    uint32_t v,
    uint32_t a,
    uint32_t m
) {
    if (pic == NULL || pic->s[3] != AORTA_NO_SHAPE) return;
    for (int i = 0; i < 4; i++) {
        if (pic->s[i] == shape) return;
        if (pic->s[i] == AORTA_NO_SHAPE) {
            pic->s[i] = shape;
            pic->v[i] = v;
            pic->a[i] = a;
            pic->m[i] = m;
            return;
        }
    }
}

static uint64_t aorta_jit_mega_get_elem(
    const AortaBaselineCtxC *ctx,
    uint32_t oid,
    uint64_t key_or_val,
    uint64_t mode
) {
    AortaPic4C *pic = (mode >= 4096ULL) ? (AortaPic4C *)(uintptr_t)mode : NULL;
    if (mode >= 4096ULL) mode = 0ULL;
    if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaObjCellC *cells = (const AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    const AortaObjCellC *cell = &cells[oid];
    uint32_t shape = cell->shape_id;
    if (shape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
    uint32_t kind = cell->flags & AORTA_CELL_KIND_MASK;
    if (kind == AORTA_CELL_KIND_PROXY || kind == AORTA_CELL_KIND_FREE) return AORTA_VAL_HOLE;
    uint32_t key_id = (uint32_t)key_or_val;
    if (mode == 3ULL) {
        int64_t ktag = (int64_t)key_or_val >> 48;
        if (ktag == -3) {
            // Symbol key fast path: Symbol.iterator (sym_id == 0) on unmodified Array / Arguments.
            if (key_id != 0U) return AORTA_VAL_HOLE;
            if (kind == AORTA_CELL_KIND_ARRAY) {
                if ((ctx->arr_elem_clean & 8U) == 0U
                    || shape != ctx->shape_root_array
                    || ctx->args_arr_proto_shape == AORTA_NO_SHAPE
                    || (uint64_t)ctx->array_proto_oid >= ctx->cells_len) {
                    return AORTA_VAL_HOLE;
                }
                const AortaObjCellC *ap_cell = &cells[ctx->array_proto_oid];
                uint64_t iv = 0ULL;
                if (ap_cell->shape_id != ctx->args_arr_proto_shape
                    || !aorta_cell_slot_ro(ctx, ap_cell, ctx->args_iter_slot, &iv)) {
                    return AORTA_VAL_HOLE;
                }
                if (iv != ctx->args_iter_val) return AORTA_VAL_HOLE;
                return iv;
            }
            if (kind == AORTA_CELL_KIND_ARGUMENTS) {
                uint64_t av = 0ULL;
                if ((shape != ctx->args_shape_strict && shape != ctx->args_shape_sloppy)
                    || !aorta_cell_slot_ro(ctx, cell, 1U, &av)) {
                    return AORTA_VAL_HOLE;
                }
                return av;
            }
            return AORTA_VAL_HOLE;
        }
        if (ktag < -7 || ktag > -2) {
            // Integer-valued f64 key (e.g. 0.0, -0.0, 1.0) on dense Array, Arguments, or Plain[0..1023].
            double d = 0.0;
            memcpy(&d, &key_or_val, sizeof(d));
            if (!(d >= 0.0 && d <= 2147483647.0)) return AORTA_VAL_HOLE;
            uint32_t idx = (uint32_t)d;
            if ((double)idx != d) return AORTA_VAL_HOLE;
            if (kind == AORTA_CELL_KIND_ARRAY) {
                const uint64_t *elems = NULL;
                uint32_t elen = 0U;
                if (aorta_cell_elems_ro(ctx, cell, &elems, &elen) && idx < elen && elems != NULL) {
                    uint64_t ev = elems[idx];
                    if (ev != AORTA_VAL_HOLE) return ev;
                }
                if (shape == ctx->shape_root_array && (ctx->arr_elem_clean & 1U) != 0U) {
                    return AORTA_VAL_UNDEFINED;
                }
                return AORTA_VAL_HOLE;
            }
            if (kind == AORTA_CELL_KIND_ARGUMENTS) {
                const uint64_t *elems = NULL;
                uint32_t elen = 0U;
                if (aorta_cell_elems_ro(ctx, cell, &elems, &elen) && idx < elen && elems != NULL) {
                    uint64_t ev = elems[idx];
                    if (ev != AORTA_VAL_HOLE) return ev;
                }
                return AORTA_VAL_HOLE;
            }
            if (kind == AORTA_CELL_KIND_PLAIN && idx < 1024U && ctx->small_int_strs_ptr != 0ULL) {
                key_id = ((const uint32_t *)(uintptr_t)ctx->small_int_strs_ptr)[idx];
                mode = 0ULL;
            } else {
                return AORTA_VAL_HOLE;
            }
        } else {
            return AORTA_VAL_HOLE;
        }
    } else if (mode == 2ULL) {
        if (key_id >= 1024U || ctx->small_int_strs_ptr == 0ULL) return AORTA_VAL_HOLE;
        key_id = ((const uint32_t *)(uintptr_t)ctx->small_int_strs_ptr)[key_id];
        mode = 0ULL;
    }
    if (ctx->mega_cache_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaMegaEntryC *me = aorta_mega_find_own_get(ctx, shape, key_id);
    if (me != NULL) {
        if (mode != 0ULL) return AORTA_VAL_TRUE;
        uint32_t slot = me->epoch_and_slot & 0x0FFFU;
        uint64_t sv = 0ULL;
        if (aorta_cell_slot_ro(ctx, cell, slot, &sv)) {
            uint32_t mtag = (me->epoch_and_slot >> 12) & 0xFU;
            if (pic != NULL && mtag <= AORTA_MEGA_TAG_SET_OWN) {
                aorta_pic4_try_insert(pic, shape, slot, 0U, 0U);
            }
            return sv;
        }
        return AORTA_VAL_HOLE;
    }
    // Probe proto-salted PROTO1 (5), MISS (6), & PROTO2 (10) across primary + victim
    if ((cell->flags & AORTA_CELL_FLAG_FAST_PROTO) == 0U
        || (kind == AORTA_CELL_KIND_ARRAY && key_id == 1U)
        || ((kind == AORTA_CELL_KIND_FUNCTION || kind == AORTA_CELL_KIND_NATIVE_FN)
            && (key_id == 1U || key_id == 2U || key_id == 8U))) {
        return AORTA_VAL_HOLE;
    }
    uint32_t p = aorta_cell_proto(ctx, cell);
    const AortaMegaEntryC *pe = aorta_mega_find_proto(ctx, shape, key_id, p);
    if (pe == NULL) return AORTA_VAL_HOLE;
    uint32_t pes = pe->epoch_and_slot;
    uint32_t ptag = (pes >> 12) & 0xFU;
    if (ptag == AORTA_MEGA_TAG_PROTO1) {
        uint32_t holder = pe->aux_id;
        if (p != holder || (uint64_t)holder >= ctx->cells_len) return AORTA_VAL_HOLE;
        const AortaObjCellC *hcell = &cells[holder];
        if (hcell->shape_id == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
        if (mode != 0ULL) return AORTA_VAL_TRUE;
        uint32_t slot = pes & 0x0FFFU;
        uint64_t hsv = 0ULL;
        if (!aorta_cell_slot_ro(ctx, hcell, slot, &hsv)) return AORTA_VAL_HOLE;
        return hsv;
    }
    if (ptag == AORTA_MEGA_TAG_MISS) {
        if (p == pe->aux_id && (kind - AORTA_CELL_KIND_FUNCTION) > 2U) {
            return (mode != 0ULL) ? AORTA_VAL_FALSE : AORTA_VAL_UNDEFINED;
        }
    }
    if (ptag == AORTA_MEGA_TAG_PROTO2) {
        if (p == pe->aux_id && (uint64_t)p < ctx->cells_len) {
            const AortaObjCellC *p1cell = &cells[p];
            if (p1cell->shape_id != AORTA_NO_SHAPE) {
                uint32_t p2 = aorta_cell_proto(ctx, p1cell);
                if ((uint64_t)p2 < ctx->cells_len) {
                    const AortaObjCellC *p2cell = &cells[p2];
                    if (p2cell->shape_id != AORTA_NO_SHAPE) {
                        if (mode != 0ULL) return AORTA_VAL_TRUE;
                        uint32_t slot = pes & 0x0FFFU;
                        uint64_t p2sv = 0ULL;
                        if (aorta_cell_slot_ro(ctx, p2cell, slot, &p2sv)) {
                            return p2sv;
                        }
                    }
                }
            }
        }
    }
    return AORTA_VAL_HOLE;
}

static inline int aorta_str_load_flat(
    const AortaBaselineCtxC *ctx,
    uint32_t sid,
    const void **out_ptr,
    uint32_t *out_len,
    int *out_is_ascii
) {
    if ((uint64_t)sid >= ctx->str_hot_len || ctx->str_hot_ptr == 0) return 0;
    const AortaStrHotC *sh = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
    uint32_t fl = sh->flags & 3U;
    if (fl == 0U) return 0;
    *out_ptr = (const void *)(uintptr_t)sh->bytes_ptr;
    *out_len = sh->utf16_len;
    *out_is_ascii = (fl & 1U) != 0U ? 1 : 0;
    return 1;
}

static inline int aorta_str_load_ascii(
    const AortaBaselineCtxC *ctx,
    uint32_t sid,
    const uint8_t **out_ptr,
    uint32_t *out_len
) {
    if ((uint64_t)sid >= ctx->str_hot_len || ctx->str_hot_ptr == 0) return 0;
    const AortaStrHotC *sh = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
    if ((sh->flags & 1U) == 0U) return 0;
    *out_ptr = (const uint8_t *)(uintptr_t)sh->bytes_ptr;
    *out_len = sh->utf16_len;
    return 1;
}

static inline uint16_t aorta_str_cu(const void *ptr, int is_ascii, uint32_t idx) {
    return is_ascii ? (uint16_t)((const uint8_t *)ptr)[idx] : ((const uint16_t *)ptr)[idx];
}

static AORTA_NOINLINE uint64_t aorta_jit_str_index_of(
    const AortaBaselineCtxC *ctx,
    uint32_t hay_sid,
    uint32_t needle_sid,
    int32_t from_idx
) {
    const void *hp = NULL, *np = NULL;
    uint32_t hlen = 0, nlen = 0;
    int h_ascii = 0, n_ascii = 0;
    if (!aorta_str_load_flat(ctx, hay_sid, &hp, &hlen, &h_ascii)) return AORTA_VAL_HOLE;
    if (!aorta_str_load_flat(ctx, needle_sid, &np, &nlen, &n_ascii)) return AORTA_VAL_HOLE;
    uint32_t start = (from_idx <= 0) ? 0U : ((uint32_t)from_idx > hlen ? hlen : (uint32_t)from_idx);
    if (nlen == 0U) {
        return AORTA_TAG_INT32 | (uint64_t)start;
    }
    if (nlen > hlen || start > hlen - nlen) {
        return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    }
    if (h_ascii && n_ascii) {
        const uint8_t *hb = (const uint8_t *)hp;
        const uint8_t *nb = (const uint8_t *)np;
        uint8_t first = nb[0];
        if (nlen == 1U) {
            const uint8_t *found = (const uint8_t *)memchr(hb + start, (int)first, (size_t)(hlen - start));
            int32_t res = found ? (int32_t)(found - hb) : -1;
            return AORTA_TAG_INT32 | (uint64_t)(uint32_t)res;
        }
        const uint8_t *cur = hb + start;
        const uint8_t *limit = hb + (hlen - nlen);
        while (cur <= limit) {
            const uint8_t *found = (const uint8_t *)memchr(cur, (int)first, (size_t)(limit - cur) + 1U);
            if (!found) break;
            if (memcmp(found + 1, nb + 1, (size_t)(nlen - 1U)) == 0) {
                return AORTA_TAG_INT32 | (uint64_t)(uint32_t)(found - hb);
            }
            cur = found + 1;
        }
        return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    }
    // UTF-16 / mixed ASCII+UTF-16 fast path (handles SlicedStrings over UTF-16 parents with zero yield!)
    uint32_t limit = hlen - nlen;
    uint16_t first = aorta_str_cu(np, n_ascii, 0U);
    if (!h_ascii && !n_ascii) {
        const uint16_t *hu = (const uint16_t *)hp;
        const uint16_t *nu = (const uint16_t *)np;
        for (uint32_t i = start; i <= limit; i++) {
            if (hu[i] == first) {
                if (nlen == 1U || memcmp(hu + i + 1U, nu + 1U, (size_t)(nlen - 1U) * 2U) == 0) {
                    return AORTA_TAG_INT32 | (uint64_t)i;
                }
            }
        }
        return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    }
    if (!h_ascii && n_ascii) {
        const uint16_t *hu = (const uint16_t *)hp;
        const uint8_t *nb = (const uint8_t *)np;
        for (uint32_t i = start; i <= limit; i++) {
            if (hu[i] == first) {
                uint32_t j = 1U;
                while (j < nlen && hu[i + j] == (uint16_t)nb[j]) j++;
                if (j == nlen) return AORTA_TAG_INT32 | (uint64_t)i;
            }
        }
        return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    }
    // h_ascii && !n_ascii: needle may still be all-ASCII (e.g. SlicedString over UTF-16 parent)
    const uint8_t *hb = (const uint8_t *)hp;
    const uint16_t *nu = (const uint16_t *)np;
    if (first >= 0x80U) return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    for (uint32_t i = start; i <= limit; i++) {
        if ((uint16_t)hb[i] == first) {
            uint32_t j = 1U;
            while (j < nlen && (uint16_t)hb[i + j] == nu[j]) j++;
            if (j == nlen) return AORTA_TAG_INT32 | (uint64_t)i;
        }
    }
    return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
}

static AORTA_ALWAYS_INLINE int aorta_val_to_int_index(uint64_t v, int64_t *out) {
    int64_t tag = (int64_t)v >> 48;
    if (tag == -7) {
        *out = (int64_t)(int32_t)(uint32_t)v;
        return 1;
    }
    if (tag < -7 || tag > -2) {
        double d = 0.0;
        memcpy(&d, &v, sizeof(d));
        if (isnan(d) || d == 0.0) {
            *out = 0;
            return 1;
        }
        if (isinf(d)) {
            *out = (d > 0.0) ? 0x7FFFFFFFLL : -0x80000000LL;
            return 1;
        }
        double t = trunc(d);
        if (t > 2147483647.0) {
            *out = 0x7FFFFFFFLL;
            return 1;
        }
        if (t < -2147483648.0) {
            *out = -0x80000000LL;
            return 1;
        }
        *out = (int64_t)t;
        return 1;
    }
    if (v == AORTA_VAL_UNDEFINED || v == AORTA_VAL_NULL || v == AORTA_VAL_FALSE) {
        *out = 0;
        return 1;
    }
    if (v == AORTA_VAL_TRUE) {
        *out = 1;
        return 1;
    }
    return 0;
}

static AORTA_NOINLINE uint64_t aorta_jit_str_last_index_of(
    const AortaBaselineCtxC *ctx,
    uint32_t hay_sid,
    uint32_t needle_sid,
    uint32_t start
) {
    const void *hp = NULL, *np = NULL;
    uint32_t hlen = 0, nlen = 0;
    int h_ascii = 0, n_ascii = 0;
    if (!aorta_str_load_flat(ctx, hay_sid, &hp, &hlen, &h_ascii)) return AORTA_VAL_HOLE;
    if (!aorta_str_load_flat(ctx, needle_sid, &np, &nlen, &n_ascii)) return AORTA_VAL_HOLE;
    if (start > hlen) start = hlen;
    if (nlen == 0U) {
        return AORTA_TAG_INT32 | (uint64_t)start;
    }
    if (nlen > hlen) {
        return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    }
    uint32_t max_i = hlen - nlen;
    if (start < max_i) max_i = start;
    if (h_ascii && n_ascii) {
        const uint8_t *hb = (const uint8_t *)hp;
        const uint8_t *nb = (const uint8_t *)np;
        uint8_t first = nb[0];
        for (int64_t i = (int64_t)max_i; i >= 0; i--) {
            if (hb[i] == first && (nlen == 1U || memcmp(hb + i + 1, nb + 1, (size_t)(nlen - 1U)) == 0)) {
                return AORTA_TAG_INT32 | (uint64_t)(uint32_t)i;
            }
        }
        return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    }
    if (!h_ascii && !n_ascii) {
        const uint16_t *hu = (const uint16_t *)hp;
        const uint16_t *nu = (const uint16_t *)np;
        uint16_t first = nu[0];
        for (int64_t i = (int64_t)max_i; i >= 0; i--) {
            if (hu[i] == first && (nlen == 1U || memcmp(hu + i + 1, nu + 1, (size_t)(nlen - 1U) * 2U) == 0)) {
                return AORTA_TAG_INT32 | (uint64_t)(uint32_t)i;
            }
        }
        return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    }
    uint16_t first = aorta_str_cu(np, n_ascii, 0U);
    if (h_ascii && first >= 0x80U) return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
    for (int64_t i = (int64_t)max_i; i >= 0; i--) {
        if (aorta_str_cu(hp, h_ascii, (uint32_t)i) == first) {
            uint32_t j = 1U;
            while (j < nlen && aorta_str_cu(hp, h_ascii, (uint32_t)i + j) == aorta_str_cu(np, n_ascii, j)) j++;
            if (j == nlen) return AORTA_TAG_INT32 | (uint64_t)(uint32_t)i;
        }
    }
    return AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1;
}

static AORTA_NOINLINE uint64_t aorta_jit_str_includes(
    const AortaBaselineCtxC *ctx,
    uint32_t hay_sid,
    uint32_t needle_sid,
    int32_t from_idx
) {
    uint64_t idx_v = aorta_jit_str_index_of(ctx, hay_sid, needle_sid, from_idx);
    if (idx_v == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
    int32_t idx = (int32_t)(uint32_t)idx_v;
    return (idx >= 0) ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
}

static AORTA_NOINLINE uint64_t aorta_jit_str_starts_with(
    const AortaBaselineCtxC *ctx,
    uint32_t hay_sid,
    uint32_t needle_sid,
    int32_t pos
) {
    const void *hp = NULL, *np = NULL;
    uint32_t hlen = 0, nlen = 0;
    int h_ascii = 0, n_ascii = 0;
    if (!aorta_str_load_flat(ctx, hay_sid, &hp, &hlen, &h_ascii)) return AORTA_VAL_HOLE;
    if (!aorta_str_load_flat(ctx, needle_sid, &np, &nlen, &n_ascii)) return AORTA_VAL_HOLE;
    uint32_t start = (pos <= 0) ? 0U : ((uint32_t)pos > hlen ? hlen : (uint32_t)pos);
    if (nlen == 0U) return AORTA_VAL_TRUE;
    if (nlen > hlen || start > hlen - nlen) return AORTA_VAL_FALSE;
    if (h_ascii && n_ascii) {
        return (memcmp((const uint8_t *)hp + start, (const uint8_t *)np, (size_t)nlen) == 0) ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
    }
    if (!h_ascii && !n_ascii) {
        return (memcmp((const uint16_t *)hp + start, (const uint16_t *)np, (size_t)nlen * 2U) == 0) ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
    }
    for (uint32_t j = 0U; j < nlen; j++) {
        if (aorta_str_cu(hp, h_ascii, start + j) != aorta_str_cu(np, n_ascii, j)) return AORTA_VAL_FALSE;
    }
    return AORTA_VAL_TRUE;
}

static AORTA_NOINLINE uint64_t aorta_jit_str_ends_with(
    const AortaBaselineCtxC *ctx,
    uint32_t hay_sid,
    uint32_t needle_sid,
    int has_end_pos,
    int32_t end_pos
) {
    const void *hp = NULL, *np = NULL;
    uint32_t hlen = 0, nlen = 0;
    int h_ascii = 0, n_ascii = 0;
    if (!aorta_str_load_flat(ctx, hay_sid, &hp, &hlen, &h_ascii)) return AORTA_VAL_HOLE;
    if (!aorta_str_load_flat(ctx, needle_sid, &np, &nlen, &n_ascii)) return AORTA_VAL_HOLE;
    uint32_t end = !has_end_pos ? hlen
        : ((end_pos <= 0) ? 0U : ((uint32_t)end_pos > hlen ? hlen : (uint32_t)end_pos));
    if (nlen == 0U) return AORTA_VAL_TRUE;
    if (nlen > end) return AORTA_VAL_FALSE;
    uint32_t off = end - nlen;
    if (h_ascii && n_ascii) {
        return (memcmp((const uint8_t *)hp + off, (const uint8_t *)np, (size_t)nlen) == 0) ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
    }
    if (!h_ascii && !n_ascii) {
        return (memcmp((const uint16_t *)hp + off, (const uint16_t *)np, (size_t)nlen * 2U) == 0) ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
    }
    for (uint32_t j = 0U; j < nlen; j++) {
        if (aorta_str_cu(hp, h_ascii, off + j) != aorta_str_cu(np, n_ascii, j)) return AORTA_VAL_FALSE;
    }
    return AORTA_VAL_TRUE;
}

static AORTA_NOINLINE uint64_t aorta_jit_arr_index_of(
    const AortaBaselineCtxC *ctx,
    uint32_t arr_oid,
    uint64_t needle_val,
    int64_t from_and_mode
) {
    if ((uint64_t)arr_oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaObjCellC *cell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[arr_oid];
    if (cell->shape_id != ctx->shape_root_array
        || (cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_ARRAY)) {
        return AORTA_VAL_HOLE;
    }
    uint32_t len = cell->aux;
    const uint64_t *elems = NULL;
    uint32_t elen = 0U;
    if (!aorta_cell_elems_ro(ctx, cell, &elems, &elen) || len != elen) return AORTA_VAL_HOLE;
    int is_includes = (int)((uint64_t)from_and_mode >> 32) & 1;
    int32_t from_i32 = (int32_t)(uint32_t)from_and_mode;
    int64_t start = (from_i32 < 0) ? ((int64_t)len + (int64_t)from_i32) : (int64_t)from_i32;
    if (start < 0) start = 0;
    if ((uint64_t)start >= (uint64_t)len) {
        return is_includes ? AORTA_VAL_FALSE : (AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1);
    }
    int64_t ntag = (int64_t)needle_val >> 48;
    // Fast bitwise path for int32 (-7), special (-6), object (-4), symbol (-3)
    // and flat-ASCII string (-5). Bail on f64 or bigint.
    if (ntag < -7 || ntag > -3) return AORTA_VAL_HOLE;
    if (elems == NULL) return AORTA_VAL_HOLE;
    if (ntag == -5) {
        const uint8_t *np = NULL;
        uint32_t nlen = 0;
        if (!aorta_str_load_ascii(ctx, (uint32_t)needle_val, &np, &nlen)) return AORTA_VAL_HOLE;
        for (uint32_t i = (uint32_t)start; i < len; i++) {
            uint64_t ev = elems[i];
            if (ev == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
            if (ev == needle_val) {
                return is_includes ? AORTA_VAL_TRUE : (AORTA_TAG_INT32 | (uint64_t)i);
            }
            if (((int64_t)ev >> 48) == -5) {
                const uint8_t *ep = NULL;
                uint32_t elen2 = 0;
                if (!aorta_str_load_ascii(ctx, (uint32_t)ev, &ep, &elen2)) return AORTA_VAL_HOLE;
                if (elen2 == nlen && (nlen == 0U || memcmp(ep, np, (size_t)nlen) == 0)) {
                    return is_includes ? AORTA_VAL_TRUE : (AORTA_TAG_INT32 | (uint64_t)i);
                }
            }
        }
        return is_includes ? AORTA_VAL_FALSE : (AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1);
    }
    if (ntag == -7) {
        // int32 needle: check exact bit match, bail only if an element is f64 (might equal int32 e.g. 0.0 == -0.0)
        for (uint32_t i = (uint32_t)start; i < len; i++) {
            uint64_t ev = elems[i];
            if (ev == needle_val) {
                return is_includes ? AORTA_VAL_TRUE : (AORTA_TAG_INT32 | (uint64_t)i);
            }
            if (ev == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
            int64_t etag = (int64_t)ev >> 48;
            if (etag < -7 || etag > -2) return AORTA_VAL_HOLE;
        }
        return is_includes ? AORTA_VAL_FALSE : (AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1);
    }
    // Special (undefined/null/bool), object, symbol: exact 64-bit equality (handle hole -> bail)
    for (uint32_t i = (uint32_t)start; i < len; i++) {
        uint64_t ev = elems[i];
        if (ev == needle_val) {
            return is_includes ? AORTA_VAL_TRUE : (AORTA_TAG_INT32 | (uint64_t)i);
        }
        if (ev == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
    }
    return is_includes ? AORTA_VAL_FALSE : (AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1);
}

static AORTA_NOINLINE uint64_t aorta_jit_map_get_has_c(
    AortaBaselineCtxC *ctx,
    uint64_t fn_id_and_argc,
    uint64_t this_val,
    const uint64_t *args
) {
    uint32_t fn_id = (uint32_t)(fn_id_and_argc & 0xFFFFFFFFULL);
    uint32_t argc = (uint32_t)(fn_id_and_argc >> 32);
    if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t oid = (uint32_t)this_val;
    if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaObjCellC *cell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
    uint32_t kind = cell->flags & AORTA_CELL_KIND_MASK;
    if ((cell->flags & AORTA_CELL_FLAG_ALIVE) == 0U) return AORTA_VAL_HOLE;
    if (kind != AORTA_CELL_KIND_MAP && kind != AORTA_CELL_KIND_WEAKMAP) return AORTA_VAL_HOLE;
    uint32_t mid = cell->aux;
    if (mid >= ctx->map_hot_len || ctx->map_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaMapHotC *mh = &((const AortaMapHotC *)(uintptr_t)ctx->map_hot_ptr)[mid];
    uint64_t raw_k = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
    if (kind == AORTA_CELL_KIND_WEAKMAP && ((int64_t)raw_k >> 48) != -4) return AORTA_VAL_HOLE;
    if (mh->size == 0U || mh->mask == 0xFFFFFFFFU) {
        return (fn_id == 344U) ? AORTA_VAL_FALSE : AORTA_VAL_UNDEFINED;
    }
    if (mh->buckets_ptr == 0ULL || mh->entries_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint64_t nk = aorta_svz_norm_key(raw_k);
    uint32_t h32 = 0U;
    if (!aorta_svz_hash_c(ctx, nk, &h32)) return AORTA_VAL_HOLE;
    uint32_t mask = mh->mask;
    const uint32_t *buckets = (const uint32_t *)(uintptr_t)mh->buckets_ptr;
    const AortaMapEntryC *entries = (const AortaMapEntryC *)(uintptr_t)mh->entries_ptr;
    uint32_t slot = h32 & mask;
    for (;;) {
        uint32_t b = buckets[slot];
        if (b == AORTA_MAP_BUCKET_EMPTY) {
            return (fn_id == 344U) ? AORTA_VAL_FALSE : AORTA_VAL_UNDEFINED;
        }
        if (b != AORTA_MAP_BUCKET_TOMB) {
            int eq = aorta_svz_key_eq_c(ctx, entries[b].key, nk);
            if (eq < 0) return AORTA_VAL_HOLE;
            if (eq > 0) {
                return (fn_id == 344U) ? AORTA_VAL_TRUE : entries[b].value;
            }
        }
        slot = (slot + 1U) & mask;
    }
}

static AORTA_NOINLINE uint64_t aorta_jit_set_has_c(
    AortaBaselineCtxC *ctx,
    uint64_t fn_id_and_argc,
    uint64_t this_val,
    const uint64_t *args
) {
    uint32_t argc = (uint32_t)(fn_id_and_argc >> 32);
    if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t oid = (uint32_t)this_val;
    if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaObjCellC *cell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
    uint32_t kind = cell->flags & AORTA_CELL_KIND_MASK;
    if ((cell->flags & AORTA_CELL_FLAG_ALIVE) == 0U) return AORTA_VAL_HOLE;
    if (kind != AORTA_CELL_KIND_SET && kind != AORTA_CELL_KIND_WEAKSET) return AORTA_VAL_HOLE;
    uint32_t sid = cell->aux;
    if (sid >= ctx->set_hot_len || ctx->set_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaSetHotC *sh = &((const AortaSetHotC *)(uintptr_t)ctx->set_hot_ptr)[sid];
    uint64_t raw_v = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
    if (kind == AORTA_CELL_KIND_WEAKSET && ((int64_t)raw_v >> 48) != -4) return AORTA_VAL_HOLE;
    if (sh->size == 0U || sh->mask == 0xFFFFFFFFU) return AORTA_VAL_FALSE;
    if (sh->buckets_ptr == 0ULL || sh->entries_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint64_t nv = aorta_svz_norm_key(raw_v);
    uint32_t h32 = 0U;
    if (!aorta_svz_hash_c(ctx, nv, &h32)) return AORTA_VAL_HOLE;
    uint32_t mask = sh->mask;
    const uint32_t *buckets = (const uint32_t *)(uintptr_t)sh->buckets_ptr;
    const uint64_t *entries = (const uint64_t *)(uintptr_t)sh->entries_ptr;
    uint32_t slot = h32 & mask;
    for (;;) {
        uint32_t b = buckets[slot];
        if (b == AORTA_MAP_BUCKET_EMPTY) return AORTA_VAL_FALSE;
        if (b != AORTA_MAP_BUCKET_TOMB) {
            int eq = aorta_svz_key_eq_c(ctx, entries[b], nv);
            if (eq < 0) return AORTA_VAL_HOLE;
            if (eq > 0) return AORTA_VAL_TRUE;
        }
        slot = (slot + 1U) & mask;
    }
}

static AORTA_NOINLINE uint64_t aorta_jit_map_set_c(
    AortaBaselineCtxC *ctx,
    uint32_t argc,
    uint64_t this_val,
    const uint64_t *args
) {
    if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t oid = (uint32_t)this_val;
    if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    AortaObjCellC *cell = &((AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
    uint32_t fl = cell->flags;
    uint32_t kind = fl & AORTA_CELL_KIND_MASK;
    if ((fl & AORTA_CELL_FLAG_ALIVE) == 0U) return AORTA_VAL_HOLE;
    if (kind != AORTA_CELL_KIND_MAP && kind != AORTA_CELL_KIND_WEAKMAP) return AORTA_VAL_HOLE;
    uint32_t mid = cell->aux;
    if (mid >= ctx->map_hot_len || ctx->map_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
    AortaMapHotC *mh = &((AortaMapHotC *)(uintptr_t)ctx->map_hot_ptr)[mid];
    uint32_t mask = mh->mask;
    if (mask == 0xFFFFFFFFU || mh->buckets_ptr == 0ULL || mh->entries_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint64_t raw_k = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
    if (kind == AORTA_CELL_KIND_WEAKMAP && ((int64_t)raw_k >> 48) != -4) return AORTA_VAL_HOLE;
    uint64_t val = (argc >= 2U) ? args[1] : AORTA_VAL_UNDEFINED;
    uint64_t nk = aorta_svz_norm_key(raw_k);
    uint32_t h32 = 0U;
    if (!aorta_svz_hash_c(ctx, nk, &h32)) return AORTA_VAL_HOLE;
    uint32_t *buckets = (uint32_t *)(uintptr_t)mh->buckets_ptr;
    AortaMapEntryC *entries = (AortaMapEntryC *)(uintptr_t)mh->entries_ptr;
    uint32_t slot = h32 & mask;
    uint32_t empty_slot = 0U;
    int saw_tomb = 0;
    for (;;) {
        uint32_t b = buckets[slot];
        if (b == AORTA_MAP_BUCKET_EMPTY) {
            empty_slot = slot;
            break;
        }
        if (b == AORTA_MAP_BUCKET_TOMB) {
            saw_tomb = 1;
        } else {
            int eq = aorta_svz_key_eq_c(ctx, entries[b].key, nk);
            if (eq < 0) return AORTA_VAL_HOLE;
            if (eq > 0) {
                entries[b].value = val;
                aorta_jit_wb_obj(ctx, cell, oid, val);
                return this_val;
            }
        }
        slot = (slot + 1U) & mask;
    }
    uint32_t sz = mh->size;
    uint32_t elen = mh->entries_len;
    if (saw_tomb || elen != sz || elen >= mh->entries_cap) return AORTA_VAL_HOLE;
    if (((uint64_t)(sz + 1U) * 4ULL) > ((uint64_t)(mask + 1U) * 3ULL)) return AORTA_VAL_HOLE;
    uint32_t tagged = oid | 0x80000000U;
    if (ctx->nursery_log_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint32_t *nlog = (uint32_t *)(uintptr_t)ctx->nursery_log_ptr;
    if (ctx->nursery_log_len == 0U || nlog[ctx->nursery_log_len - 1U] != tagged) {
        if (ctx->nursery_log_len >= ctx->nursery_alloc_cap) return AORTA_VAL_HOLE;
        nlog[ctx->nursery_log_len++] = tagged;
    }
    entries[elen].key = nk;
    entries[elen].value = val;
    entries[elen].deleted = 0U;
    buckets[empty_slot] = elen;
    mh->entries_len = elen + 1U;
    mh->size = sz + 1U;
    aorta_jit_wb_obj(ctx, cell, oid, nk);
    aorta_jit_wb_obj(ctx, cell, oid, val);
    return this_val;
}

static AORTA_NOINLINE uint64_t aorta_jit_set_add_c(
    AortaBaselineCtxC *ctx,
    uint32_t argc,
    uint64_t this_val,
    const uint64_t *args
) {
    if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t oid = (uint32_t)this_val;
    if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    AortaObjCellC *cell = &((AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
    uint32_t fl = cell->flags;
    uint32_t kind = fl & AORTA_CELL_KIND_MASK;
    if ((fl & AORTA_CELL_FLAG_ALIVE) == 0U) return AORTA_VAL_HOLE;
    if (kind != AORTA_CELL_KIND_SET && kind != AORTA_CELL_KIND_WEAKSET) return AORTA_VAL_HOLE;
    uint32_t sid = cell->aux;
    if (sid >= ctx->set_hot_len || ctx->set_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
    AortaSetHotC *sh = &((AortaSetHotC *)(uintptr_t)ctx->set_hot_ptr)[sid];
    uint32_t mask = sh->mask;
    if (mask == 0xFFFFFFFFU || sh->buckets_ptr == 0ULL || sh->entries_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint64_t raw_v = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
    if (kind == AORTA_CELL_KIND_WEAKSET && ((int64_t)raw_v >> 48) != -4) return AORTA_VAL_HOLE;
    uint64_t nv = aorta_svz_norm_key(raw_v);
    uint32_t h32 = 0U;
    if (!aorta_svz_hash_c(ctx, nv, &h32)) return AORTA_VAL_HOLE;
    uint32_t *buckets = (uint32_t *)(uintptr_t)sh->buckets_ptr;
    uint64_t *entries = (uint64_t *)(uintptr_t)sh->entries_ptr;
    uint32_t slot = h32 & mask;
    uint32_t empty_slot = 0U;
    int saw_tomb = 0;
    for (;;) {
        uint32_t b = buckets[slot];
        if (b == AORTA_MAP_BUCKET_EMPTY) {
            empty_slot = slot;
            break;
        }
        if (b == AORTA_MAP_BUCKET_TOMB) {
            saw_tomb = 1;
        } else {
            int eq = aorta_svz_key_eq_c(ctx, entries[b], nv);
            if (eq < 0) return AORTA_VAL_HOLE;
            if (eq > 0) return this_val;
        }
        slot = (slot + 1U) & mask;
    }
    uint32_t sz = sh->size;
    uint32_t elen = sh->entries_len;
    if (saw_tomb || elen != sz || elen >= sh->entries_cap) return AORTA_VAL_HOLE;
    if (((uint64_t)(sz + 1U) * 4ULL) > ((uint64_t)(mask + 1U) * 3ULL)) return AORTA_VAL_HOLE;
    uint32_t tagged = oid | 0x80000000U;
    if (ctx->nursery_log_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint32_t *nlog = (uint32_t *)(uintptr_t)ctx->nursery_log_ptr;
    if (ctx->nursery_log_len == 0U || nlog[ctx->nursery_log_len - 1U] != tagged) {
        if (ctx->nursery_log_len >= ctx->nursery_alloc_cap) return AORTA_VAL_HOLE;
        nlog[ctx->nursery_log_len++] = tagged;
    }
    entries[elen] = nv;
    buckets[empty_slot] = elen;
    sh->entries_len = elen + 1U;
    sh->size = sz + 1U;
    aorta_jit_wb_obj(ctx, cell, oid, nv);
    return this_val;
}

static AORTA_NOINLINE uint64_t aorta_jit_arr_slice_c(
    AortaBaselineCtxC *ctx,
    uint32_t argc,
    uint64_t this_val,
    const uint64_t *args
) {
    if (((int64_t)this_val >> 48) != -4 || argc > 2U) return AORTA_VAL_HOLE;
    // Require arr_elem_clean (bit 0) AND Blood-verified default Array[Symbol.species] / Array.prototype.constructor (bit 2).
    if ((ctx->arr_elem_clean & 5U) != 5U || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint32_t oid = (uint32_t)this_val;
    if ((uint64_t)oid >= ctx->cells_len || (uint64_t)ctx->array_proto_oid >= ctx->cells_len) {
        return AORTA_VAL_HOLE;
    }
    const AortaObjCellC *cells = (const AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    const AortaObjCellC *cell = &cells[oid];
    if (cell->shape_id != ctx->shape_root_array
        || (cell->flags & AORTA_CELL_INLINE_LEN_MASK) != 0U
        || (cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_ARRAY)
        || (cell->flags & AORTA_CELL_ELEM_KIND_MASK) == AORTA_CELL_ELEM_KIND_HOLEY) {
        return AORTA_VAL_HOLE;
    }
    const uint64_t *elems = NULL;
    uint32_t elen = 0U;
    if (!aorta_cell_elems_ro(ctx, cell, &elems, &elen) || cell->aux != elen) {
        return AORTA_VAL_HOLE;
    }
    // Live slot check catches in-place zero-yield JIT writes to Array.prototype.constructor (slot 0 is ALWAYS inline!).
    const AortaObjCellC *ap_cell = &cells[ctx->array_proto_oid];
    uint64_t ctor_val = 0ULL;
    if ((ap_cell->flags & AORTA_CELL_FLAG_ALIVE) == 0U
        || aorta_cell_proto(ctx, ap_cell) != ctx->object_proto_oid
        || !aorta_cell_slot_ro(ctx, ap_cell, 0U, &ctor_val)) {
        return AORTA_VAL_HOLE;
    }
    if (((int64_t)ctor_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t ctor_oid = (uint32_t)ctor_val;
    if ((uint64_t)ctor_oid >= ctx->cells_len) return AORTA_VAL_HOLE;
    const AortaObjCellC *ccell = &cells[ctor_oid];
    if ((ccell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_NATIVE_FN)
        || ccell->fast_id != 170U) {
        return AORTA_VAL_HOLE;
    }
    int64_t len = (int64_t)cell->aux;
    int64_t k = 0;
    if (argc >= 1U && args[0] != AORTA_VAL_UNDEFINED) {
        int64_t s = 0;
        if (!aorta_val_to_int_index(args[0], &s)) return AORTA_VAL_HOLE;
        k = (s < 0) ? (len + s) : s;
        if (k < 0) k = 0;
        if (k > len) k = len;
    }
    int64_t fin = len;
    if (argc == 2U && args[1] != AORTA_VAL_UNDEFINED) {
        int64_t e = 0;
        if (!aorta_val_to_int_index(args[1], &e)) return AORTA_VAL_HOLE;
        fin = (e < 0) ? (len + e) : e;
        if (fin < 0) fin = 0;
        if (fin > len) fin = len;
    }
    uint32_t count = (fin > k) ? (uint32_t)(fin - k) : 0U;
    if (count > 64U) return AORTA_VAL_HOLE;
    if (count > 0U && elems == NULL) return AORTA_VAL_HOLE;
    const uint64_t *src = (count > 0U) ? (elems + (uint32_t)k) : NULL;
    for (uint32_t i = 0U; i < count; i++) {
        if (src[i] == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
    }
    return aorta_jit_alloc_fast(ctx, 1ULL, (uint64_t)count, src);
}

static AORTA_NOINLINE uint64_t aorta_jit_date_to_iso_c(
    AortaBaselineCtxC *ctx,
    uint64_t this_val
) {
    if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
    if (ctx->str_nursery_free_len == 0U || ctx->str_nursery_log_len >= ctx->str_nursery_log_cap
        || ctx->str_nursery_free_ptr == 0ULL || ctx->str_nursery_log_ptr == 0ULL
        || ctx->cells_ptr == 0ULL || ctx->str_hot_ptr == 0ULL || ctx->dates_ptr == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    uint32_t doid = (uint32_t)this_val;
    if ((uint64_t)doid >= ctx->cells_len) return AORTA_VAL_HOLE;
    const AortaObjCellC *dcell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[doid];
    if ((dcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
        != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_DATE)) {
        return AORTA_VAL_HOLE;
    }
    uint32_t did = dcell->aux;
    if (did >= ctx->dates_len) return AORTA_VAL_HOLE;
    double t = ((const double *)(uintptr_t)ctx->dates_ptr)[did];
    if (!(t >= 0.0 && t <= 8640000000000000.0)) return AORTA_VAL_HOLE;
    uint64_t total_ms = (uint64_t)t;
    uint64_t total_sec = total_ms / 1000ULL;
    uint64_t ms = total_ms - total_sec * 1000ULL;
    uint64_t d_all = total_sec / 86400ULL;
    uint64_t sec_day = total_sec - d_all * 86400ULL;
    uint64_t hh = sec_day / 3600ULL;
    uint64_t rem_s = sec_day - hh * 3600ULL;
    uint64_t mm = rem_s / 60ULL;
    uint64_t ss = rem_s - mm * 60ULL;
    uint64_t z = d_all + 719468ULL;
    uint64_t era = z / 146097ULL;
    uint64_t doe = z - era * 146097ULL;
    uint64_t yoe = (doe - doe / 1460ULL + doe / 36524ULL - doe / 146096ULL) / 365ULL;
    uint64_t y0 = yoe + era * 400ULL;
    uint64_t doy = doe - (365ULL * yoe + yoe / 4ULL - yoe / 100ULL);
    uint64_t mp = (5ULL * doy + 2ULL) / 153ULL;
    uint64_t d = doy - (153ULL * mp + 2ULL) / 5ULL + 1ULL;
    uint64_t m = (mp < 10ULL) ? (mp + 3ULL) : (mp - 9ULL);
    uint64_t y = (m <= 2ULL) ? (y0 + 1ULL) : y0;
    if (y > 9999ULL) return AORTA_VAL_HOLE;
    uint32_t nsid = ((const uint32_t *)(uintptr_t)ctx->str_nursery_free_ptr)[ctx->str_nursery_free_len - 1U];
    if ((uint64_t)nsid >= ctx->str_hot_len) return AORTA_VAL_HOLE;
    ctx->str_nursery_free_len -= 1U;
    AortaStrNurseryEntryC *ent = &((AortaStrNurseryEntryC *)(uintptr_t)ctx->str_nursery_log_ptr)[ctx->str_nursery_log_len++];
    ent->sid = nsid;
    ent->parent_sid = 0U;
    ent->off = 0U;
    ent->len = 24U;
    ent->kind = AORTA_STR_NURSERY_INLINE_ASCII;
    static const char d2[201] =
        "0001020304050607080910111213141516171819202122232425262728293031323334353637383940414243444546474849"
        "5051525354555657585960616263646566676869707172737475767778798081828384858687888990919293949596979899";
    uint8_t *b = ent->buf;
    uint64_t yhi = (y / 100ULL) * 2ULL;
    uint64_t ylo = (y - (y / 100ULL) * 100ULL) * 2ULL;
    uint64_t ms_h = ms / 100ULL;
    uint64_t ms_lo = (ms - ms_h * 100ULL) * 2ULL;
    b[0] = (uint8_t)d2[yhi]; b[1] = (uint8_t)d2[yhi + 1ULL];
    b[2] = (uint8_t)d2[ylo]; b[3] = (uint8_t)d2[ylo + 1ULL];
    b[4] = '-';
    b[5] = (uint8_t)d2[m * 2ULL]; b[6] = (uint8_t)d2[m * 2ULL + 1ULL];
    b[7] = '-';
    b[8] = (uint8_t)d2[d * 2ULL]; b[9] = (uint8_t)d2[d * 2ULL + 1ULL];
    b[10] = 'T';
    b[11] = (uint8_t)d2[hh * 2ULL]; b[12] = (uint8_t)d2[hh * 2ULL + 1ULL];
    b[13] = ':';
    b[14] = (uint8_t)d2[mm * 2ULL]; b[15] = (uint8_t)d2[mm * 2ULL + 1ULL];
    b[16] = ':';
    b[17] = (uint8_t)d2[ss * 2ULL]; b[18] = (uint8_t)d2[ss * 2ULL + 1ULL];
    b[19] = '.';
    b[20] = (uint8_t)('0' + ms_h);
    b[21] = (uint8_t)d2[ms_lo]; b[22] = (uint8_t)d2[ms_lo + 1ULL];
    b[23] = 'Z';
    AortaStrHotC *nsh = &((AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[nsid];
    nsh->bytes_ptr = (uint64_t)(uintptr_t)&ent->buf[0];
    nsh->utf16_len = 24U;
    nsh->flags = 1U;
    return AORTA_TAG_STRING | (uint64_t)nsid;
}

static AORTA_NOINLINE uint64_t aorta_jit_regexp_run_c(
    AortaBaselineCtxC *ctx,
    uint32_t fn_id,
    uint32_t argc,
    uint64_t this_val,
    const uint64_t *args
) {
    if (((int64_t)this_val >> 48) != -4 || argc < 1U || ((int64_t)args[0] >> 48) != -5) return AORTA_VAL_HOLE;
    if (ctx->cells_ptr == 0ULL || ctx->str_hot_ptr == 0ULL || ctx->regexp_hot_ptr == 0ULL
        || ctx->regexp_default_shape == AORTA_NO_SHAPE
        || ctx->regexp_proto_oid == AORTA_NO_OBJ
        || ctx->regexp_proto_shape == AORTA_NO_SHAPE
        || ctx->re_jit_pool_epoch == 0U || ctx->re_jit_pool_id == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    uint32_t roid = (uint32_t)this_val;
    uint32_t sid = (uint32_t)args[0];
    if ((uint64_t)roid >= ctx->cells_len || (uint64_t)ctx->regexp_proto_oid >= ctx->cells_len
        || (uint64_t)sid >= ctx->str_hot_len) {
        return AORTA_VAL_HOLE;
    }
    AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    AortaObjCellC *rcell = &cells[roid];
    if ((rcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_REGEXP)
        || rcell->shape_id != ctx->regexp_default_shape) {
        return AORTA_VAL_HOLE;
    }
    const AortaObjCellC *rp_cell = &cells[ctx->regexp_proto_oid];
    uint64_t rp_exec = 0ULL;
    if (rp_cell->shape_id != ctx->regexp_proto_shape
        || !aorta_cell_slot_ro(ctx, rp_cell, ctx->regexp_exec_slot, &rp_exec)
        || rp_exec != ctx->regexp_exec_val) {
        return AORTA_VAL_HOLE;
    }
    uint32_t eidx = rcell->fast_id;
    if (eidx >= ctx->regexp_hot_len) return AORTA_VAL_HOLE;
    const AortaRegExpHotC *rh = &((const AortaRegExpHotC *)(uintptr_t)ctx->regexp_hot_ptr)[eidx];
    if (rh->jit_fn == 0ULL || rh->pool_epoch != ctx->re_jit_pool_epoch || rh->pool_id != ctx->re_jit_pool_id) {
        return AORTA_VAL_HOLE;
    }
    uint32_t rflags = rh->rflags;
    if ((rflags & 8U) != 0U || (rflags & 4U) == 0U) return AORTA_VAL_HOLE;
    const AortaStrHotC *sh = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
    if ((sh->flags & 1U) == 0U || sh->utf16_len == 0xFFFFFFFFU || sh->utf16_len > 0x7FFFFFFEU) {
        return AORTA_VAL_HOLE;
    }
    uint64_t slen = (uint64_t)sh->utf16_len;
    if (slen > 0ULL && sh->bytes_ptr == 0ULL) return AORTA_VAL_HOLE;
    // `RegExp.lastIndex` is slot 0 — ALWAYS inline at `rcell->s[0]` (1 cache line, zero `bf_ptr` load!).
    if (((rcell->flags & AORTA_CELL_INLINE_LEN_MASK) >> AORTA_CELL_INLINE_LEN_SHIFT) == 0U) {
        return AORTA_VAL_HOLE;
    }
    uint64_t *li_slot_ptr = &rcell->s[0];
    uint64_t li_val = li_slot_ptr[0];
    if (((int64_t)li_val >> 48) != -7) return AORTA_VAL_HOLE;
    int g_or_y = ((rflags & 3U) != 0U);
    uint64_t start = 0ULL;
    if (g_or_y) {
        int32_t li = (int32_t)(uint32_t)li_val;
        start = (li > 0) ? (uint64_t)li : 0ULL;
        if (start > slen) {
            li_slot_ptr[0] = AORTA_TAG_INT32;
            return (fn_id == 282U) ? AORTA_VAL_FALSE : AORTA_VAL_NULL;
        }
    }
    int64_t caps[2] = { -1, -1 };
    const uint8_t *in_ptr = (slen > 0ULL) ? (const uint8_t *)(uintptr_t)sh->bytes_ptr : NULL;
    int64_t rc = ((bjs_re_jit_fn_t)(uintptr_t)rh->jit_fn)(in_ptr, slen, start, caps);
    if (rc == 0) {
        if (g_or_y) li_slot_ptr[0] = AORTA_TAG_INT32;
        return (fn_id == 282U) ? AORTA_VAL_FALSE : AORTA_VAL_NULL;
    }
    if (rc == 1) {
        if (fn_id == 281U) return AORTA_VAL_HOLE;
        if (caps[0] < 0 || caps[1] < 0 || (uint64_t)caps[1] > 0x7FFFFFFFULL) return AORTA_VAL_HOLE;
        if (g_or_y) li_slot_ptr[0] = AORTA_TAG_INT32 | (uint64_t)(uint32_t)caps[1];
        ctx->re_last_match_sid = sid;
        ctx->re_last_match_start = (uint32_t)caps[0];
        ctx->re_last_match_end = (uint32_t)caps[1];
        ctx->re_last_match_eng_idx = eidx;
        return AORTA_VAL_TRUE;
    }
    return AORTA_VAL_HOLE;
}

static AORTA_NOINLINE uint64_t aorta_jit_call_native_fast_cold(
    AortaBaselineCtxC *ctx,
    uint64_t fn_id_and_argc,
    uint64_t this_val,
    const uint64_t *args
) {
    uint32_t fn_id = (uint32_t)(fn_id_and_argc & 0xFFFFFFFFULL);
    uint32_t argc = (uint32_t)(fn_id_and_argc >> 32);
    switch (fn_id) {
    case 221: { // String.fromCharCode (zero-alloc 1-arg ASCII fast path!)
        if (argc == 0U) return AORTA_TAG_STRING;
        if (argc == 1U && ctx->ascii_chars_ptr != 0) {
            if (((int64_t)args[0] >> 48) == -7) {
                uint32_t cu = (uint32_t)args[0] & 0xFFFFU;
                if (cu < 128U) return ((const uint64_t *)(uintptr_t)ctx->ascii_chars_ptr)[cu];
            }
        }
        return AORTA_VAL_HOLE;
    }
    case 227: { // String.prototype.slice
        if (((int64_t)this_val >> 48) != -5 || argc > 2U) return AORTA_VAL_HOLE;
        uint32_t sid = (uint32_t)this_val;
        if ((uint64_t)sid >= ctx->str_hot_len || ctx->str_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaStrHotC *sh = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
        if (sh->utf16_len == 0xFFFFFFFFU) return AORTA_VAL_HOLE;
        int64_t len = (int64_t)sh->utf16_len;
        int64_t from = 0;
        if (argc >= 1U && args[0] != AORTA_VAL_UNDEFINED) {
            int64_t s = 0;
            if (!aorta_val_to_int_index(args[0], &s)) return AORTA_VAL_HOLE;
            from = (s < 0) ? (len + s) : s;
            if (from < 0) from = 0;
            if (from > len) from = len;
        }
        int64_t to = len;
        if (argc == 2U && args[1] != AORTA_VAL_UNDEFINED) {
            int64_t e = 0;
            if (!aorta_val_to_int_index(args[1], &e)) return AORTA_VAL_HOLE;
            to = (e < 0) ? (len + e) : e;
            if (to < 0) to = 0;
            if (to > len) to = len;
        }
        if (from >= to) return AORTA_TAG_STRING;
        if (from == 0 && to == len) return this_val;
        if (to - from == 1 && sh->bytes_ptr != 0 && ctx->ascii_chars_ptr != 0) {
            if ((sh->flags & 1U) != 0U) {
                uint8_t b = ((const uint8_t *)(uintptr_t)sh->bytes_ptr)[(uint32_t)from];
                if (b < 128U) return ((const uint64_t *)(uintptr_t)ctx->ascii_chars_ptr)[b];
            } else if ((sh->flags & 2U) != 0U) {
                uint16_t cu = ((const uint16_t *)(uintptr_t)sh->bytes_ptr)[(uint32_t)from];
                if (cu < 128U) return ((const uint64_t *)(uintptr_t)ctx->ascii_chars_ptr)[cu];
            }
            return AORTA_VAL_HOLE;
        }
        return aorta_jit_str_nursery_slice_c(ctx, sid, sh, from, to);
    }
    case 228: { // String.prototype.substring
        if (((int64_t)this_val >> 48) != -5 || argc > 2U) return AORTA_VAL_HOLE;
        uint32_t sid = (uint32_t)this_val;
        if ((uint64_t)sid >= ctx->str_hot_len || ctx->str_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaStrHotC *sh = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
        if (sh->utf16_len == 0xFFFFFFFFU) return AORTA_VAL_HOLE;
        int64_t len = (int64_t)sh->utf16_len;
        int64_t s = 0;
        if (argc >= 1U && args[0] != AORTA_VAL_UNDEFINED) {
            if (!aorta_val_to_int_index(args[0], &s)) return AORTA_VAL_HOLE;
            if (s < 0) s = 0;
            if (s > len) s = len;
        }
        int64_t e = len;
        if (argc == 2U && args[1] != AORTA_VAL_UNDEFINED) {
            if (!aorta_val_to_int_index(args[1], &e)) return AORTA_VAL_HOLE;
            if (e < 0) e = 0;
            if (e > len) e = len;
        }
        int64_t from = (s < e) ? s : e;
        int64_t to = (s < e) ? e : s;
        if (from == to) return AORTA_TAG_STRING;
        if (from == 0 && to == len) return this_val;
        if (to - from == 1 && sh->bytes_ptr != 0 && ctx->ascii_chars_ptr != 0) {
            if ((sh->flags & 1U) != 0U) {
                uint8_t b = ((const uint8_t *)(uintptr_t)sh->bytes_ptr)[(uint32_t)from];
                if (b < 128U) return ((const uint64_t *)(uintptr_t)ctx->ascii_chars_ptr)[b];
            } else if ((sh->flags & 2U) != 0U) {
                uint16_t cu = ((const uint16_t *)(uintptr_t)sh->bytes_ptr)[(uint32_t)from];
                if (cu < 128U) return ((const uint64_t *)(uintptr_t)ctx->ascii_chars_ptr)[cu];
            }
            return AORTA_VAL_HOLE;
        }
        return aorta_jit_str_nursery_slice_c(ctx, sid, sh, from, to);
    }
    case 249: { // String.prototype.at
        if (((int64_t)this_val >> 48) != -5) return AORTA_VAL_HOLE;
        uint32_t sid = (uint32_t)this_val;
        if ((uint64_t)sid >= ctx->str_hot_len || ctx->str_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaStrHotC *sh = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
        if ((sh->flags & 3U) == 0U || ctx->ascii_chars_ptr == 0) return AORTA_VAL_HOLE;
        int64_t idx = 0;
        if (argc >= 1U && args[0] != AORTA_VAL_UNDEFINED) {
            if (!aorta_val_to_int_index(args[0], &idx)) return AORTA_VAL_HOLE;
        }
        int64_t k = (idx < 0) ? ((int64_t)sh->utf16_len + idx) : idx;
        if (k < 0 || (uint64_t)k >= (uint64_t)sh->utf16_len) return AORTA_VAL_UNDEFINED;
        if (sh->bytes_ptr == 0) return AORTA_VAL_HOLE;
        uint32_t cu = ((sh->flags & 1U) != 0U)
            ? (uint32_t)((const uint8_t *)(uintptr_t)sh->bytes_ptr)[(uint32_t)k]
            : (uint32_t)((const uint16_t *)(uintptr_t)sh->bytes_ptr)[(uint32_t)k];
        if (cu < 128U) return ((const uint64_t *)(uintptr_t)ctx->ascii_chars_ptr)[cu];
        return AORTA_VAL_HOLE;
    }
    case 230: // String.prototype.indexOf
    case 232: // String.prototype.includes
    case 233: // String.prototype.startsWith
    case 234: { // String.prototype.endsWith
        if (argc < 1U || argc > 2U) return AORTA_VAL_HOLE;
        if (((int64_t)this_val >> 48) != -5 || ((int64_t)args[0] >> 48) != -5) return AORTA_VAL_HOLE;
        int has_pos = (argc == 2U && args[1] != AORTA_VAL_UNDEFINED) ? 1 : 0;
        int32_t pos = 0;
        if (has_pos) {
            int64_t pos64 = 0;
            if (!aorta_val_to_int_index(args[1], &pos64)) return AORTA_VAL_HOLE;
            pos = (int32_t)pos64;
        }
        if (fn_id == 230U) return aorta_jit_str_index_of(ctx, (uint32_t)this_val, (uint32_t)args[0], pos);
        if (fn_id == 232U) return aorta_jit_str_includes(ctx, (uint32_t)this_val, (uint32_t)args[0], pos);
        if (fn_id == 233U) return aorta_jit_str_starts_with(ctx, (uint32_t)this_val, (uint32_t)args[0], pos);
        return aorta_jit_str_ends_with(ctx, (uint32_t)this_val, (uint32_t)args[0], has_pos, pos);
    }
    case 231: { // String.prototype.lastIndexOf
        if (argc < 1U || argc > 2U) return AORTA_VAL_HOLE;
        if (((int64_t)this_val >> 48) != -5 || ((int64_t)args[0] >> 48) != -5) return AORTA_VAL_HOLE;
        uint32_t start = 0xFFFFFFFFU;
        if (argc == 2U && args[1] != AORTA_VAL_UNDEFINED) {
            uint64_t pv = args[1];
            int64_t ptag = (int64_t)pv >> 48;
            if (ptag == -7) {
                int32_t pi = (int32_t)(uint32_t)pv;
                start = (pi <= 0) ? 0U : (uint32_t)pi;
            } else if (ptag < -7 || ptag > -2) {
                double d = 0.0;
                memcpy(&d, &pv, sizeof(d));
                if (!isnan(d)) {
                    if (d <= 0.0) start = 0U;
                    else if (isinf(d) || d >= 2147483647.0) start = 0xFFFFFFFFU;
                    else start = (uint32_t)trunc(d);
                }
            } else if (pv == AORTA_VAL_NULL || pv == AORTA_VAL_FALSE) {
                start = 0U;
            } else if (pv == AORTA_VAL_TRUE) {
                start = 1U;
            } else {
                return AORTA_VAL_HOLE;
            }
        }
        return aorta_jit_str_last_index_of(ctx, (uint32_t)this_val, (uint32_t)args[0], start);
    }
    case 176: { // Array.prototype.shift
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        if ((ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
        AortaObjCellC *cell = &((AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
        uint32_t fl = cell->flags;
        if (cell->shape_id != ctx->shape_root_array
            || (fl & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_ARRAY)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t len = cell->aux;
        if (len == 0U) return AORTA_VAL_UNDEFINED;
        uint32_t bid = cell->bf_id;
        if (bid == AORTA_NO_BF) return AORTA_VAL_HOLE;
        if ((bid & AORTA_BF_LARGE_FLAG) != 0U) {
            uint32_t lidx = bid & 0x7FFFFFFFU;
            if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL
                || ctx->nursery_log_len >= ctx->nursery_alloc_cap || ctx->nursery_log_ptr == 0ULL) {
                return AORTA_VAL_HOLE;
            }
            AortaLargeBfHdrC *lh = &((AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
            if (len != lh->elems_len || lh->elems_ptr == 0ULL) return AORTA_VAL_HOLE;
            uint64_t *elems = (uint64_t *)(uintptr_t)lh->elems_ptr;
            uint64_t first = elems[0];
            if (first == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
            if (len > 1U) {
                memmove(elems, elems + 1, (size_t)(len - 1U) * sizeof(uint64_t));
            }
            lh->elems_len = len - 1U;
            cell->aux = len - 1U;
            ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0xC0000000U | oid;
            return first;
        }
        if (cell->bf_ptr == 0ULL) return AORTA_VAL_HOLE;
        uint64_t *hdr_p = (uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
        uint64_t hdr = *hdr_p;
        if (len != aorta_bf_hdr_elems_len(hdr)) return AORTA_VAL_HOLE;
        uint64_t *elems = ((uint64_t *)(uintptr_t)cell->bf_ptr) + aorta_bf_hdr_slots_cap(hdr);
        uint64_t first = elems[0];
        if (first == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
        if (len > 1U) {
            memmove(elems, elems + 1, (size_t)(len - 1U) * sizeof(uint64_t));
        }
        *hdr_p = aorta_bf_hdr_pack(aorta_bf_hdr_slots_len(hdr), aorta_bf_hdr_slots_cap(hdr), len - 1U, aorta_bf_hdr_elems_cap(hdr));
        cell->aux = len - 1U;
        return first;
    }
    case 177: { // Array.prototype.unshift
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        if ((ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
        AortaObjCellC *cell = &((AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
        uint32_t fl = cell->flags;
        if (cell->shape_id != ctx->shape_root_array
            || (fl & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_ARRAY)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t len = cell->aux;
        if (argc == 0U) {
            if (len > 0x7FFFFFFFU) return AORTA_VAL_HOLE;
            return AORTA_TAG_INT32 | (uint64_t)len;
        }
        uint64_t new_len = (uint64_t)len + (uint64_t)argc;
        if (new_len > 0x7FFFFFFFULL) return AORTA_VAL_HOLE;
        uint32_t bid = cell->bf_id;
        if (bid != AORTA_NO_BF && (bid & AORTA_BF_LARGE_FLAG) != 0U) {
            uint32_t lidx = bid & 0x7FFFFFFFU;
            if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL
                || ctx->nursery_log_len >= ctx->nursery_alloc_cap || ctx->nursery_log_ptr == 0ULL) {
                return AORTA_VAL_HOLE;
            }
            AortaLargeBfHdrC *lh = &((AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
            if (len != lh->elems_len || new_len > (uint64_t)lh->elems_cap || lh->elems_ptr == 0ULL) {
                return AORTA_VAL_HOLE;
            }
            uint64_t *elems = (uint64_t *)(uintptr_t)lh->elems_ptr;
            if (len > 0U) {
                memmove(elems + argc, elems, (size_t)len * sizeof(uint64_t));
            }
            uint32_t new_fl = cell->flags;
            for (uint32_t i = 0; i < argc; i++) {
                uint64_t av = args[i];
                elems[i] = av;
                new_fl = aorta_widen_elem_kind_flags(new_fl, av);
                aorta_jit_wb_obj(ctx, cell, oid, av);
            }
            if ((new_fl & AORTA_CELL_ELEM_KIND_MASK) != (cell->flags & AORTA_CELL_ELEM_KIND_MASK)) {
                cell->flags = (cell->flags & ~AORTA_CELL_ELEM_KIND_MASK) | (new_fl & AORTA_CELL_ELEM_KIND_MASK);
            }
            lh->elems_len = (uint32_t)new_len;
            cell->aux = (uint32_t)new_len;
            ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0xC0000000U | oid;
            return AORTA_TAG_INT32 | new_len;
        }
        uint32_t slen = 0U, scap = 0U, ecap = 0U;
        uint64_t *old_base = NULL;
        if (bid != AORTA_NO_BF) {
            if (cell->bf_ptr == 0ULL) return AORTA_VAL_HOLE;
            uint64_t *hdr_p = (uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
            uint64_t hdr = *hdr_p;
            if (len != aorta_bf_hdr_elems_len(hdr)) return AORTA_VAL_HOLE;
            slen = aorta_bf_hdr_slots_len(hdr);
            scap = aorta_bf_hdr_slots_cap(hdr);
            ecap = aorta_bf_hdr_elems_cap(hdr);
            old_base = (uint64_t *)(uintptr_t)cell->bf_ptr;
            if (new_len <= (uint64_t)ecap) {
                uint64_t *elems = old_base + scap;
                if (len > 0U) {
                    memmove(elems + argc, elems, (size_t)len * sizeof(uint64_t));
                }
                uint32_t new_fl = cell->flags;
                for (uint32_t i = 0; i < argc; i++) {
                    uint64_t av = args[i];
                    elems[i] = av;
                    new_fl = aorta_widen_elem_kind_flags(new_fl, av);
                    aorta_jit_wb_obj(ctx, cell, oid, av);
                }
                if ((new_fl & AORTA_CELL_ELEM_KIND_MASK) != (cell->flags & AORTA_CELL_ELEM_KIND_MASK)) {
                    cell->flags = (cell->flags & ~AORTA_CELL_ELEM_KIND_MASK) | (new_fl & AORTA_CELL_ELEM_KIND_MASK);
                }
                *hdr_p = aorta_bf_hdr_pack(slen, scap, (uint32_t)new_len, ecap);
                cell->aux = (uint32_t)new_len;
                return AORTA_TAG_INT32 | new_len;
            }
        } else if (len != 0U) {
            return AORTA_VAL_HOLE;
        }
        // Slab growth for unshift (<= 256 words total)
        uint64_t need64 = (uint64_t)scap + new_len;
        if (need64 > (uint64_t)AORTA_BF_SLAB_MAX_DATA_WORDS) return AORTA_VAL_HOLE;
        int is_young = ((cell->flags & AORTA_CELL_FLAG_OLD) == 0U);
        int old_in_nursery = ((cell->flags & AORTA_CELL_FLAG_NURSERY_BF) != 0U);
        if (bid != AORTA_NO_BF && !old_in_nursery && (ctx->bf_retired_len >= ctx->bf_retired_cap || ctx->bf_retired_ptr == 0ULL)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t new_bid = AORTA_NO_BF;
        uint64_t new_bptr = 0ULL;
        uint32_t ok_bf = is_young
            ? aorta_bf_slab_alloc_nursery(ctx, (uint32_t)need64, slen, scap, (uint32_t)new_len, 0xFFFFU, &new_bid, &new_bptr)
            : aorta_bf_slab_alloc(ctx, (uint32_t)need64, slen, scap, (uint32_t)new_len, 0xFFFFU, &new_bid, &new_bptr);
        if (ok_bf == 0U) {
            return AORTA_VAL_HOLE;
        }
        uint64_t *new_base = (uint64_t *)(uintptr_t)new_bptr;
        if (slen > 0U && old_base != NULL) {
            memcpy(new_base, old_base, (size_t)slen * sizeof(uint64_t));
        }
        uint64_t *new_elems = new_base + scap;
        if (len > 0U && old_base != NULL) {
            memcpy(new_elems + argc, old_base + scap, (size_t)len * sizeof(uint64_t));
        }
        uint32_t new_fl = cell->flags;
        for (uint32_t i = 0; i < argc; i++) {
            uint64_t av = args[i];
            new_elems[i] = av;
            new_fl = aorta_widen_elem_kind_flags(new_fl, av);
            aorta_jit_wb_obj(ctx, cell, oid, av);
        }
        if (bid != AORTA_NO_BF && !old_in_nursery) {
            ((uint32_t *)(uintptr_t)ctx->bf_retired_ptr)[ctx->bf_retired_len++] = bid;
        }
        cell->flags = (cell->flags & ~(AORTA_CELL_ELEM_KIND_MASK | AORTA_CELL_FLAG_NURSERY_BF))
            | (new_fl & AORTA_CELL_ELEM_KIND_MASK)
            | AORTA_CELL_FLAG_HAS_BF
            | (is_young ? AORTA_CELL_FLAG_NURSERY_BF : 0U);
        cell->bf_id = new_bid;
        cell->bf_ptr = new_bptr;
        cell->aux = (uint32_t)new_len;
        return AORTA_TAG_INT32 | new_len;
    }
    case 178: // Array.prototype.slice
        return aorta_jit_arr_slice_c(ctx, argc, this_val, args);
    case 184: // Array.prototype.indexOf
    case 186: { // Array.prototype.includes
        if (((int64_t)this_val >> 48) != -4 || argc > 2U) return AORTA_VAL_HOLE;
        uint64_t needle = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
        int32_t from = 0;
        if (argc == 2U && args[1] != AORTA_VAL_UNDEFINED) {
            int64_t from64 = 0;
            if (!aorta_val_to_int_index(args[1], &from64)) return AORTA_VAL_HOLE;
            from = (int32_t)from64;
        }
        int64_t fam = (int64_t)((uint64_t)(uint32_t)from | ((fn_id == 186U) ? (1ULL << 32) : 0ULL));
        return aorta_jit_arr_index_of(ctx, (uint32_t)this_val, needle, fam);
    }
    case 200: { // Array.prototype.at
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaObjCellC *cell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
        if (cell->shape_id != ctx->shape_root_array
            || (cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_ARRAY)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t len = cell->aux;
        const uint64_t *elems = NULL;
        uint32_t elen = 0U;
        if (!aorta_cell_elems_ro(ctx, cell, &elems, &elen) || len != elen) return AORTA_VAL_HOLE;
        int64_t idx = 0;
        if (argc >= 1U && args[0] != AORTA_VAL_UNDEFINED) {
            if (!aorta_val_to_int_index(args[0], &idx)) return AORTA_VAL_HOLE;
        }
        int64_t k = (idx < 0) ? ((int64_t)len + idx) : idx;
        if (k < 0 || (uint64_t)k >= (uint64_t)len) return AORTA_VAL_UNDEFINED;
        if (elems == NULL) return AORTA_VAL_HOLE;
        return elems[(uint32_t)k];
    }
    case 343: // Map/WeakMap.prototype.set
        return aorta_jit_map_set_c(ctx, argc, this_val, args);
    case 353: // Set/WeakSet.prototype.add
        return aorta_jit_set_add_c(ctx, argc, this_val, args);
    case 88: // Number.isInteger
    case 89: { // Number.isSafeInteger
        if (argc == 0U) return AORTA_VAL_FALSE;
        uint64_t v = args[0];
        int64_t tag = (int64_t)v >> 48;
        if (tag == -7) return AORTA_VAL_TRUE;
        if (tag >= -6 && tag <= -2) return AORTA_VAL_FALSE;
        double d = 0.0;
        memcpy(&d, &v, sizeof(d));
        if (!isfinite(d) || trunc(d) != d) return AORTA_VAL_FALSE;
        if (fn_id == 89U && fabs(d) > 9007199254740991.0) return AORTA_VAL_FALSE;
        return AORTA_VAL_TRUE;
    }
    case 133: { // Math.round
        if (argc == 0U) return AORTA_CANON_NAN;
        uint64_t v = args[0];
        if (((int64_t)v >> 48) == -7) return v;
        double d = 0.0;
        if (!aorta_val_as_num(v, &d)) return AORTA_VAL_HOLE;
        if (isnan(d)) return AORTA_CANON_NAN;
        if (isinf(d) || d == 0.0) return v;
        if (d > -0.5 && d < 0.0) return 0x8000000000000000ULL;
        if (d >= 4503599627370496.0 || d <= -4503599627370496.0) return aorta_box_f64(d);
        double f = floor(d);
        double r = (d - f >= 0.5) ? (f + 1.0) : f;
        if (r == 0.0 && d < 0.0) return 0x8000000000000000ULL;
        return aorta_box_f64(r);
    }
    case 138: { // Math.pow
        if (argc == 0U) return AORTA_CANON_NAN;
        double a = 0.0, b = 0.0;
        if (argc == 1U) {
            int64_t t0 = (int64_t)args[0] >> 48;
            if (t0 == -7 || t0 < -7 || t0 > -2 || (t0 == -6 && args[0] != AORTA_VAL_HOLE)) {
                return AORTA_CANON_NAN;
            }
            return AORTA_VAL_HOLE;
        }
        if (!aorta_val_as_num(args[0], &a) || !aorta_val_as_num(args[1], &b)) return AORTA_VAL_HOLE;
        return aorta_box_f64(aorta_jit_math_pow(a, b));
    }
    case 201: // Array.prototype.keys
    case 202: // Array.prototype.values
    case 203: // Array.prototype.entries
    case 348: // Map.prototype.keys
    case 349: // Map.prototype.values
    case 350: // Map.prototype.entries
    case 358: // Set.prototype.values
    case 359: { // Set.prototype.entries
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        if (ctx->nursery_oid_cur >= ctx->nursery_oid_end || ctx->cells_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        int needs_iter_log = (fn_id >= 348U);
        if (needs_iter_log && (ctx->nursery_log_len >= ctx->nursery_alloc_cap || ctx->nursery_log_ptr == 0ULL)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t toid = (uint32_t)this_val;
        if ((uint64_t)toid >= ctx->cells_len) return AORTA_VAL_HOLE;
        AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
        const AortaObjCellC *tcell = &cells[toid];
        uint32_t iter_shape = AORTA_NO_SHAPE;
        uint32_t iter_tag = 0U;
        if (fn_id == 201U || fn_id == 202U || fn_id == 203U) {
            if ((ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
            if ((tcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
                    != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_ARRAY)
                || aorta_cell_proto(ctx, tcell) != ctx->array_proto_oid) {
                return AORTA_VAL_HOLE;
            }
            if (tcell->shape_id != ctx->shape_root_array) {
                if ((ctx->arr_elem_clean & 16U) == 0U
                    || (tcell->flags & AORTA_CELL_ELEM_KIND_MASK) == AORTA_CELL_ELEM_KIND_MASK) {
                    return AORTA_VAL_HOLE;
                }
            }
            iter_shape = ctx->shape_root_arr_iter;
            iter_tag = (fn_id == 202U) ? AORTA_CELL_ITER_ARRAY_VALS
                : ((fn_id == 201U) ? AORTA_CELL_ITER_ARRAY_KEYS : AORTA_CELL_ITER_ARRAY_ENTRIES);
        } else if (fn_id == 348U || fn_id == 349U || fn_id == 350U) {
            if ((tcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MAP)) {
                return AORTA_VAL_HOLE;
            }
            iter_shape = ctx->shape_root_map_iter;
            iter_tag = (fn_id == 348U) ? AORTA_CELL_ITER_MAP_KEYS
                : ((fn_id == 349U) ? AORTA_CELL_ITER_MAP_VALS : AORTA_CELL_ITER_MAP_ENTRIES);
        } else {
            if ((tcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_SET)) {
                return AORTA_VAL_HOLE;
            }
            iter_shape = ctx->shape_root_set_iter;
            iter_tag = (fn_id == 358U) ? AORTA_CELL_ITER_SET_VALS : AORTA_CELL_ITER_SET_ENTRIES;
        }
        if (iter_shape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
        uint32_t oid = ctx->nursery_oid_cur++;
        ctx->jit_nursery_had_side_table = 1U;
        if (needs_iter_log) {
            ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0x40000000U | oid;
        }
        AortaObjCellC *cell = &cells[oid];
        cell->shape_id = iter_shape;
        cell->alloc_meta = 0U;
        cell->flags = AORTA_CELL_KIND_ITERATOR
            | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
            | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_NO_HAS_INSTANCE
            | (iter_tag << AORTA_CELL_ITER_KIND_SHIFT);
        cell->aux = toid;
        cell->fast_id = 0U;
        cell->bf_id = AORTA_NO_BF;
        cell->bf_ptr = 0ULL;
        aorta_cell_init_inline_undef(cell);
        return AORTA_TAG_OBJECT | (uint64_t)oid;
    }
    case 362: { // Iterator.prototype.next
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        if (ctx->iter_result_shape == AORTA_NO_SHAPE
            || ctx->nursery_oid_cur >= ctx->nursery_oid_end
            || ctx->cells_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        uint64_t val = AORTA_VAL_UNDEFINED;
        int done = 0;
        if (!aorta_jit_iter_step_c(ctx, (uint32_t)this_val, &val, &done)) return AORTA_VAL_HOLE;
        uint32_t roid = ctx->nursery_oid_cur++;
        AortaObjCellC *rcell = &((AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[roid];
        rcell->shape_id = ctx->iter_result_shape;
        rcell->alloc_meta = 0U;
        rcell->flags = AORTA_CELL_KIND_PLAIN
            | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
            | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_NO_HAS_INSTANCE
            | (2U << AORTA_CELL_INLINE_LEN_SHIFT);
        rcell->aux = AORTA_NO_OBJ;
        rcell->fast_id = 0U;
        rcell->bf_id = AORTA_NO_BF;
        rcell->bf_ptr = 0ULL;
        rcell->s[0] = val;
        rcell->s[1] = done ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
        rcell->s[2] = AORTA_VAL_UNDEFINED;
        rcell->s[3] = AORTA_VAL_UNDEFINED;
        return AORTA_TAG_OBJECT | (uint64_t)roid;
    }
    case 305: // Date.prototype.toISOString
        return aorta_jit_date_to_iso_c(ctx, this_val);
    case 281: // RegExp.prototype.exec
    case 282: // RegExp.prototype.test
        return aorta_jit_regexp_run_c(ctx, fn_id, argc, this_val, args);
    case 451: { // Promise.resolve
        if (ctx->promise_ctor_oid == AORTA_NO_OBJ || ctx->promise_proto_oid == AORTA_NO_OBJ
            || ctx->promise_proto_shape == AORTA_NO_SHAPE || ctx->cells_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        if (this_val != (AORTA_TAG_OBJECT | (uint64_t)ctx->promise_ctor_oid)) return AORTA_VAL_HOLE;
        if ((uint64_t)ctx->promise_proto_oid >= ctx->cells_len) return AORTA_VAL_HOLE;
        uint64_t v = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
        if (v == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
        AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
        int64_t vtag = (int64_t)v >> 48;
        if (vtag == -4) {
            uint32_t poid = (uint32_t)v;
            if ((uint64_t)poid >= ctx->cells_len) return AORTA_VAL_HOLE;
            const AortaObjCellC *pcell = &cells[poid];
            if ((pcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
                    != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_PROMISE)
                || pcell->shape_id != ctx->shape_root_promise) {
                return AORTA_VAL_HOLE;
            }
            const AortaObjCellC *pp_cell = &cells[ctx->promise_proto_oid];
            uint64_t pp_ctor = 0ULL;
            if (pp_cell->shape_id != ctx->promise_proto_shape
                || !aorta_cell_slot_ro(ctx, pp_cell, ctx->promise_ctor_slot, &pp_ctor)
                || pp_ctor != this_val) {
                return AORTA_VAL_HOLE;
            }
            return v;
        }
        // Non-object primitive: allocate a pre-fulfilled Promise ObjCell in nursery (`aux = NO_OBJ`,
        // fulfilled result stashed in `s[0]`, materialized into `Heap.promises` by `vm_drain_jit_nursery_and_wb`).
        if (ctx->nursery_oid_cur >= ctx->nursery_oid_end
            || ctx->nursery_log_len >= ctx->nursery_alloc_cap
            || ctx->nursery_log_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        if (ctx->shape_root_promise == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
        uint32_t noid = ctx->nursery_oid_cur++;
        ctx->jit_nursery_had_side_table = 1U;
        ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0x40000000U | noid;
        AortaObjCellC *ncell = &cells[noid];
        ncell->shape_id = ctx->shape_root_promise;
        ncell->alloc_meta = 0U;
        ncell->flags = AORTA_CELL_KIND_PROMISE
            | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
            | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_NO_HAS_INSTANCE;
        ncell->aux = AORTA_NO_OBJ;
        ncell->fast_id = 0U;
        ncell->bf_id = AORTA_NO_BF;
        ncell->bf_ptr = 0ULL;
        ncell->s[0] = v;
        ncell->s[1] = AORTA_VAL_UNDEFINED;
        ncell->s[2] = AORTA_VAL_UNDEFINED;
        ncell->s[3] = AORTA_VAL_UNDEFINED;
        return AORTA_TAG_OBJECT | (uint64_t)noid;
    }
    default:
        return AORTA_VAL_HOLE;
    }
}

// Cold NOINLINE helper for Array.prototype.push slab-to-slab growth (<=256 words) & LargeBfHdr in-cap push,
// keeping `aorta_jit_call_native_fast` strictly leaf-register-only (zero `___stack_chk_guard`).
static AORTA_NOINLINE uint64_t aorta_jit_arr_push_slow_c(
    AortaBaselineCtxC *ctx,
    AortaObjCellC *cell,
    uint32_t oid,
    uint32_t argc,
    const uint64_t *args
) {
    uint32_t len = cell->aux;
    uint64_t new_len = (uint64_t)len + (uint64_t)argc;
    if (new_len > 0x7FFFFFFFULL) return AORTA_VAL_HOLE;
    uint32_t bid = cell->bf_id;
    if (bid != AORTA_NO_BF && (bid & AORTA_BF_LARGE_FLAG) != 0U) {
        uint32_t lidx = bid & 0x7FFFFFFFU;
        if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL
            || ctx->nursery_log_len >= ctx->nursery_alloc_cap || ctx->nursery_log_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        AortaLargeBfHdrC *lh = &((AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
        if (len != lh->elems_len || new_len > (uint64_t)lh->elems_cap || lh->elems_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        uint64_t *elems = (uint64_t *)(uintptr_t)lh->elems_ptr;
        uint32_t new_fl = cell->flags;
        for (uint32_t i = 0; i < argc; i++) {
            uint64_t av = args[i];
            elems[len + i] = av;
            new_fl = aorta_widen_elem_kind_flags(new_fl, av);
            aorta_jit_wb_obj(ctx, cell, oid, av);
        }
        if ((new_fl & AORTA_CELL_ELEM_KIND_MASK) != (cell->flags & AORTA_CELL_ELEM_KIND_MASK)) {
            cell->flags = (cell->flags & ~AORTA_CELL_ELEM_KIND_MASK) | (new_fl & AORTA_CELL_ELEM_KIND_MASK);
        }
        lh->elems_len = (uint32_t)new_len;
        cell->aux = (uint32_t)new_len;
        ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0xC0000000U | oid;
        return AORTA_TAG_INT32 | new_len;
    }
    uint32_t slen = 0U, scap = 0U;
    uint64_t *old_base = NULL;
    int is_young = ((cell->flags & AORTA_CELL_FLAG_OLD) == 0U);
    int old_in_nursery = ((cell->flags & AORTA_CELL_FLAG_NURSERY_BF) != 0U);
    if (bid != AORTA_NO_BF) {
        if (cell->bf_ptr == 0ULL) return AORTA_VAL_HOLE;
        uint64_t hdr = *(const uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
        if (len != aorta_bf_hdr_elems_len(hdr)) return AORTA_VAL_HOLE;
        slen = aorta_bf_hdr_slots_len(hdr);
        scap = aorta_bf_hdr_slots_cap(hdr);
        old_base = (uint64_t *)(uintptr_t)cell->bf_ptr;
        if (!old_in_nursery && (ctx->bf_retired_len >= ctx->bf_retired_cap || ctx->bf_retired_ptr == 0ULL)) return AORTA_VAL_HOLE;
    } else if (len != 0U) {
        return AORTA_VAL_HOLE;
    }
    uint64_t need64 = (uint64_t)scap + new_len;
    if (need64 > (uint64_t)AORTA_BF_SLAB_MAX_DATA_WORDS) return AORTA_VAL_HOLE;
    uint32_t new_bid = AORTA_NO_BF;
    uint64_t new_bptr = 0ULL;
    uint32_t ok_bf = is_young
        ? aorta_bf_slab_alloc_nursery(ctx, (uint32_t)need64, slen, scap, (uint32_t)new_len, 0xFFFFU, &new_bid, &new_bptr)
        : aorta_bf_slab_alloc(ctx, (uint32_t)need64, slen, scap, (uint32_t)new_len, 0xFFFFU, &new_bid, &new_bptr);
    if (ok_bf == 0U) {
        return AORTA_VAL_HOLE;
    }
    uint64_t *new_base = (uint64_t *)(uintptr_t)new_bptr;
    if (slen > 0U && old_base != NULL) {
        memcpy(new_base, old_base, (size_t)slen * sizeof(uint64_t));
    }
    uint64_t *new_elems = new_base + scap;
    if (len > 0U && old_base != NULL) {
        memcpy(new_elems, old_base + scap, (size_t)len * sizeof(uint64_t));
    }
    uint32_t new_fl = cell->flags;
    for (uint32_t i = 0; i < argc; i++) {
        uint64_t av = args[i];
        new_elems[len + i] = av;
        new_fl = aorta_widen_elem_kind_flags(new_fl, av);
        aorta_jit_wb_obj(ctx, cell, oid, av);
    }
    if (bid != AORTA_NO_BF && !old_in_nursery) {
        ((uint32_t *)(uintptr_t)ctx->bf_retired_ptr)[ctx->bf_retired_len++] = bid;
    }
    cell->flags = (cell->flags & ~(AORTA_CELL_ELEM_KIND_MASK | AORTA_CELL_FLAG_NURSERY_BF))
        | (new_fl & AORTA_CELL_ELEM_KIND_MASK)
        | AORTA_CELL_FLAG_HAS_BF
        | (is_young ? AORTA_CELL_FLAG_NURSERY_BF : 0U);
    cell->bf_id = new_bid;
    cell->bf_ptr = new_bptr;
    cell->aux = (uint32_t)new_len;
    return AORTA_TAG_INT32 | new_len;
}

// Leaf-register-only front dispatcher for hot C-ABI native builtins (ZERO local stack arrays ->
// ZERO `___stack_chk_guard` stack canary, minimal prologue/epilogue!). Tail-calls `AORTA_NOINLINE`
// cold helpers for stack-buffer / complex builtins.
static uint64_t aorta_jit_call_native_fast(
    AortaBaselineCtxC *ctx,
    uint64_t fn_id_and_argc,
    uint64_t this_val,
    const uint64_t *args
) {
    uint32_t fn_id = (uint32_t)(fn_id_and_argc & 0xFFFFFFFFULL);
    uint32_t argc = (uint32_t)(fn_id_and_argc >> 32);
    switch (fn_id) {
    case 225: // String.prototype.charCodeAt
    case 226: // String.prototype.codePointAt
    case 224: { // String.prototype.charAt
        if (((int64_t)this_val >> 48) != -5) return AORTA_VAL_HOLE;
        uint32_t sid = (uint32_t)this_val;
        if ((uint64_t)sid >= ctx->str_hot_len || ctx->str_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaStrHotC *sh = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
        if ((sh->flags & 3U) == 0U) return AORTA_VAL_HOLE;
        int64_t idx = 0;
        if (argc >= 1U && args[0] != AORTA_VAL_UNDEFINED) {
            if (!aorta_val_to_int_index(args[0], &idx)) return AORTA_VAL_HOLE;
        }
        if (idx < 0 || (uint64_t)idx >= (uint64_t)sh->utf16_len) {
            if (fn_id == 225U) return AORTA_CANON_NAN;
            if (fn_id == 226U) return AORTA_VAL_UNDEFINED;
            return AORTA_TAG_STRING;
        }
        if (sh->bytes_ptr == 0) return AORTA_VAL_HOLE;
        uint32_t cu = 0;
        if ((sh->flags & 1U) != 0U) {
            cu = ((const uint8_t *)(uintptr_t)sh->bytes_ptr)[(uint32_t)idx];
        } else {
            const uint16_t *u16 = (const uint16_t *)(uintptr_t)sh->bytes_ptr;
            cu = u16[(uint32_t)idx];
            if (fn_id == 226U && cu >= 0xD800U && cu <= 0xDBFFU && (uint32_t)idx + 1U < sh->utf16_len) {
                uint32_t lo = u16[(uint32_t)idx + 1U];
                if (lo >= 0xDC00U && lo <= 0xDFFFU) {
                    cu = 0x10000U + (((cu - 0xD800U) << 10) | (lo - 0xDC00U));
                }
            }
        }
        if (fn_id == 224U) {
            if (cu < 128U && ctx->ascii_chars_ptr != 0) {
                return ((const uint64_t *)(uintptr_t)ctx->ascii_chars_ptr)[cu];
            }
            return AORTA_VAL_HOLE;
        }
        return AORTA_TAG_INT32 | (uint64_t)cu;
    }
    case 862: { // BI_RT_FOR_IN_NEXT
        if (argc < 1U || ((int64_t)args[0] >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t it_oid = (uint32_t)args[0];
        if ((uint64_t)it_oid >= ctx->cells_len || ctx->cells_ptr == 0ULL || ctx->map_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaObjCellC *cells = (const AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
        const AortaObjCellC *it_cell = &cells[it_oid];
        if ((it_cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_WEAKMAP)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t mid = it_cell->aux;
        if (mid >= ctx->map_hot_len) return AORTA_VAL_HOLE;
        const AortaMapHotC *mh = &((const AortaMapHotC *)(uintptr_t)ctx->map_hot_ptr)[mid];
        if (mh->entries_len != 4U || mh->entries_ptr == 0ULL) return AORTA_VAL_HOLE;
        AortaMapEntryC *entries = (AortaMapEntryC *)(uintptr_t)mh->entries_ptr;
        if (entries[0].key != (AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1040)) return AORTA_VAL_HOLE;
        uint64_t fast_meta = entries[3].value;
        if (((int64_t)fast_meta >> 48) != -7) return AORTA_VAL_HOLE;
        uint32_t packed = (uint32_t)fast_meta;
        if (packed == 0U) return AORTA_VAL_HOLE;
        uint64_t cur_val = entries[0].value;
        if (cur_val == AORTA_VAL_NULL) return AORTA_VAL_NULL;
        if (((int64_t)cur_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t cur_oid = (uint32_t)cur_val;
        if ((uint64_t)cur_oid >= ctx->cells_len) return AORTA_VAL_HOLE;
        const AortaObjCellC *cur_cell = &cells[cur_oid];
        uint32_t expected_shape = (packed & 0xFFFFU) - 1U;
        if ((cur_cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_PLAIN)
            || cur_cell->shape_id != expected_shape) {
            return AORTA_VAL_HOLE;
        }
        uint32_t cur_proto = aorta_cell_proto(ctx, cur_cell);
        if (cur_proto != AORTA_NO_OBJ) {
            uint32_t op_oid = ctx->object_proto_oid;
            if (cur_proto != op_oid || (uint64_t)op_oid >= ctx->cells_len) return AORTA_VAL_HOLE;
            const AortaObjCellC *op_cell = &cells[op_oid];
            if ((op_cell->flags & AORTA_CELL_FLAG_ALIVE) == 0U
                || op_cell->shape_id != (packed >> 16)
                || aorta_cell_proto(ctx, op_cell) != AORTA_NO_OBJ
                || (ctx->arr_elem_clean & 1U) == 0U) {
                return AORTA_VAL_HOLE;
            }
            uint32_t op_bid = op_cell->bf_id;
            if (op_bid != AORTA_NO_BF) {
                if ((op_bid & AORTA_BF_LARGE_FLAG) == 0U) {
                    if (op_cell->bf_ptr == 0ULL
                        || aorta_bf_hdr_elems_len(*(const uint64_t *)(uintptr_t)(op_cell->bf_ptr - 8ULL)) != 0U) {
                        return AORTA_VAL_HOLE;
                    }
                } else {
                    uint32_t lidx = op_bid & 0x7FFFFFFFU;
                    if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL
                        || ((const AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx].elems_len != 0U) {
                        return AORTA_VAL_HOLE;
                    }
                }
            }
        }
        uint64_t keys_val = entries[1].value;
        if (((int64_t)keys_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t keys_oid = (uint32_t)keys_val;
        if ((uint64_t)keys_oid >= ctx->cells_len) return AORTA_VAL_HOLE;
        const AortaObjCellC *keys_cell = &cells[keys_oid];
        if ((keys_cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_ARRAY)) {
            return AORTA_VAL_HOLE;
        }
        uint64_t idx_val = entries[2].key;
        if (((int64_t)idx_val >> 48) != -7) return AORTA_VAL_HOLE;
        int32_t idx_i = (int32_t)(uint32_t)idx_val;
        if (idx_i < 0) return AORTA_VAL_HOLE;
        uint32_t idx = (uint32_t)idx_i;
        uint32_t kbid = keys_cell->bf_id;
        uint32_t keys_len = 0U;
        const uint64_t *keys_elems = NULL;
        if (kbid != AORTA_NO_BF) {
            if ((kbid & AORTA_BF_LARGE_FLAG) == 0U) {
                if (keys_cell->bf_ptr == 0ULL) return AORTA_VAL_HOLE;
                uint64_t khdr = *(const uint64_t *)(uintptr_t)(keys_cell->bf_ptr - 8ULL);
                keys_len = aorta_bf_hdr_elems_len(khdr);
                keys_elems = ((const uint64_t *)(uintptr_t)keys_cell->bf_ptr) + aorta_bf_hdr_slots_cap(khdr);
            } else {
                uint32_t lidx = kbid & 0x7FFFFFFFU;
                if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL) return AORTA_VAL_HOLE;
                const AortaLargeBfHdrC *lh = &((const AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
                keys_len = lh->elems_len;
                keys_elems = (const uint64_t *)(uintptr_t)lh->elems_ptr;
            }
        }
        if (idx < keys_len) {
            if (keys_elems == NULL) return AORTA_VAL_HOLE;
            uint64_t kv = keys_elems[idx];
            if (((int64_t)kv >> 48) != -5) return AORTA_VAL_HOLE;
            entries[2].key = AORTA_TAG_INT32 | (uint64_t)(idx + 1U);
            return kv;
        }
        entries[0].value = AORTA_VAL_NULL;
        entries[1].value = AORTA_VAL_NULL;
        return AORTA_VAL_NULL;
    }
    case 3:  // global isNaN
    case 86: { // Number.isNaN
        if (argc == 0U) return (fn_id == 3U) ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
        uint64_t v = args[0];
        int64_t tag = (int64_t)v >> 48;
        if (tag == -7) return AORTA_VAL_FALSE;
        if (tag < -7 || tag > -2) {
            double d = 0.0;
            memcpy(&d, &v, sizeof(d));
            return isnan(d) ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
        }
        if (fn_id == 86U) return AORTA_VAL_FALSE;
        if (v == AORTA_VAL_UNDEFINED) return AORTA_VAL_TRUE;
        if (v == AORTA_VAL_NULL || v == AORTA_VAL_FALSE || v == AORTA_VAL_TRUE) return AORTA_VAL_FALSE;
        return AORTA_VAL_HOLE;
    }
    case 4:  // global isFinite
    case 87: { // Number.isFinite
        if (argc == 0U) return AORTA_VAL_FALSE;
        uint64_t v = args[0];
        int64_t tag = (int64_t)v >> 48;
        if (tag == -7) return AORTA_VAL_TRUE;
        if (tag < -7 || tag > -2) {
            double d = 0.0;
            memcpy(&d, &v, sizeof(d));
            return isfinite(d) ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
        }
        if (fn_id == 87U) return AORTA_VAL_FALSE;
        return AORTA_VAL_HOLE;
    }
    case 171: // Array.isArray
    case 854: {
        if (argc == 0U) return AORTA_VAL_FALSE;
        uint64_t v = args[0];
        if (((int64_t)v >> 48) != -4) return AORTA_VAL_FALSE;
        uint32_t oid = (uint32_t)v;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
        uint32_t kind = ((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid].flags & AORTA_CELL_KIND_MASK;
        if (kind == AORTA_CELL_KIND_ARRAY) return AORTA_VAL_TRUE;
        if (kind == AORTA_CELL_KIND_PROXY || kind == AORTA_CELL_KIND_FREE) return AORTA_VAL_HOLE;
        return AORTA_VAL_FALSE;
    }
    case 175: { // Array.prototype.pop
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
        AortaObjCellC *cell = &((AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
        uint32_t fl = cell->flags;
        if (cell->shape_id != ctx->shape_root_array
            || (fl & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_ARRAY)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t len = cell->aux;
        if (len == 0U) return AORTA_VAL_UNDEFINED;
        uint32_t bid = cell->bf_id;
        if (bid == AORTA_NO_BF) return AORTA_VAL_HOLE;
        if ((bid & AORTA_BF_LARGE_FLAG) != 0U) {
            uint32_t lidx = bid & 0x7FFFFFFFU;
            if (lidx >= ctx->large_bf_hdrs_len || ctx->large_bf_hdrs_ptr == 0ULL
                || ctx->nursery_log_len >= ctx->nursery_alloc_cap || ctx->nursery_log_ptr == 0ULL) {
                return AORTA_VAL_HOLE;
            }
            AortaLargeBfHdrC *lh = &((AortaLargeBfHdrC *)(uintptr_t)ctx->large_bf_hdrs_ptr)[lidx];
            if (len != lh->elems_len || lh->elems_ptr == 0ULL) return AORTA_VAL_HOLE;
            uint64_t v = ((const uint64_t *)(uintptr_t)lh->elems_ptr)[len - 1U];
            if (v == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
            lh->elems_len = len - 1U;
            cell->aux = len - 1U;
            ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0xC0000000U | oid;
            return v;
        }
        if (cell->bf_ptr == 0ULL) return AORTA_VAL_HOLE;
        uint64_t *hdr_p = (uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
        uint64_t hdr = *hdr_p;
        if (len != aorta_bf_hdr_elems_len(hdr)) return AORTA_VAL_HOLE;
        uint64_t v = (((const uint64_t *)(uintptr_t)cell->bf_ptr) + aorta_bf_hdr_slots_cap(hdr))[len - 1U];
        if (v == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
        *hdr_p = aorta_bf_hdr_pack(aorta_bf_hdr_slots_len(hdr), aorta_bf_hdr_slots_cap(hdr), len - 1U, aorta_bf_hdr_elems_cap(hdr));
        cell->aux = len - 1U;
        return v;
    }
    case 174: { // Array.prototype.push
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        if ((ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
        AortaObjCellC *cell = &((AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
        uint32_t fl = cell->flags;
        if (cell->shape_id != ctx->shape_root_array
            || (fl & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_KIND_ARRAY)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t len = cell->aux;
        if (argc == 0U) {
            if (len > 0x7FFFFFFFU) return AORTA_VAL_HOLE;
            return AORTA_TAG_INT32 | (uint64_t)len;
        }
        uint32_t bid = cell->bf_id;
        if (bid == AORTA_NO_BF || (bid & AORTA_BF_LARGE_FLAG) != 0U || cell->bf_ptr == 0ULL) {
            return aorta_jit_arr_push_slow_c(ctx, cell, oid, argc, args);
        }
        uint64_t *hdr_p = (uint64_t *)(uintptr_t)(cell->bf_ptr - 8ULL);
        uint64_t hdr = *hdr_p;
        if (len != aorta_bf_hdr_elems_len(hdr)) return AORTA_VAL_HOLE;
        uint64_t new_len = (uint64_t)len + (uint64_t)argc;
        if (new_len > (uint64_t)aorta_bf_hdr_elems_cap(hdr)) {
            return aorta_jit_arr_push_slow_c(ctx, cell, oid, argc, args);
        }
        if (new_len > 0x7FFFFFFFULL) return AORTA_VAL_HOLE;
        uint64_t *elems = ((uint64_t *)(uintptr_t)cell->bf_ptr) + aorta_bf_hdr_slots_cap(hdr);
        uint32_t new_fl = cell->flags;
        for (uint32_t i = 0; i < argc; i++) {
            uint64_t av = args[i];
            elems[len + i] = av;
            new_fl = aorta_widen_elem_kind_flags(new_fl, av);
            aorta_jit_wb_obj(ctx, cell, oid, av);
        }
        if ((new_fl & AORTA_CELL_ELEM_KIND_MASK) != (cell->flags & AORTA_CELL_ELEM_KIND_MASK)) {
            cell->flags = (cell->flags & ~AORTA_CELL_ELEM_KIND_MASK) | (new_fl & AORTA_CELL_ELEM_KIND_MASK);
        }
        *hdr_p = aorta_bf_hdr_pack(aorta_bf_hdr_slots_len(hdr), aorta_bf_hdr_slots_cap(hdr), (uint32_t)new_len, aorta_bf_hdr_elems_cap(hdr));
        cell->aux = (uint32_t)new_len;
        return AORTA_TAG_INT32 | new_len;
    }
    case 55: { // Object.prototype.hasOwnProperty
        if (argc < 1U || ((int64_t)this_val >> 48) != -4 || ((int64_t)args[0] >> 48) != -5) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL || ctx->mega_cache_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaObjCellC *cell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
        uint32_t fl = cell->flags;
        uint32_t kind = fl & AORTA_CELL_KIND_MASK;
        if ((fl & AORTA_CELL_FLAG_ALIVE) == 0U
            || kind == AORTA_CELL_KIND_PROXY
            || kind == AORTA_CELL_KIND_TYPED_ARRAY
            || kind == AORTA_CELL_KIND_BOXED_STR) {
            return AORTA_VAL_HOLE;
        }
        uint32_t shape = cell->shape_id;
        if (shape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
        uint32_t key_id = (uint32_t)args[0];
        if (aorta_mega_find_own(ctx, shape, key_id, AORTA_MEGA_TAG_SET_OWN) != NULL) {
            return AORTA_VAL_TRUE;
        }
        if ((fl & AORTA_CELL_FLAG_FAST_PROTO) != 0U
            && !(kind == AORTA_CELL_KIND_ARRAY && key_id == 1U)
            && !((kind == AORTA_CELL_KIND_FUNCTION || kind == AORTA_CELL_KIND_NATIVE_FN)
                && (key_id == 1U || key_id == 2U || key_id == 8U))) {
            if (aorta_mega_find_proto(ctx, shape, key_id, aorta_cell_proto(ctx, cell)) != NULL) {
                return AORTA_VAL_FALSE;
            }
        }
        return AORTA_VAL_HOLE;
    }
    case 37: { // Object.defineProperty(obj, key, desc) standard data-descriptor fast path
        return aorta_jit_obj_define_prop_c(ctx, argc, args);
    }
    case 71: { // Function.prototype.call
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t foid = (uint32_t)this_val;
        if ((uint64_t)foid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaObjCellC *fcell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[foid];
        if ((fcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_NATIVE_FN)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t inner_id = fcell->fast_id;
        if (inner_id == 71U || inner_id == 72U) return AORTA_VAL_HOLE;
        uint64_t inner_this = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
        uint32_t inner_argc = (argc >= 1U) ? (argc - 1U) : 0U;
        const uint64_t *inner_args = (argc >= 1U) ? (args + 1) : args;
        return aorta_jit_call_native_fast(ctx, (uint64_t)inner_id | ((uint64_t)inner_argc << 32), inner_this, inner_args);
    }
    case 72: { // Function.prototype.apply (NativeFn receiver with null/undefined or clean dense Array argArray)
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t foid = (uint32_t)this_val;
        if ((uint64_t)foid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaObjCellC *cells = (const AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
        const AortaObjCellC *fcell = &cells[foid];
        if ((fcell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_NATIVE_FN)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t inner_id = fcell->fast_id;
        if (inner_id == 71U || inner_id == 72U) return AORTA_VAL_HOLE;
        uint64_t inner_this = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
        if (argc < 2U || args[1] == AORTA_VAL_UNDEFINED || args[1] == AORTA_VAL_NULL) {
            return aorta_jit_call_native_fast(ctx, (uint64_t)inner_id, inner_this, args);
        }
        if (((int64_t)args[1] >> 48) != -4 || (ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
        uint32_t aoid = (uint32_t)args[1];
        if ((uint64_t)aoid >= ctx->cells_len) return AORTA_VAL_HOLE;
        const AortaObjCellC *acell = &cells[aoid];
        if ((acell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
                != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_ARRAY)
            || aorta_cell_proto(ctx, acell) != ctx->array_proto_oid
            || (acell->flags & AORTA_CELL_ELEM_KIND_MASK) == AORTA_CELL_ELEM_KIND_MASK) {
            return AORTA_VAL_HOLE;
        }
        if (acell->shape_id != ctx->shape_root_array && (ctx->arr_elem_clean & 16U) == 0U) return AORTA_VAL_HOLE;
        uint32_t alen = acell->aux;
        if (alen == 0U) {
            return aorta_jit_call_native_fast(ctx, (uint64_t)inner_id, inner_this, args);
        }
        if (alen > 64U) return AORTA_VAL_HOLE;
        const uint64_t *elems = NULL;
        uint32_t elen = 0U;
        if (!aorta_cell_elems_ro(ctx, acell, &elems, &elen) || elen != alen || elems == NULL) {
            return AORTA_VAL_HOLE;
        }
        return aorta_jit_call_native_fast(ctx, (uint64_t)inner_id | ((uint64_t)elen << 32), inner_this, elems);
    }
    case 341: { // Map.prototype.size getter
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL || ctx->map_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaObjCellC *cell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
        if ((cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MAP)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t mid = cell->aux;
        if (mid >= ctx->map_hot_len) return AORTA_VAL_HOLE;
        return AORTA_TAG_INT32 | (uint64_t)((const AortaMapHotC *)(uintptr_t)ctx->map_hot_ptr)[mid].size;
    }
    case 352: { // Set.prototype.size getter
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL || ctx->set_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaObjCellC *cell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid];
        if ((cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_SET)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t sid = cell->aux;
        if (sid >= ctx->set_hot_len) return AORTA_VAL_HOLE;
        return AORTA_TAG_INT32 | (uint64_t)((const AortaSetHotC *)(uintptr_t)ctx->set_hot_ptr)[sid].size;
    }
    case 342: // Map/WeakMap.prototype.get
    case 344: // Map/WeakMap.prototype.has
        return aorta_jit_map_get_has_c(ctx, fn_id_and_argc, this_val, args);
    case 354: // Set/WeakSet.prototype.has
        return aorta_jit_set_has_c(ctx, fn_id_and_argc, this_val, args);
    case 130: { // Math.abs
        if (argc == 0U) return AORTA_CANON_NAN;
        double d = 0.0;
        if (!aorta_val_as_num(args[0], &d)) return AORTA_VAL_HOLE;
        return aorta_box_f64(fabs(d));
    }
    case 135: { // Math.sign
        if (argc == 0U) return AORTA_CANON_NAN;
        uint64_t v = args[0];
        if (((int64_t)v >> 48) == -7) {
            int32_t iv = (int32_t)(uint32_t)v;
            int32_t s = (iv > 0) ? 1 : (iv < 0 ? -1 : 0);
            return AORTA_TAG_INT32 | (uint64_t)(uint32_t)s;
        }
        double d = 0.0;
        if (!aorta_val_as_num(v, &d)) return AORTA_VAL_HOLE;
        if (isnan(d)) return AORTA_CANON_NAN;
        if (d == 0.0) return v;
        return AORTA_TAG_INT32 | (uint64_t)(uint32_t)(d > 0.0 ? 1 : -1);
    }
    case 131: // Math.ceil
    case 132: // Math.floor
    case 134: // Math.trunc
    case 136: // Math.sqrt
    case 139: // Math.exp
    case 141: // Math.log
    case 145: // Math.sin
    case 146: // Math.cos
    case 147: { // Math.tan
        if (argc == 0U) return AORTA_CANON_NAN;
        double d = 0.0;
        if (!aorta_val_as_num(args[0], &d)) return AORTA_VAL_HOLE;
        double r = (fn_id == 131U) ? ceil(d)
            : (fn_id == 132U) ? floor(d)
            : (fn_id == 134U) ? trunc(d)
            : (fn_id == 136U) ? sqrt(d)
            : (fn_id == 139U) ? exp(d)
            : (fn_id == 141U) ? log(d)
            : (fn_id == 145U) ? sin(d)
            : (fn_id == 146U) ? cos(d)
            : tan(d);
        return aorta_box_f64(r);
    }
    case 159: // Math.min
    case 160: { // Math.max
        if (argc != 2U) return AORTA_VAL_HOLE;
        if (((int64_t)args[0] >> 48) == -7 && ((int64_t)args[1] >> 48) == -7) {
            int32_t a = (int32_t)(uint32_t)args[0];
            int32_t b = (int32_t)(uint32_t)args[1];
            int32_t r = (fn_id == 159U) ? (a < b ? a : b) : (a > b ? a : b);
            return AORTA_TAG_INT32 | (uint64_t)(uint32_t)r;
        }
        double a = 0.0, b = 0.0;
        if (!aorta_val_as_num(args[0], &a) || !aorta_val_as_num(args[1], &b)) return AORTA_VAL_HOLE;
        if (isnan(a) || isnan(b)) return AORTA_CANON_NAN;
        if (a == 0.0 && b == 0.0) {
            uint64_t ab = 0, bb = 0;
            memcpy(&ab, &a, 8);
            memcpy(&bb, &b, 8);
            if (fn_id == 159U) return ((ab | bb) >> 63) ? 0x8000000000000000ULL : AORTA_TAG_INT32;
            return ((ab & bb) >> 63) ? 0x8000000000000000ULL : AORTA_TAG_INT32;
        }
        return aorta_box_f64((fn_id == 159U) ? (a < b ? a : b) : (a > b ? a : b));
    }
    case 161: { // Math.imul
        if (argc == 0U) return AORTA_TAG_INT32;
        if (argc == 1U) {
            int64_t t0 = (int64_t)args[0] >> 48;
            if (t0 == -7 || t0 < -7 || t0 > -2 || (t0 == -6 && args[0] != AORTA_VAL_HOLE)) {
                return AORTA_TAG_INT32;
            }
            return AORTA_VAL_HOLE;
        }
        uint32_t ua = 0U, ub = 0U;
        if (((int64_t)args[0] >> 48) == -7) {
            ua = (uint32_t)args[0];
        } else {
            double da = 0.0;
            if (!aorta_val_as_num(args[0], &da)) return AORTA_VAL_HOLE;
            if (isfinite(da) && da != 0.0) {
                double m = fmod(trunc(da), 4294967296.0);
                if (m < 0.0) m += 4294967296.0;
                ua = (uint32_t)m;
            }
        }
        if (((int64_t)args[1] >> 48) == -7) {
            ub = (uint32_t)args[1];
        } else {
            double db = 0.0;
            if (!aorta_val_as_num(args[1], &db)) return AORTA_VAL_HOLE;
            if (isfinite(db) && db != 0.0) {
                double m = fmod(trunc(db), 4294967296.0);
                if (m < 0.0) m += 4294967296.0;
                ub = (uint32_t)m;
            }
        }
        uint32_t p = ua * ub;
        return AORTA_TAG_INT32 | (uint64_t)p;
    }
    case 162: { // Math.clz32
        if (argc == 0U) return AORTA_TAG_INT32 | 32ULL;
        if (((int64_t)args[0] >> 48) != -7) return AORTA_VAL_HOLE;
        uint32_t u = (uint32_t)args[0];
        uint32_t r = 32U;
        if (u != 0U) {
#if defined(_MSC_VER)
            unsigned long idx = 0;
            _BitScanReverse(&idx, (unsigned long)u);
            r = 31U - (uint32_t)idx;
#else
            r = (uint32_t)__builtin_clz(u);
#endif
        }
        return AORTA_TAG_INT32 | (uint64_t)r;
    }
    default:
        return aorta_jit_call_native_fast_cold(ctx, fn_id_and_argc, this_val, args);
    }
}

// Fast C string-nursery OP_ADD (`str+str`, `str+i32`, `i32+str`) for BaselineVal JIT.
// Allocates flat-ASCII results <= 31 bytes directly in `str_nursery_log` and populates `StrHot`
// immediately so subsequent `.length` / `charCodeAt` / `OP_ADD` never yield!
static AORTA_NOINLINE uint64_t aorta_jit_str_add_c(
    AortaBaselineCtxC *ctx,
    uint64_t lhs,
    uint64_t rhs
) {
    if (ctx->str_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
    int64_t ltag = (int64_t)lhs >> 48;
    int64_t rtag = (int64_t)rhs >> 48;
    AortaStrHotC *strs = (AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr;

    if (ltag == -5 && rtag == -5) {
        uint32_t lsid = (uint32_t)lhs;
        uint32_t rsid = (uint32_t)rhs;
        if ((uint64_t)lsid >= ctx->str_hot_len || (uint64_t)rsid >= ctx->str_hot_len) return AORTA_VAL_HOLE;
        const AortaStrHotC *ls = &strs[lsid];
        const AortaStrHotC *rs = &strs[rsid];
        if (ls->utf16_len == 0U) return rhs;
        if (rs->utf16_len == 0U) return lhs;
        if ((ls->flags & 1U) == 0U || (rs->flags & 1U) == 0U
            || ls->bytes_ptr == 0ULL || rs->bytes_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        uint32_t llen = ls->utf16_len;
        uint32_t rlen = rs->utf16_len;
        uint64_t total = (uint64_t)llen + (uint64_t)rlen;
        if (total > 31ULL) return AORTA_VAL_HOLE;
        if (ctx->str_nursery_free_len == 0U || ctx->str_nursery_log_len >= ctx->str_nursery_log_cap
            || ctx->str_nursery_free_ptr == 0ULL || ctx->str_nursery_log_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        uint32_t nsid = ((const uint32_t *)(uintptr_t)ctx->str_nursery_free_ptr)[ctx->str_nursery_free_len - 1U];
        if ((uint64_t)nsid >= ctx->str_hot_len) return AORTA_VAL_HOLE;
        ctx->str_nursery_free_len -= 1U;
        AortaStrNurseryEntryC *ent = &((AortaStrNurseryEntryC *)(uintptr_t)ctx->str_nursery_log_ptr)[ctx->str_nursery_log_len++];
        ent->sid = nsid;
        ent->parent_sid = 0U;
        ent->off = 0U;
        ent->len = (uint32_t)total;
        ent->kind = AORTA_STR_NURSERY_INLINE_ASCII;
        memcpy(ent->buf, (const void *)(uintptr_t)ls->bytes_ptr, (size_t)llen);
        memcpy(ent->buf + llen, (const void *)(uintptr_t)rs->bytes_ptr, (size_t)rlen);
        AortaStrHotC *nsh = &strs[nsid];
        nsh->bytes_ptr = (uint64_t)(uintptr_t)&ent->buf[0];
        nsh->utf16_len = (uint32_t)total;
        nsh->flags = 1U;
        return AORTA_TAG_STRING | (uint64_t)nsid;
    }

    if ((ltag == -5 && rtag == -7) || (ltag == -7 && rtag == -5)) {
        int str_first = (ltag == -5);
        uint32_t ssid = str_first ? (uint32_t)lhs : (uint32_t)rhs;
        int32_t iv = str_first ? (int32_t)(uint32_t)rhs : (int32_t)(uint32_t)lhs;
        if ((uint64_t)ssid >= ctx->str_hot_len) return AORTA_VAL_HOLE;
        const AortaStrHotC *sh = &strs[ssid];
        if ((sh->flags & 1U) == 0U || (sh->utf16_len > 0U && sh->bytes_ptr == 0ULL)) {
            return AORTA_VAL_HOLE;
        }
        uint8_t num_buf[12];
        uint32_t pos = 12U;
        uint32_t u = (iv < 0) ? (0U - (uint32_t)iv) : (uint32_t)iv;
        do {
            uint32_t q = u / 10U;
            num_buf[--pos] = (uint8_t)('0' + (u - q * 10U));
            u = q;
        } while (u != 0U);
        if (iv < 0) {
            num_buf[--pos] = '-';
        }
        uint32_t nlen = 12U - pos;
        uint32_t slen = sh->utf16_len;
        uint64_t total = (uint64_t)slen + (uint64_t)nlen;
        if (total > 31ULL) return AORTA_VAL_HOLE;
        if (total == 1ULL && ctx->ascii_chars_ptr != 0ULL) {
            return ((const uint64_t *)(uintptr_t)ctx->ascii_chars_ptr)[num_buf[pos]];
        }
        if (ctx->str_nursery_free_len == 0U || ctx->str_nursery_log_len >= ctx->str_nursery_log_cap
            || ctx->str_nursery_free_ptr == 0ULL || ctx->str_nursery_log_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        uint32_t nsid = ((const uint32_t *)(uintptr_t)ctx->str_nursery_free_ptr)[ctx->str_nursery_free_len - 1U];
        if ((uint64_t)nsid >= ctx->str_hot_len) return AORTA_VAL_HOLE;
        ctx->str_nursery_free_len -= 1U;
        AortaStrNurseryEntryC *ent = &((AortaStrNurseryEntryC *)(uintptr_t)ctx->str_nursery_log_ptr)[ctx->str_nursery_log_len++];
        ent->sid = nsid;
        ent->parent_sid = 0U;
        ent->off = 0U;
        ent->len = (uint32_t)total;
        ent->kind = AORTA_STR_NURSERY_INLINE_ASCII;
        if (str_first) {
            if (slen > 0U) memcpy(ent->buf, (const void *)(uintptr_t)sh->bytes_ptr, (size_t)slen);
            memcpy(ent->buf + slen, num_buf + pos, (size_t)nlen);
        } else {
            memcpy(ent->buf, num_buf + pos, (size_t)nlen);
            if (slen > 0U) memcpy(ent->buf + nlen, (const void *)(uintptr_t)sh->bytes_ptr, (size_t)slen);
        }
        AortaStrHotC *nsh = &strs[nsid];
        nsh->bytes_ptr = (uint64_t)(uintptr_t)&ent->buf[0];
        nsh->utf16_len = (uint32_t)total;
        nsh->flags = 1U;
        return AORTA_TAG_STRING | (uint64_t)nsid;
    }

    return AORTA_VAL_HOLE;
}

// Zero-yield C-ABI `OP_INSTANCEOF` (mode == 0) + flat-ASCII string relational compare
// (mode 1: `<`, 2: `<=`, 3: `>`, 4: `>=`) fast path!
// Returns AORTA_VAL_TRUE / AORTA_VAL_FALSE on hit, AORTA_VAL_HOLE on slow fallback.
static uint64_t aorta_jit_instanceof(
    const AortaBaselineCtxC *ctx,
    uint64_t lhs_val,
    uint64_t rhs_val,
    uint64_t mode
) {
    if (mode != 0ULL) {
        if (((int64_t)lhs_val >> 48) != -5 || ((int64_t)rhs_val >> 48) != -5) return AORTA_VAL_HOLE;
        uint32_t lid = (uint32_t)lhs_val;
        uint32_t rid = (uint32_t)rhs_val;
        int cmp = 0;
        if (lid != rid) {
            if ((uint64_t)lid >= ctx->str_hot_len || (uint64_t)rid >= ctx->str_hot_len || ctx->str_hot_ptr == 0) {
                return AORTA_VAL_HOLE;
            }
            const AortaStrHotC *strs = (const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr;
            const AortaStrHotC *ls = &strs[lid];
            const AortaStrHotC *rs = &strs[rid];
            if (ls->utf16_len == 0xFFFFFFFFU || rs->utf16_len == 0xFFFFFFFFU) return AORTA_VAL_HOLE;
            if ((ls->flags & 1U) == 0U || (rs->flags & 1U) == 0U) return AORTA_VAL_HOLE;
            uint32_t llen = ls->utf16_len;
            uint32_t rlen = rs->utf16_len;
            uint32_t mlen = (llen < rlen) ? llen : rlen;
            if (mlen > 0U) {
                if (ls->bytes_ptr == 0 || rs->bytes_ptr == 0) return AORTA_VAL_HOLE;
                cmp = memcmp((const void *)(uintptr_t)ls->bytes_ptr, (const void *)(uintptr_t)rs->bytes_ptr, (size_t)mlen);
            }
            if (cmp == 0) {
                cmp = (llen < rlen) ? -1 : ((llen > rlen) ? 1 : 0);
            }
        }
        int res = (mode == 1ULL) ? (cmp < 0)
                : (mode == 2ULL) ? (cmp <= 0)
                : (mode == 3ULL) ? (cmp > 0)
                : (cmp >= 0);
        return res ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
    }
    if ((ctx->arr_elem_clean & 2U) != 0U) return AORTA_VAL_HOLE; // custom @@hasInstance exists
    if (((int64_t)rhs_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t roid = (uint32_t)rhs_val;
    if ((uint64_t)roid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaObjCellC *cells = (const AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    const AortaObjCellC *rcell = &cells[roid];
    if ((rcell->flags & AORTA_CELL_FLAG_ALIVE) == 0U) return AORTA_VAL_HOLE;
    uint32_t rkind = rcell->flags & AORTA_CELL_KIND_MASK;
    if (rkind != AORTA_CELL_KIND_FUNCTION && rkind != AORTA_CELL_KIND_NATIVE_FN) return AORTA_VAL_HOLE;
    if ((rcell->flags & AORTA_CELL_FLAG_NO_HAS_INSTANCE) == 0U) return AORTA_VAL_HOLE;
    // Verify rhs inherits from Function.prototype with no own @@hasInstance on any intermediate proto
    uint32_t fn_proto = ctx->function_proto_oid;
    uint32_t rp = aorta_cell_proto(ctx, rcell);
    int inherits_fn = 0;
    for (int hop = 0; hop < 8 && rp != AORTA_NO_OBJ; hop++) {
        if (rp == fn_proto) { inherits_fn = 1; break; }
        if ((uint64_t)rp >= ctx->cells_len) return AORTA_VAL_HOLE;
        const AortaObjCellC *rp_cell = &cells[rp];
        if ((rp_cell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_NO_HAS_INSTANCE))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_NO_HAS_INSTANCE)) {
            return AORTA_VAL_HOLE;
        }
        uint32_t rpk = rp_cell->flags & AORTA_CELL_KIND_MASK;
        if (rpk == AORTA_CELL_KIND_PROXY || rpk == AORTA_CELL_KIND_FREE) return AORTA_VAL_HOLE;
        rp = aorta_cell_proto(ctx, rp_cell);
    }
    if (!inherits_fn) return AORTA_VAL_HOLE;
    // OrdinaryHasInstance: primitive lhs is ALWAYS false!
    if (((int64_t)lhs_val >> 48) != -4) return AORTA_VAL_FALSE;
    // Look up rhs.prototype via 2-level StubCache (STR_PROTOTYPE == 2)
    if (ctx->mega_cache_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint32_t rshape = rcell->shape_id;
    if (rshape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
    const AortaMegaEntryC *me = aorta_mega_find_own(ctx, rshape, 2U, AORTA_MEGA_TAG_SET_OWN);
    if (me == NULL) return AORTA_VAL_HOLE;
    uint32_t slot = me->epoch_and_slot & 0x0FFFU;
    uint64_t tproto_val = 0ULL;
    if (!aorta_cell_slot_ro(ctx, rcell, slot, &tproto_val)) return AORTA_VAL_HOLE;
    if (((int64_t)tproto_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t target_proto = (uint32_t)tproto_val;
    uint32_t loid = (uint32_t)lhs_val;
    if ((uint64_t)loid >= ctx->cells_len) return AORTA_VAL_HOLE;
    const AortaObjCellC *lcell = &cells[loid];
    if ((lcell->flags & AORTA_CELL_FLAG_ALIVE) == 0U) return AORTA_VAL_HOLE;
    uint32_t lk = lcell->flags & AORTA_CELL_KIND_MASK;
    if (lk == AORTA_CELL_KIND_PROXY || lk == AORTA_CELL_KIND_FREE) return AORTA_VAL_HOLE;
    uint32_t cur = aorta_cell_proto(ctx, lcell);
    for (int hop = 0; hop < 32 && cur != AORTA_NO_OBJ; hop++) {
        if (cur == target_proto) return AORTA_VAL_TRUE;
        if ((uint64_t)cur >= ctx->cells_len) return AORTA_VAL_HOLE;
        const AortaObjCellC *cc = &cells[cur];
        if ((cc->flags & AORTA_CELL_FLAG_ALIVE) == 0U) return AORTA_VAL_HOLE;
        uint32_t ck = cc->flags & AORTA_CELL_KIND_MASK;
        if (ck == AORTA_CELL_KIND_PROXY || ck == AORTA_CELL_KIND_FREE) return AORTA_VAL_HOLE;
        cur = aorta_cell_proto(ctx, cc);
    }
    return (cur == AORTA_NO_OBJ) ? AORTA_VAL_FALSE : AORTA_VAL_HOLE;
}

static inline uint64_t aorta_val_typeof_c(const AortaBaselineCtxC *ctx, uint64_t v) {
    int64_t tag = (int64_t)v >> 48;
    if (tag == -7 || tag < -7 || tag > -2) return ctx->typeof_num;
    if (tag == -6) {
        uint32_t lo = (uint32_t)v;
        if (lo == 0U) return ctx->typeof_undef;
        if (lo == 1U) return ctx->typeof_obj;
        if (lo == 4U) return AORTA_VAL_HOLE;
        return ctx->typeof_bool;
    }
    if (tag == -5) return ctx->typeof_str;
    if (tag == -3) return ctx->typeof_sym;
    if (tag == -2) return ctx->typeof_bigint;
    // tag == -4: object
    uint32_t oid = (uint32_t)v;
    if ((uint64_t)oid >= ctx->cells_len || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint32_t fl = ((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[oid].flags;
    uint32_t kind = fl & AORTA_CELL_KIND_MASK;
    if ((fl & AORTA_CELL_FLAG_ALIVE) == 0U || kind == AORTA_CELL_KIND_PROXY) return AORTA_VAL_HOLE;
    if ((kind - AORTA_CELL_KIND_FUNCTION) <= 2U) return ctx->typeof_fn;
    return ctx->typeof_obj;
}

// Zero-yield C-ABI `OP_TYPEOF_GLOBAL` fast path via `mega_cache` (tags 38/39/40).
// Kills 312K `typeof <global>` yields in Zod!
static uint64_t aorta_jit_typeof_global(
    const AortaBaselineCtxC *ctx,
    uint32_t str_id,
    uint64_t unused1,
    uint64_t unused2
) {
    (void)unused1;
    (void)unused2;
    if (ctx->mega_cache_ptr == 0) return AORTA_VAL_HOLE;
    uint32_t gshape = ctx->global_obj_shape;
    uint32_t idx = ((gshape ^ str_id ^ 0x517CC1B7U) * 0x9E3779B1U) >> 20;
    const AortaMegaEntryC *me = &((const AortaMegaEntryC *)(uintptr_t)ctx->mega_cache_ptr)[idx];
    uint32_t es = 0U;
    int ghit = 0;
    if (me->shape_id == gshape && me->key_id == str_id && me->aux_id == ctx->global_lex_epoch) {
        es = me->epoch_and_slot;
        if ((es >> 16) == ctx->mega_epoch) {
            uint32_t t = (es >> 12) & 0xFU;
            if (t >= AORTA_MEGA_TAG_GLOBAL_UNDEF && t <= AORTA_MEGA_TAG_GLOBAL_LEX) ghit = 1;
        }
    }
    if (!ghit && ctx->mega_victim_ptr != 0) {
        const AortaMegaEntryC *ve = &((const AortaMegaEntryC *)(uintptr_t)ctx->mega_victim_ptr)[aorta_mega_victim_hash(gshape, str_id)];
        if (ve->shape_id == gshape && ve->key_id == str_id && ve->aux_id == ctx->global_lex_epoch) {
            es = ve->epoch_and_slot;
            if ((es >> 16) == ctx->mega_epoch) {
                uint32_t t = (es >> 12) & 0xFU;
                if (t >= AORTA_MEGA_TAG_GLOBAL_UNDEF && t <= AORTA_MEGA_TAG_GLOBAL_LEX) ghit = 1;
            }
        }
    }
    if (!ghit) return AORTA_VAL_HOLE;
    uint32_t tag = (es >> 12) & 0xFU;
    if (tag == AORTA_MEGA_TAG_GLOBAL_UNDEF) {
        return ctx->typeof_undef;
    }
    uint32_t slot = es & 0x0FFFU;
    if (tag == AORTA_MEGA_TAG_GLOBAL_OBJ) {
        uint64_t v = AORTA_VAL_HOLE;
        if (slot < 4U) {
            if (((int64_t)ctx->global_this_val >> 48) != -4 || ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
            uint32_t goid = (uint32_t)ctx->global_this_val;
            if ((uint64_t)goid >= ctx->cells_len) return AORTA_VAL_HOLE;
            const AortaObjCellC *gcell = &((const AortaObjCellC *)(uintptr_t)ctx->cells_ptr)[goid];
            if (!aorta_cell_slot_ro(ctx, gcell, slot, &v)) return AORTA_VAL_HOLE;
        } else {
            uint32_t ov = slot - 4U;
            if (ov >= ctx->global_slots_len || ctx->global_slots_ptr == 0ULL) return AORTA_VAL_HOLE;
            v = ((const uint64_t *)(uintptr_t)ctx->global_slots_ptr)[ov];
        }
        return aorta_val_typeof_c(ctx, v);
    }
    if (tag == AORTA_MEGA_TAG_GLOBAL_LEX) {
        if (slot >= ctx->global_lex_len || ctx->global_lex_ptr == 0) return AORTA_VAL_HOLE;
        uint64_t v = ((const uint64_t *)(uintptr_t)ctx->global_lex_ptr)[slot];
        if (v == AORTA_VAL_HOLE) return AORTA_VAL_HOLE; // TDZ ReferenceError yields
        return aorta_val_typeof_c(ctx, v);
    }
    return AORTA_VAL_HOLE;
}

// Zero-yield C-ABI fused `for-of` dense Array/Map/Set Iterator.next (fn_id == 362)!
// Returns element Val on hit, AORTA_VAL_ITER_DONE when exhausted, or AORTA_VAL_HOLE on slow fallback.
static uint64_t aorta_jit_arr_iter_next(
    AortaBaselineCtxC *ctx,
    uint64_t iter_val,
    uint64_t callee_val,
    uint64_t unused
) {
    (void)unused;
    if (ctx->cells_ptr == 0ULL) return AORTA_VAL_HOLE;
    if (((int64_t)iter_val >> 48) != -4 || ((int64_t)callee_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t ioid = (uint32_t)iter_val;
    uint32_t coid = (uint32_t)callee_val;
    if ((uint64_t)ioid >= ctx->cells_len || (uint64_t)coid >= ctx->cells_len) return AORTA_VAL_HOLE;
    const AortaObjCellC *cells = (const AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    const AortaObjCellC *ccell = &cells[coid];
    if ((ccell->flags & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_MASK))
            != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_KIND_NATIVE_FN)
        || ccell->fast_id != 362U) {
        return AORTA_VAL_HOLE;
    }
    uint64_t val = AORTA_VAL_UNDEFINED;
    int done = 0;
    if (!aorta_jit_iter_step_c(ctx, ioid, &val, &done)) return AORTA_VAL_HOLE;
    return done ? AORTA_VAL_ITER_DONE : val;
}

// Wave 1E: Upvalue free-list fast-path cache keyed by `upvals_all_ptr` (zero JitBaselineCtx layout change!).
typedef struct {
    uint64_t upvals_ptr;
    uint64_t free_ptr;
    uint32_t free_len;
    uint32_t _pad;
} AortaUvFreeCacheC;

#if defined(_WIN32)
static __declspec(thread) AortaUvFreeCacheC g_aorta_uv_free = { 0ULL, 0ULL, 0U, 0U };
#else
static __thread AortaUvFreeCacheC g_aorta_uv_free = { 0ULL, 0ULL, 0U, 0U };
#endif

void aorta_jit_uv_free_set(uint64_t upvals_ptr, uint64_t free_ptr, uint32_t free_len) {
    g_aorta_uv_free.upvals_ptr = upvals_ptr;
    g_aorta_uv_free.free_ptr = free_ptr;
    g_aorta_uv_free.free_len = free_len;
}

uint32_t aorta_jit_uv_free_get_len(uint64_t upvals_ptr) {
    if (upvals_ptr != 0ULL && g_aorta_uv_free.upvals_ptr == upvals_ptr && g_aorta_uv_free.free_ptr != 0ULL) {
        return g_aorta_uv_free.free_len;
    }
    return 0xFFFFFFFFU;
}

// Wave 1E: Bulk slow-op header unpack (replaces ~30 per-field JitMem effect dispatches with 1 call!).
void aorta_jit_slow_op_unpack(uint64_t ctx_ptr, uint64_t *out, size_t out_len) {
    if (ctx_ptr == 0ULL || out == NULL || out_len < 20) return;
    const AortaBaselineCtxC *ctx = (const AortaBaselineCtxC *)(uintptr_t)ctx_ptr;
    uint64_t fp = ctx->top_js_fp;
    out[0] = fp;
    out[1] = (uint64_t)ctx->bf_active_chunk | ((uint64_t)ctx->bf_bump_word << 32);
    out[2] = (uint64_t)ctx->bf_nursery_chunk | ((uint64_t)ctx->bf_nursery_word << 32);
    out[3] = (uint64_t)ctx->bf_free0_len | ((uint64_t)ctx->bf_free1_len << 32);
    out[4] = (uint64_t)ctx->bf_free2_len | ((uint64_t)ctx->bf_free3_len << 32);
    out[5] = (uint64_t)ctx->nursery_span_start | ((uint64_t)ctx->nursery_oid_cur << 32);
    out[6] = (uint64_t)ctx->nursery_oid_end | ((uint64_t)ctx->jit_nursery_had_side_table << 32);
    out[7] = (uint64_t)ctx->nursery_log_len | ((uint64_t)ctx->bf_retired_len << 32);
    out[8] = (uint64_t)ctx->str_nursery_log_len | ((uint64_t)ctx->re_last_match_sid << 32);
    out[9] = (uint64_t)ctx->call_poly_len | ((uint64_t)ctx->str_nursery_free_len << 32);
    out[10] = ctx->str_nursery_free_ptr;
    if (fp != 0ULL) {
        const uint64_t *fpw = (const uint64_t *)(uintptr_t)fp;
        out[11] = fpw[0];
        out[12] = fpw[2];
        uint64_t raw_cb = fpw[3];
        out[13] = raw_cb;
        out[14] = fpw[4];
        out[15] = fpw[5];
        uint64_t cb_ptr = raw_cb & 0xFFFFFFFFFFFFFFFEULL;
        if (cb_ptr != 0ULL) {
            uint32_t fidx = 0U, rc_word = 0U;
            memcpy(&fidx, (const uint8_t *)(uintptr_t)(cb_ptr + 56U), 4U);
            memcpy(&rc_word, (const uint8_t *)(uintptr_t)(cb_ptr + 24U), 4U);
            out[16] = (uint64_t)fidx | ((uint64_t)((rc_word >> 16) & 0xFFFFU) << 32);
        } else {
            out[16] = 0ULL;
        }
    } else {
        out[11] = 0ULL; out[12] = 0ULL; out[13] = 0ULL;
        out[14] = 0ULL; out[15] = 0ULL; out[16] = 0ULL;
    }
    uint32_t uv_len = 0xFFFFFFFFU;
    if (ctx->upvals_all_ptr != 0ULL && g_aorta_uv_free.upvals_ptr == ctx->upvals_all_ptr && g_aorta_uv_free.free_ptr != 0ULL) {
        uv_len = g_aorta_uv_free.free_len;
    }
    g_aorta_uv_free.upvals_ptr = 0ULL;
    g_aorta_uv_free.free_ptr = 0ULL;
    g_aorta_uv_free.free_len = 0U;
    out[17] = (uint64_t)uv_len | ((uint64_t)ctx->re_last_match_start << 32);
    out[18] = (uint64_t)ctx->re_last_match_end | ((uint64_t)ctx->re_last_match_eng_idx << 32);
    out[19] = (uint64_t)ctx->global_wp_epoch | ((uint64_t)ctx->global_obj_shape << 32);
}

// Wave 1E: Bulk slow-op fast refresh (replaces ~31 per-field JitMem effect dispatches with 1 call!).
void aorta_jit_ctx_fast_refresh(uint64_t ctx_ptr, const uint64_t *in, size_t in_len) {
    if (ctx_ptr == 0ULL || in == NULL || in_len < 22) return;
    AortaBaselineCtxC *ctx = (AortaBaselineCtxC *)(uintptr_t)ctx_ptr;
    ctx->cells_len = in[0];
    ctx->fn_table_len = in[1];
    ctx->str_hot_len = in[2];
    ctx->bf_nursery_ptr = in[3];
    ctx->bf_bump_word = (uint32_t)in[4];
    ctx->bf_nursery_word = (uint32_t)(in[4] >> 32);
    ctx->bf_nursery_chunk = (uint32_t)in[5];
    ctx->large_bf_hdrs_len = (uint32_t)(in[5] >> 32);
    ctx->closure_hot_len = (uint32_t)in[6];
    ctx->map_hot_len = (uint32_t)(in[6] >> 32);
    ctx->set_hot_len = (uint32_t)in[7];
    ctx->regexp_hot_len = (uint32_t)(in[7] >> 32);
    ctx->dates_len = (uint32_t)in[8];
    ctx->bf_chunk_ptrs_len = (uint32_t)(in[8] >> 32);
    uint32_t cur_noid_cur = (uint32_t)in[9];
    ctx->nursery_span_start = cur_noid_cur;
    ctx->jit_nursery_had_side_table = 0U;
    ctx->nursery_oid_cur = cur_noid_cur;
    ctx->nursery_oid_end = (uint32_t)(in[9] >> 32);
    ctx->str_nursery_free_len = (uint32_t)in[10];
    ctx->call_poly_len = (uint32_t)(in[10] >> 32);
    ctx->global_wp_epoch = (uint32_t)in[11];
    ctx->resume_off = (uint32_t)(in[11] >> 32);
    uint32_t new_budget = (uint32_t)in[12];
    if (new_budget != 0U) ctx->backedge_budget = new_budget;
    uint32_t uv_len = (uint32_t)(in[12] >> 32);
    g_aorta_uv_free.upvals_ptr = in[13];
    g_aorta_uv_free.free_ptr = in[14];
    g_aorta_uv_free.free_len = uv_len;
    if (in[15] != 0xFFFFFFFFFFFFFFFFULL) {
        ctx->bf_free0_ptr = in[15];
        ctx->bf_free1_ptr = in[16];
        ctx->bf_free2_ptr = in[17];
        ctx->bf_free3_ptr = in[18];
        ctx->bf_free0_len = (uint32_t)in[19];
        ctx->bf_free1_len = (uint32_t)(in[19] >> 32);
        ctx->bf_free2_len = (uint32_t)in[20];
        ctx->bf_free3_len = (uint32_t)(in[20] >> 32);
    }
    ctx->shape_protos_len = (uint32_t)in[21];
}

// Zero-yield C-ABI nursery allocator writing directly into canonical `ObjCell` + `bf_chunks`
// for OP_NEW_OBJECT_LIT (mode 0), OP_NEW_ARRAY (mode 1), OP_MAKE_CLOSURE (mode 2), OP_NEW_OBJECT (mode 3),
// OP_NEW_BOX (mode 4), and OP_REBOX_BOX (mode 5).
// Returns boxed Val.object(oid) / TAG_UPVAL_BOX|uid on hit, AORTA_VAL_HOLE on miss/nursery-empty (caller yields).
static uint64_t aorta_jit_alloc_fast(
    AortaBaselineCtxC *ctx,
    uint64_t mode,
    uint64_t arg2,
    const uint64_t *src_regs
) {
    if (mode == 4ULL || mode == 5ULL) {
        // Wave 1E: Zero-yield D6 OP_NEW_BOX (mode 4: arg2=init_val) / OP_REBOX_BOX (mode 5: arg2=cur_box_val).
        uint64_t uptr = ctx->upvals_all_ptr;
        if (uptr == 0ULL || g_aorta_uv_free.upvals_ptr != uptr
            || g_aorta_uv_free.free_ptr == 0ULL || g_aorta_uv_free.free_len == 0U) {
            return AORTA_VAL_HOLE;
        }
        AortaUpvalueC *uvs = (AortaUpvalueC *)(uintptr_t)uptr;
        uint64_t init_val = arg2;
        if (mode == 5ULL) {
            if ((arg2 >> 48) == 0xFFFFULL) {
                init_val = uvs[(uint32_t)arg2].val;
            }
        }
        uint32_t new_len = g_aorta_uv_free.free_len - 1U;
        g_aorta_uv_free.free_len = new_len;
        uint32_t uid = ((const uint32_t *)(uintptr_t)g_aorta_uv_free.free_ptr)[new_len];
        AortaUpvalueC *dst = &uvs[uid];
        dst->is_open = 0U;
        dst->stack_slot = 0U;
        dst->val = init_val;
        // 5-tag generational write barrier: heap-ref tag in -5..-1 (>= 0xFFFB) marks uv_card_table[uid >> 4] = 1!
        int64_t vtag = (int64_t)init_val >> 48;
        if ((uint64_t)(vtag + 5) <= 4ULL && ctx->uv_card_table_ptr != 0ULL) {
            ((uint8_t *)(uintptr_t)ctx->uv_card_table_ptr)[uid >> 4] = 1U;
        }
        return 0xFFFF000000000000ULL | (uint64_t)uid;
    }

    if (ctx->nursery_oid_cur >= ctx->nursery_oid_end || ctx->cells_ptr == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;

    if (mode == 0ULL) {
        // OP_NEW_OBJECT_LIT: arg2 = global_tpl_idx, src_regs = &regs[vstart]
        if (ctx->tpl_cache_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaJitObjLitTplC *tpl = &((const AortaJitObjLitTplC *)(uintptr_t)ctx->tpl_cache_ptr)[(uint32_t)arg2];
        uint32_t shape = tpl->shape_id;
        if (shape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
        uint32_t cnt = tpl->count;
        uint32_t bid = AORTA_NO_BF;
        uint64_t bptr = 0ULL;
        uint32_t il_field = cnt;
        uint32_t bf_flag = 0U;
        if (cnt > 4U) {
            uint32_t ov_cnt = cnt - 4U;
            if (aorta_bf_slab_alloc_nursery(ctx, ov_cnt, ov_cnt, 0xFFFFU, 0U, 0U, &bid, &bptr) == 0U) {
                return AORTA_VAL_HOLE;
            }
            memcpy((void *)(uintptr_t)bptr, src_regs + 4U, (size_t)ov_cnt * sizeof(uint64_t));
            il_field = AORTA_CELL_INLINE_OVERFLOW;
            bf_flag = AORTA_CELL_FLAG_HAS_BF | AORTA_CELL_FLAG_NURSERY_BF;
        }
        uint32_t oid = ctx->nursery_oid_cur++;
        AortaObjCellC *cell = &cells[oid];
        cell->shape_id = shape;
        cell->alloc_meta = 0U;
        cell->flags = AORTA_CELL_KIND_PLAIN
            | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
            | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_NO_HAS_INSTANCE
            | bf_flag | (il_field << AORTA_CELL_INLINE_LEN_SHIFT);
        cell->aux = AORTA_NO_OBJ;
        cell->fast_id = 0U;
        cell->bf_id = bid;
        cell->bf_ptr = bptr;
        if (cnt >= 4U) {
            cell->s[0] = src_regs[0];
            cell->s[1] = src_regs[1];
            cell->s[2] = src_regs[2];
            cell->s[3] = src_regs[3];
        } else {
            aorta_cell_init_inline_undef(cell);
            for (uint32_t i = 0; i < cnt; i++) cell->s[i] = src_regs[i];
        }
        return AORTA_TAG_OBJECT | (uint64_t)oid;
    }

    if (mode == 1ULL) {
        // OP_NEW_ARRAY: arg2 = count, src_regs = &regs[vstart]
        uint32_t cnt = (uint32_t)arg2;
        uint32_t need = (cnt < 2U) ? 2U : cnt;
        uint32_t bid = AORTA_NO_BF;
        uint64_t bptr = 0ULL;
        if (aorta_bf_slab_alloc_nursery(ctx, need, 0U, 0U, cnt, 0xFFFFU, &bid, &bptr) == 0U) {
            return AORTA_VAL_HOLE;
        }
        uint64_t *edst = (uint64_t *)(uintptr_t)bptr;
        uint32_t ek = 0U;
        for (uint32_t i = 0; i < cnt; i++) {
            uint64_t v = src_regs[i];
            edst[i] = v;
            uint32_t vk = aorta_elem_kind_for_val_bits(v);
            if (vk > ek) ek = vk;
        }
        if (ctx->shape_root_array == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
        uint32_t oid = ctx->nursery_oid_cur++;
        AortaObjCellC *cell = &cells[oid];
        cell->shape_id = ctx->shape_root_array;
        cell->alloc_meta = 0U;
        cell->flags = AORTA_CELL_KIND_ARRAY
            | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
            | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_HAS_BF
            | AORTA_CELL_FLAG_NURSERY_BF
            | AORTA_CELL_FLAG_NO_HAS_INSTANCE
            | (ek << AORTA_CELL_ELEM_KIND_SHIFT);
        cell->aux = cnt;
        cell->fast_id = 0U;
        cell->bf_id = bid;
        cell->bf_ptr = bptr;
        aorta_cell_init_inline_undef(cell);
        return AORTA_TAG_OBJECT | (uint64_t)oid;
    }

    if (mode == 2ULL) {
        // OP_MAKE_CLOSURE: arg2 = child_func_idx, src_regs = active frame's BL_REGS
        if (ctx->nursery_log_len >= ctx->nursery_alloc_cap || ctx->nursery_log_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        uint32_t cfidx = (uint32_t)arg2;
        if ((uint64_t)cfidx >= ctx->fn_meta_len || ctx->fn_meta_ptr == 0ULL) return AORTA_VAL_HOLE;
        const AortaJitFnMetaC *meta = &((const AortaJitFnMetaC *)(uintptr_t)ctx->fn_meta_ptr)[cfidx];
        uint32_t ctor_flag = ((meta->flags & AORTA_FN_META_IS_CTOR) != 0U) ? AORTA_CELL_FLAG_IS_CTOR : 0U;
        if ((meta->flags & AORTA_FN_META_ZERO_UPVALS) != 0U) {
            if (ctx->shape_root_function == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
            uint32_t oid = ctx->nursery_oid_cur++;
            ctx->jit_nursery_had_side_table = 1U;
            ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0x40000000U | oid;
            AortaObjCellC *cell = &cells[oid];
            cell->shape_id = ctx->shape_root_function;
            cell->alloc_meta = 0U;
            cell->flags = AORTA_CELL_KIND_FUNCTION
                | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
                | AORTA_CELL_FLAG_FAST_PROTO
                | ctor_flag | AORTA_CELL_FLAG_NO_HAS_INSTANCE | AORTA_CELL_FLAG_ZERO_UPVALS;
            cell->aux = AORTA_NO_OBJ;
            cell->fast_id = cfidx;
            cell->bf_id = AORTA_NO_BF;
            cell->bf_ptr = 0ULL;
            aorta_cell_init_inline_undef(cell);
            return AORTA_TAG_OBJECT | (uint64_t)oid;
        }
        if ((meta->flags & AORTA_FN_META_FAST_UPVALS) == 0U) return AORTA_VAL_HOLE;
        uint32_t ucnt = (uint32_t)meta->upval_count;
        if (ucnt == 0U || ucnt > 8U) return AORTA_VAL_HOLE;
        uint32_t uids[8];
        for (uint32_t i = 0; i < ucnt; i++) {
            uint16_t packed = meta->uv[i];
            uint32_t idx = (uint32_t)(packed & 0x7FFFU);
            if ((packed & 0x8000U) == 0U) {
                if (ctx->top_js_fp == 0ULL) return AORTA_VAL_HOLE;
                const uint64_t *fp = (const uint64_t *)(uintptr_t)ctx->top_js_fp;
                uint64_t callee_v = fp[2];
                if ((callee_v >> 48) != 0xFFFCULL) return AORTA_VAL_HOLE;
                uint32_t pcoid = (uint32_t)callee_v;
                if ((uint64_t)pcoid >= ctx->cells_len) return AORTA_VAL_HOLE;
                uint32_t pcid = cells[pcoid].aux;
                uint32_t uid;
                if (pcid == AORTA_NO_OBJ) {
                    // Nursery-allocated parent closure: upval IDs live directly in its nursery slab `bf_ptr`!
                    if ((cells[pcoid].flags & AORTA_CELL_FLAG_NURSERY_BF) == 0U || cells[pcoid].bf_ptr == 0ULL) {
                        return AORTA_VAL_HOLE;
                    }
                    uint16_t p_uv_len = ((const uint16_t *)(uintptr_t)cells[pcoid].bf_ptr)[-2];
                    if (idx >= (uint32_t)p_uv_len) return AORTA_VAL_HOLE;
                    uid = ((const uint32_t *)(uintptr_t)cells[pcoid].bf_ptr)[idx];
                } else {
                    if (ctx->closure_hot_ptr == 0ULL || pcid >= ctx->closure_hot_len) return AORTA_VAL_HOLE;
                    const AortaClosureHotC *pch = &((const AortaClosureHotC *)(uintptr_t)ctx->closure_hot_ptr)[pcid];
                    if (idx >= pch->uv_len) return AORTA_VAL_HOLE;
                    if (pch->uv_len <= 4U && pch->uv_ptr == 0ULL) {
                        uid = pch->uv_inline[idx];
                    } else {
                        if (pch->uv_ptr == 0ULL) return AORTA_VAL_HOLE;
                        uid = ((const uint32_t *)(uintptr_t)pch->uv_ptr)[idx];
                    }
                }
                if (uid == AORTA_NO_OBJ) return AORTA_VAL_HOLE;
                uids[i] = uid;
            } else {
                // D6 eager upvalue box: captured local holds TAG_UPVAL_BOX | uid!
                if (src_regs == NULL || (src_regs[idx] >> 48) != 0xFFFFULL) return AORTA_VAL_HOLE;
                uids[i] = (uint32_t)src_regs[idx];
            }
        }
        // Stash 1..8 u32 upvalue IDs in a Class-0/1 nursery slab block (drained into ClosureData by vm_drain_jit_nursery_and_wb).
        uint32_t bid = AORTA_NO_BF;
        uint64_t bptr = 0ULL;
        uint32_t c_words = (ucnt <= 4U) ? 2U : 4U;
        if (aorta_bf_slab_alloc_nursery(ctx, c_words, 0U, 0U, ucnt, c_words, &bid, &bptr) == 0U) {
            return AORTA_VAL_HOLE;
        }
        uint32_t *udst = (uint32_t *)(uintptr_t)bptr;
        for (uint32_t i = 0; i < ucnt; i++) udst[i] = uids[i];
        if (ctx->shape_root_function == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
        uint32_t oid = ctx->nursery_oid_cur++;
        ctx->jit_nursery_had_side_table = 1U;
        ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = 0x40000000U | oid;
        AortaObjCellC *cell = &cells[oid];
        cell->shape_id = ctx->shape_root_function;
        cell->alloc_meta = 0U;
        cell->flags = AORTA_CELL_KIND_FUNCTION
            | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
            | AORTA_CELL_FLAG_FAST_PROTO
            | ctor_flag | AORTA_CELL_FLAG_NO_HAS_INSTANCE
            | AORTA_CELL_FLAG_HAS_BF | AORTA_CELL_FLAG_NURSERY_BF;
        cell->aux = AORTA_NO_OBJ;
        cell->fast_id = cfidx;
        cell->bf_id = bid;
        cell->bf_ptr = bptr;
        aorta_cell_init_inline_undef(cell);
        return AORTA_TAG_OBJECT | (uint64_t)oid;
    }

    // mode == 3ULL: OP_NEW_OBJECT (empty Plain object with inline 4-slot storage)
    if (ctx->shape_root_object == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
    uint32_t oid = ctx->nursery_oid_cur++;
    AortaObjCellC *cell = &cells[oid];
    cell->shape_id = ctx->shape_root_object;
    cell->alloc_meta = 0U;
    cell->flags = AORTA_CELL_KIND_PLAIN
        | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
        | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_NO_HAS_INSTANCE;
    cell->aux = AORTA_NO_OBJ;
    cell->fast_id = 0U;
    cell->bf_id = AORTA_NO_BF;
    cell->bf_ptr = 0ULL;
    aorta_cell_init_inline_undef(cell);
    return AORTA_TAG_OBJECT | (uint64_t)oid;
}

// Zero-yield C-ABI `OP_NEW` constructor validation & nursery instance allocation!
// Validates IS_CTOR + direct-callable non-derived BaselineVal target + cached `callee.prototype`,
// bumps `ctx->nursery_oid_cur++` and initializes `ObjCell` directly in `Heap.objects`!
static uint64_t aorta_jit_new_alloc(
    AortaBaselineCtxC *ctx,
    uint64_t callee_val,
    uint64_t unused1,
    uint64_t unused2
) {
    (void)unused1;
    (void)unused2;
    if (((int64_t)callee_val >> 48) != -4) return AORTA_VAL_HOLE;
    if (ctx->nursery_oid_cur >= ctx->nursery_oid_end
        || ctx->cells_ptr == 0ULL
        || ctx->mega_cache_ptr == 0ULL || ctx->fn_table_ptr == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    uint32_t coid = (uint32_t)callee_val;
    if ((uint64_t)coid >= ctx->cells_len) return AORTA_VAL_HOLE;
    AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    const AortaObjCellC *ccell = &cells[coid];
    uint32_t cfl = ccell->flags;
    if ((cfl & (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_IS_CTOR | AORTA_CELL_KIND_MASK))
        != (AORTA_CELL_FLAG_ALIVE | AORTA_CELL_FLAG_IS_CTOR | AORTA_CELL_KIND_FUNCTION)) {
        return AORTA_VAL_HOLE;
    }
    uint32_t fidx = ccell->fast_id;
    if ((uint64_t)fidx >= ctx->fn_table_len) return AORTA_VAL_HOLE;
    uint64_t cb_addr = ((const uint64_t *)(uintptr_t)ctx->fn_table_ptr)[fidx];
    if (cb_addr == 0ULL) return AORTA_VAL_HOLE;
    const AortaNativeCodeBlockC *cb = (const AortaNativeCodeBlockC *)(uintptr_t)cb_addr;
    if (cb->bl_entry_addr == 0ULL
        || (cb->flags & (AORTA_CALL_TARGET_CAN_DIRECT | AORTA_CALL_TARGET_CLASS_CTOR)) == 0U
        || (cb->flags & AORTA_CALL_TARGET_DERIVED_CTOR) != 0U) {
        return AORTA_VAL_HOLE;
    }
    uint32_t cshape = ccell->shape_id;
    if (cshape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
    const AortaMegaEntryC *me = aorta_mega_find_own(ctx, cshape, 2U, AORTA_MEGA_TAG_SET_OWN);
    if (me == NULL) return AORTA_VAL_HOLE;
    uint32_t pslot = me->epoch_and_slot & 0x0FFFU;
    uint64_t pval = 0ULL;
    if (!aorta_cell_slot_ro(ctx, ccell, pslot, &pval)) return AORTA_VAL_HOLE;
    uint32_t inst_proto = (((int64_t)pval >> 48) == -4) ? (uint32_t)pval : ctx->object_proto_oid;
    if ((uint64_t)inst_proto >= ctx->cells_len) return AORTA_VAL_HOLE;
    uint32_t inst_shape = AORTA_NO_SHAPE;
    if (inst_proto == ctx->object_proto_oid) {
        inst_shape = ctx->shape_root_object;
    } else {
        const AortaObjCellC *pcell = &cells[inst_proto];
        uint32_t rsh = pcell->alloc_meta;
        if (rsh != 0U && rsh != AORTA_NO_SHAPE
            && (pcell->flags & AORTA_CELL_FLAG_PROTO_WATCHED) != 0U
            && ctx->shape_protos_ptr != 0ULL
            && (uint64_t)rsh < ctx->shape_protos_len
            && ((const uint32_t *)(uintptr_t)ctx->shape_protos_ptr)[rsh] == inst_proto) {
            inst_shape = rsh;
        }
    }
    if (inst_shape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;

    uint32_t oid = ctx->nursery_oid_cur++;
    AortaObjCellC *cell = &cells[oid];
    cell->shape_id = inst_shape;
    cell->alloc_meta = 0U;
    cell->flags = AORTA_CELL_KIND_PLAIN
        | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
        | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_NO_HAS_INSTANCE;
    cell->aux = AORTA_NO_OBJ;
    cell->fast_id = 0U;
    cell->bf_id = AORTA_NO_BF;
    cell->bf_ptr = 0ULL;
    aorta_cell_init_inline_undef(cell);
    return AORTA_TAG_OBJECT | (uint64_t)oid;
}

// Zero-yield C-ABI `OP_LOAD_ARGUMENTS` nursery fast path (strict & sloppy)!
static uint64_t aorta_jit_alloc_args(
    AortaBaselineCtxC *ctx,
    uint64_t is_sloppy,
    uint64_t unused1,
    uint64_t unused2
) {
    (void)unused1;
    (void)unused2;
    if (ctx->nursery_oid_cur >= ctx->nursery_oid_end
        || ctx->cells_ptr == 0ULL
        || ctx->top_js_fp == 0ULL
        || ctx->args_arr_proto_shape == AORTA_NO_SHAPE) {
        return AORTA_VAL_HOLE;
    }
    AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    if ((uint64_t)ctx->array_proto_oid >= ctx->cells_len) return AORTA_VAL_HOLE;
    const AortaObjCellC *ap_cell = &cells[ctx->array_proto_oid];
    uint64_t ap_iter = 0ULL;
    if (ap_cell->shape_id != ctx->args_arr_proto_shape
        || !aorta_cell_slot_ro(ctx, ap_cell, ctx->args_iter_slot, &ap_iter)
        || ap_iter != ctx->args_iter_val) {
        return AORTA_VAL_HOLE;
    }

    const uint64_t *fp = (const uint64_t *)(uintptr_t)ctx->top_js_fp;
    uint64_t callee_v = fp[2];
    uint32_t closure_oid = ((callee_v >> 48) == 0xFFFCULL) ? (uint32_t)callee_v : AORTA_NO_OBJ;
    uint64_t argc_flags = fp[4];
    uint32_t argc = (uint32_t)argc_flags;
    uint32_t padded_n = (uint32_t)(argc_flags >> 48);
    if (argc > padded_n) return AORTA_VAL_HOLE;
    const uint64_t *asrc = fp + 6;
    int sloppy = (is_sloppy != 0ULL) && (closure_oid != AORTA_NO_OBJ);
    uint32_t target_shape = sloppy ? ctx->args_shape_sloppy : ctx->args_shape_strict;
    if (target_shape == AORTA_NO_SHAPE || argc > 64U) return AORTA_VAL_HOLE;
    uint32_t bid = AORTA_NO_BF;
    uint64_t bptr = 0ULL;
    if (argc > 0U) {
        if (aorta_bf_slab_alloc_nursery(ctx, argc, 0U, 0U, argc, 0xFFFFU, &bid, &bptr) == 0U) {
            return AORTA_VAL_HOLE;
        }
        memcpy((void *)(uintptr_t)bptr, asrc, (size_t)argc * sizeof(uint64_t));
    }
    uint32_t oid = ctx->nursery_oid_cur++;
    AortaObjCellC *cell = &cells[oid];
    uint32_t slen = sloppy ? 3U : 2U;
    cell->shape_id = target_shape;
    cell->alloc_meta = 0U;
    cell->flags = AORTA_CELL_KIND_ARGUMENTS
        | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
        | AORTA_CELL_FLAG_NO_HAS_INSTANCE
        | (bid != AORTA_NO_BF ? (AORTA_CELL_FLAG_HAS_BF | AORTA_CELL_FLAG_NURSERY_BF) : 0U)
        | AORTA_CELL_ELEM_KIND_VAL
        | (slen << AORTA_CELL_INLINE_LEN_SHIFT);
    cell->aux = argc;
    cell->fast_id = 0U;
    cell->bf_id = bid;
    cell->bf_ptr = bptr;
    cell->s[0] = AORTA_TAG_INT32 | (uint64_t)argc;
    cell->s[1] = ctx->args_iter_val;
    cell->s[2] = sloppy ? (AORTA_TAG_OBJECT | (uint64_t)closure_oid) : AORTA_VAL_UNDEFINED;
    cell->s[3] = AORTA_VAL_UNDEFINED;
    return AORTA_TAG_OBJECT | (uint64_t)oid;
}

// Cold NOINLINE C-ABI helper for Pillar 5 cold-branch `OPT_MAT_OBJ`:
// Allocates a 64 B `ObjCell` (plus overflow-only slab `ObjButterfly` if `field_count > 4`)
// directly via contiguous Immix `nursery_oid_cur++` + `bf_nursery`, writes `s[0..3]` and overflow
// slots `4..field_count-1`, and returns `Val.object(oid)` (or `AORTA_VAL_HOLE` on nursery empty).
AORTA_NOINLINE uint64_t aorta_jit_new_obj_mat(
    AortaBaselineCtxC *ctx,
    uint32_t shape_id,
    uint32_t field_count,
    const uint64_t *vals
) {
    if (ctx == NULL || ctx->nursery_oid_cur >= ctx->nursery_oid_end
        || ctx->cells_ptr == 0ULL || shape_id == AORTA_NO_SHAPE) {
        return AORTA_VAL_HOLE;
    }
    if (field_count > 0U && vals == NULL) return AORTA_VAL_HOLE;
    if (field_count > (4U + AORTA_BF_SLAB_MAX_DATA_WORDS)) return AORTA_VAL_HOLE;
    uint32_t bid = AORTA_NO_BF;
    uint64_t bptr = 0ULL;
    uint32_t il_field = field_count;
    uint32_t bf_flag = 0U;
    if (field_count > 4U) {
        uint32_t ov_cnt = field_count - 4U;
        if (aorta_bf_slab_alloc_nursery(ctx, ov_cnt, ov_cnt, 0xFFFFU, 0U, 0U, &bid, &bptr) == 0U) {
            return AORTA_VAL_HOLE;
        }
        memcpy((void *)(uintptr_t)bptr, vals + 4U, (size_t)ov_cnt * sizeof(uint64_t));
        il_field = AORTA_CELL_INLINE_OVERFLOW;
        bf_flag = AORTA_CELL_FLAG_HAS_BF | AORTA_CELL_FLAG_NURSERY_BF;
    }
    uint32_t oid = ctx->nursery_oid_cur++;
    AortaObjCellC *cells = (AortaObjCellC *)(uintptr_t)ctx->cells_ptr;
    AortaObjCellC *cell = &cells[oid];
    cell->shape_id = shape_id;
    cell->alloc_meta = 0U;
    cell->flags = AORTA_CELL_KIND_PLAIN
        | AORTA_CELL_FLAG_EXTENSIBLE | AORTA_CELL_FLAG_ALIVE
        | AORTA_CELL_FLAG_FAST_PROTO | AORTA_CELL_FLAG_NO_HAS_INSTANCE
        | bf_flag | (il_field << AORTA_CELL_INLINE_LEN_SHIFT);
    cell->aux = AORTA_NO_OBJ;
    cell->fast_id = 0U;
    cell->bf_id = bid;
    cell->bf_ptr = bptr;
    if (field_count >= 4U) {
        cell->s[0] = vals[0];
        cell->s[1] = vals[1];
        cell->s[2] = vals[2];
        cell->s[3] = vals[3];
    } else {
        aorta_cell_init_inline_undef(cell);
        for (uint32_t i = 0; i < field_count; i++) cell->s[i] = vals[i];
    }
    return AORTA_TAG_OBJECT | (uint64_t)oid;
}

uint64_t aorta_jit_helper_addr(uint32_t tag) {
    switch (tag) {
        case 1: return (uint64_t)(uintptr_t)&aorta_jit_mega_set_trans;
        case 2: return (uint64_t)(uintptr_t)&aorta_jit_call_native_fast;
        case 3: return (uint64_t)(uintptr_t)&aorta_jit_mega_get_elem;
        case 4: return (uint64_t)(uintptr_t)&aorta_jit_instanceof;
        case 5: return (uint64_t)(uintptr_t)&aorta_jit_typeof_global;
        case 6: return (uint64_t)(uintptr_t)&aorta_jit_arr_iter_next;
        case 7: return (uint64_t)(uintptr_t)&aorta_jit_alloc_fast;
        case 8: return (uint64_t)(uintptr_t)&aorta_jit_new_alloc;
        case 9: return (uint64_t)(uintptr_t)&aorta_jit_alloc_args;
        case 10: return (uint64_t)(uintptr_t)&aorta_jit_str_add_c;
        case 11: return (uint64_t)(uintptr_t)&aorta_jit_new_obj_mat;
        default: return 0;
    }
}
