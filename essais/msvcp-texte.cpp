// Fins de ligne et modes texte / binaire (stdio, descripteurs, iostream) : la sortie est comparee octet pour octet.
#define _CRT_SECURE_NO_WARNINGS
#define _CRT_NONSTDC_NO_DEPRECATE
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <fstream>
#include <string>
#include <io.h>
#include <fcntl.h>
#include <share.h>
#include <sys/stat.h>
static void brut(const char *p) { // contenu exact du fichier
	FILE *f = fopen(p, "rb"); int c; printf("%s:", p); while ((c = fgetc(f)) != EOF) printf(" %02x", c); printf("\n"); fclose(f);
}
static void pose(const char *p, const char *s, int n) { FILE *f = fopen(p, "wb"); fwrite(s, 1, n, f); fclose(f); }
static void montre(const char *s) { for (; *s; s++) printf(" %02x", (unsigned char)*s); printf("\n"); }
int main() {
	FILE *f = fopen("t.txt", "w");
	fputs("un\n", f); fprintf(f, "%d\n", 22); fputc('\n', f); fwrite("a\nb\r\n", 1, 5, f); printf("ftell %ld\n", ftell(f)); fclose(f); brut("t.txt");
	f = fopen("t.txt", "r"); char l[64]; while (fgets(l, sizeof l, f)) { printf("%ld", ftell(f)); montre(l); } printf("fin %d\n", feof(f) != 0); fclose(f);
	f = fopen("t.txt", "r"); int c = getc(f); c = getc(f); c = getc(f); printf("lu %d pos %ld", c, ftell(f)); ungetc(c, f); printf(" rendu %ld", ftell(f)); printf(" relu %d pos %ld\n", getc(f), ftell(f));
	fseek(f, 4, SEEK_SET); int a = 0; fscanf(f, "%d", &a); printf("scan %d\n", a); fpos_t fp; fgetpos(f, &fp); getc(f); getc(f); fsetpos(f, &fp); printf("fsetpos %ld\n", ftell(f));
	fseek(f, 0, SEEK_SET); char b[64]; size_t n = fread(b, 1, sizeof b - 1, f); b[n] = 0; printf("fread %zu", n); montre(b); fclose(f);
	f = fopen("t.txt", "rb"); n = fread(b, 1, sizeof b - 1, f); b[n] = 0; printf("binaire %zu", n); montre(b); fclose(f);
	pose("z.txt", "ab\r\ncd\x1a" "ef\r\n", 11);
	f = fopen("z.txt", "r"); while ((c = getc(f)) != EOF) printf(" %d", c); printf(" | feof %d encore %d\n", feof(f) != 0, getc(f)); fclose(f);
	f = fopen("z.txt", "rt"); n = fread(b, 1, sizeof b, f); printf("ctrlz %zu\n", n); fclose(f);
	f = fopen("z.txt", "rb"); n = fread(b, 1, sizeof b, f); printf("ctrlz binaire %zu\n", n); fclose(f);
	pose("z2.txt", "xy\x1a", 3); f = fopen("z2.txt", "a+"); fputs("s\n", f); fclose(f); brut("z2.txt");
	pose("r.txt", "a\rb\r\r\nc\r", 8); f = fopen("r.txt", "r"); while ((c = getc(f)) != EOF) printf(" %d", c); printf("\n"); fclose(f);
	_set_fmode(_O_BINARY); f = fopen("m.txt", "w"); fputs("x\n", f); fclose(f); f = fopen("m2.txt", "wt"); fputs("x\n", f); fclose(f); _set_fmode(_O_TEXT); brut("m.txt"); brut("m2.txt");
	int fd = _open("d.txt", _O_WRONLY | _O_CREAT | _O_TRUNC, _S_IREAD | _S_IWRITE); printf("write %d\n", _write(fd, "p\nq\n", 4)); printf("tell %ld\n", _telli64(fd) > 0 ? (long)_telli64(fd) : -1); _close(fd); brut("d.txt");
	fd = _open("d.txt", _O_RDONLY); int r = _read(fd, b, sizeof b); b[r] = 0; printf("read %d", r); montre(b); _lseek(fd, 0, SEEK_SET); r = _read(fd, b, 2); b[r] = 0; printf("read2 %d", r); montre(b); r = _read(fd, b, 2); b[r] = 0; printf("suite %d", r); montre(b); _close(fd);
	fd = _open("d.txt", _O_RDONLY | _O_BINARY); printf("binaire %d\n", _read(fd, b, sizeof b)); printf("setmode %d", _setmode(fd, _O_TEXT)); printf(" %d\n", _setmode(fd, _O_BINARY)); _close(fd);
	fd = _open("e.txt", _O_WRONLY | _O_CREAT | _O_BINARY, _S_IWRITE); _write(fd, "k\n", 2); _setmode(fd, _O_TEXT); _write(fd, "k\n", 2); _close(fd); brut("e.txt");
	{ std::ofstream o("i.txt"); o << "alpha\nbeta" << std::endl << 5 << '\n'; std::cout << "tellp " << o.tellp() << "\n"; }
	brut("i.txt");
	{ std::ifstream i("i.txt"); std::string s; while (std::getline(i, s)) std::cout << s.size() << ' ' << s << " @" << i.tellg() << "\n"; }
	{ std::ifstream i("i.txt"); i.peek(); std::cout << i.tellg() << ' '; std::string s; i >> s; std::cout << i.tellg() << ' ' << i.peek() << ' ' << i.tellg() << ' ' << i.get() << ' ' << i.tellg() << "\n";
	  i.seekg(0, std::ios::end); std::cout << "fin " << i.tellg() << "\n"; i.seekg(7); i >> s; std::cout << s << "\n"; }
	{ std::ofstream o("j.bin", std::ios::binary); o << "x\ny" << std::endl; } brut("j.bin");
	{ std::ifstream i("z.txt"); std::string s; int k = 0; while (std::getline(i, s)) std::cout << ++k << ':' << s << "\n"; std::cout << "eof " << i.eof() << "\n"; }
	{ std::ofstream o("i.txt", std::ios::app); o << "plus\n"; std::cout << "app " << o.tellp() << "\n"; }
	std::cout << "cout\n" << std::flush; std::wcout << L"wcout\n" << std::flush; puts("puts"); putchar('P'); putchar('\n'); fputs("fputs\n", stdout); wprintf(L"wprintf %d\n", 1); fputws(L"ws\n", stdout); fwrite("fw\n", 1, 3, stdout);
	fflush(stdout); _write(1, "_write\n", 7);
	printf("ancien %d\n", _setmode(_fileno(stdout), _O_BINARY)); std::cout << "bin\n"; printf("bin2\n"); std::cout << std::flush; fflush(stdout);
	_setmode(1, _O_TEXT); printf("texte\n"); fflush(stdout);
	_setmode(1, _O_U16TEXT); wprintf(L"u16 é\n"); std::wcout << L"wc\n" << std::flush; fflush(stdout); _setmode(1, _O_U8TEXT); wprintf(L"u8 é\n"); fflush(stdout); _setmode(1, _O_TEXT);
	std::string x; std::getline(std::cin, x); std::cout << "cin " << x.size() << "\n"; char y[64]; fgets(y, sizeof y, stdin); std::cout << "fgets " << strlen(y) << std::endl;
	for (const char *p : {"t.txt", "z.txt", "z2.txt", "r.txt", "m.txt", "m2.txt", "d.txt", "e.txt", "i.txt", "j.bin"}) remove(p);
	return 0;
}
