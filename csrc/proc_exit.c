// Route process termination through ISO C exit(int) so libc atexit() handlers
// run (including LLVM's __llvm_profile_write_file() for PGO .profraw flush),
// stdio streams are flushed, and no further JS executes.
//
// Blood's std.os.exit calls raw _exit() on POSIX and ExitProcess() on Windows.
// Those skip atexit(); this file links into the Aorta executable and interposes
// the process-termination symbols so JS process.exit() flushes profiles cleanly.
#include <stdlib.h>

#if defined(__clang__) || defined(__GNUC__)
#define AORTA_NORETURN __attribute__((noreturn))
#else
#define AORTA_NORETURN __declspec(noreturn)
#endif

#if defined(_WIN32)
static volatile int aorta_exiting = 0;

AORTA_NORETURN void aorta_proc_exit(int code) {
    aorta_exiting = 1;
    exit(code);
}

// std.sys.Process.exit -> std.os.exit -> win_exit_process -> ExitProcess.
AORTA_NORETURN void ExitProcess(unsigned int code) {
    if (aorta_exiting) {
        _Exit((int)(code & 0xFFu));
    }
    aorta_proc_exit((int)(code & 0xFFu));
}
#else
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif

static volatile int aorta_exiting = 0;

static void aorta_mark_exiting(void) {
    aorta_exiting = 1;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((constructor))
static void aorta_register_exit_marker(void) {
    atexit(aorta_mark_exiting);
}
#endif

AORTA_NORETURN static void aorta_terminate_now(int status) {
#if defined(__linux__)
    (void)syscall(SYS_exit_group, status);
    for (;;) {}
#else
    _Exit(status);
#endif
}

AORTA_NORETURN void aorta_proc_exit(int code) {
    aorta_exiting = 1;
    exit(code);
}

// std.sys.Process.exit -> std.os.exit -> ProcSys._exit.
AORTA_NORETURN void _exit(int status) {
    if (aorta_exiting) {
        aorta_terminate_now(status);
    }
    aorta_proc_exit(status);
}
#endif
