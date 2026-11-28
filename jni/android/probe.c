// Platform probes for Phase 0: can an app run code it generated (the dynarec needs it),
// and how fast is a plain loop. Each probe survives a crash through a signal handler, so
// a refused mapping is reported instead of killing the app.
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "probe.h"

static sigjmp_buf s_jump;
static volatile sig_atomic_t s_signal;

static void on_fault(int sig)
{
    s_signal = sig;
    siglongjmp(s_jump, 1);
}

typedef int (*gen_fn)(void);

// mov r0, #imm8 ; bx lr  (ARM state)
static void emit_return(uint32_t *code, int value)
{
    code[0] = 0xE3A00000u | (uint32_t)(value & 0xFF);
    code[1] = 0xE12FFF1Eu;
}

// Runs one variant. rwx = 1 maps the page writable and executable at once; rwx = 0 maps it
// writable, then switches it to read+execute with mprotect (W^X style), and back for the
// second write. Writes into out; returns 1 if both calls returned the expected values.
static int exec_variant(int rwx, char *out, size_t n)
{
    struct sigaction sa, old_segv, old_ill, old_bus;
    volatile int stage = 0;
    int first = -1, second = -1, ok = 0;
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    int prot = rwx ? (PROT_READ | PROT_WRITE | PROT_EXEC) : (PROT_READ | PROT_WRITE);
    uint32_t *code = mmap(NULL, page, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (code == MAP_FAILED) {
        snprintf(out, n, "%s: mmap failed", rwx ? "rwx" : "w^x");
        return 0;
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_fault;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &old_segv);
    sigaction(SIGILL, &sa, &old_ill);
    sigaction(SIGBUS, &sa, &old_bus);
    s_signal = 0;

    if (sigsetjmp(s_jump, 1) == 0) {
        stage = 1;
        emit_return(code, 42);
        if (!rwx && mprotect(code, page, PROT_READ | PROT_EXEC) != 0) {
            snprintf(out, n, "w^x: mprotect rx refused");
            goto done;
        }
        __builtin___clear_cache((char *)code, (char *)(code + 2));
        stage = 2;
        first = ((gen_fn)code)();

        // Rewrite the same instructions, as a dynarec does when it recompiles a block.
        stage = 3;
        if (!rwx && mprotect(code, page, PROT_READ | PROT_WRITE) != 0) {
            snprintf(out, n, "w^x: mprotect rw refused");
            goto done;
        }
        emit_return(code, 43);
        if (!rwx && mprotect(code, page, PROT_READ | PROT_EXEC) != 0) {
            snprintf(out, n, "w^x: second mprotect rx refused");
            goto done;
        }
        __builtin___clear_cache((char *)code, (char *)(code + 2));
        stage = 4;
        second = ((gen_fn)code)();
        ok = (first == 42 && second == 43);
        snprintf(out, n, "%s: %s (first=%d second=%d)", rwx ? "rwx" : "w^x",
                 ok ? "ok" : "WRONG RESULT", first, second);
    } else {
        snprintf(out, n, "%s: signal %d at stage %d", rwx ? "rwx" : "w^x", (int)s_signal, stage);
    }

done:
    sigaction(SIGSEGV, &old_segv, NULL);
    sigaction(SIGILL, &old_ill, NULL);
    sigaction(SIGBUS, &old_bus, NULL);
    munmap(code, page);
    return ok;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

// A dependent subtract-and-branch loop: one iteration is about one to two cycles on a
// Cortex-A5. Under QEMU the number describes the host, not the camera.
static double loop_rate_mhz(void)
{
    const uint32_t iters = 50000000u;
    uint32_t r = iters;
    double t0 = now_s(), t1;
    __asm__ volatile("1: subs %0, %0, #1\n\tbne 1b\n" : "+r"(r) : : "cc");
    t1 = now_s();
    return iters / (t1 - t0) / 1e6;
}

void probe_run(char *out, size_t n)
{
    char a[96], b[96];
    exec_variant(1, a, sizeof a);
    exec_variant(0, b, sizeof b);
    snprintf(out, n,
             "exec %s; %s\n"
             "cpus online=%ld configured=%ld page=%ld\n"
             "loop rate %.0f M iterations/s",
             a, b,
             sysconf(_SC_NPROCESSORS_ONLN), sysconf(_SC_NPROCESSORS_CONF),
             sysconf(_SC_PAGESIZE), loop_rate_mhz());
}
