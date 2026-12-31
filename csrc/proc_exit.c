#include <stdlib.h>

#if defined(__clang__) || defined(__GNUC__)
#define AORTA_NORETURN __attribute__((noreturn))
#else
#define AORTA_NORETURN __declspec(noreturn)
#endif

AORTA_NORETURN void aorta_proc_exit(int code) {
    exit(code);
}
