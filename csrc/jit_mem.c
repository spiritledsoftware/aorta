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

static uint32_t aorta_jit_slow_op_c_tramp(uint64_t ctx_ptr, uint32_t yield_pc, uint32_t op_tag) {
    if (ctx_ptr == 0) {
        return 2U; // SLOW_OP_RET_UNWIND
    }
    const uint8_t *b = (const uint8_t *)(uintptr_t)ctx_ptr;
    uint64_t cb_ctx_raw = 0;
    uint64_t cb_raw = 0;
    memcpy(&cb_ctx_raw, b + 592, sizeof(cb_ctx_raw));
    memcpy(&cb_raw, b + 696, sizeof(cb_raw));
    if (cb_raw == 0) {
        return 2U;
    }
    bjs_slow_op_cb_t cb = (bjs_slow_op_cb_t)(uintptr_t)cb_raw;
    void *cb_ctx = (void *)(uintptr_t)cb_ctx_raw;
    return cb(ctx_ptr, yield_pc, op_tag, cb_ctx);
}

AORTA_NOINLINE uint64_t aorta_jit_call_baseline(uint64_t fn_addr, void *ctx, size_t ctx_len) {
    if (fn_addr == 0 || ctx == NULL || ctx_len < 1) {
        return 1ULL;
    }
    AORTA_MEM_BARRIER();
    uint64_t rc = ((bjs_baseline_fn_t)(uintptr_t)fn_addr)(ctx);
    AORTA_MEM_BARRIER();
    return rc;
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
    memcpy(&saved_vm_ptr, b + 592, sizeof(saved_vm_ptr));
    memcpy(&saved_fn_slow_op, b + 600, sizeof(saved_fn_slow_op));
    memcpy(&saved_cb, b + 696, sizeof(saved_cb));

    uint64_t new_vm_ptr = (uint64_t)(uintptr_t)cb_ctx;
    uint64_t new_fn_slow_op = (cb != NULL) ? (uint64_t)(uintptr_t)&aorta_jit_slow_op_c_tramp : 0ULL;
    uint64_t new_cb = (uint64_t)(uintptr_t)cb;
    memcpy(b + 592, &new_vm_ptr, sizeof(new_vm_ptr));
    memcpy(b + 600, &new_fn_slow_op, sizeof(new_fn_slow_op));
    memcpy(b + 696, &new_cb, sizeof(new_cb));
    AORTA_MEM_BARRIER();
    uint64_t rc = ((bjs_baseline_fn_t)(uintptr_t)fn_addr)(ctx);
    AORTA_MEM_BARRIER();
    memcpy(b + 592, &saved_vm_ptr, sizeof(saved_vm_ptr));
    memcpy(b + 600, &saved_fn_slow_op, sizeof(saved_fn_slow_op));
    memcpy(b + 696, &saved_cb, sizeof(saved_cb));
    return rc;
}

