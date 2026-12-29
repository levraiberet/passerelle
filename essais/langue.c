// Langues, dates, nombres, tri, normalisation, pages de codes et fuseaux : memes sorties que le vrai Windows.
#include <windows.h>
#include <stdio.h>
#pragma comment(lib, "normaliz")
#pragma comment(lib, "user32")

static void w(const wchar_t *s, int n) {
	if (n < 0) n = (int)wcslen(s);
	for (int i = 0; i < n; i++) if (s[i] >= 32 && s[i] < 127) putchar(s[i]); else printf("{%04X}", s[i]);
}
static void res(const char *k, int r, const wchar_t *b) {
	printf("%s = %d ", k, r);
	if (r > 0) w(b, -1); else printf("err %lu", GetLastError());
	printf("\n");
}
static const wchar_t *locs[] = {L"fr-FR", L"en-US", L"en-GB", L"de-DE", L"es-ES", L"it-IT", L""};
#define NO LOCALE_NOUSEROVERRIDE
static void infos(const wchar_t *l) {
	static const LCTYPE t[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 0xa, 0xb, 0xc, 0xd, 0xe, 0xf, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
		0x28, 0x29, 0x2a, 0x2e, 0x31, 0x38, 0x44, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x59, 0x5a, 0x5c, 0x60, 0x67, 0x68, 0x6a, 0x6b, 0x6d, 0x6e, 0x6f, 0x70, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79,
		0x1001, 0x1002, 0x1003, 0x1004, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0x100a, 0x100b, 0x100c, 0x100d, 0x100e, 0x1010};
	wchar_t b[128];
	for (int i = 0; i < sizeof t / sizeof *t; i++) {
		char k[32];
		sprintf(k, "info %X", t[i]);
		res(k, GetLocaleInfoEx(l, t[i] | NO, b, 128), b);
	}
	static const LCTYPE nums[] = {1, 0xb, 0x11, 0x12, 0x19, 0x1010, 0x100c, 0x1004};
	for (int i = 0; i < 8; i++) {
		DWORD v = 0;
		int r = GetLocaleInfoEx(l, nums[i] | NO | LOCALE_RETURN_NUMBER, (wchar_t *)&v, 2);
		printf("num %X = %d %lu\n", nums[i], r, v);
	}
}
static void dates(const wchar_t *l) {
	wchar_t b[128];
	SYSTEMTIME s = {2026, 3, 0, 5, 14, 7, 9, 0}, s2 = {2001, 12, 0, 25, 0, 0, 0, 0}, s3 = {2026, 8, 0, 1, 12, 30, 45, 0};
	const SYSTEMTIME *t[] = {&s, &s2, &s3};
	static const DWORD df[] = {0, DATE_SHORTDATE, DATE_LONGDATE, DATE_YEARMONTH, DATE_MONTHDAY};
	static const DWORD tf[] = {0, TIME_NOSECONDS, TIME_NOMINUTESORSECONDS, TIME_FORCE24HOURFORMAT, TIME_NOTIMEMARKER, TIME_NOSECONDS | TIME_FORCE24HOURFORMAT};
	for (int j = 0; j < 3; j++) {
		for (int i = 0; i < 5; i++) res("date", GetDateFormatEx(l, (df[i] == DATE_MONTHDAY ? df[i] : df[i] | NO), t[j], 0, b, 128, 0), b);
		for (int i = 0; i < 6; i++) res("heure", GetTimeFormatEx(l, tf[i] | NO, t[j], 0, b, 128), b);
	}
	static const wchar_t *dp[] = {L"d/M/y", L"dd-MM-yy", L"ddd d MMM yyyy", L"dddd dd MMMM yyyyy", L"MMMM", L"d MMMM", L"'le' d 'de' MMMM", L"''d''", L"gg yyy h"};
	for (int i = 0; i < 9; i++) res("image", GetDateFormatEx(l, 0, &s, dp[i], b, 128, 0), b);
	static const wchar_t *tp[] = {L"h:m:s t", L"hh:mm:ss tt", L"H 'h' mm", L"'a' HH", L"d MM"};
	for (int i = 0; i < 5; i++) res("image", GetTimeFormatEx(l, 0, &s, tp[i], b, 128), b);
	res("sec", GetTimeFormatEx(l, TIME_NOSECONDS, &s, L"HH:mm:ss tt", b, 128), b);
	res("lcid", GetDateFormatW(LocaleNameToLCID(l, 0), DATE_LONGDATE | NO, &s, 0, b, 128), b);
	printf("taille %d\n", GetDateFormatEx(l, NO, &s, 0, 0, 0, 0));
	res("court", GetDateFormatEx(l, NO, &s, 0, b, 4, 0), b);
	SYSTEMTIME bad = {2026, 13, 0, 1};
	res("faux", GetDateFormatEx(l, NO, &bad, 0, b, 128, 0), b);
	res("faux", GetDateFormatEx(l, DATE_LONGDATE, &s, L"d", b, 128, 0), b);
}
static void numbers(const wchar_t *l) {
	static const wchar_t *v[] = {L"0", L"1", L"-1", L"1234567.891", L"-1234567.895", L"0.5", L"-.5", L"12.005", L"999.999", L"-0.001", L"00012", L"1000000000000000000000.25", L"abc", L"1,5", L"1.2.3", L"", L"+1", L"1e3", L"-", L"."};
	wchar_t b[128];
	for (int i = 0; i < sizeof v / sizeof *v; i++) {
		res("nombre", GetNumberFormatEx(l, NO, v[i], 0, b, 128), b);
		res("monnaie", GetCurrencyFormatEx(l, NO, v[i], 0, b, 128), b);
	}
	for (int o = 0; o <= 4; o++) {
		NUMBERFMTW f = {o, o & 1, o == 4 ? 32 : 3, L",", L" ", o};
		res("fmt", GetNumberFormatEx(l, 0, L"-1234567.45", &f, b, 128), b);
		res("fmt", GetNumberFormatEx(l, 0, L"0.45", &f, b, 128), b);
	}
	for (int o = 0; o <= 15; o++) {
		CURRENCYFMTW f = {2, 1, 3, L".", L",", o, o % 4, L"$"};
		res("cfmt", GetCurrencyFormatEx(l, 0, L"-1234.5", &f, b, 128), b);
		res("cfmt", GetCurrencyFormatEx(l, 0, L"1234.5", &f, b, 128), b);
	}
	res("lcid", GetNumberFormatW(LocaleNameToLCID(l, 0), NO, L"12345.6", 0, b, 128), b);
	printf("taille %d\n", GetNumberFormatEx(l, NO, L"1234", 0, 0, 0));
	res("court", GetNumberFormatEx(l, NO, L"1234", 0, b, 3), b);
}
static const wchar_t *words[] = {L"", L"a", L"A", L"b", L"ab", L"abc", L"abd", L"aB", L"Abc", L"e", L"\x00e9", L"\x00c9", L"\x00e8", L"f", L"ez", L"\x00e9t\x00e9", L"ete", L"cote", L"c\x00f4te", L"cot\x00e9", L"c\x00f4t\x00e9", L"coop", L"co-op", L"coop's", L"co op", L"1", L"2", L"10", L"a10", L"a2", L"a02",
	L"_a", L"-a", L"'a", L"!a", L"~", L"+", L" ", L"(", L"oe", L"\x0153", L"of", L"ss", L"\x00df", L"st", L"z", L"\x00e0", L"e\x0301", L"\x00e7", L"c", L"d", L"\x00f1", L"n", L"o", L"\x03b1", L"\x0430"};
