// kern_ap_stub (runtime/kernel.c) on its own, for ap_stub_test.py, which takes its assembly out of the compiled
// kernel.c. ap_run "interrupts" itself by jumping to the stub with every register the stub keeps set; kern_ap_yield
// overwrites them, and the stub must bring back each one, the flags, MXCSR, the stack pointer and, on System V, the red
// zone. Built with -mno-red-zone, as the call to ap_run is one the compiler does not see.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __AVX__
#define VBYTES 32
#define VMOV "vmovdqu"
#define VREG "%ymm"
#define VSHIFT "5"
#else
#define VBYTES 16
#define VMOV "movdqu"
#define VREG "%xmm"
#define VSHIFT "4"
#endif

typedef struct {
    uint64_t g[10];           // 0: rax rcx rdx rsi rdi r8 r9 r10 r11 rbp
    uint64_t flags;           // 80
    uint64_t rsp;             // 88
    uint64_t mxcsr;           // 96
    uint64_t red[2];          // 104: rsp - 8 and rsp - 128
    uint8_t v[16][VBYTES];    // 120
} Regs;
_Static_assert(__builtin_offsetof(Regs, v) == 120, "the offsets in ap_run");

Regs ap_in, ap_out;
uint64_t ap_off;              // how far below the caller's frame the interrupted stack pointer is
extern char ap_back[];
void ap_run(void);
static int yields, fails;
static uint32_t yield_mxcsr;
static uint64_t yield_flags;