AORTA_NOINLINE void aorta_jit_read_u64_into(uint64_t *dst, size_t dst_len, uint64_t src_addr, uint64_t count) {
    if (count > 0 && dst != NULL && src_addr != 0 && count <= dst_len) {
        AORTA_MEM_BARRIER();
        memcpy(dst, (const void *)(uintptr_t)src_addr, (size_t)count * sizeof(uint64_t));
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
#define AORTA_OBJ_HOT_STALE_SHAPE      0xFFFFFFFDU
#define AORTA_JIT_OBJ_KIND_STALE       7U
#define AORTA_JIT_OBJ_KIND_EXOTIC      8U
#define AORTA_JIT_OBJ_KIND_MAP         9U
#define AORTA_JIT_OBJ_KIND_SET         10U
#define AORTA_JIT_OBJ_KIND_WEAKMAP     11U
#define AORTA_JIT_OBJ_KIND_WEAKSET     12U
#define AORTA_JIT_OBJ_KIND_ARGUMENTS   13U
#define AORTA_JIT_OBJ_KIND_REGEXP      14U
#define AORTA_JIT_OBJ_KIND_DATE        15U
#define AORTA_JIT_OBJ_KIND_PROMISE     16U
#define AORTA_STR_NURSERY_SLICE_ASCII  1U
#define AORTA_STR_NURSERY_SLICE_UTF16  2U
#define AORTA_STR_NURSERY_INLINE_ASCII 3U
#define AORTA_MAP_BUCKET_EMPTY         0xFFFFFFFFU
#define AORTA_MAP_BUCKET_TOMB          0xFFFFFFFEU
#define AORTA_OBJ_HOT_FLAG_SLOT_LOGGED 0x800U
#define AORTA_OBJ_HOT_FLAG_FAST_PROTO  0x4000U
#define AORTA_OBJ_HOT_FLAG_INLINE_SLOTS 0x8000U
#define AORTA_OBJ_HOT_FLAG_IS_CTOR     0x10000U
#define AORTA_OBJ_HOT_FLAG_OLD         0x20000U
#define AORTA_OBJ_HOT_FLAG_REMEMBERED  0x40000U
#define AORTA_OBJ_HOT_FLAG_NURSERY_ELEMS 0x80000U
#define AORTA_OBJ_HOT_FLAG_NURSERY_NEW 0x100000U
#define AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE 0x200000U
#define AORTA_OBJ_HOT_ELEM_KIND_SHIFT  22U
#define AORTA_OBJ_HOT_ELEM_KIND_MASK   0x00C00000U
#define AORTA_OBJ_HOT_ELEM_KIND_I32    0x00000000U
#define AORTA_OBJ_HOT_ELEM_KIND_F64    0x00400000U
#define AORTA_OBJ_HOT_ELEM_KIND_VAL    0x00800000U
#define AORTA_OBJ_HOT_ELEM_KIND_HOLEY  0x00C00000U

static AORTA_ALWAYS_INLINE uint32_t aorta_elem_kind_for_val_bits(uint64_t v) {
    int64_t tag = (int64_t)v >> 48;
    if (tag == -7) return 0U; // PACKED_I32
    if (tag < -7 || tag > -2) return 1U; // PACKED_F64
    if (v == AORTA_VAL_HOLE) return 3U; // HOLEY
    return 2U; // PACKED_VAL
}

static AORTA_ALWAYS_INLINE uint32_t aorta_widen_elem_kind_kf(uint32_t kf, uint64_t v) {
    uint32_t cur = (kf & AORTA_OBJ_HOT_ELEM_KIND_MASK) >> AORTA_OBJ_HOT_ELEM_KIND_SHIFT;
    if (cur == 3U) return kf;
    uint32_t vk = aorta_elem_kind_for_val_bits(v);
    if (vk > cur) {
        return (kf & ~AORTA_OBJ_HOT_ELEM_KIND_MASK) | (vk << AORTA_OBJ_HOT_ELEM_KIND_SHIFT);
    }
    return kf;
}
#define AORTA_NURSERY_ARGS_MAGIC       0x41524753U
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

typedef struct {
    uint32_t shape_id;       // +0
    uint32_t proto;          // +4
    uint32_t kind_flags;     // +8
    uint32_t array_len;      // +12
    uint32_t func_idx;       // +16
    uint32_t slots_len;      // +20
    uint64_t slots_ptr;      // +24
    uint64_t elems_ptr;      // +32
    uint32_t elems_len;      // +40
    uint32_t elems_cap;      // +44
    uint32_t slots_cap;      // +48
    uint32_t pad0_hi;        // +52
    uint64_t pad1;           // +56
} AortaObjHotC;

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
    uint16_t uv[4];          // +8..+15 (bit 15: is_local, bits 0..14: index)
} AortaJitFnMetaC;

typedef char aorta_fn_meta_size_check[(sizeof(AortaJitFnMetaC) == 16) ? 1 : -1];

typedef struct {
    uint64_t entry_addr;       // +0
    uint64_t pics_ptr;         // +8
    uint64_t esm_ptr;          // +16
    uint16_t param_count;      // +24
    uint16_t reg_count;        // +26
    uint32_t flags;            // +28
    uint64_t fast_entry_addr;  // +32
    uint64_t call_ics_ptr;     // +40
    uint64_t pad0;             // +48
    uint64_t pad1;             // +56
} AortaJitCallTargetC;

typedef char aorta_call_target_size_check[(sizeof(AortaJitCallTargetC) == 64) ? 1 : -1];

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

typedef struct {
    uint32_t func_idx;         // +0
    uint32_t closure_oid;      // +4
    uint32_t base_reg_u32;     // +8
    uint32_t regs_restore;     // +12
    uint64_t this_val;         // +16
    uint32_t caller_pc;        // +24
    uint16_t ret_reg;          // +28
    uint16_t reg_count;        // +30
    uint32_t arg_vals_start;   // +32
    uint32_t argc;             // +36
    uint64_t saved_uv_ids_ptr; // +40
    uint32_t saved_uv_ids_len; // +48
    uint32_t pad0;             // +52
    uint64_t saved_esm_ptr;    // +56
} AortaJitNativeFrameC;

// Full view of JitBaselineCtx matching exact byte offsets in `src/jit_ffi.blood` (704 bytes).
typedef struct {
    uint64_t regs_ptr;           // +0
    uint64_t all_regs_ptr;       // +8
    uint64_t obj_hot_ptr;        // +16
    uint64_t obj_hot_len;        // +24
    uint64_t upvals_all_ptr;     // +32
    uint64_t uv_ids_ptr;         // +40
    uint64_t uv_ids_len;         // +48
    uint64_t pics_ptr;           // +56
    uint64_t this_val;           // +64
    uint64_t ret_val;            // +72
    uint32_t resume_off;         // +80
    uint32_t yield_pc;           // +84
    uint32_t backedge_budget;    // +88
    uint32_t status;             // +92
    uint64_t typeof_undef;       // +96
    uint64_t typeof_bool;        // +104
    uint64_t typeof_num;         // +112
    uint64_t typeof_str;         // +120
    uint64_t typeof_sym;         // +128
    uint64_t typeof_bigint;      // +136
    uint64_t typeof_obj;         // +144
    uint32_t dict_epoch;         // +152
    uint32_t frame_depth;        // +156
    uint64_t fn_table_ptr;       // +160
    uint64_t fn_table_len;       // +168
    uint64_t all_regs_end;       // +176
    uint64_t regs_top_ptr;       // +184
    uint32_t max_depth;          // +192
    uint32_t native_sp;          // +196
    uint64_t native_frames_ptr;  // +200
    uint32_t native_frames_cap;  // +208
    uint32_t global_lex_epoch;   // +212
    uint64_t global_lex_ptr;     // +216
    uint64_t global_slots_ptr;   // +224
    uint32_t global_obj_shape;   // +232
    uint32_t global_slots_len;   // +236
    uint64_t global_this_val;    // +240
    uint64_t esm_ptr;            // +248
    uint64_t str_hot_ptr;        // +256
    uint64_t str_hot_len;        // +264
    uint64_t mutated_arrs_ptr;   // +272
    uint32_t mutated_arrs_len;   // +280
    uint32_t mutated_arrs_cap;   // +284
    uint32_t string_proto_oid;   // +288
    uint32_t global_lex_len;     // +292
    uint64_t typeof_fn;          // +296
    uint64_t mega_cache_ptr;     // +304
    uint64_t mega_protos_ptr;    // +312
    uint64_t ascii_chars_ptr;    // +320
    uint64_t mutated_slots_ptr;  // +328
    uint32_t mutated_slots_len;  // +336
    uint32_t mutated_slots_cap;  // +340
    uint32_t mega_epoch;         // +344
    uint32_t object_proto_oid;   // +348
    uint32_t array_proto_oid;    // +352
    uint32_t proto_shape_epoch;  // +356
    uint32_t arr_elem_clean;     // +360 (bit 0: arr_elem_clean, bit 1: has_custom_has_instance)
    uint32_t function_proto_oid; // +364
    uint64_t fn_mega_set;        // +368
    uint64_t fn_native_fast;     // +376
    uint64_t fn_mega_get_elem;   // +384
    uint64_t fn_instanceof;      // +392
    uint64_t fn_typeof_global;   // +400
    uint64_t fn_arr_iter_next;   // +408
    // Wave 1 Nursery bump-allocator, inline slot pool & generational write-barrier buffers (+416..+592)
    uint64_t nursery_free_ptr;    // +416
    uint32_t nursery_free_len;    // +424
    uint32_t nursery_alloc_cap;   // +428
    uint64_t nursery_log_ptr;     // +432
    uint32_t nursery_log_len;     // +440
    uint32_t nursery_elem_bump;   // +444
    uint64_t nursery_elem_slab;   // +448
    uint32_t nursery_elem_cap;    // +456
    uint32_t nursery_gen_epoch;   // +460
    uint64_t nursery_inline_ptr;  // +464
    uint64_t remembered_old_ptr;  // +472
    uint32_t remembered_old_len;  // +480
    uint32_t remembered_old_cap;  // +484
    uint32_t remembered_overflow; // +488
    uint32_t remembered_uv_len;   // +492
    uint64_t remembered_uv_ptr;   // +496
    uint32_t remembered_uv_cap;   // +504
    uint32_t args_shape_strict;   // +508
    uint32_t args_shape_sloppy;   // +512
    uint32_t args_arr_proto_shape;// +516
    uint64_t args_iter_val;       // +520
    uint32_t top_arg_start;       // +528
    uint32_t top_argc;            // +532
    uint32_t top_closure_oid;     // +536
    uint32_t args_iter_slot;      // +540
    uint64_t fn_meta_ptr;         // +544
    uint64_t fn_meta_len;         // +552
    uint64_t fn_alloc_fast;       // +560
    uint64_t fn_new_alloc;        // +568
    uint64_t fn_alloc_args;       // +576
    uint64_t tpl_cache_ptr;       // +584
    // Wave 3A: Never-Leave-JIT fn_slow_op, EntryFrame, shared IC stubs, CallLinkInfo, 2-level StubCache (+592..+704)
    uint64_t vm_ptr;              // +592
    uint64_t fn_slow_op;          // +600
    uint64_t entry_target;        // +608
    uint64_t stub_load_ic;        // +616
    uint64_t stub_store_ic;       // +624
    uint64_t call_ics_ptr;        // +632
    uint64_t mega_victim_ptr;     // +640
    uint64_t stub_call_ic;        // +648
    uint32_t entry_frame_depth;   // +656
    uint32_t top_func_idx;        // +660
    uint32_t top_frame_idx;       // +664
    uint32_t promoted_nsp;        // +668
    uint32_t global_wp_epoch;     // +672
    uint32_t mega_protos_len;     // +676
    uint32_t active_base_reg;     // +680
    uint32_t slow_op_flags;       // +684
    uint64_t stub_new_ic;         // +688
    uint64_t pad_w3a;             // +696
    // Round 3 PR E1: L1i-resident Threaded Assembly Interpreter (LLInt) fields (+704..+736)
    uint64_t llint_code_ptr;      // +704
    uint64_t llint_consts_ptr;    // +712
    uint64_t llint_dispatch_ptr;  // +720
    uint32_t llint_code_len;      // +728
    uint32_t llint_consts_len;    // +732
    // Round 4 PR 3: Small-int StrId table (0..1023) & open_upval_by_slot for C-ABI fast paths (+736..+760)
    uint64_t small_int_strs_ptr;     // +736
    uint64_t open_upval_by_slot_ptr; // +744
    uint32_t open_upval_by_slot_len; // +752
    uint32_t pad_r4pr3;              // +756
    // Round 4 PR 4: C-ABI native builtin fast paths (+760..+872)
    uint64_t str_nursery_free_ptr;   // +760
    uint64_t str_nursery_log_ptr;    // +768
    uint32_t str_nursery_free_len;   // +776
    uint32_t str_nursery_log_len;    // +780
    uint32_t str_nursery_log_cap;    // +784
    uint32_t iter_result_shape;      // +788
    uint32_t arr_iter_proto_oid;     // +792
    uint32_t map_iter_proto_oid;     // +796
    uint32_t set_iter_proto_oid;     // +800
    uint32_t regexp_proto_oid;       // +804
    uint32_t regexp_default_shape;   // +808
    uint32_t regexp_proto_shape;     // +812
    uint32_t regexp_exec_slot;       // +816
    uint32_t re_jit_pool_epoch;      // +820
    uint64_t regexp_exec_val;        // +824
    uint64_t re_jit_pool_id;         // +832
    uint32_t re_last_match_sid;      // +840
    uint32_t re_last_match_start;    // +844
    uint32_t re_last_match_end;      // +848
    uint32_t re_last_match_eng_idx;  // +852
    uint32_t promise_proto_oid;      // +856
    uint32_t promise_ctor_oid;       // +860
    uint32_t promise_proto_shape;    // +864
    uint32_t promise_ctor_slot;      // +868
} AortaBaselineCtxC;

typedef char aorta_ctx_size_check[(sizeof(AortaBaselineCtxC) == 872) ? 1 : -1];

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

static AORTA_NOINLINE int aorta_jit_iter_step_c(
    AortaBaselineCtxC *ctx,
    uint32_t ioid,
    uint64_t *out_val,
    int *out_done
) {
    if (ctx->obj_hot_ptr == 0ULL || (uint64_t)ioid >= ctx->obj_hot_len) return 0;
    AortaObjHotC *objs = (AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    AortaObjHotC *ioh = &objs[ioid];
    if (ioh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE || (ioh->kind_flags & 0x2FFU) != 0x200U) return 0;
    uint32_t tag = (uint32_t)(ioh->pad1 >> 32);
    if (tag == 0U) return 0;
    uint32_t idx = (uint32_t)ioh->pad1;
    if (idx == 0xFFFFFFFFU) {
        *out_val = AORTA_VAL_UNDEFINED;
        *out_done = 1;
        return 1;
    }
    uint32_t ikind = tag & 3U;
    uint32_t menc = (tag >> 2) & 3U; // 0=values, 1=keys, 2=entries
    uint32_t toid = ioh->pad0_hi;
    if ((uint64_t)toid >= ctx->obj_hot_len) return 0;
    const AortaObjHotC *toh = &objs[toid];
    uint32_t ikf = ioh->kind_flags;
    if ((ikf & 0x2000U) == 0U) {
        if (ctx->mutated_arrs_len >= ctx->mutated_arrs_cap || ctx->mutated_arrs_ptr == 0ULL) return 0;
    }

    if (ikind == 1U) { // Array
        if ((ctx->arr_elem_clean & 1U) == 0U) return 0;
        if (toh->shape_id != 0U || (toh->kind_flags & 0x2FFU) != 0x201U || toh->proto != ctx->array_proto_oid) return 0;
        if (idx >= toh->array_len) {
            if ((ikf & 0x2000U) == 0U) {
                ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = ioid | 0x80000000U;
                ioh->kind_flags = ikf | 0x2000U;
            }
            ioh->pad1 = ((uint64_t)tag << 32) | 0xFFFFFFFFULL;
            *out_val = AORTA_VAL_UNDEFINED;
            *out_done = 1;
            return 1;
        }
        uint64_t res_v = AORTA_VAL_UNDEFINED;
        if (menc == 1U) {
            if (idx > 0x7FFFFFFFU) return 0;
            res_v = AORTA_TAG_INT32 | (uint64_t)idx;
        } else {
            if (idx >= toh->elems_len || toh->elems_ptr == 0ULL) return 0;
            uint64_t ev = ((const uint64_t *)(uintptr_t)toh->elems_ptr)[idx];
            if (ev == AORTA_VAL_HOLE) return 0;
            if (menc == 2U) {
                if (idx > 0x7FFFFFFFU) return 0;
                uint64_t pair[2] = { AORTA_TAG_INT32 | (uint64_t)idx, ev };
                res_v = aorta_jit_alloc_fast(ctx, 1ULL, 2ULL, pair);
                if (res_v == AORTA_VAL_HOLE) return 0;
            } else {
                res_v = ev;
            }
        }
        if ((ikf & 0x2000U) == 0U) {
            ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = ioid | 0x80000000U;
            ioh->kind_flags = ikf | 0x2000U;
        }
        ioh->pad1 = ((uint64_t)tag << 32) | (uint64_t)(idx + 1U);
        *out_val = res_v;
        *out_done = 0;
        return 1;
    }

    if (ikind == 2U) { // Map
        if ((toh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_MAP) || toh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return 0;
        uint32_t elen = toh->pad0_hi;
        if (elen > 0U && toh->pad1 == 0ULL) return 0;
        const AortaMapEntryC *entries = (const AortaMapEntryC *)(uintptr_t)toh->pad1;
        uint32_t cur = idx;
        while (cur < elen && entries[cur].deleted != 0U) cur++;
        if (cur >= elen) {
            if ((ikf & 0x2000U) == 0U) {
                ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = ioid | 0x80000000U;
                ioh->kind_flags = ikf | 0x2000U;
            }
            ioh->pad1 = ((uint64_t)tag << 32) | 0xFFFFFFFFULL;
            *out_val = AORTA_VAL_UNDEFINED;
            *out_done = 1;
            return 1;
        }
        uint64_t k = entries[cur].key;
        uint64_t v = entries[cur].value;
        uint64_t res_v = v;
        if (menc == 1U) {
            res_v = k;
        } else if (menc == 2U) {
            uint64_t pair[2] = { k, v };
            res_v = aorta_jit_alloc_fast(ctx, 1ULL, 2ULL, pair);
            if (res_v == AORTA_VAL_HOLE) return 0;
        }
        if ((ikf & 0x2000U) == 0U) {
            ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = ioid | 0x80000000U;
            ioh->kind_flags = ikf | 0x2000U;
        }
        ioh->pad1 = ((uint64_t)tag << 32) | (uint64_t)(cur + 1U);
        *out_val = res_v;
        *out_done = 0;
        return 1;
    }

    if (ikind == 3U) { // Set
        if ((toh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_SET) || toh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return 0;
        uint32_t elen = toh->pad0_hi;
        if (elen > 0U && toh->pad1 == 0ULL) return 0;
        const uint64_t *entries = (const uint64_t *)(uintptr_t)toh->pad1;
        uint32_t cur = idx;
        while (cur < elen && entries[cur] == AORTA_VAL_HOLE) cur++;
        if (cur >= elen) {
            if ((ikf & 0x2000U) == 0U) {
                ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = ioid | 0x80000000U;
                ioh->kind_flags = ikf | 0x2000U;
            }
            ioh->pad1 = ((uint64_t)tag << 32) | 0xFFFFFFFFULL;
            *out_val = AORTA_VAL_UNDEFINED;
            *out_done = 1;
            return 1;
        }
        uint64_t v = entries[cur];
        uint64_t res_v = v;
        if (menc == 2U) {
            uint64_t pair[2] = { v, v };
            res_v = aorta_jit_alloc_fast(ctx, 1ULL, 2ULL, pair);
            if (res_v == AORTA_VAL_HOLE) return 0;
        }
        if ((ikf & 0x2000U) == 0U) {
            ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = ioid | 0x80000000U;
            ioh->kind_flags = ikf | 0x2000U;
        }
        ioh->pad1 = ((uint64_t)tag << 32) | (uint64_t)(cur + 1U);
        *out_val = res_v;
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

static AORTA_ALWAYS_INLINE void aorta_jit_wb_obj(AortaBaselineCtxC *ctx, AortaObjHotC *oh, uint32_t oid, uint64_t val) {
    if (((int64_t)val >> 48) != -4) return;
    uint32_t kf = oh->kind_flags;
    if ((kf & (AORTA_OBJ_HOT_FLAG_OLD | AORTA_OBJ_HOT_FLAG_REMEMBERED)) == AORTA_OBJ_HOT_FLAG_OLD) {
        oh->kind_flags = kf | AORTA_OBJ_HOT_FLAG_REMEMBERED;
        if (ctx->remembered_old_len < ctx->remembered_old_cap && ctx->remembered_old_ptr != 0) {
            ((uint32_t *)(uintptr_t)ctx->remembered_old_ptr)[ctx->remembered_old_len++] = oid;
        } else {
            ctx->remembered_overflow = 1U;
        }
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
// in-place shape-transition store (2-level StubCache 4096+1024 + 1024 tracked prototypes).
// Returns 1 on hit, 0 on miss (caller yields to fn_slow_op).
static uint64_t aorta_jit_mega_set_trans(
    AortaBaselineCtxC *ctx,
    uint32_t oid,
    uint32_t key_id,
    uint64_t val
) {
    if ((uint64_t)oid >= ctx->obj_hot_len || ctx->mega_cache_ptr == 0) return 0;
    int trans_only = (key_id & 0x80000000U) != 0U;
    key_id &= 0x7FFFFFFFU;
    AortaObjHotC *objs = (AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    AortaObjHotC *oh = &objs[oid];
    uint32_t shape = oh->shape_id;
    if (shape == AORTA_OBJ_HOT_STALE_SHAPE) return 0;
    if (!trans_only) {
        const AortaMegaEntryC *me = aorta_mega_find_set_own(ctx, shape, key_id);
        if (me != NULL) {
            uint32_t slot = me->epoch_and_slot & 0x0FFFU;
            if (slot < oh->slots_len && oh->slots_ptr != 0) {
                ((uint64_t *)(uintptr_t)oh->slots_ptr)[slot] = val;
                aorta_jit_wb_obj(ctx, oh, oid, val);
                return 1;
            }
            return 0;
        }
    }
    if (oid < 64U) return 0;
    uint32_t kf = oh->kind_flags;
    // Require extensible (0x100) + alive (0x200) + NOT proto_watched (0x1000)
    if ((kf & 0x1300U) != 0x300U) return 0;
    uint32_t kind = kf & 0xFFU;
    if (kind != 0U && !(kind == 1U && key_id != 1U)) return 0;
    uint32_t p = oh->proto;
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
            if (oh->slots_len == tslot
                && ((tslot < oh->slots_cap && oh->slots_ptr != 0)
                    || (kind == 0U && tslot >= oh->slots_cap && (tslot == 0U || oh->slots_ptr != 0)))
                && aorta_mega_trans_proto_ok(ctx, ttag, te->aux_id, p, &target_shape)) {
                hit = 1;
            }
        }
    }
    if (!hit && ctx->mega_victim_ptr != 0) {
        const AortaMegaEntryC *victim = (const AortaMegaEntryC *)(uintptr_t)ctx->mega_victim_ptr;
        const AortaMegaEntryC *ve = &victim[aorta_mega_victim_hash(shape, key_id)];
        if (ve->shape_id == shape && ve->key_id == key_id) {
            uint32_t ves = ve->epoch_and_slot;
            if ((ves >> 16) == ctx->mega_epoch) {
                uint32_t ttag = (ves >> 12) & 0xFU;
                tslot = ves & 0x0FFFU;
                if (oh->slots_len == tslot
                    && ((tslot < oh->slots_cap && oh->slots_ptr != 0)
                        || (kind == 0U && tslot >= oh->slots_cap && (tslot == 0U || oh->slots_ptr != 0)))
                    && aorta_mega_trans_proto_ok(ctx, ttag, ve->aux_id, p, &target_shape)) {
                    hit = 1;
                }
            }
        }
    }
    if (!hit) return 0;
    if (tslot >= oh->slots_cap) {
        // Plain object growing past inline-4 or current overflow capacity: bump-allocate in nursery_elem_slab!
        uint32_t new_cap = (oh->slots_cap >= 4U) ? (oh->slots_cap * 2U) : 8U;
        if (tslot + 1U > new_cap) new_cap = tslot + 1U;
        if (ctx->nursery_elem_slab == 0
            || (uint64_t)ctx->nursery_elem_bump + (uint64_t)new_cap > (uint64_t)ctx->nursery_elem_cap) {
            return 0;
        }
        if ((kf & AORTA_OBJ_HOT_FLAG_SLOT_LOGGED) == 0U) {
            if (ctx->mutated_slots_len >= ctx->mutated_slots_cap || ctx->mutated_slots_ptr == 0) return 0;
        }
        uint32_t bump = ctx->nursery_elem_bump;
        ctx->nursery_elem_bump = bump + new_cap;
        uint64_t *new_slots = ((uint64_t *)(uintptr_t)ctx->nursery_elem_slab) + bump;
        if (tslot > 0U) {
            memcpy(new_slots, (const void *)(uintptr_t)oh->slots_ptr, (size_t)tslot * sizeof(uint64_t));
        }
        new_slots[tslot] = val;
        if ((kf & AORTA_OBJ_HOT_FLAG_SLOT_LOGGED) == 0U) {
            uint32_t *mlog = (uint32_t *)(uintptr_t)ctx->mutated_slots_ptr;
            mlog[ctx->mutated_slots_len++] = oid;
        }
        oh->slots_ptr = (uint64_t)(uintptr_t)new_slots;
        oh->slots_cap = new_cap;
        oh->slots_len = tslot + 1U;
        oh->shape_id = target_shape;
        oh->kind_flags = (kf & ~AORTA_OBJ_HOT_FLAG_INLINE_SLOTS)
            | AORTA_OBJ_HOT_FLAG_NURSERY_ELEMS
            | AORTA_OBJ_HOT_FLAG_SLOT_LOGGED;
        aorta_jit_wb_obj(ctx, oh, oid, val);
        return 1;
    }
    if ((kf & AORTA_OBJ_HOT_FLAG_SLOT_LOGGED) == 0U) {
        if (ctx->mutated_slots_len >= ctx->mutated_slots_cap || ctx->mutated_slots_ptr == 0) return 0;
        uint32_t *mlog = (uint32_t *)(uintptr_t)ctx->mutated_slots_ptr;
        mlog[ctx->mutated_slots_len++] = oid;
        oh->kind_flags = kf | AORTA_OBJ_HOT_FLAG_SLOT_LOGGED;
    }
    ((uint64_t *)(uintptr_t)oh->slots_ptr)[tslot] = val;
    aorta_jit_wb_obj(ctx, oh, oid, val);
    oh->shape_id = target_shape;
    oh->slots_len = tslot + 1U;
    return 1;
}

// Megamorphic OP_GET_PROP / OP_GET_ELEM(str_key) (`mode == 0`), OP_IN (`mode == 1`),
// Plain[0..1023] (`mode == 2`), and non-i32/non-str key (`mode == 3`: Symbol.iterator on
// Array/Arguments, integer-valued f64 including -0.0 on Array/Arguments/Plain).
// Returns Val (or TRUE/FALSE for mode==1) on hit, AORTA_VAL_HOLE on miss.
static uint64_t aorta_jit_mega_get_elem(
    const AortaBaselineCtxC *ctx,
    uint32_t oid,
    uint64_t key_or_val,
    uint64_t mode
) {
    if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
    const AortaObjHotC *objs = (const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    const AortaObjHotC *oh = &objs[oid];
    uint32_t shape = oh->shape_id;
    if (shape == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    uint32_t kind = oh->kind_flags & 0xFFU;
    if (kind == 4U || kind == AORTA_JIT_OBJ_KIND_STALE) return AORTA_VAL_HOLE;
    uint32_t key_id = (uint32_t)key_or_val;
    if (mode == 3ULL) {
        int64_t ktag = (int64_t)key_or_val >> 48;
        if (ktag == -3) {
            // Symbol key fast path: Symbol.iterator (sym_id == 0) on unmodified Array / Arguments.
            if (key_id != 0U) return AORTA_VAL_HOLE;
            if (kind == 1U) {
                if ((ctx->arr_elem_clean & 8U) == 0U
                    || shape != 0U || oh->proto != ctx->array_proto_oid
                    || ctx->args_arr_proto_shape == AORTA_NO_SHAPE
                    || (uint64_t)ctx->array_proto_oid >= ctx->obj_hot_len) {
                    return AORTA_VAL_HOLE;
                }
                const AortaObjHotC *ap_oh = &objs[ctx->array_proto_oid];
                if (ap_oh->shape_id != ctx->args_arr_proto_shape
                    || ctx->args_iter_slot >= ap_oh->slots_len
                    || ap_oh->slots_ptr == 0ULL) {
                    return AORTA_VAL_HOLE;
                }
                uint64_t iv = ((const uint64_t *)(uintptr_t)ap_oh->slots_ptr)[ctx->args_iter_slot];
                if (iv != ctx->args_iter_val) return AORTA_VAL_HOLE;
                return iv;
            }
            if (kind == AORTA_JIT_OBJ_KIND_ARGUMENTS) {
                if (shape == AORTA_NO_SHAPE
                    || (shape != ctx->args_shape_strict && shape != ctx->args_shape_sloppy)
                    || oh->slots_len < 2U || oh->slots_ptr == 0ULL) {
                    return AORTA_VAL_HOLE;
                }
                return ((const uint64_t *)(uintptr_t)oh->slots_ptr)[1];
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
            if (kind == 1U) {
                if (idx < oh->elems_len && oh->elems_ptr != 0ULL) {
                    uint64_t ev = ((const uint64_t *)(uintptr_t)oh->elems_ptr)[idx];
                    if (ev != AORTA_VAL_HOLE) return ev;
                }
                if (shape == 0U && (ctx->arr_elem_clean & 1U) != 0U && oh->proto == ctx->array_proto_oid) {
                    return AORTA_VAL_UNDEFINED;
                }
                return AORTA_VAL_HOLE;
            }
            if (kind == AORTA_JIT_OBJ_KIND_ARGUMENTS) {
                if (idx < oh->elems_len && oh->elems_ptr != 0ULL) {
                    uint64_t ev = ((const uint64_t *)(uintptr_t)oh->elems_ptr)[idx];
                    if (ev != AORTA_VAL_HOLE) return ev;
                }
                return AORTA_VAL_HOLE;
            }
            if (kind == 0U && idx < 1024U && ctx->small_int_strs_ptr != 0ULL) {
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
        if (slot < oh->slots_len && oh->slots_ptr != 0ULL) {
            return ((const uint64_t *)(uintptr_t)oh->slots_ptr)[slot];
        }
        return AORTA_VAL_HOLE;
    }
    // Probe proto-salted PROTO1 (5), MISS (6), & PROTO2 (10) across primary + victim
    if ((oh->kind_flags & AORTA_OBJ_HOT_FLAG_FAST_PROTO) == 0U || (kind == 1U && key_id == 1U)) return AORTA_VAL_HOLE;
    uint32_t p = oh->proto;
    const AortaMegaEntryC *pe = aorta_mega_find_proto(ctx, shape, key_id, p);
    if (pe == NULL) return AORTA_VAL_HOLE;
    uint32_t pes = pe->epoch_and_slot;
    uint32_t ptag = (pes >> 12) & 0xFU;
    if (ptag == AORTA_MEGA_TAG_PROTO1) {
        uint32_t holder = pe->aux_id;
        if (p != holder || (uint64_t)holder >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
        const AortaObjHotC *hoh = &objs[holder];
        if (hoh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
        if (mode != 0ULL) return AORTA_VAL_TRUE;
        uint32_t slot = pes & 0x0FFFU;
        if (slot >= hoh->slots_len || hoh->slots_ptr == 0) return AORTA_VAL_HOLE;
        return ((const uint64_t *)(uintptr_t)hoh->slots_ptr)[slot];
    }
    if (ptag == AORTA_MEGA_TAG_MISS) {
        if (p == pe->aux_id && kind != 2U && kind != 3U && kind != 6U) {
            return (mode != 0ULL) ? AORTA_VAL_FALSE : AORTA_VAL_UNDEFINED;
        }
    }
    if (ptag == AORTA_MEGA_TAG_PROTO2) {
        if (p == pe->aux_id && (uint64_t)p < ctx->obj_hot_len) {
            const AortaObjHotC *p1oh = &objs[p];
            if (p1oh->shape_id != AORTA_OBJ_HOT_STALE_SHAPE) {
                uint32_t p2 = p1oh->proto;
                if ((uint64_t)p2 < ctx->obj_hot_len) {
                    const AortaObjHotC *p2oh = &objs[p2];
                    if (p2oh->shape_id != AORTA_OBJ_HOT_STALE_SHAPE) {
                        if (mode != 0ULL) return AORTA_VAL_TRUE;
                        uint32_t slot = pes & 0x0FFFU;
                        if (slot < p2oh->slots_len && p2oh->slots_ptr != 0) {
                            return ((const uint64_t *)(uintptr_t)p2oh->slots_ptr)[slot];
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
    if ((uint64_t)arr_oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
    const AortaObjHotC *oh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[arr_oid];
    if (oh->shape_id != 0U || (oh->kind_flags & 0xFFU) != 1U) return AORTA_VAL_HOLE;
    uint32_t len = oh->array_len;
    if (len != oh->elems_len) return AORTA_VAL_HOLE;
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
    const uint64_t *elems = (const uint64_t *)(uintptr_t)oh->elems_ptr;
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
                uint32_t elen = 0;
                if (!aorta_str_load_ascii(ctx, (uint32_t)ev, &ep, &elen)) return AORTA_VAL_HOLE;
                if (elen == nlen && (nlen == 0U || memcmp(ep, np, (size_t)nlen) == 0)) {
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
    if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
    const AortaObjHotC *oh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
    uint32_t kind = oh->kind_flags & 0xFFU;
    if ((oh->kind_flags & 0x200U) == 0U || oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    if (kind != AORTA_JIT_OBJ_KIND_MAP && kind != AORTA_JIT_OBJ_KIND_WEAKMAP) return AORTA_VAL_HOLE;
    uint64_t raw_k = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
    if (kind == AORTA_JIT_OBJ_KIND_WEAKMAP && ((int64_t)raw_k >> 48) != -4) return AORTA_VAL_HOLE;
    if (oh->array_len == 0U || oh->elems_len == 0xFFFFFFFFU) {
        return (fn_id == 344U) ? AORTA_VAL_FALSE : AORTA_VAL_UNDEFINED;
    }
    if (oh->elems_ptr == 0 || oh->pad1 == 0) return AORTA_VAL_HOLE;
    uint64_t nk = aorta_svz_norm_key(raw_k);
    uint32_t h32 = 0U;
    if (!aorta_svz_hash_c(ctx, nk, &h32)) return AORTA_VAL_HOLE;
    uint32_t mask = oh->elems_len;
    const uint32_t *buckets = (const uint32_t *)(uintptr_t)oh->elems_ptr;
    const AortaMapEntryC *entries = (const AortaMapEntryC *)(uintptr_t)oh->pad1;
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
    if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
    const AortaObjHotC *oh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
    uint32_t kind = oh->kind_flags & 0xFFU;
    if ((oh->kind_flags & 0x200U) == 0U || oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    if (kind != AORTA_JIT_OBJ_KIND_SET && kind != AORTA_JIT_OBJ_KIND_WEAKSET) return AORTA_VAL_HOLE;
    uint64_t raw_v = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
    if (kind == AORTA_JIT_OBJ_KIND_WEAKSET && ((int64_t)raw_v >> 48) != -4) return AORTA_VAL_HOLE;
    if (oh->array_len == 0U || oh->elems_len == 0xFFFFFFFFU) return AORTA_VAL_FALSE;
    if (oh->elems_ptr == 0 || oh->pad1 == 0) return AORTA_VAL_HOLE;
    uint64_t nv = aorta_svz_norm_key(raw_v);
    uint32_t h32 = 0U;
    if (!aorta_svz_hash_c(ctx, nv, &h32)) return AORTA_VAL_HOLE;
    uint32_t mask = oh->elems_len;
    const uint32_t *buckets = (const uint32_t *)(uintptr_t)oh->elems_ptr;
    const uint64_t *entries = (const uint64_t *)(uintptr_t)oh->pad1;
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
    if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
    AortaObjHotC *oh = &((AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
    uint32_t kf = oh->kind_flags;
    uint32_t kind = kf & 0xFFU;
    if ((kf & 0x200U) == 0U || oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    if (kind != AORTA_JIT_OBJ_KIND_MAP && kind != AORTA_JIT_OBJ_KIND_WEAKMAP) return AORTA_VAL_HOLE;
    uint32_t mask = oh->elems_len;
    if (mask == 0xFFFFFFFFU || oh->elems_ptr == 0 || oh->pad1 == 0) return AORTA_VAL_HOLE;
    uint64_t raw_k = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
    if (kind == AORTA_JIT_OBJ_KIND_WEAKMAP && ((int64_t)raw_k >> 48) != -4) return AORTA_VAL_HOLE;
    uint64_t val = (argc >= 2U) ? args[1] : AORTA_VAL_UNDEFINED;
    uint64_t nk = aorta_svz_norm_key(raw_k);
    uint32_t h32 = 0U;
    if (!aorta_svz_hash_c(ctx, nk, &h32)) return AORTA_VAL_HOLE;
    uint32_t *buckets = (uint32_t *)(uintptr_t)oh->elems_ptr;
    AortaMapEntryC *entries = (AortaMapEntryC *)(uintptr_t)oh->pad1;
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
                aorta_jit_wb_obj(ctx, oh, oid, val);
                return this_val;
            }
        }
        slot = (slot + 1U) & mask;
    }
    uint32_t sz = oh->array_len;
    uint32_t elen = oh->pad0_hi;
    if (saw_tomb || elen != sz || elen >= oh->elems_cap) return AORTA_VAL_HOLE;
    if (((uint64_t)(sz + 1U) * 4ULL) > ((uint64_t)(mask + 1U) * 3ULL)) return AORTA_VAL_HOLE;
    if ((kf & 0x400U) == 0U) {
        if (ctx->mutated_arrs_len >= ctx->mutated_arrs_cap || ctx->mutated_arrs_ptr == 0) return AORTA_VAL_HOLE;
        ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = oid;
        oh->kind_flags = kf | 0x400U;
    }
    entries[elen].key = nk;
    entries[elen].value = val;
    entries[elen].deleted = 0U;
    buckets[empty_slot] = elen;
    oh->pad0_hi = elen + 1U;
    oh->array_len = sz + 1U;
    aorta_jit_wb_obj(ctx, oh, oid, nk);
    aorta_jit_wb_obj(ctx, oh, oid, val);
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
    if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
    AortaObjHotC *oh = &((AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
    uint32_t kf = oh->kind_flags;
    uint32_t kind = kf & 0xFFU;
    if ((kf & 0x200U) == 0U || oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    if (kind != AORTA_JIT_OBJ_KIND_SET && kind != AORTA_JIT_OBJ_KIND_WEAKSET) return AORTA_VAL_HOLE;
    uint32_t mask = oh->elems_len;
    if (mask == 0xFFFFFFFFU || oh->elems_ptr == 0 || oh->pad1 == 0) return AORTA_VAL_HOLE;
    uint64_t raw_v = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
    if (kind == AORTA_JIT_OBJ_KIND_WEAKSET && ((int64_t)raw_v >> 48) != -4) return AORTA_VAL_HOLE;
    uint64_t nv = aorta_svz_norm_key(raw_v);
    uint32_t h32 = 0U;
    if (!aorta_svz_hash_c(ctx, nv, &h32)) return AORTA_VAL_HOLE;
    uint32_t *buckets = (uint32_t *)(uintptr_t)oh->elems_ptr;
    uint64_t *entries = (uint64_t *)(uintptr_t)oh->pad1;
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
    uint32_t sz = oh->array_len;
    uint32_t elen = oh->pad0_hi;
    if (saw_tomb || elen != sz || elen >= oh->elems_cap) return AORTA_VAL_HOLE;
    if (((uint64_t)(sz + 1U) * 4ULL) > ((uint64_t)(mask + 1U) * 3ULL)) return AORTA_VAL_HOLE;
    if ((kf & 0x400U) == 0U) {
        if (ctx->mutated_arrs_len >= ctx->mutated_arrs_cap || ctx->mutated_arrs_ptr == 0) return AORTA_VAL_HOLE;
        ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = oid;
        oh->kind_flags = kf | 0x400U;
    }
    entries[elen] = nv;
    buckets[empty_slot] = elen;
    oh->pad0_hi = elen + 1U;
    oh->array_len = sz + 1U;
    aorta_jit_wb_obj(ctx, oh, oid, nv);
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
    if ((ctx->arr_elem_clean & 5U) != 5U || ctx->obj_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint32_t oid = (uint32_t)this_val;
    if ((uint64_t)oid >= ctx->obj_hot_len || (uint64_t)ctx->array_proto_oid >= ctx->obj_hot_len) {
        return AORTA_VAL_HOLE;
    }
    const AortaObjHotC *objs = (const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    const AortaObjHotC *oh = &objs[oid];
    if (oh->shape_id != 0U
        || oh->slots_len != 0U
        || (oh->kind_flags & 0x2FFU) != 0x201U
        || oh->proto != ctx->array_proto_oid
        || oh->array_len != oh->elems_len
        || (oh->kind_flags & AORTA_OBJ_HOT_ELEM_KIND_MASK) == AORTA_OBJ_HOT_ELEM_KIND_HOLEY) {
        return AORTA_VAL_HOLE;
    }
    // Live slot check catches in-place zero-yield JIT writes to Array.prototype.constructor.
    const AortaObjHotC *ap_oh = &objs[ctx->array_proto_oid];
    if ((ap_oh->kind_flags & 0x200U) == 0U
        || ap_oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE
        || ap_oh->proto != ctx->object_proto_oid
        || ap_oh->slots_len < 1U || ap_oh->slots_ptr == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    uint64_t ctor_val = ((const uint64_t *)(uintptr_t)ap_oh->slots_ptr)[0];
    if (((int64_t)ctor_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t ctor_oid = (uint32_t)ctor_val;
    if ((uint64_t)ctor_oid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
    const AortaObjHotC *coh = &objs[ctor_oid];
    if ((coh->kind_flags & 0x2FFU) != (0x200U | 3U) || coh->func_idx != 170U) {
        return AORTA_VAL_HOLE;
    }
    int64_t len = (int64_t)oh->array_len;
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
    if (count > 0U && oh->elems_ptr == 0ULL) return AORTA_VAL_HOLE;
    const uint64_t *src = (count > 0U) ? (((const uint64_t *)(uintptr_t)oh->elems_ptr) + (uint32_t)k) : NULL;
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
        || ctx->obj_hot_ptr == 0ULL || ctx->str_hot_ptr == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    uint32_t doid = (uint32_t)this_val;
    if ((uint64_t)doid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
    const AortaObjHotC *doh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[doid];
    if ((doh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_DATE) || doh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) {
        return AORTA_VAL_HOLE;
    }
    double t = 0.0;
    memcpy(&t, &doh->pad1, sizeof(double));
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
    if (ctx->obj_hot_ptr == 0ULL || ctx->str_hot_ptr == 0ULL
        || ctx->regexp_default_shape == AORTA_NO_SHAPE
        || ctx->regexp_proto_oid == AORTA_NO_OBJ
        || ctx->regexp_proto_shape == AORTA_NO_SHAPE
        || ctx->re_jit_pool_epoch == 0U || ctx->re_jit_pool_id == 0ULL) {
        return AORTA_VAL_HOLE;
    }
    uint32_t roid = (uint32_t)this_val;
    uint32_t sid = (uint32_t)args[0];
    if ((uint64_t)roid >= ctx->obj_hot_len || (uint64_t)ctx->regexp_proto_oid >= ctx->obj_hot_len
        || (uint64_t)sid >= ctx->str_hot_len) {
        return AORTA_VAL_HOLE;
    }
    AortaObjHotC *objs = (AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    AortaObjHotC *roh = &objs[roid];
    if ((roh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_REGEXP)
        || roh->shape_id != ctx->regexp_default_shape
        || roh->proto != ctx->regexp_proto_oid) {
        return AORTA_VAL_HOLE;
    }
    const AortaObjHotC *rp_oh = &objs[ctx->regexp_proto_oid];
    if (rp_oh->shape_id != ctx->regexp_proto_shape
        || ctx->regexp_exec_slot >= rp_oh->slots_len
        || rp_oh->slots_ptr == 0ULL
        || ((const uint64_t *)(uintptr_t)rp_oh->slots_ptr)[ctx->regexp_exec_slot] != ctx->regexp_exec_val) {
        return AORTA_VAL_HOLE;
    }
    if (roh->pad1 == 0ULL || roh->elems_cap != ctx->re_jit_pool_epoch || roh->elems_ptr != ctx->re_jit_pool_id) {
        return AORTA_VAL_HOLE;
    }
    uint32_t rflags = roh->pad0_hi;
    if ((rflags & 8U) != 0U || (rflags & 4U) == 0U) return AORTA_VAL_HOLE;
    const AortaStrHotC *sh = &((const AortaStrHotC *)(uintptr_t)ctx->str_hot_ptr)[sid];
    if ((sh->flags & 1U) == 0U || sh->utf16_len == 0xFFFFFFFFU || sh->utf16_len > 0x7FFFFFFEU) {
        return AORTA_VAL_HOLE;
    }
    uint64_t slen = (uint64_t)sh->utf16_len;
    if (slen > 0ULL && sh->bytes_ptr == 0ULL) return AORTA_VAL_HOLE;
    if (roh->slots_len < 1U || roh->slots_ptr == 0ULL) return AORTA_VAL_HOLE;
    uint64_t *li_slot_ptr = (uint64_t *)(uintptr_t)roh->slots_ptr;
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
    int64_t rc = ((bjs_re_jit_fn_t)(uintptr_t)roh->pad1)(in_ptr, slen, start, caps);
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
        ctx->re_last_match_eng_idx = roh->array_len;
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
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        AortaObjHotC *oh = &((AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
        uint32_t kf = oh->kind_flags;
        if (oh->shape_id != 0U || (kf & 0x3FFU) != 0x301U || oh->proto != ctx->array_proto_oid) return AORTA_VAL_HOLE;
        uint32_t len = oh->array_len;
        if (len != oh->elems_len) return AORTA_VAL_HOLE;
        if (len == 0U) return AORTA_VAL_UNDEFINED;
        if (oh->elems_ptr == 0) return AORTA_VAL_HOLE;
        uint64_t *elems = (uint64_t *)(uintptr_t)oh->elems_ptr;
        uint64_t first = elems[0];
        if (first == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
        if ((kf & 0x400U) == 0U) {
            if (ctx->mutated_arrs_len >= ctx->mutated_arrs_cap || ctx->mutated_arrs_ptr == 0) return AORTA_VAL_HOLE;
            ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = oid;
            oh->kind_flags = kf | 0x400U;
        }
        if (len > 1U) {
            memmove(elems, elems + 1, (size_t)(len - 1U) * sizeof(uint64_t));
        }
        oh->array_len = len - 1U;
        oh->elems_len = len - 1U;
        return first;
    }
    case 177: { // Array.prototype.unshift
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        if ((ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        AortaObjHotC *oh = &((AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
        uint32_t kf = oh->kind_flags;
        if (oh->shape_id != 0U || (kf & 0x3FFU) != 0x301U || oh->proto != ctx->array_proto_oid) return AORTA_VAL_HOLE;
        uint32_t len = oh->array_len;
        if (len != oh->elems_len) return AORTA_VAL_HOLE;
        if (argc == 0U) {
            if (len > 0x7FFFFFFFU) return AORTA_VAL_HOLE;
            return AORTA_TAG_INT32 | (uint64_t)len;
        }
        uint64_t new_len = (uint64_t)len + (uint64_t)argc;
        if (new_len > (uint64_t)oh->elems_cap || new_len > 0x7FFFFFFFULL || oh->elems_ptr == 0) return AORTA_VAL_HOLE;
        if ((kf & 0x400U) == 0U) {
            if (ctx->mutated_arrs_len >= ctx->mutated_arrs_cap || ctx->mutated_arrs_ptr == 0) return AORTA_VAL_HOLE;
            ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = oid;
            oh->kind_flags = kf | 0x400U;
        }
        uint64_t *elems = (uint64_t *)(uintptr_t)oh->elems_ptr;
        if (len > 0U) {
            memmove(elems + argc, elems, (size_t)len * sizeof(uint64_t));
        }
        uint32_t new_kf = oh->kind_flags;
        for (uint32_t i = 0; i < argc; i++) {
            uint64_t av = args[i];
            elems[i] = av;
            new_kf = aorta_widen_elem_kind_kf(new_kf, av);
            aorta_jit_wb_obj(ctx, oh, oid, av);
        }
        if ((new_kf & AORTA_OBJ_HOT_ELEM_KIND_MASK) != (oh->kind_flags & AORTA_OBJ_HOT_ELEM_KIND_MASK)) {
            oh->kind_flags = (oh->kind_flags & ~AORTA_OBJ_HOT_ELEM_KIND_MASK) | (new_kf & AORTA_OBJ_HOT_ELEM_KIND_MASK);
        }
        oh->array_len = (uint32_t)new_len;
        oh->elems_len = (uint32_t)new_len;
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
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaObjHotC *oh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
        if (oh->shape_id != 0U || (oh->kind_flags & 0xFFU) != 1U) return AORTA_VAL_HOLE;
        uint32_t len = oh->array_len;
        if (len != oh->elems_len) return AORTA_VAL_HOLE;
        int64_t idx = 0;
        if (argc >= 1U && args[0] != AORTA_VAL_UNDEFINED) {
            if (!aorta_val_to_int_index(args[0], &idx)) return AORTA_VAL_HOLE;
        }
        int64_t k = (idx < 0) ? ((int64_t)len + idx) : idx;
        if (k < 0 || (uint64_t)k >= (uint64_t)len) return AORTA_VAL_UNDEFINED;
        if (oh->elems_ptr == 0) return AORTA_VAL_HOLE;
        return ((const uint64_t *)(uintptr_t)oh->elems_ptr)[(uint32_t)k];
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
        if (ctx->nursery_free_len == 0U || ctx->nursery_log_len >= ctx->nursery_alloc_cap
            || ctx->nursery_free_ptr == 0ULL || ctx->nursery_log_ptr == 0ULL
            || ctx->obj_hot_ptr == 0ULL || ctx->nursery_inline_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        uint32_t toid = (uint32_t)this_val;
        if ((uint64_t)toid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
        AortaObjHotC *objs = (AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
        const AortaObjHotC *toh = &objs[toid];
        uint32_t iter_proto = AORTA_NO_OBJ;
        uint32_t tag = 0U;
        if (fn_id == 201U || fn_id == 202U || fn_id == 203U) {
            if ((ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
            if (toh->shape_id != 0U || (toh->kind_flags & 0x2FFU) != 0x201U || toh->proto != ctx->array_proto_oid) {
                return AORTA_VAL_HOLE;
            }
            iter_proto = ctx->arr_iter_proto_oid;
            uint32_t menc = (fn_id == 202U) ? 0U : ((fn_id == 201U) ? 1U : 2U);
            tag = (menc << 2) | 1U;
        } else if (fn_id == 348U || fn_id == 349U || fn_id == 350U) {
            if ((toh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_MAP) || toh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) {
                return AORTA_VAL_HOLE;
            }
            iter_proto = ctx->map_iter_proto_oid;
            uint32_t menc = (fn_id == 349U) ? 0U : ((fn_id == 348U) ? 1U : 2U);
            tag = (menc << 2) | 2U;
        } else {
            if ((toh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_SET) || toh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) {
                return AORTA_VAL_HOLE;
            }
            iter_proto = ctx->set_iter_proto_oid;
            uint32_t menc = (fn_id == 358U) ? 0U : 2U;
            tag = (menc << 2) | 3U;
        }
        if (iter_proto == AORTA_NO_OBJ) return AORTA_VAL_HOLE;
        uint32_t oid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
        ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = oid;
        AortaObjHotC *oh = &objs[oid];
        oh->shape_id = 0U;
        oh->proto = iter_proto;
        oh->kind_flags = 0U | 0x300U | AORTA_OBJ_HOT_FLAG_FAST_PROTO | AORTA_OBJ_HOT_FLAG_INLINE_SLOTS
            | AORTA_OBJ_HOT_FLAG_NURSERY_NEW | AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE;
        oh->array_len = 0U;
        oh->func_idx = AORTA_NO_OBJ;
        oh->slots_len = 0U;
        oh->slots_ptr = ctx->nursery_inline_ptr + ((uint64_t)oid << 5);
        oh->elems_ptr = 0ULL;
        oh->elems_len = 0U;
        oh->elems_cap = 0U;
        oh->slots_cap = 4U;
        oh->pad0_hi = toid;
        oh->pad1 = ((uint64_t)tag << 32) | 0ULL;
        return AORTA_TAG_OBJECT | (uint64_t)oid;
    }
    case 362: { // Iterator.prototype.next
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        if (ctx->iter_result_shape == AORTA_NO_SHAPE
            || ctx->nursery_free_len < 2U
            || ctx->nursery_log_len + 2U > ctx->nursery_alloc_cap
            || ctx->nursery_free_ptr == 0ULL || ctx->nursery_log_ptr == 0ULL
            || ctx->obj_hot_ptr == 0ULL || ctx->nursery_inline_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        uint64_t val = AORTA_VAL_UNDEFINED;
        int done = 0;
        if (!aorta_jit_iter_step_c(ctx, (uint32_t)this_val, &val, &done)) return AORTA_VAL_HOLE;
        uint32_t roid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
        ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = roid;
        uint64_t *islots = (uint64_t *)(uintptr_t)(ctx->nursery_inline_ptr + ((uint64_t)roid << 5));
        islots[0] = val;
        islots[1] = done ? AORTA_VAL_TRUE : AORTA_VAL_FALSE;
        AortaObjHotC *roh = &((AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[roid];
        roh->shape_id = ctx->iter_result_shape;
        roh->proto = ctx->object_proto_oid;
        roh->kind_flags = 0U | 0x300U | AORTA_OBJ_HOT_FLAG_FAST_PROTO | AORTA_OBJ_HOT_FLAG_INLINE_SLOTS
            | AORTA_OBJ_HOT_FLAG_NURSERY_NEW | AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE;
        roh->array_len = 0U;
        roh->func_idx = AORTA_NO_OBJ;
        roh->slots_len = 2U;
        roh->slots_ptr = (uint64_t)(uintptr_t)islots;
        roh->elems_ptr = 0ULL;
        roh->elems_len = 0U;
        roh->elems_cap = 0U;
        roh->slots_cap = 4U;
        roh->pad0_hi = 0U;
        roh->pad1 = 0ULL;
        return AORTA_TAG_OBJECT | (uint64_t)roid;
    }
    case 305: // Date.prototype.toISOString
        return aorta_jit_date_to_iso_c(ctx, this_val);
    case 281: // RegExp.prototype.exec
    case 282: // RegExp.prototype.test
        return aorta_jit_regexp_run_c(ctx, fn_id, argc, this_val, args);
    case 451: { // Promise.resolve
        if (argc < 1U || ((int64_t)args[0] >> 48) != -4) return AORTA_VAL_HOLE;
        if (ctx->promise_ctor_oid == AORTA_NO_OBJ || ctx->promise_proto_oid == AORTA_NO_OBJ
            || ctx->promise_proto_shape == AORTA_NO_SHAPE || ctx->obj_hot_ptr == 0ULL) {
            return AORTA_VAL_HOLE;
        }
        if (this_val != (AORTA_TAG_OBJECT | (uint64_t)ctx->promise_ctor_oid)) return AORTA_VAL_HOLE;
        uint32_t poid = (uint32_t)args[0];
        if ((uint64_t)poid >= ctx->obj_hot_len || (uint64_t)ctx->promise_proto_oid >= ctx->obj_hot_len) {
            return AORTA_VAL_HOLE;
        }
        const AortaObjHotC *objs = (const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
        const AortaObjHotC *poh = &objs[poid];
        if ((poh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_PROMISE)
            || poh->shape_id != 0U
            || poh->proto != ctx->promise_proto_oid) {
            return AORTA_VAL_HOLE;
        }
        const AortaObjHotC *pp_oh = &objs[ctx->promise_proto_oid];
        if (pp_oh->shape_id != ctx->promise_proto_shape
            || ctx->promise_ctor_slot >= pp_oh->slots_len
            || pp_oh->slots_ptr == 0ULL
            || ((const uint64_t *)(uintptr_t)pp_oh->slots_ptr)[ctx->promise_ctor_slot] != this_val) {
            return AORTA_VAL_HOLE;
        }
        return args[0];
    }
    default:
        return AORTA_VAL_HOLE;
    }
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
        if ((uint64_t)it_oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaObjHotC *objs = (const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
        const AortaObjHotC *it_oh = &objs[it_oid];
        if ((it_oh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_WEAKMAP)
            || it_oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE
            || it_oh->pad0_hi != 4U || it_oh->pad1 == 0) return AORTA_VAL_HOLE;
        AortaMapEntryC *entries = (AortaMapEntryC *)(uintptr_t)it_oh->pad1;
        if (entries[0].key != (AORTA_TAG_INT32 | (uint64_t)(uint32_t)-1040)) return AORTA_VAL_HOLE;
        uint64_t fast_meta = entries[3].value;
        if (((int64_t)fast_meta >> 48) != -7) return AORTA_VAL_HOLE;
        uint32_t packed = (uint32_t)fast_meta;
        if (packed == 0U) return AORTA_VAL_HOLE;
        uint64_t cur_val = entries[0].value;
        if (cur_val == AORTA_VAL_NULL) return AORTA_VAL_NULL;
        if (((int64_t)cur_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t cur_oid = (uint32_t)cur_val;
        if ((uint64_t)cur_oid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
        const AortaObjHotC *cur_oh = &objs[cur_oid];
        uint32_t expected_shape = (packed & 0xFFFFU) - 1U;
        if ((cur_oh->kind_flags & 0x2FFU) != 0x200U || cur_oh->shape_id != expected_shape) return AORTA_VAL_HOLE;
        uint32_t cur_proto = cur_oh->proto;
        if (cur_proto != AORTA_NO_OBJ) {
            uint32_t op_oid = ctx->object_proto_oid;
            if (cur_proto != op_oid || (uint64_t)op_oid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
            const AortaObjHotC *op_oh = &objs[op_oid];
            if ((op_oh->kind_flags & 0x200U) == 0U
                || op_oh->shape_id != (packed >> 16)
                || op_oh->proto != AORTA_NO_OBJ
                || op_oh->elems_len != 0U
                || (ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
        }
        uint64_t keys_val = entries[1].value;
        if (((int64_t)keys_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t keys_oid = (uint32_t)keys_val;
        if ((uint64_t)keys_oid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
        const AortaObjHotC *keys_oh = &objs[keys_oid];
        if ((keys_oh->kind_flags & 0x2FFU) != 0x201U || keys_oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
        uint64_t idx_val = entries[2].key;
        if (((int64_t)idx_val >> 48) != -7) return AORTA_VAL_HOLE;
        int32_t idx_i = (int32_t)(uint32_t)idx_val;
        if (idx_i < 0) return AORTA_VAL_HOLE;
        uint32_t idx = (uint32_t)idx_i;
        uint32_t keys_len = keys_oh->elems_len;
        if (idx < keys_len) {
            if (keys_oh->elems_ptr == 0) return AORTA_VAL_HOLE;
            uint64_t kv = ((const uint64_t *)(uintptr_t)keys_oh->elems_ptr)[idx];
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
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        uint32_t kind = ((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid].kind_flags & 0xFFU;
        if (kind == 1U) return AORTA_VAL_TRUE;
        if (kind == 4U || kind == AORTA_JIT_OBJ_KIND_STALE) return AORTA_VAL_HOLE;
        return AORTA_VAL_FALSE;
    }
    case 175: { // Array.prototype.pop
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        AortaObjHotC *oh = &((AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
        uint32_t kf = oh->kind_flags;
        if (oh->shape_id != 0U || (kf & 0x3FFU) != 0x301U) return AORTA_VAL_HOLE;
        uint32_t len = oh->array_len;
        if (len != oh->elems_len) return AORTA_VAL_HOLE;
        if (len == 0U) return AORTA_VAL_UNDEFINED;
        if (oh->elems_ptr == 0) return AORTA_VAL_HOLE;
        uint64_t v = ((const uint64_t *)(uintptr_t)oh->elems_ptr)[len - 1U];
        if (v == AORTA_VAL_HOLE) return AORTA_VAL_HOLE;
        if ((kf & 0x400U) == 0U) {
            if (ctx->mutated_arrs_len >= ctx->mutated_arrs_cap || ctx->mutated_arrs_ptr == 0) return AORTA_VAL_HOLE;
            ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = oid;
            oh->kind_flags = kf | 0x400U;
        }
        oh->array_len = len - 1U;
        oh->elems_len = len - 1U;
        return v;
    }
    case 174: { // Array.prototype.push
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        if ((ctx->arr_elem_clean & 1U) == 0U) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        AortaObjHotC *oh = &((AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
        uint32_t kf = oh->kind_flags;
        if (oh->shape_id != 0U || (kf & 0x3FFU) != 0x301U || oh->proto != ctx->array_proto_oid) return AORTA_VAL_HOLE;
        uint32_t len = oh->array_len;
        if (len != oh->elems_len) return AORTA_VAL_HOLE;
        if (argc == 0U) {
            if (len > 0x7FFFFFFFU) return AORTA_VAL_HOLE;
            return AORTA_TAG_INT32 | (uint64_t)len;
        }
        uint64_t new_len = (uint64_t)len + (uint64_t)argc;
        if (new_len > (uint64_t)oh->elems_cap || new_len > 0x7FFFFFFFULL || oh->elems_ptr == 0) return AORTA_VAL_HOLE;
        if ((kf & 0x400U) == 0U) {
            if (ctx->mutated_arrs_len >= ctx->mutated_arrs_cap || ctx->mutated_arrs_ptr == 0) return AORTA_VAL_HOLE;
            ((uint32_t *)(uintptr_t)ctx->mutated_arrs_ptr)[ctx->mutated_arrs_len++] = oid;
            oh->kind_flags = kf | 0x400U;
        }
        uint64_t *elems = (uint64_t *)(uintptr_t)oh->elems_ptr;
        uint32_t new_kf = oh->kind_flags;
        for (uint32_t i = 0; i < argc; i++) {
            uint64_t av = args[i];
            elems[len + i] = av;
            new_kf = aorta_widen_elem_kind_kf(new_kf, av);
            aorta_jit_wb_obj(ctx, oh, oid, av);
        }
        if ((new_kf & AORTA_OBJ_HOT_ELEM_KIND_MASK) != (oh->kind_flags & AORTA_OBJ_HOT_ELEM_KIND_MASK)) {
            oh->kind_flags = (oh->kind_flags & ~AORTA_OBJ_HOT_ELEM_KIND_MASK) | (new_kf & AORTA_OBJ_HOT_ELEM_KIND_MASK);
        }
        oh->array_len = (uint32_t)new_len;
        oh->elems_len = (uint32_t)new_len;
        return AORTA_TAG_INT32 | new_len;
    }
    case 55: { // Object.prototype.hasOwnProperty
        if (argc < 1U || ((int64_t)this_val >> 48) != -4 || ((int64_t)args[0] >> 48) != -5) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0 || ctx->mega_cache_ptr == 0) return AORTA_VAL_HOLE;
        const AortaObjHotC *oh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
        uint32_t kind = oh->kind_flags & 0xFFU;
        if (kind == 4U || kind == AORTA_JIT_OBJ_KIND_STALE || kind == AORTA_JIT_OBJ_KIND_EXOTIC) return AORTA_VAL_HOLE;
        uint32_t shape = oh->shape_id;
        if (shape == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
        uint32_t key_id = (uint32_t)args[0];
        if (aorta_mega_find_own(ctx, shape, key_id, AORTA_MEGA_TAG_SET_OWN) != NULL) {
            return AORTA_VAL_TRUE;
        }
        if ((oh->kind_flags & AORTA_OBJ_HOT_FLAG_FAST_PROTO) != 0U && !(kind == 1U && key_id == 1U)) {
            if (aorta_mega_find_proto(ctx, shape, key_id, oh->proto) != NULL) {
                return AORTA_VAL_FALSE;
            }
        }
        return AORTA_VAL_HOLE;
    }
    case 71: { // Function.prototype.call
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t foid = (uint32_t)this_val;
        if ((uint64_t)foid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaObjHotC *foh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[foid];
        if ((foh->kind_flags & 0xFFU) != 3U) return AORTA_VAL_HOLE;
        uint32_t inner_id = foh->func_idx;
        if (inner_id == 71U) return AORTA_VAL_HOLE;
        uint64_t inner_this = (argc >= 1U) ? args[0] : AORTA_VAL_UNDEFINED;
        uint32_t inner_argc = (argc >= 1U) ? (argc - 1U) : 0U;
        const uint64_t *inner_args = (argc >= 1U) ? (args + 1) : args;
        return aorta_jit_call_native_fast(ctx, (uint64_t)inner_id | ((uint64_t)inner_argc << 32), inner_this, inner_args);
    }
    case 341: { // Map.prototype.size getter
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaObjHotC *oh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
        if ((oh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_MAP) || oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
        return AORTA_TAG_INT32 | (uint64_t)oh->array_len;
    }
    case 352: { // Set.prototype.size getter
        if (((int64_t)this_val >> 48) != -4) return AORTA_VAL_HOLE;
        uint32_t oid = (uint32_t)this_val;
        if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
        const AortaObjHotC *oh = &((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid];
        if ((oh->kind_flags & 0x2FFU) != (0x200U | AORTA_JIT_OBJ_KIND_SET) || oh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
        return AORTA_TAG_INT32 | (uint64_t)oh->array_len;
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
    case 136: { // Math.sqrt
        if (argc == 0U) return AORTA_CANON_NAN;
        double d = 0.0;
        if (!aorta_val_as_num(args[0], &d)) return AORTA_VAL_HOLE;
        double r = (fn_id == 131U) ? ceil(d) : (fn_id == 132U) ? floor(d) : (fn_id == 134U) ? trunc(d) : sqrt(d);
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
        if (((int64_t)args[0] >> 48) != -7 || ((int64_t)args[1] >> 48) != -7) return AORTA_VAL_HOLE;
        uint32_t p = (uint32_t)args[0] * (uint32_t)args[1];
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
    if ((uint64_t)roid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
    const AortaObjHotC *objs = (const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    const AortaObjHotC *roh = &objs[roid];
    uint32_t rkind = roh->kind_flags & 0xFFU;
    if (rkind != 2U && rkind != 3U) return AORTA_VAL_HOLE; // Function or NativeFn only
    if (roh->shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    if ((roh->kind_flags & AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE) == 0U) return AORTA_VAL_HOLE;
    // Verify rhs inherits from Function.prototype with no own @@hasInstance on any intermediate proto
    uint32_t fn_proto = ctx->function_proto_oid;
    uint32_t rp = roh->proto;
    int inherits_fn = 0;
    for (int hop = 0; hop < 8 && rp != AORTA_NO_OBJ; hop++) {
        if (rp == fn_proto) { inherits_fn = 1; break; }
        if ((uint64_t)rp >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
        if (objs[rp].shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
        if ((objs[rp].kind_flags & AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE) == 0U) return AORTA_VAL_HOLE;
        uint32_t rpk = objs[rp].kind_flags & 0xFFU;
        if (rpk == 4U || rpk == AORTA_JIT_OBJ_KIND_STALE) return AORTA_VAL_HOLE; // Proxy or Stale
        rp = objs[rp].proto;
    }
    if (!inherits_fn) return AORTA_VAL_HOLE;
    // OrdinaryHasInstance: primitive lhs is ALWAYS false!
    if (((int64_t)lhs_val >> 48) != -4) return AORTA_VAL_FALSE;
    // Look up rhs.prototype via 2-level StubCache (STR_PROTOTYPE == 2)
    if (ctx->mega_cache_ptr == 0) return AORTA_VAL_HOLE;
    uint32_t rshape = roh->shape_id;
    if (rshape == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    const AortaMegaEntryC *me = aorta_mega_find_own(ctx, rshape, 2U, AORTA_MEGA_TAG_SET_OWN);
    if (me == NULL) return AORTA_VAL_HOLE;
    uint32_t slot = me->epoch_and_slot & 0x0FFFU;
    if (slot >= roh->slots_len || roh->slots_ptr == 0) return AORTA_VAL_HOLE;
    uint64_t tproto_val = ((const uint64_t *)(uintptr_t)roh->slots_ptr)[slot];
    if (((int64_t)tproto_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t target_proto = (uint32_t)tproto_val;
    uint32_t loid = (uint32_t)lhs_val;
    if ((uint64_t)loid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
    if (objs[loid].shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    uint32_t lk = objs[loid].kind_flags & 0xFFU;
    if (lk == 4U || lk == AORTA_JIT_OBJ_KIND_STALE) return AORTA_VAL_HOLE; // Proxy or Stale lhs
    uint32_t cur = objs[loid].proto;
    for (int hop = 0; hop < 32 && cur != AORTA_NO_OBJ; hop++) {
        if (cur == target_proto) return AORTA_VAL_TRUE;
        if ((uint64_t)cur >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
        if (objs[cur].shape_id == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
        uint32_t ck = objs[cur].kind_flags & 0xFFU;
        if (ck == 4U || ck == AORTA_JIT_OBJ_KIND_STALE) return AORTA_VAL_HOLE;
        cur = objs[cur].proto;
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
    if ((uint64_t)oid >= ctx->obj_hot_len || ctx->obj_hot_ptr == 0) return AORTA_VAL_HOLE;
    uint32_t kind = ((const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr)[oid].kind_flags & 0xFFU;
    if (kind == 4U || kind == AORTA_JIT_OBJ_KIND_STALE) return AORTA_VAL_HOLE;
    if (kind == 2U || kind == 3U || kind == 6U) return ctx->typeof_fn;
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
        if (slot >= ctx->global_slots_len || ctx->global_slots_ptr == 0) return AORTA_VAL_HOLE;
        uint64_t v = ((const uint64_t *)(uintptr_t)ctx->global_slots_ptr)[slot];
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
// Kills 672K yields in Zod, 467K in Prettier, 333K in TS with ZERO {value, done} allocations!
// Returns element Val on hit, AORTA_VAL_ITER_DONE when exhausted, or AORTA_VAL_HOLE on slow fallback.
static uint64_t aorta_jit_arr_iter_next(
    AortaBaselineCtxC *ctx,
    uint64_t iter_val,
    uint64_t callee_val,
    uint64_t unused
) {
    (void)unused;
    if (ctx->obj_hot_ptr == 0ULL) return AORTA_VAL_HOLE;
    if (((int64_t)iter_val >> 48) != -4 || ((int64_t)callee_val >> 48) != -4) return AORTA_VAL_HOLE;
    uint32_t ioid = (uint32_t)iter_val;
    uint32_t coid = (uint32_t)callee_val;
    if ((uint64_t)ioid >= ctx->obj_hot_len || (uint64_t)coid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
    const AortaObjHotC *objs = (const AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    const AortaObjHotC *coh = &objs[coid];
    if ((coh->kind_flags & 0xFFU) != 3U || coh->func_idx != 362U) return AORTA_VAL_HOLE;
    uint64_t val = AORTA_VAL_UNDEFINED;
    int done = 0;
    if (!aorta_jit_iter_step_c(ctx, ioid, &val, &done)) return AORTA_VAL_HOLE;
    return done ? AORTA_VAL_ITER_DONE : val;
}

// Zero-yield C-ABI nursery allocator for OP_NEW_OBJECT_LIT (mode 0), OP_NEW_ARRAY (mode 1),
// 0-upvalue OP_MAKE_CLOSURE (mode 2), and OP_NEW_OBJECT (mode 3).
// Returns boxed Val.object(oid) on hit, AORTA_VAL_HOLE on miss/nursery-empty (caller yields).
static uint64_t aorta_jit_alloc_fast(
    AortaBaselineCtxC *ctx,
    uint64_t mode,
    uint64_t arg2,
    const uint64_t *src_regs
) {
    if (ctx->nursery_free_len == 0U || ctx->nursery_log_len >= ctx->nursery_alloc_cap
        || ctx->nursery_free_ptr == 0 || ctx->nursery_log_ptr == 0
        || ctx->obj_hot_ptr == 0 || ctx->nursery_inline_ptr == 0) {
        return AORTA_VAL_HOLE;
    }
    AortaObjHotC *objs = (AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;

    if (mode == 0ULL) {
        // OP_NEW_OBJECT_LIT: arg2 = global_tpl_idx, src_regs = &regs[vstart]
        if (ctx->tpl_cache_ptr == 0) return AORTA_VAL_HOLE;
        const AortaJitObjLitTplC *tpl = &((const AortaJitObjLitTplC *)(uintptr_t)ctx->tpl_cache_ptr)[(uint32_t)arg2];
        uint32_t shape = tpl->shape_id;
        if (shape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
        uint32_t cnt = tpl->count;
        uint64_t sptr = 0;
        uint32_t scap = 4U;
        uint32_t extra_flags = AORTA_OBJ_HOT_FLAG_INLINE_SLOTS;
        if (cnt > 4U) {
            if (ctx->nursery_elem_slab == 0 || (uint64_t)ctx->nursery_elem_bump + (uint64_t)cnt > (uint64_t)ctx->nursery_elem_cap) {
                return AORTA_VAL_HOLE;
            }
            uint32_t bump = ctx->nursery_elem_bump;
            ctx->nursery_elem_bump = bump + cnt;
            uint64_t *dst = ((uint64_t *)(uintptr_t)ctx->nursery_elem_slab) + bump;
            memcpy(dst, src_regs, (size_t)cnt * sizeof(uint64_t));
            sptr = (uint64_t)(uintptr_t)dst;
            scap = cnt;
            extra_flags = AORTA_OBJ_HOT_FLAG_NURSERY_ELEMS;
        }
        uint32_t oid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
        ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = oid;
        if (cnt <= 4U) {
            uint64_t *dst = (uint64_t *)(uintptr_t)(ctx->nursery_inline_ptr + ((uint64_t)oid << 5));
            for (uint32_t i = 0; i < cnt; i++) dst[i] = src_regs[i];
            sptr = (uint64_t)(uintptr_t)dst;
        }
        AortaObjHotC *oh = &objs[oid];
        oh->shape_id = shape;
        oh->proto = ctx->object_proto_oid;
        oh->kind_flags = 0U | 0x300U | AORTA_OBJ_HOT_FLAG_FAST_PROTO | extra_flags | AORTA_OBJ_HOT_FLAG_NURSERY_NEW | AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE;
        oh->array_len = 0U;
        oh->func_idx = AORTA_NO_OBJ;
        oh->slots_len = cnt;
        oh->slots_ptr = sptr;
        oh->elems_ptr = 0ULL;
        oh->elems_len = 0U;
        oh->elems_cap = 0U;
        oh->slots_cap = scap;
        oh->pad0_hi = 0U;
        oh->pad1 = 0ULL;
        return AORTA_TAG_OBJECT | (uint64_t)oid;
    }

    if (mode == 1ULL) {
        // OP_NEW_ARRAY: arg2 = count, src_regs = &regs[vstart]
        uint32_t cnt = (uint32_t)arg2;
        uint32_t cap = (cnt < 4U) ? 4U : ((cnt <= 16U) ? (cnt + 4U) : cnt);
        if (ctx->nursery_elem_slab == 0 || (uint64_t)ctx->nursery_elem_bump + (uint64_t)cap > (uint64_t)ctx->nursery_elem_cap) {
            return AORTA_VAL_HOLE;
        }
        uint32_t bump = ctx->nursery_elem_bump;
        ctx->nursery_elem_bump = bump + cap;
        uint64_t *edst = ((uint64_t *)(uintptr_t)ctx->nursery_elem_slab) + bump;
        uint32_t ek = 0U;
        if (cnt > 0U) {
            for (uint32_t i = 0; i < cnt; i++) {
                uint64_t v = src_regs[i];
                edst[i] = v;
                uint32_t vk = aorta_elem_kind_for_val_bits(v);
                if (vk > ek) ek = vk;
            }
        }
        uint32_t oid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
        ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = oid;
        AortaObjHotC *oh = &objs[oid];
        oh->shape_id = 0U;
        oh->proto = ctx->array_proto_oid;
        oh->kind_flags = 1U | 0x300U | AORTA_OBJ_HOT_FLAG_FAST_PROTO | AORTA_OBJ_HOT_FLAG_INLINE_SLOTS
            | AORTA_OBJ_HOT_FLAG_NURSERY_ELEMS | AORTA_OBJ_HOT_FLAG_NURSERY_NEW | AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE
            | (ek << AORTA_OBJ_HOT_ELEM_KIND_SHIFT);
        oh->array_len = cnt;
        oh->func_idx = AORTA_NO_OBJ;
        oh->slots_len = 0U;
        oh->slots_ptr = ctx->nursery_inline_ptr + ((uint64_t)oid << 5);
        oh->elems_ptr = (uint64_t)(uintptr_t)edst;
        oh->elems_len = cnt;
        oh->elems_cap = cap;
        oh->slots_cap = 4U;
        oh->pad0_hi = 0U;
        oh->pad1 = 0ULL;
        return AORTA_TAG_OBJECT | (uint64_t)oid;
    }

    if (mode == 2ULL) {
        // OP_MAKE_CLOSURE: arg2 = child_func_idx, src_regs = active frame's BL_REGS
        uint32_t cfidx = (uint32_t)arg2;
        if ((uint64_t)cfidx >= ctx->fn_meta_len || ctx->fn_meta_ptr == 0) return AORTA_VAL_HOLE;
        const AortaJitFnMetaC *meta = &((const AortaJitFnMetaC *)(uintptr_t)ctx->fn_meta_ptr)[cfidx];
        uint32_t ctor_flag = ((meta->flags & AORTA_FN_META_IS_CTOR) != 0U) ? AORTA_OBJ_HOT_FLAG_IS_CTOR : 0U;
        if ((meta->flags & AORTA_FN_META_ZERO_UPVALS) != 0U) {
            uint32_t oid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
            ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = oid;
            AortaObjHotC *oh = &objs[oid];
            oh->shape_id = 0U;
            oh->proto = ctx->function_proto_oid;
            oh->kind_flags = 2U | 0x300U | AORTA_OBJ_HOT_FLAG_INLINE_SLOTS | ctor_flag | AORTA_OBJ_HOT_FLAG_NURSERY_NEW | AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE;
            oh->array_len = 0U;
            oh->func_idx = cfidx;
            oh->slots_len = 0U;
            oh->slots_ptr = ctx->nursery_inline_ptr + ((uint64_t)oid << 5);
            oh->elems_ptr = 0ULL;
            oh->elems_len = 0U;
            oh->elems_cap = 0U;
            oh->slots_cap = 4U;
            oh->pad0_hi = 0U;
            oh->pad1 = 0ULL;
            return AORTA_TAG_OBJECT | (uint64_t)oid;
        }
        if ((meta->flags & AORTA_FN_META_FAST_UPVALS) == 0U) return AORTA_VAL_HOLE;
        uint32_t ucnt = (uint32_t)meta->upval_count;
        if (ucnt == 0U || ucnt > 4U || ctx->nursery_elem_slab == 0) return AORTA_VAL_HOLE;
        uint64_t cur_regs = (uint64_t)(uintptr_t)src_regs;
        uint32_t uids[4];
        const uint32_t *p_uvs = (const uint32_t *)(uintptr_t)ctx->uv_ids_ptr;
        const uint32_t *ou_by_slot = (const uint32_t *)(uintptr_t)ctx->open_upval_by_slot_ptr;
        for (uint32_t i = 0; i < ucnt; i++) {
            uint16_t packed = meta->uv[i];
            uint32_t idx = (uint32_t)(packed & 0x7FFFU);
            if ((packed & 0x8000U) == 0U) {
                if ((uint64_t)idx >= ctx->uv_ids_len || p_uvs == NULL) return AORTA_VAL_HOLE;
                uint32_t uid = p_uvs[idx];
                if (uid == AORTA_NO_OBJ) return AORTA_VAL_HOLE;
                uids[i] = uid;
            } else {
                if (ctx->all_regs_ptr == 0 || cur_regs < ctx->all_regs_ptr) return AORTA_VAL_HOLE;
                uint64_t base_reg = (cur_regs - ctx->all_regs_ptr) >> 3;
                uint64_t slot = base_reg + (uint64_t)idx;
                if (slot >= (uint64_t)ctx->open_upval_by_slot_len || ou_by_slot == NULL) return AORTA_VAL_HOLE;
                uint32_t uid = ou_by_slot[slot];
                if (uid == AORTA_NO_OBJ) return AORTA_VAL_HOLE;
                uids[i] = uid;
            }
        }
        uint32_t words = (ucnt + 1U) >> 1;
        if ((uint64_t)ctx->nursery_elem_bump + (uint64_t)words > (uint64_t)ctx->nursery_elem_cap) {
            return AORTA_VAL_HOLE;
        }
        uint32_t bump = ctx->nursery_elem_bump;
        ctx->nursery_elem_bump = bump + words;
        uint32_t *udst = (uint32_t *)(((uint64_t *)(uintptr_t)ctx->nursery_elem_slab) + bump);
        for (uint32_t i = 0; i < ucnt; i++) udst[i] = uids[i];
        uint32_t oid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
        ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = oid;
        AortaObjHotC *oh = &objs[oid];
        oh->shape_id = 0U;
        oh->proto = ctx->function_proto_oid;
        oh->kind_flags = 2U | 0x300U | AORTA_OBJ_HOT_FLAG_INLINE_SLOTS | ctor_flag
            | AORTA_OBJ_HOT_FLAG_NURSERY_ELEMS | AORTA_OBJ_HOT_FLAG_NURSERY_NEW | AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE;
        oh->array_len = 0U;
        oh->func_idx = cfidx;
        oh->slots_len = 0U;
        oh->slots_ptr = ctx->nursery_inline_ptr + ((uint64_t)oid << 5);
        oh->elems_ptr = (uint64_t)(uintptr_t)udst;
        oh->elems_len = ucnt;
        oh->elems_cap = ucnt;
        oh->slots_cap = 4U;
        oh->pad0_hi = 0U;
        oh->pad1 = 0ULL;
        return AORTA_TAG_OBJECT | (uint64_t)oid;
    }

    // mode == 3ULL: OP_NEW_OBJECT (empty Plain object with inline 4-slot storage)
    uint32_t oid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
    ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = oid;
    AortaObjHotC *oh = &objs[oid];
    oh->shape_id = 0U;
    oh->proto = ctx->object_proto_oid;
    oh->kind_flags = 0U | 0x300U | AORTA_OBJ_HOT_FLAG_FAST_PROTO | AORTA_OBJ_HOT_FLAG_INLINE_SLOTS | AORTA_OBJ_HOT_FLAG_NURSERY_NEW | AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE;
    oh->array_len = 0U;
    oh->func_idx = AORTA_NO_OBJ;
    oh->slots_len = 0U;
    oh->slots_ptr = ctx->nursery_inline_ptr + ((uint64_t)oid << 5);
    oh->elems_ptr = 0ULL;
    oh->elems_len = 0U;
    oh->elems_cap = 0U;
    oh->slots_cap = 4U;
    oh->pad0_hi = 0U;
    oh->pad1 = 0ULL;
    return AORTA_TAG_OBJECT | (uint64_t)oid;
}

// Zero-yield C-ABI `OP_NEW` constructor validation & nursery instance allocation!
// Validates IS_CTOR + direct-callable non-derived BaselineVal target + cached `callee.prototype`,
// pops a nursery `oid` with inline 4-slot storage, and returns `Val.object(oid)` (or `AORTA_VAL_HOLE` to yield).
static uint64_t aorta_jit_new_alloc(
    AortaBaselineCtxC *ctx,
    uint64_t callee_val,
    uint64_t unused1,
    uint64_t unused2
) {
    (void)unused1;
    (void)unused2;
    if (((int64_t)callee_val >> 48) != -4) return AORTA_VAL_HOLE;
    if (ctx->nursery_free_len == 0U || ctx->nursery_log_len >= ctx->nursery_alloc_cap
        || ctx->nursery_free_ptr == 0 || ctx->nursery_log_ptr == 0
        || ctx->obj_hot_ptr == 0 || ctx->nursery_inline_ptr == 0
        || ctx->mega_cache_ptr == 0 || ctx->fn_table_ptr == 0) {
        return AORTA_VAL_HOLE;
    }
    uint32_t coid = (uint32_t)callee_val;
    if ((uint64_t)coid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
    AortaObjHotC *objs = (AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    const AortaObjHotC *coh = &objs[coid];
    uint32_t ckf = coh->kind_flags;
    if ((ckf & 0xFFU) != 2U || (ckf & AORTA_OBJ_HOT_FLAG_IS_CTOR) == 0U) return AORTA_VAL_HOLE;
    uint32_t fidx = coh->func_idx;
    if ((uint64_t)fidx >= ctx->fn_table_len) return AORTA_VAL_HOLE;
    const AortaJitCallTargetC *tgt = &((const AortaJitCallTargetC *)(uintptr_t)ctx->fn_table_ptr)[fidx];
    if (tgt->entry_addr == 0ULL
        || (tgt->flags & (AORTA_CALL_TARGET_CAN_DIRECT | AORTA_CALL_TARGET_CLASS_CTOR)) == 0U
        || (tgt->flags & AORTA_CALL_TARGET_DERIVED_CTOR) != 0U) {
        return AORTA_VAL_HOLE;
    }
    uint32_t cshape = coh->shape_id;
    if (cshape == AORTA_OBJ_HOT_STALE_SHAPE) return AORTA_VAL_HOLE;
    const AortaMegaEntryC *me = aorta_mega_find_own(ctx, cshape, 2U, AORTA_MEGA_TAG_SET_OWN);
    if (me == NULL) return AORTA_VAL_HOLE;
    uint32_t pslot = me->epoch_and_slot & 0x0FFFU;
    if (pslot >= coh->slots_len || coh->slots_ptr == 0) return AORTA_VAL_HOLE;
    uint64_t pval = ((const uint64_t *)(uintptr_t)coh->slots_ptr)[pslot];
    uint32_t inst_proto = (((int64_t)pval >> 48) == -4) ? (uint32_t)pval : ctx->object_proto_oid;
    if ((uint64_t)inst_proto >= ctx->obj_hot_len) return AORTA_VAL_HOLE;

    uint32_t oid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
    ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = oid;
    AortaObjHotC *oh = &objs[oid];
    oh->shape_id = 0U;
    oh->proto = inst_proto;
    oh->kind_flags = 0U | 0x300U | AORTA_OBJ_HOT_FLAG_FAST_PROTO | AORTA_OBJ_HOT_FLAG_INLINE_SLOTS | AORTA_OBJ_HOT_FLAG_NURSERY_NEW | AORTA_OBJ_HOT_FLAG_NO_HAS_INSTANCE;
    oh->array_len = 0U;
    oh->func_idx = AORTA_NO_OBJ;
    oh->slots_len = 0U;
    oh->slots_ptr = ctx->nursery_inline_ptr + ((uint64_t)oid << 5);
    oh->elems_ptr = 0ULL;
    oh->elems_len = 0U;
    oh->elems_cap = 0U;
    oh->slots_cap = 4U;
    oh->pad0_hi = 0U;
    oh->pad1 = 0ULL;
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
    if (ctx->nursery_free_len == 0U || ctx->nursery_log_len >= ctx->nursery_alloc_cap
        || ctx->nursery_free_ptr == 0 || ctx->nursery_log_ptr == 0
        || ctx->obj_hot_ptr == 0 || ctx->nursery_inline_ptr == 0
        || ctx->nursery_elem_slab == 0 || ctx->all_regs_ptr == 0
        || ctx->args_arr_proto_shape == AORTA_NO_SHAPE) {
        return AORTA_VAL_HOLE;
    }
    AortaObjHotC *objs = (AortaObjHotC *)(uintptr_t)ctx->obj_hot_ptr;
    if ((uint64_t)ctx->array_proto_oid >= ctx->obj_hot_len) return AORTA_VAL_HOLE;
    const AortaObjHotC *ap_oh = &objs[ctx->array_proto_oid];
    if (ap_oh->shape_id != ctx->args_arr_proto_shape) return AORTA_VAL_HOLE;
    if (ctx->args_iter_slot >= ap_oh->slots_len || ap_oh->slots_ptr == 0) return AORTA_VAL_HOLE;
    if (((const uint64_t *)(uintptr_t)ap_oh->slots_ptr)[ctx->args_iter_slot] != ctx->args_iter_val) return AORTA_VAL_HOLE;

    uint32_t arg_start = ctx->top_arg_start;
    uint32_t argc = ctx->top_argc;
    uint32_t closure_oid = ctx->top_closure_oid;
    if (ctx->native_sp > 0U) {
        if (ctx->native_frames_ptr == 0) return AORTA_VAL_HOLE;
        const AortaJitNativeFrameC *nf = &((const AortaJitNativeFrameC *)(uintptr_t)ctx->native_frames_ptr)[ctx->native_sp - 1U];
        arg_start = nf->arg_vals_start;
        argc = nf->argc;
        closure_oid = nf->closure_oid;
    }
    int sloppy = (is_sloppy != 0ULL) && (closure_oid != AORTA_NO_OBJ);
    uint32_t target_shape = sloppy ? ctx->args_shape_sloppy : ctx->args_shape_strict;
    if (target_shape == AORTA_NO_SHAPE) return AORTA_VAL_HOLE;
    if (argc > 64U || (uint64_t)ctx->nursery_elem_bump + (uint64_t)argc > (uint64_t)ctx->nursery_elem_cap) {
        return AORTA_VAL_HOLE;
    }
    if (argc > 0U) {
        if (ctx->all_regs_end < ctx->all_regs_ptr
            || ((uint64_t)arg_start + (uint64_t)argc) * 8ULL > (ctx->all_regs_end - ctx->all_regs_ptr)) {
            return AORTA_VAL_HOLE;
        }
    }
    uint32_t bump = ctx->nursery_elem_bump;
    ctx->nursery_elem_bump = bump + argc;
    uint64_t *edst = ((uint64_t *)(uintptr_t)ctx->nursery_elem_slab) + bump;
    if (argc > 0U) {
        const uint64_t *asrc = ((const uint64_t *)(uintptr_t)ctx->all_regs_ptr) + arg_start;
        memcpy(edst, asrc, (size_t)argc * sizeof(uint64_t));
    }
    uint32_t oid = ((const uint32_t *)(uintptr_t)ctx->nursery_free_ptr)[--ctx->nursery_free_len];
    ((uint32_t *)(uintptr_t)ctx->nursery_log_ptr)[ctx->nursery_log_len++] = oid;
    uint64_t *islots = (uint64_t *)(uintptr_t)(ctx->nursery_inline_ptr + ((uint64_t)oid << 5));
    islots[0] = AORTA_TAG_INT32 | (uint64_t)argc;
    islots[1] = ctx->args_iter_val;
    uint32_t slen = 2U;
    if (sloppy) {
        islots[2] = AORTA_TAG_OBJECT | (uint64_t)closure_oid;
        slen = 3U;
    }
    AortaObjHotC *oh = &objs[oid];
    oh->shape_id = target_shape;
    oh->proto = ctx->object_proto_oid;
    oh->kind_flags = AORTA_JIT_OBJ_KIND_ARGUMENTS | 0x300U | AORTA_OBJ_HOT_FLAG_INLINE_SLOTS | AORTA_OBJ_HOT_FLAG_NURSERY_ELEMS | AORTA_OBJ_HOT_FLAG_NURSERY_NEW;
    oh->array_len = argc;
    oh->func_idx = AORTA_NO_OBJ;
    oh->slots_len = slen;
    oh->slots_ptr = (uint64_t)(uintptr_t)islots;
    oh->elems_ptr = (argc > 0U) ? (uint64_t)(uintptr_t)edst : 0ULL;
    oh->elems_len = argc;
    oh->elems_cap = argc;
    oh->slots_cap = 4U;
    oh->pad0_hi = AORTA_NURSERY_ARGS_MAGIC;
    oh->pad1 = 0ULL;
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
        default: return 0;
    }
}
