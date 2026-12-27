/*
 * Start-up code for a self-contained HarmonyOS program that can sit at any address: fix up its own pointers, then hand over to the
 * HarmonyOS C library. The SDK's own start file expects either a fixed address or the system's dynamic linker.
 */
#include <elf.h>
#include <stddef.h>
#include <stdint.h>

extern int main(int, char **, char **);
extern int __libc_start_main(int (*)(int, char **, char **), int, char **, void (*)(void), void (*)(void), void (*)(void));
extern const Elf64_Ehdr __ehdr_start __attribute__((visibility("hidden")));
extern const Elf64_Dyn _DYNAMIC[] __attribute__((visibility("hidden")));

static void nothing(void) { }

__asm__(".text\n.global _start\n.type _start,%function\n_start:\n"
        " mov x29, xzr\n mov x30, xzr\n mov x0, sp\n b harbor_start\n");

__attribute__((used, visibility("hidden"), noreturn, no_stack_protector)) void harbor_start(uint64_t *sp)
{
    uint64_t base = (uint64_t)&__ehdr_start, rela = 0, size = 0;
    for (const Elf64_Dyn *d = _DYNAMIC; d->d_tag; d++) {
        if (d->d_tag == DT_RELA) rela = d->d_un.d_ptr;
        if (d->d_tag == DT_RELASZ) size = d->d_un.d_val;
    }
    for (const Elf64_Rela *r = (const void *)(base + rela), *end = (const void *)(base + rela + size); r < end; r++) {
        if (ELF64_R_TYPE(r->r_info) != R_AARCH64_RELATIVE) __builtin_trap();
        *(uint64_t *)(base + r->r_offset) = base + (uint64_t)r->r_addend;
    }
    __asm__ volatile("" ::: "memory");
    __libc_start_main(main, (int)sp[0], (char **)(sp + 1), nothing, nothing, NULL);
    __builtin_trap();
}
