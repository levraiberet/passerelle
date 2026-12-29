// Exceptions C++ de Visual C++. Le meme .exe tourne sur le vrai Windows et chez nous : les sorties doivent etre identiques.
#include <exception>
#include <stdio.h>
#include <string.h>
#include <typeinfo>
#include <windows.h>
#define NI __declspec(noinline)
static int vivants;
struct T { const char *n; T(const char *n) : n(n) { vivants++; } T(const T &o) : n(o.n) { vivants++; printf("  copie %s\n", n); } ~T() { vivants--; printf("  ~%s\n", n); } };
struct Base { virtual ~Base() {} int b = 1; virtual const char *nom() const { return "Base"; } };
struct Autre { virtual ~Autre() {} int a = 2; };
struct Derivee : Base, Autre { int d = 3; const char *nom() const override { return "Derivee"; } };
struct Virt : virtual Base { int v = 4; const char *nom() const override { return "Virt"; } };
struct Exc : std::exception { int code; T t; Exc(int c) : std::exception("maison"), code(c), t("exc") {} };
volatile int zero = 0;
NI void lance(int k) {
	T t("lance");
	switch (k) {
	case 1: throw 42;
	case 2: throw Exc(7);
	case 3: throw Derivee();
	case 4: { static Derivee d; throw &d; }
	case 5: throw Virt();
	case 6: throw "texte";
	case 7: throw std::exception("std");
	case 8: throw std::bad_alloc();
	}
}
NI void milieu(int k) { T a("a"); { T b("b"); lance(k); } }
NI void attrape(int k) {
	T c("c");
	try { milieu(k); printf("rien\n"); }
	catch (int i) { printf("int %d\n", i); }
	catch (Exc &e) { printf("Exc %d %s\n", e.code, e.what()); }
	catch (Autre &e) { printf("Autre %d\n", e.a); }
	catch (Autre *e) { printf("Autre* %d\n", e->a); }
	catch (Base &e) { printf("Base %s %d\n", e.nom(), e.b); }
	catch (std::exception &e) { printf("std %s\n", e.what()); }
	catch (...) { printf("autre chose\n"); }
}
NI int retour(int k) { try { T x("x"); if (k) throw k; return -1; } catch (int i) { if (i == 1) return 100; } return 200; }
NI void relance() { try { try { throw Exc(9); } catch (std::exception &) { printf("relance\n"); throw; } } catch (Exc &e) { printf("repris %d\n", e.code); } }
NI void dans_catch() { try { try { throw 1; } catch (int i) { T z("z"); printf("premier %d\n", i); throw 2.5; } catch (double) { printf("ERREUR\n"); } } catch (double d) { printf("second %.1f\n", d); } }
NI void imbrique() { try { throw 1; } catch (int i) { try { T y("y"); throw i + 1; } catch (int j) { try { throw; } catch (int m) { printf("fond %d %d %d\n", i, j, m); } } try { throw; } catch (int r) { printf("exterieur %d\n", r); } } }
NI void sort_de_catch() { for (int i = 0; i < 4; i++) { try { throw i; } catch (int v) { if (v == 1) continue; if (v == 3) break; } printf("tour %d\n", i); } }
NI void valeur() { try { throw Exc(5); } catch (Exc e) { printf("par valeur %d\n", e.code); } }
struct Dtor { ~Dtor() { try { throw 5; } catch (int i) { printf("  dans un destructeur %d\n", i); } } };
NI void destructeur() { try { Dtor d; throw 6; } catch (int i) { printf("dehors %d\n", i); } }
NI int faute() { __try { return 10 / zero; } __except (GetExceptionCode() == EXCEPTION_INT_DIVIDE_BY_ZERO) { return -5; } }
NI void a_travers() { T s("seh"); RaiseException(0xE0001234, 0, 0, 0); }
NI int seh_cxx() { __try { a_travers(); } __except (1) { return 1; } return 0; }
NI int recurse(int n) { T r("r"); if (!n) throw 77; return recurse(n - 1) + 1; }
NI double registres(double a, double b, int n) { double s = a * 1.5, t = b * 2.5; for (int i = 0; i < n; i++) { try { if (i & 1) throw i; s += 1; } catch (int v) { t += v; } } return s * 1000 + t; }
NI void sans() noexcept(false) { std::exception_ptr p; try { throw 31; } catch (...) { p = nullptr; } }
int main() {
	setvbuf(stdout, 0, _IONBF, 0);
	for (int k = 0; k < 9; k++) { printf("- %d\n", k); attrape(k); }
	printf("- retour %d %d %d\n", retour(0), retour(1), retour(2));
	printf("- relance\n"); relance();
	printf("- dans\n"); dans_catch();
	printf("- imbrique\n"); imbrique();
	printf("- sortie\n"); sort_de_catch();
	printf("- valeur\n"); valeur();
	printf("- destructeur\n"); destructeur();
	printf("- faute %d\n", faute());
	printf("- seh %d\n", seh_cxx());
	printf("- recurse\n"); try { recurse(3); } catch (int i) { printf("%d\n", i); }
	printf("- registres %.1f\n", registres(1.25, 3, 10));
	sans();
	int n = 0; for (int i = 0; i < 20000; i++) try { throw i; } catch (int v) { n += v & 1; } printf("- boucle %d\n", n);
	HANDLE h = CreateThread(0, 0, [](void *) -> DWORD { attrape(2); return 0; }, 0, 0, 0); WaitForSingleObject(h, INFINITE);
	Derivee d; Virt v; Base *b = &d, *w = &v; Autre *a = dynamic_cast<Autre *>(b);
	printf("- cast %d %d %d %d\n", a ? a->a : -1, dynamic_cast<Derivee *>(a) == &d, dynamic_cast<Virt *>(w) == &v, dynamic_cast<Derivee *>(w) == nullptr);
	printf("- types %s, %s, %s, %d\n", typeid(*b).name(), typeid(*w).name(), typeid(int).name(), typeid(*b) == typeid(Derivee));
	int *t = new int[10]; t[9] = 3; printf("- new %d\n", t[9]); delete[] t;
	printf("vivants %d\n", vivants);
	return 0;
}
