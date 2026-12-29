// Langues : setlocale et std::locale, nombres et dates en francais, en anglais, en allemand, en espagnol et en « C ».
// La passerelle ecrit en UTF-8 : les textes accentues sont compares avec des noms « .UTF-8 ». L'espace des milliers
// (insecable sur Windows) est montre par « _ ».
#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <clocale>
#include <ctime>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <locale>
#include <string>
using namespace std;
static string milliers(string s, bool dates = false) {
	for (size_t k; (k = s.find("\xe2\x80\xaf")) != string::npos;) s.replace(k, 3, "_");
	if (!dates) for (char &c : s) if (c == ' ' || c == '\xa0' || c == '\xe2') c = '_';
	return s;
}
static void nom(const char *n) { printf("%s\n", n ? n : "(nul)"); }
static void nombres() {
	lconv *c = localeconv();
	printf("conv [%s] [%s] [%d] [%s] %d\n", c->decimal_point, milliers(c->thousands_sep).c_str(), c->grouping[0], c->mon_decimal_point, c->frac_digits);
	char b[128]; sprintf(b, "%.3f %g %d %10.2f|", 1234567.5, 0.25, 1234567, -3.5); puts(b);
	printf("lus %g %g %g\n", atof("3,5"), atof("3.5"), strtod("12,25", 0));
	double d = 0; int k = sscanf("7,75", "%lf", &d); printf("scan %d %g\n", k, d);
}
static void dates(const tm &t, bool lettres) {
	char b[200];
	if (lettres) for (const char *f : {"%A %d %B %Y", "%a %d %b %y", "%#x", "%#c"}) { size_t n = strftime(b, sizeof b, f, &t); printf("%s -> %zu %s\n", f, n, n ? b : ""); }
	for (const char *f : {"%x", "%X", "%c", "%p", "%H:%M:%S %j %%", "%#d/%#m"}) { size_t n = strftime(b, sizeof b, f, &t); printf("%s -> %zu %s\n", f, n, n ? b : ""); }
}
static void flux(const locale &l, const tm &t) {
	nom(l.name().c_str());
	ostringstream o; o.imbue(l); o << 1234567 << '|' << -0.5 << '|' << 1234567.25 << '|' << fixed << setprecision(2) << 9876543.125 << '|' << boolalpha << true; puts(milliers(o.str()).c_str());
	const numpunct<char> &np = use_facet<numpunct<char>>(l); printf("np [%c] [%d] %s %s\n", np.decimal_point(), np.grouping().c_str()[0], np.truename().c_str(), np.falsename().c_str());
	stringstream i; i.imbue(l); i << 1234567.5 << ' ' << 890; double a = 0; int n = 0; i >> a >> n; printf("relu %.3f %d %d\n", a, n, (int)i.fail());
	for (const char *s : {"1234567,5 2.5", "1,234,567.5", "1,23,4", "1.234.567,5", "12.34"}) { istringstream j(s); j.imbue(l); a = 0; j >> a; printf("lu %.3f %d|", a, (int)j.fail()); istringstream k(s); k.imbue(l); long long v = 0; k >> v; printf("%lld %d\n", v, (int)k.fail()); }
	wostringstream w; w.imbue(l); w << 1234567 << L' ' << 2.5; wstring ws = w.str(); for (wchar_t c : ws) printf("%x.", c == 0xa0 ? 0x202f : (unsigned)c); putchar('\n');
	ostringstream od; od.imbue(l); od << put_time(&t, "%A %d %Y %x %X") /* pas de mois : Windows le rend en 1252 */; puts(od.str().c_str());
}
int main() {
	tm t{}; t.tm_year = 124; t.tm_mon = 1; t.tm_mday = 5; t.tm_wday = 1; t.tm_yday = 35; t.tm_hour = 14; t.tm_min = 7; t.tm_sec = 9;
	nom(setlocale(LC_ALL, nullptr)); nombres(); dates(t, true);
	for (const char *n : {"fr-FR.UTF-8", "en-US.UTF-8", "en-GB.UTF-8", "de-DE.UTF-8", "es-ES.UTF-8", "it-IT.UTF-8", "C"}) {
		printf("== %s\n", n); const char *r = setlocale(LC_ALL, n); nom(r); if (r) { nombres(); dates(t, true); }
	}
	for (const char *n : {"", "fr-FR", "French_France.1252", "french", "xx-inconnu"}) {
		printf("== %s\n", n); if (setlocale(LC_ALL, n)) { nombres(); dates(t, false); } else puts("(nul)");
	}
	setlocale(LC_ALL, "C");
	printf("== num seul\n"); nom(setlocale(LC_NUMERIC, "fr-FR")); printf("%.2f\n", 1.5); nom(setlocale(LC_NUMERIC, nullptr)); nom(setlocale(LC_TIME, nullptr)); nom(setlocale(LC_ALL, nullptr));
	string tout = setlocale(LC_ALL, nullptr); setlocale(LC_ALL, "C"); nom(setlocale(LC_ALL, tout.c_str())); setlocale(LC_ALL, "C");
	printf("== std\n");
	flux(locale::classic(), t);
	for (const char *n : {"fr-FR.UTF-8", "en-US.UTF-8", "de-DE.UTF-8"}) { try { flux(locale(n), t); } catch (const exception &e) { printf("echec %s\n", e.what()); } }
	flux(locale(locale::classic(), "fr-FR.UTF-8", locale::numeric), t);
	for (const char *n : {"", "fr-FR", "French_France.1252"}) { try { locale l(n); ostringstream o; o.imbue(l); o << 1234567 << '|' << 2.5; puts(milliers(o.str()).c_str()); } catch (const exception &e) { printf("echec %s\n", e.what()); } }
	try { locale l("xx-inconnu"); puts("accepte"); } catch (const runtime_error &e) { printf("refuse %s\n", e.what()); }
	locale::global(locale("fr-FR.UTF-8")); nom(setlocale(LC_ALL, nullptr)); printf("%.1f\n", 2.5);
	ostringstream o; o << 1234567.5; puts(milliers(o.str()).c_str());
	locale::global(locale::classic());
	cout.imbue(locale("en-US.UTF-8")); cout << 1234567 << ' ' << 3.25 << endl;
	return 0;
}
