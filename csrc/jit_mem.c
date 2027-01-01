#include <stddef.h>
#include <stdint.h>

uint64_t aorta_jit_raw_slice_ptr(const void *ptr, size_t len) { (void)len; return (uint64_t)(uintptr_t)ptr; }

void aorta_jit_clear_cache(uint64_t addr, uint64_t len) {
#if defined(__linux__) && (defined(__GNUC__) || defined(__clang__))
    if (len > 0) __builtin___clear_cache((char *)(uintptr_t)addr, (char *)(uintptr_t)(addr + len));
#else
    (void)addr; (void)len;
#endif
}

#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
uint64_t aorta_jit_cur_sp(void) {
    volatile uint8_t anchor = 0;
    return (uint64_t)(uintptr_t)&anchor;
}

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#if defined(_M_ARM64) || defined(_M_ARM64EC)
#define AORTA_BARRIER() __dmb(_ARM64_BARRIER_ISH)
#else
#define AORTA_BARRIER() _ReadWriteBarrier()
#endif
#define AORTA_LD64(p) (*(const volatile uint64_t *)(p))
#define AORTA_ST64_REL(p, v) do { AORTA_BARRIER(); *(volatile uint64_t *)(p) = (v); } while (0)
#define AORTA_ACQ_FENCE() AORTA_BARRIER()
#define AORTA_CAS8(p, e, d) (_InterlockedCompareExchange8((volatile char *)(p), (char)(d), (char)(e)) == (char)(e))
#else
#define AORTA_LD64(p) __atomic_load_n((const uint64_t *)(p), __ATOMIC_RELAXED)
#define AORTA_ST64_REL(p, v) __atomic_store_n((uint64_t *)(p), (v), __ATOMIC_RELEASE)
#define AORTA_ACQ_FENCE() __atomic_thread_fence(__ATOMIC_ACQUIRE)
#define AORTA_CAS8(p, e, d) __atomic_compare_exchange_n((uint8_t *)(p), &(e), (d), 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)
#endif
void aorta_atomic_load_cell64(uint64_t addr, uint64_t *out8) {
    for (int i = 0; i < 8; i++) out8[i] = AORTA_LD64((uintptr_t)addr + (size_t)i * 8);
    AORTA_ACQ_FENCE();
}
uint64_t aorta_atomic_load_u64(uint64_t addr) { return AORTA_LD64((uintptr_t)addr); }
void aorta_atomic_store_u64_rel(uint64_t addr, uint64_t val) { AORTA_ST64_REL((uintptr_t)addr, val); }
uint8_t aorta_atomic_cas_card_u8(uint64_t addr, uint8_t exp, uint8_t des) { return (uint8_t)AORTA_CAS8((uintptr_t)addr, exp, des); }
