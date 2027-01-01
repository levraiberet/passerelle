// Lance par make.sh apres l'edition de liens : range les noms des fonctions Windows dans la table « winidx » du programme,
// pour que le chargeur les trouve sans rien trier au demarrage (pe.c, builtin).
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../index.h"
int main(int argc, char **argv) {
	FILE *f = fopen(argv[1], "r+b");
	if (argc != 2 || !f) return 2;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	char *b = malloc(n);
	rewind(f);
	if (fread(b, 1, n, f) != (size_t)n) return 2;
	ElfW(Ehdr) *e = (void *)b;
	ElfW(Shdr) *s = (void *)(b + e->e_shoff), *fn = NULL, *ix = NULL;
	ElfW(Phdr) *p = (void *)(b + e->e_phoff);
	const char *noms = b + s[e->e_shstrndx].sh_offset;
	for (int i = 0; i < e->e_shnum; i++) { const char *m = noms + s[i].sh_name; if (!strcmp(m, "winfn")) fn = s + i; if (!strcmp(m, "winidx")) ix = s + i; }
	if (!fn || !ix || ix->sh_size != INDEX * 4) { fprintf(stderr, "index : sections absentes\n"); return 1; }
	struct { uintptr_t name, fn; } *t = (void *)(b + fn->sh_offset);
	uint32_t *idx = (void *)(b + ix->sh_offset), k = fn->sh_size / sizeof *t, doubles = 0, pire = 0;
	memset(idx, 0, ix->sh_size);
	if (k > 65534 || k > INDEX * 3 / 4) { fprintf(stderr, "index : trop de fonctions\n"); return 1; }
	const char **nom = calloc(k, sizeof *nom);
	for (uint32_t i = 0; i < k; i++) {
		for (int j = 0; j < e->e_phnum; j++) if (p[j].p_type == PT_LOAD && t[i].name >= p[j].p_vaddr && t[i].name < p[j].p_vaddr + p[j].p_filesz) nom[i] = b + p[j].p_offset + (t[i].name - p[j].p_vaddr);
		if (!nom[i]) { fprintf(stderr, "index : nom %u hors du fichier\n", i); return 1; }
		uint32_t h = nom_hache(nom[i]), c = 0;
		for (;; h += 1, c++) {
			uint32_t v = idx[h % INDEX];
			if (!v) { idx[h % INDEX] = (i + 1) | (nom_hache(nom[i]) & 0xffff0000u); break; }
			if (!strcmp(nom[(v & 0xffff) - 1], nom[i])) { doubles++; break; }
		}
		if (c > pire) pire = c;
	}
	fseek(f, ix->sh_offset, SEEK_SET);
	if (fwrite(idx, 1, ix->sh_size, f) != ix->sh_size || fclose(f)) return 2;
	printf("index : %u fonctions, %u en double, %u essais au pire\n", k, doubles, pire + 1);
	return 0;
}