#define OVERWRITE \
    __asm__ volatile("movq $-1, %%rax\n movq $-1, %%rcx\n movq $-1, %%rdx\n movq $-1, %%r8\n movq $-1, %%r9\n" \
                     "movq $-1, %%r10\n movq $-1, %%r11\n" \
                     "pcmpeqd %%xmm0, %%xmm0\n pcmpeqd %%xmm1, %%xmm1\n pcmpeqd %%xmm2, %%xmm2\n" \
                     "pcmpeqd %%xmm3, %%xmm3\n pcmpeqd %%xmm4, %%xmm4\n pcmpeqd %%xmm5, %%xmm5\n" \
                     "pcmpeqd %%xmm6, %%xmm6\n pcmpeqd %%xmm7, %%xmm7\n pcmpeqd %%xmm8, %%xmm8\n" \
                     "pcmpeqd %%xmm9, %%xmm9\n pcmpeqd %%xmm10, %%xmm10\n pcmpeqd %%xmm11, %%xmm11\n" \
                     "pcmpeqd %%xmm12, %%xmm12\n pcmpeqd %%xmm13, %%xmm13\n pcmpeqd %%xmm14, %%xmm14\n" \
                     "pcmpeqd %%xmm15, %%xmm15\n" \
                     ::: "rax", "rcx", "rdx", "r8", "r9", "r10", "r11", "cc", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", \
                     "xmm5", "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15")
#ifdef _WIN32
#define OVERWRITE_SYSV (void)0   // rsi and rdi are the callee's to keep there
#else
#define OVERWRITE_SYSV __asm__ volatile("movq $-1, %%rsi\n movq $-1, %%rdi\n" ::: "rsi", "rdi")
#endif

uint64_t kern_ap_rip(void) {
    OVERWRITE;
    OVERWRITE_SYSV;
    return (uint64_t)(uintptr_t)ap_back;
}

void kern_ap_yield(void) {
    yields++;
    __asm__ volatile("stmxcsr %0" : "=m"(yield_mxcsr));
    __asm__ volatile("pushfq\n popq %0\n cld" : "=r"(yield_flags)::"cc");   // cld: a missing one must not reach the CRT
    OVERWRITE;
    OVERWRITE_SYSV;
#ifdef __AVX__
    __asm__ volatile("vzeroupper");   // the upper halves, which the xmm writes above leave alone
#endif
}

#define ALL(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15)
#define LD(n) "    " VMOV " 120+(" #n "<<" VSHIFT ")(%rbx), " VREG #n "\n"
#define ST(n) "    " VMOV " " VREG #n ", 120+(" #n "<<" VSHIFT ")(%r12)\n"
__asm__(".text\n"
        ".globl ap_run\n"
        "ap_run:\n"
        "    pushq %rbx\n"
        "    pushq %r12\n"
        "    pushq %r13\n"
        "    pushq %rbp\n"
        "    movq %rsp, %r13\n"
        "    leaq ap_in(%rip), %rbx\n"
        "    leaq ap_out(%rip), %r12\n"
        "    subq ap_off(%rip), %rsp\n"
        "    movq %rsp, 88(%rbx)\n"
        ALL(LD)
        "    ldmxcsr 96(%rbx)\n"
        "    pushq 80(%rbx)\n"
        "    popfq\n"                        // only mov and lea from here to the stub: the flags stay
        "    movq 104(%rbx), %rax\n"
        "    movq %rax, -8(%rsp)\n"
        "    movq 112(%rbx), %rax\n"
        "    movq %rax, -128(%rsp)\n"
        "    movq 0(%rbx), %rax\n"
        "    movq 8(%rbx), %rcx\n"
        "    movq 16(%rbx), %rdx\n"
        "    movq 24(%rbx), %rsi\n"
        "    movq 32(%rbx), %rdi\n"
        "    movq 40(%rbx), %r8\n"
        "    movq 48(%rbx), %r9\n"
        "    movq 56(%rbx), %r10\n"
        "    movq 64(%rbx), %r11\n"
        "    movq 72(%rbx), %rbp\n"
        "    jmp kern_ap_stub\n"
        ".globl ap_back\n"
        "ap_back:\n"
        "    movq %rax, 0(%r12)\n"
        "    movq %rcx, 8(%r12)\n"
        "    movq %rdx, 16(%r12)\n"
        "    movq %rsi, 24(%r12)\n"
        "    movq %rdi, 32(%r12)\n"
        "    movq %r8, 40(%r12)\n"
        "    movq %r9, 48(%r12)\n"
        "    movq %r10, 56(%r12)\n"
        "    movq %r11, 64(%r12)\n"
        "    movq %rbp, 72(%r12)\n"
        "    movq %rsp, 88(%r12)\n"
        "    movq -8(%rsp), %rax\n"
        "    movq %rax, 104(%r12)\n"
        "    movq -128(%rsp), %rax\n"
        "    movq %rax, 112(%r12)\n"
        "    pushfq\n"
        "    popq 80(%r12)\n"
        "    cld\n"                          // the C code's
        "    stmxcsr 96(%r12)\n"
        ALL(ST)
        "    movq %r13, %rsp\n"
        "    popq %rbp\n"
        "    popq %r13\n"
        "    popq %r12\n"
        "    popq %rbx\n"
        "    ret\n");

#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); putchar('\n'); } } while (0)

static void round_trip(uint64_t off, uint64_t flags, uint64_t mxcsr) {
    static const char *const names[] = {"rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "rbp"};
    uint32_t mxcsr0;
    memset(&ap_out, 0, sizeof ap_out);
    for (int i = 0; i < 10; i++) ap_in.g[i] = 0x1111111111111111ull * (unsigned)(i + 1) ^ off;
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < VBYTES; k++) ap_in.v[i][k] = (uint8_t)(i * VBYTES + k + (int)off);
    ap_in.flags = flags;
    ap_in.mxcsr = mxcsr;
    ap_in.red[0] = 0x5a5a5a5a5a5a5a5aull;
    ap_in.red[1] = 0xa5a5a5a5a5a5a5a5ull;
    ap_off = off;
    int before = yields;
    __asm__ volatile("stmxcsr %0" : "=m"(mxcsr0));
    __asm__ volatile("call ap_run" ::: "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "cc", "memory", "xmm0",
                     "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12",
                     "xmm13", "xmm14", "xmm15");
    __asm__ volatile("ldmxcsr %0" :: "m"(mxcsr0));
    CHECK(yields == before + 1, "kern_ap_yield ran %d times", yields - before);
    CHECK(yield_mxcsr == 0x1f80, "kern_ap_yield ran with MXCSR %#x", yield_mxcsr);
    CHECK(!(yield_flags & 0x400), "kern_ap_yield ran with the direction flag set");
    for (int i = 0; i < 10; i++)
        CHECK(ap_out.g[i] == ap_in.g[i], "%s came back as %#llx", names[i], (unsigned long long)ap_out.g[i]);
    for (int i = 0; i < 16; i++)
        CHECK(!memcmp(ap_out.v[i], ap_in.v[i], VBYTES), "vector register %d changed (offset %d)", i, (int)off);
    CHECK((ap_out.flags & 0xcd5) == (flags & 0xcd5), "flags %#llx came back as %#llx", (unsigned long long)flags,
          (unsigned long long)ap_out.flags);
    CHECK(ap_out.rsp == ap_in.rsp, "the stack pointer changed (offset %d)", (int)off);
    CHECK((uint32_t)ap_out.mxcsr == (uint32_t)mxcsr, "MXCSR %#x came back as %#x", (unsigned)mxcsr,
          (unsigned)ap_out.mxcsr);
#ifndef _WIN32
    CHECK(ap_out.red[0] == ap_in.red[0] && ap_out.red[1] == ap_in.red[1], "the red zone changed (offset %d)", (int)off);
#endif
}

int main(void) {
#ifdef __AVX__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx2")) {
        printf("this CPU has no AVX2\n");
        return 77;
    }
#endif
    for (uint64_t off = 256; off < 256 + 32; off += 8) {   // every alignment the stub's and $-32 can meet
        round_trip(off, 0x202, 0x1f80);
        round_trip(off, 0x202 | 0xcd5, 0x9fc0);            // CF PF AF ZF SF DF OF; flush to zero, denormals are zero
    }
    printf("%d vector bytes, %d round trips, %d failures\n", VBYTES, yields, fails);
    return fails != 0;
}