#define NW (int)(sizeof words / sizeof *words)
static void sorts(const wchar_t *l) {
	static const DWORD f[] = {0, NORM_IGNORECASE, NORM_IGNORENONSPACE, NORM_IGNORECASE | NORM_IGNORENONSPACE, SORT_DIGITSASNUMBERS, LINGUISTIC_IGNORECASE, LINGUISTIC_IGNOREDIACRITIC, SORT_STRINGSORT, NORM_IGNORESYMBOLS};
	for (int k = 0; k < 9; k++) {
		int o[NW];
		for (int i = 0; i < NW; i++) o[i] = i;
		for (int i = 1; i < NW; i++) for (int j = i; j && CompareStringEx(l, f[k], words[o[j - 1]], -1, words[o[j]], -1, 0, 0, 0) == CSTR_GREATER_THAN; j--) { int x = o[j]; o[j] = o[j - 1]; o[j - 1] = x; }
		printf("tri %lX :", f[k]);
		for (int i = 0; i < NW; i++) {
			putchar(' ');
			if (i && CompareStringEx(l, f[k], words[o[i - 1]], -1, words[o[i]], -1, 0, 0, 0) == CSTR_EQUAL) putchar('=');
			w(words[o[i]], -1);
		}
		printf("\n");
	}
}
static void maps(void) {
	const wchar_t *s = L"Abc \x00e9t\x00e9 \x00c0 \x00df \x0153 \x00ff \x0131 i I \x03c3\x03c2 \x01c5";
	wchar_t b[128];
	static const DWORD f[] = {LCMAP_UPPERCASE, LCMAP_LOWERCASE, LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING, LCMAP_TITLECASE};
	for (int i = 0; i < 4; i++) { int n = LCMapStringEx(L"fr-FR", f[i], s, -1, b, 128, 0, 0, 0); res("casse", n, b); }
	wcscpy(b, s); CharUpperW(b); res("CharUpper", 1, b);
	CharLowerW(b); res("CharLower", 1, b);
	printf("lstrcmp %d %d %d %d\n", lstrcmpW(L"a", L"B"), lstrcmpW(L"a", L"A"), lstrcmpiW(L"\x00c9t\x00e9", L"\x00e9t\x00e9"), lstrcmpiW(L"co-op", L"coop"));
	int r = 0;
	for (int i = 0; i < NW; i++) for (int j = 0; j < NW; j++) {
		unsigned char a[256], c[256];
		int n = LCMapStringEx(L"fr-FR", LCMAP_SORTKEY, words[i], -1, (wchar_t *)a, 256, 0, 0, 0), m = LCMapStringEx(L"fr-FR", LCMAP_SORTKEY, words[j], -1, (wchar_t *)c, 256, 0, 0, 0);
		int x = strcmp((char *)a, (char *)c);
		int y = CompareStringEx(L"fr-FR", 0, words[i], -1, words[j], -1, 0, 0, 0) - 2;
		if ((x > 0) - (x < 0) != y) r++;
		if (!n || !m) r += 1000000;
	}
	printf("cles de tri en desaccord : %d\n", r);
	printf("trouve %d", FindNLSStringEx(L"fr-FR", FIND_FROMSTART | LINGUISTIC_IGNORECASE, L"un \x00c9T\x00c9 chaud", -1, L"\x00e9t\x00e9", -1, &r, 0, 0, 0));
	printf(" %d\n", r);
	printf("trouve %d\n", FindNLSStringEx(L"fr-FR", FIND_FROMEND, L"abcabc", -1, L"b", -1, 0, 0, 0, 0));
}
static void norms(void) {
	static const wchar_t *s[] = {L"e\x0301t\x00e9", L"\x00c5 \x212b \x2126", L"\xfb01 \x2460 \x00bd \x00b2", L"\xac00 \x1100\x1161\x11a8", L"q\x0323\x0307 q\x0307\x0323", L"\x1e9b\x0323", L"\x3300 \xff21", L"abc", L"\x0958"};
	static const NORM_FORM f[] = {NormalizationC, NormalizationD, NormalizationKC, NormalizationKD};
	wchar_t b[128];
	for (int i = 0; i < 9; i++) for (int k = 0; k < 4; k++) {
		int n = NormalizeString(f[k], s[i], -1, b, 128);
		printf("norme %d.%d = %d %d ", i, k, n > 0, IsNormalizedString(f[k], s[i], -1));
		if (n > 0) w(b, n - 1);
		printf("\n");
	}
	int n = NormalizeString(NormalizationD, L"\x00e9\x00e9", 2, 0, 0);
	printf("estimation %d\n", n >= 4);
	n = NormalizeString(NormalizationD, L"\x00e9\x00e9", 2, b, 3);
	printf("%d %d\n", n <= 0, (int)GetLastError());
}
static void pages(void) {
	static const UINT cp[] = {437, 850, 852, 855, 857, 858, 860, 861, 862, 863, 865, 866, 869, 874, 1250, 1251, 1252, 1253, 1254, 1255, 1256, 1257, 1258, 10000, 20127, 20866, 28591, 28592, 28595, 28597, 28599, 28605, 65001};
	for (int i = 0; i < sizeof cp / sizeof *cp; i++) {
		unsigned char in[256];
		char out[512];
		wchar_t b[512];
		for (int j = 0; j < 255; j++) in[j] = j + 1;
		int n = MultiByteToWideChar(cp[i], 0, (char *)in, 255, b, 512);
		unsigned h = 2166136261u;
		for (int j = 0; j < n; j++) h = (h ^ b[j]) * 16777619u;
		BOOL used = 0;
		int m = WideCharToMultiByte(cp[i], 0, b, n, out, 512, 0, cp[i] == 65001 ? 0 : &used);
		unsigned h2 = 2166136261u;
		for (int j = 0; j < m; j++) h2 = (h2 ^ (unsigned char)out[j]) * 16777619u;
		int m2 = WideCharToMultiByte(cp[i], 0, L"\x00e9\x20ac\x0153\x4e00", 4, out, 512, 0, cp[i] == 65001 ? 0 : &used);
		CPINFOEXW info = {0};
		GetCPInfoExW(cp[i], 0, &info);
		printf("page %u : %d %d %08x %d %08x %d taille %u :", cp[i], IsValidCodePage(cp[i]), n, h, m, h2, used, info.MaxCharSize);
		for (int j = 0; j < m2; j++) printf(" %02x", (unsigned char)out[j]);
		printf("\n");
	}
	wchar_t b[8];
	int r = MultiByteToWideChar(12345, 0, "a", 1, b, 8);
	printf("page inconnue %d %lu\n", r, GetLastError());
	r = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, "a\xff", 2, b, 8);
	printf("strict %d %lu\n", r, GetLastError());
	b[1] = 0;
	r = MultiByteToWideChar(CP_UTF8, 0, "a\xff", 2, b, 8);
	printf("remplace %d %04X\n", r, b[1]);
}
static void names(void) {
	static const wchar_t *n[] = {L"fr-FR", L"en-US", L"en-GB", L"de-DE", L"es-ES", L"it-IT", L"ja-JP", L"fr-CA", L"fr", L"en", L"", L"xx-YY"};
	wchar_t b[86];
	for (int i = 0; i < 12; i++) {
		LCID id = LocaleNameToLCID(n[i], 0);
		printf("nom %d : %d %04lx", i, IsValidLocaleName(n[i]), id);
		int r = id && id != 0x1000 ? LCIDToLocaleName(id, b, 85, 0) : 0;
		if (r) { printf(" "); w(b, -1); }
		printf("\n");
	}
	printf("%d\n", GetUserDefaultLocaleName(b, 85));
}
static void zones(void) {
	TIME_ZONE_INFORMATION z;
	DWORD r = GetTimeZoneInformation(&z);
	printf("zone %lu %ld %ld %ld\n", r >= 1, z.Bias, z.StandardBias, z.DaylightBias);
	printf("ete %u/%u/%u %u %u, hiver %u/%u/%u %u %u\n", z.DaylightDate.wMonth, z.DaylightDate.wDay, z.DaylightDate.wDayOfWeek, z.DaylightDate.wHour, z.DaylightDate.wYear, z.StandardDate.wMonth, z.StandardDate.wDay, z.StandardDate.wDayOfWeek, z.StandardDate.wHour, z.StandardDate.wYear);
	DYNAMIC_TIME_ZONE_INFORMATION d;
	GetDynamicTimeZoneInformation(&d);
	printf("cle "); w(d.TimeZoneKeyName, -1); printf("\n");
	static const SYSTEMTIME u[] = {{2026, 1, 0, 15, 12, 0, 0, 0}, {2026, 7, 0, 15, 12, 0, 0, 0}, {2026, 3, 0, 29, 0, 59, 59, 0}, {2026, 3, 0, 29, 1, 0, 0, 0}, {2001, 10, 0, 28, 1, 30, 0, 0}};
	for (int i = 0; i < 5; i++) {
		SYSTEMTIME l, back;
		SystemTimeToTzSpecificLocalTime(0, &u[i], &l);
		TzSpecificLocalTimeToSystemTime(0, &l, &back);
		FILETIME f, g;
		SystemTimeToFileTime(&u[i], &f);
		FileTimeToLocalFileTime(&f, &g);
		printf("local %u-%u-%u %u:%02u jour %u ; retour %u:%02u\n", l.wYear, l.wMonth, l.wDay, l.wHour, l.wMinute, l.wDayOfWeek, back.wHour, back.wMinute);
	}
	z.Bias = 300; z.DaylightDate.wMonth = 0; z.StandardDate.wMonth = 0;
	SYSTEMTIME l;
	SystemTimeToTzSpecificLocalTime(&z, &u[0], &l);
	printf("autre fuseau %u:%02u\n", l.wHour, l.wMinute);
}
int main(void) {
	setvbuf(stdout, 0, _IONBF, 0);
	for (int i = 0; i < 7; i++) {
		printf("=== "); w(locs[i], -1); printf("\n");
		infos(locs[i]);
		dates(locs[i]);
		numbers(locs[i]);
	}
	printf("=== tri\n");
	sorts(L"fr-FR");
	maps();
	norms();
	printf("=== pages\n");
	pages();
	names();
	zones();
	return 0;
}
