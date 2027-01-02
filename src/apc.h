// Appels asynchrones (apc.c).
#pragma once
#include "noyau.h"
void apc_post(uint32_t tid, void *fn, int n, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d); // n : arguments (1, 3 ou 4)
int apc_run(void); // lance ceux de ce fil ; rend leur nombre
DWORD apc_wait(DWORD n, const HANDLE *h, BOOL all, DWORD ms);
DWORD apc_msgwait(DWORD n, const HANDLE *h, DWORD ms, DWORD mask);
