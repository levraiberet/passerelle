// Ordre des methodes virtuelles des facettes : chaque methode des facettes « C » (table de la bibliotheque) et de classes
// derivees (table du programme, methodes de base importees), puis des facettes maison vues par les flux.
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <locale>
#include <string>
#include <cwchar>
using namespace std;
template <class C> static void montre(const C *s, size_t n) { for (size_t i = 0; i < n; i++) printf(" %x", (unsigned)s[i] & 0xffff); }
template <class F> struct Libre : F { Libre() : F() {} ~Libre() {} };
static void cchar(const ctype<char> &f, const char *nom) {
	char a[] = "aBc1 ", b[] = "aBc1 ", w[8] = {0}, n[8] = {0}; const char src[] = "xY9";
	printf("%s: %c %c %c %c", nom, f.toupper('a'), f.tolower('A'), f.widen('w'), f.narrow('n', '?'));
	f.toupper(a, a + 5); f.tolower(b, b + 5); f.widen(src, src + 3, w); f.narrow(src, src + 3, '?', n);
	printf(" [%s] [%s] [%s] [%s]", a, b, w, n);
	const char *s = "ab7c";
	printf(" %d%d %d%d\n", f.is(ctype_base::alpha, 'a'), f.is(ctype_base::digit, 'a'), (int)(f.scan_is(ctype_base::digit, s, s + 4) - s), (int)(f.scan_not(ctype_base::alpha, s, s + 4) - s));
}
static void cwide(const ctype<wchar_t> &f, const char *nom) {
	wchar_t a[] = L"aBc1 ", b[] = L"aBc1 ", w[8] = {0}; const char src[] = "xY9"; const wchar_t ws[] = L"pq\x20ac"; char n[8] = {0};
	printf("%s: %x %x %x %c", nom, f.toupper(L'a'), f.tolower(L'A'), f.widen('w'), f.narrow(L'n', '?'));
	f.toupper(a, a + 5); f.tolower(b, b + 5); f.widen(src, src + 3, w); f.narrow(ws, ws + 3, '?', n);
	montre(a, 5); montre(b, 5); montre(w, 3); printf(" [%s]", n);
	ctype_base::mask m[4]; const wchar_t t[] = L"a1 ."; f.is(t, t + 4, m);
	for (int i = 0; i < 4; i++) printf(" %d%d%d%d", !!(m[i] & ctype_base::alpha), !!(m[i] & ctype_base::digit), !!(m[i] & ctype_base::space), !!(m[i] & ctype_base::punct));
	const wchar_t s[] = L"ab7c";
	printf(" %d%d %d%d\n", f.is(ctype_base::alpha, L'a'), f.is(ctype_base::digit, L'a'), (int)(f.scan_is(ctype_base::digit, s, s + 4) - s), (int)(f.scan_not(ctype_base::alpha, s, s + 4) - s));
}
template <class Cv, class In> static void conv(const Cv &f, const char *nom, const In *src, size_t n) {
	mbstate_t st{}; const In *sn; char out[32], *on;
	auto r = f.out(st, src, src + n, sn, out, out + 32, on);
	printf("%s: out %d %d %d", nom, (int)r, (int)(sn - src), (int)(on - out)); montre(out, on - out);
	const char *in = "h\xe9y", *inext; In w[32], *wn; st = mbstate_t();
	r = f.in(st, in, in + 3, inext, w, w + 32, wn);
	printf(" in %d %d %d", (int)r, (int)(inext - in), (int)(wn - w)); montre(w, wn - w);
	char u[8], *un; r = f.unshift(st, u, u + 8, un);
	printf(" unshift %d %d", (int)r, (int)(un - u));
	printf(" len %d max %d enc %d noconv %d\n", f.length(st, in, in + 3, 2), f.max_length(), f.encoding(), (int)f.always_noconv());
}
struct Cri : ctype<char> { char do_toupper(char c) const override { return c == 'a' ? '!' : ctype<char>::do_toupper(c); }
	const char *do_toupper(char *a, const char *b) const override { for (; a < b; a++) *a = '#'; return b; }
	char do_widen(char c) const override { return c == 'w' ? 'W' : c; } };
struct Virgules : ctype<char> {
	static const mask *table() { static mask t[table_size]; memcpy(t, classic_table(), sizeof t); t[','] |= space; return t; }
	Virgules() : ctype<char>(table()) {}
};
struct Fr : numpunct<char> { char do_decimal_point() const override { return ','; } char do_thousands_sep() const override { return '.'; }
	string do_grouping() const override { return "\3"; } string do_truename() const override { return "vrai"; } string do_falsename() const override { return "faux"; } };
struct WFr : numpunct<wchar_t> { wchar_t do_decimal_point() const override { return L';'; } wchar_t do_thousands_sep() const override { return L'\''; }
	string do_grouping() const override { return "\2"; } wstring do_truename() const override { return L"oui"; } wstring do_falsename() const override { return L"non"; } };
int main() {
	const locale &l = locale::classic();
	cchar(use_facet<ctype<char>>(l), "char C"); Libre<ctype<char>> lc; cchar(lc, "char derivee"); Cri cri; cchar(cri, "char maison");
	cwide(use_facet<ctype<wchar_t>>(l), "wchar C"); Libre<ctype<wchar_t>> lw; cwide(lw, "wchar derivee");
	typedef codecvt<char, char, mbstate_t> CC; typedef codecvt<wchar_t, char, mbstate_t> CW;
	conv(use_facet<CC>(l), "cc C", "abc", 3); Libre<CC> d1; conv(d1, "cc derivee", "abc", 3);
	conv(use_facet<CW>(l), "wc C", L"a\xe9", 2); Libre<CW> d2; conv(d2, "wc derivee", L"a\x20ac", 2);
	locale fr(l, new Fr);
	ostringstream o; o.imbue(fr); o << 1234567 << ' ' << 3.5 << ' ' << boolalpha << true << ' ' << false << ' ' << -9876543210LL; printf("%s\n", o.str().c_str());
	istringstream i("1.234,5 vrai faux"); i.imbue(fr); double d = 0; bool v = false, f = true; i >> d >> boolalpha >> v >> f; printf("%g %d %d %d\n", d, v, f, (int)i.fail());
	wostringstream wo; wo.imbue(locale(l, new WFr)); wo << 1234567 << L' ' << 2.25 << L' ' << boolalpha << true << false; wstring ws = wo.str(); for (wchar_t c : ws) putchar((char)c); putchar('\n');
	istringstream iv("un,deux,,trois quatre"); iv.imbue(locale(l, new Virgules)); string m; while (iv >> m) printf("<%s>", m.c_str()); putchar('\n');
	printf("%s\n", l.name().c_str());
	return 0;
}
