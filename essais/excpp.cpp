// Essai des exceptions C++ (SEH de MinGW) : destructeurs, relance, a travers plusieurs cadres, dans un fil.
#include <cstdio>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>
#ifdef _MSC_VER
#define __attribute__(x) __declspec(noinline)
#endif
struct Trace { const char *n; Trace(const char *n) : n(n) {} ~Trace() { std::printf("destructeur %s\n", n); } };
__attribute__((noinline)) void fond(int x) { Trace t("fond"); double d[4] = {x * 1.5, 2, 3, 4}; if (x > 2) throw std::runtime_error("trop grand " + std::to_string((int)d[0])); }
__attribute__((noinline)) void milieu(int x) { Trace t("milieu"); try { fond(x); } catch (const std::logic_error &) { std::puts("pas celui-ci"); } }
int main() {
	volatile double garde = 12.5; // registre flottant conserve a travers le deroulement
	double g = garde;
	try { milieu(5); } catch (const std::exception &e) { std::printf("rattrape: %s\n", e.what()); }
	try { try { throw 42; } catch (int v) { std::printf("interne %d\n", v); throw; } } catch (int v) { std::printf("relance %d\n", v); }
	for (int i = 0; i < 1000; i++) { try { throw i; } catch (int v) { if (v == 999) std::puts("1000 exceptions"); } }
#if defined _GLIBCXX_HAS_GTHREADS || defined _MSC_VER
	std::thread th([] { try { milieu(9); } catch (...) { std::puts("rattrape dans le fil"); } }); th.join();
#else // MinGW 32 bits « win32 » : pas de std::thread
	HANDLE th = CreateThread(0, 0, [](void *) WINAPI -> DWORD { try { milieu(9); } catch (...) { std::puts("rattrape dans le fil"); } return 0; }, 0, 0, 0);
	WaitForSingleObject(th, INFINITE);
#endif
	std::vector<int> v(3); try { v.at(10) = 1; } catch (const std::out_of_range &) { std::puts("out_of_range"); }
	std::printf("garde %.1f\n", g);
	return 0;
}
