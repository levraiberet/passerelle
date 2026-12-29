// Exceptions lancees par du code du programme appele depuis la bibliotheque (tri, recherche, streambuf, procedure de
// fenetre, fil) : meme sortie que sous Windows. La fenetre est « message seulement » : rien ne s'affiche.
#include <windows.h>
#include <process.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <streambuf>
#include <stdexcept>
#include <mutex>
#include <thread>
#include <future>
#include <string>
struct D { const char *n; ~D() { printf("  ~%s\n", n); } };
static int compte;
static int cmp(const void *a, const void *b) { if (++compte == 5) throw std::runtime_error("du tri"); return *(const int *)a - *(const int *)b; }
static int cmp_s(void *, const void *a, const void *b) { if (++compte == 3) throw 33; return *(const int *)a - *(const int *)b; }
static int cmp_ok(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
struct Casse : std::streambuf { // lance a l'ecriture, a la lecture et au vidage selon « quoi »
	int quoi;
	Casse(int q) : quoi(q) {}
	int_type overflow(int_type) override { D d{"overflow"}; throw std::runtime_error("overflow casse"); }
	std::streamsize xsputn(const char *, std::streamsize) override { if (quoi == 1) throw 5; return 0; }
	int_type underflow() override { throw std::logic_error("underflow casse"); }
	int_type uflow() override { throw std::logic_error("uflow casse"); }
	int sync() override { if (quoi == 2) throw std::runtime_error("sync casse"); return 0; }
};
static void etat(const std::ios &s) { printf("  etat %d%d%d\n", s.bad(), s.fail(), s.eof()); }
template <class F> static void essai(const char *nom, F f) {
	printf("%s\n", nom);
	try { D d{nom}; f(); printf("  pas d'exception\n"); }
	catch (const std::exception &e) { printf("  attrape %s\n", e.what()); }
	catch (int i) { printf("  attrape int %d\n", i); }
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
	if (m == WM_USER) { D d{"proc"}; throw std::runtime_error("de la fenetre"); }
	if (m == WM_USER + 1) { try { SendMessageW(h, WM_USER, 0, 0); } catch (const std::exception &e) { printf("  interne %s\n", e.what()); } return 7; }
	return DefWindowProcW(h, m, w, l);
}
static unsigned __stdcall fil(void *) { try { int v[6] = {6, 5, 4, 3, 2, 1}; compte = 0; qsort(v, 6, sizeof *v, cmp); } catch (const std::exception &e) { printf("  dans le fil %s\n", e.what()); } return 4; }
int main() {
	setvbuf(stdout, 0, _IONBF, 0);
	int v[8] = {8, 7, 6, 5, 4, 3, 2, 1};
	for (int k = 0; k < 3; k++) essai("qsort", [&] { compte = 0; qsort(v, 8, sizeof *v, cmp); });
	essai("qsort_s", [&] { compte = 0; qsort_s(v, 8, sizeof *v, cmp_s, 0); });
	qsort(v, 8, sizeof *v, cmp_ok); printf("trie %d%d%d%d%d%d%d%d\n", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
	essai("bsearch", [&] { compte = 4; int c = 3; bsearch(&c, v, 8, sizeof *v, cmp); });
	essai("lfind", [&] { compte = 4; int c = 3; unsigned n = 8; _lfind(&c, v, &n, sizeof *v, cmp); });
	essai("<< int", [] { Casse b(0); std::ostream o(&b); o << 12; etat(o); o << 3; etat(o); });
	essai("<< int, exceptions", [] { Casse b(0); std::ostream o(&b); o.exceptions(std::ios::badbit); try { o << 12; } catch (...) { etat(o); throw; } });
	essai("<< chaine", [] { Casse b(1); std::ostream o(&b); o << "abc"; etat(o); });
	essai("put et write", [] { Casse b(1); std::ostream o(&b); o.put('a'); etat(o); o.clear(); o.write("xy", 2); etat(o); });
	essai("flush", [] { Casse b(2); std::ostream o(&b); o.flush(); etat(o); });
	essai(">> int", [] { Casse b(0); std::istream i(&b); int x = 9; i >> x; printf("  x %d\n", x); etat(i); });
	essai(">> int, exceptions", [] { Casse b(0); std::istream i(&b); i.exceptions(std::ios::badbit); int x; i >> x; });
	essai("get et peek", [] { Casse b(0); std::istream i(&b); printf("  %d\n", i.get()); etat(i); i.clear(); printf("  %d\n", i.peek()); etat(i); });
	essai("getline", [] { Casse b(0); std::istream i(&b); std::string s; std::getline(i, s); etat(i); });
	essai("sputc direct", [] { Casse b(0); b.sputc('a'); });
	essai("sputn direct", [] { Casse b(1); b.sputn("ab", 2); });
	WNDCLASSW c = {}; c.lpfnWndProc = proc; c.lpszClassName = L"essai-rappel"; c.hInstance = GetModuleHandleW(0); RegisterClassW(&c);
	HWND h = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, 0, c.hInstance, 0);
	printf("fenetre %d\n", h != 0);
	essai("SendMessage", [&] { SendMessageW(h, WM_USER, 0, 0); });
	essai("DispatchMessage", [&] { PostMessageW(h, WM_USER, 0, 0); MSG m; while (PeekMessageW(&m, h, 0, 0, PM_REMOVE)) DispatchMessageW(&m); });
	essai("SendMessage imbrique", [&] { printf("  rendu %d\n", (int)SendMessageW(h, WM_USER + 1, 0, 0)); });
	essai("call_once", [] { static std::once_flag o; try { std::call_once(o, [] { D d{"once"}; throw std::runtime_error("une fois"); }); } catch (const std::exception &e) { printf("  %s\n", e.what()); } std::call_once(o, [] { printf("  seconde\n"); }); });
	essai("fil", [] { HANDLE t = (HANDLE)_beginthreadex(0, 0, fil, 0, 0, 0); WaitForSingleObject(t, INFINITE); DWORD r; GetExitCodeThread(t, &r); CloseHandle(t); printf("  code %lu\n", r); });
	essai("std::thread", [] { std::thread t([] { try { throw std::runtime_error("du fil"); } catch (const std::exception &e) { printf("  %s\n", e.what()); } }); t.join(); });
	essai("async", [] { auto f = std::async(std::launch::async, []() -> int { throw std::out_of_range("futur"); }); f.get(); });
	printf("%d\n", std::uncaught_exceptions());
	return 0;
}
