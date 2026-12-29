// Essai du filtre d'appels en 32 bits, avec les appels Linux bruts qu'un programme hostile tenterait.
#include <stdio.h>

static long appel(long n, long a, long b) {
	long r;
	__asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(0), "S"(0), "D"(0) : "memory");
	return r;
}
int main(void) {
	printf("pointeurs de %d octets, identifiant Linux %ld\n", (int)sizeof(void *), appel(199, 0, 0)); // getuid32
	printf("ptrace 32 bits : %s\n", appel(26, 0, 0) == -1 ? "refuse" : "PERMIS");
	printf("mount 32 bits : %s\n", appel(21, 0, 0) == -1 ? "refuse" : "PERMIS");
	printf("unshare 32 bits : %s\n", appel(310, 0x10000000, 0) == -1 ? "refuse" : "PERMIS");
	puts("appels 64 bits depuis ce processus : ptrace et unshare doivent aussi etre refuses (code 42)");
	fflush(stdout);
	// saut lointain vers le segment 64 bits : ptrace(TRACEME) et unshare(NEWUSER) reussiraient sans le filtre
	__asm__ volatile("ljmp $0x33, $1f\n .code64\n"
		"1: movl $101, %eax\n xorl %edi, %edi\n xorl %esi, %esi\n syscall\n cmpq $-1, %rax\n jne 2f\n"
		"movl $272, %eax\n movl $0x10000000, %edi\n syscall\n cmpq $-1, %rax\n jne 2f\n"
		"movl $42, %edi\n jmp 3f\n 2: movl $13, %edi\n 3: movl $231, %eax\n syscall\n ud2\n .code32\n");
	return 1;
}
