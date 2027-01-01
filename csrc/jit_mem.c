#include <stddef.h>
#include <stdint.h>

uint64_t aorta_jit_raw_slice_ptr(const void *ptr, size_t len) {
    (void)len;
    return (uint64_t)(uintptr_t)ptr;
}

void aorta_jit_clear_cache(uint64_t addr, uint64_t len) {
#if defined(__linux__) && (defined(__GNUC__) || defined(__clang__))
    if (len > 0) {
        __builtin___clear_cache((char *)(uintptr_t)addr, (char *)(uintptr_t)(addr + len));
    }
#else
    (void)addr;
    (void)len;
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
