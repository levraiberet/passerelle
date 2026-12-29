// Essai de notre msvcp140 : meme sortie que sous Windows (msvc.cmd construit et note la sortie, msvc.sh compare).
#include <cstdio>
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <shared_mutex>
#include <atomic>
#include <chrono>
#include <future>
#include <vector>
#include <queue>
#include <random>
using namespace std;
using namespace std::chrono;
thread_local int tl = 5;
struct D { const char *n; ~D() { printf("fin %s\n", n); } };
int main() {
	setvbuf(stdout, 0, _IONBF, 0);
	mutex m; recursive_mutex r; timed_mutex tm; condition_variable cv; shared_mutex sm;
	int total = 0; vector<thread> v;
	for (int i = 0; i < 8; i++) v.emplace_back([&, i] { for (int k = 0; k < 1000; k++) { lock_guard<mutex> l(m); total++; } tl += i; });
	for (auto &t : v) t.join();
	printf("total %d tl %d\n", total, tl);
	queue<int> q; bool fini = false; long somme = 0;
	thread c([&] { unique_lock<mutex> l(m); for (;;) { cv.wait(l, [&] { return !q.empty() || fini; }); if (q.empty()) return; somme += q.front(); q.pop(); } });
	for (int i = 1; i <= 100; i++) { { lock_guard<mutex> l(m); q.push(i); } cv.notify_one(); }
	{ lock_guard<mutex> l(m); fini = true; } cv.notify_all(); c.join();
	printf("somme %ld\n", somme);
	{ unique_lock<mutex> l(m); auto s = cv.wait_for(l, milliseconds(30)); printf("attente %d\n", s == cv_status::timeout); }
	{ unique_lock<mutex> l(m); bool b = cv.wait_until(l, steady_clock::now() + milliseconds(20), [] { return false; }); printf("jusqu'a %d\n", b); }
	{ unique_lock<mutex> l(m); auto s = cv.wait_until(l, system_clock::now() + milliseconds(20)); printf("sys %d\n", s == cv_status::timeout); }
	r.lock(); r.lock(); r.unlock(); r.unlock(); printf("essai %d\n", m.try_lock()); m.unlock();
	tm.lock(); thread([&] { printf("timed %d\n", tm.try_lock_for(milliseconds(15))); }).join(); tm.unlock();
	{ shared_lock<shared_mutex> a(sm), b(sm, try_to_lock); printf("partage %d\n", b.owns_lock()); } { unique_lock<shared_mutex> x(sm); printf("seul\n"); }
	{ scoped_lock l(m, r); printf("scoped\n"); }
	once_flag o; int n = 0; for (int i = 0; i < 3; i++) call_once(o, [&] { n++; }); printf("once %d\n", n);
	auto t0 = steady_clock::now(); this_thread::sleep_for(milliseconds(50)); auto dt = duration_cast<milliseconds>(steady_clock::now() - t0).count();
	printf("dodo %d\n", dt >= 49 && dt < 500);
	auto h0 = high_resolution_clock::now(); this_thread::sleep_until(steady_clock::now() + milliseconds(10)); printf("hr %d\n", (high_resolution_clock::now() - h0).count() > 0);
	printf("annee %d\n", system_clock::to_time_t(system_clock::now()) > 1700000000);
	printf("hw %d\n", thread::hardware_concurrency() > 0);
	thread::id id = this_thread::get_id(); this_thread::yield();
	int autre = 0; thread u([&] { autre = this_thread::get_id() != id; }); int j = u.joinable(); u.join(); printf("joignable %d\nautre id %d\n", j, autre);
	thread det([] {}); det.detach();
	try { thread vide; vide.join(); } catch (const system_error &e) { printf("join %d\n", e.code() == errc::invalid_argument); }
	auto f = async(launch::async, [] { return 6 * 7; }); printf("async %d\n", f.get());
	auto g = async(launch::deferred, [] { return 3; }); printf("differe %d\n", g.get());
	auto f2 = async([] { throw runtime_error("du fil"); return 1; }); try { f2.get(); } catch (const exception &e) { printf("attrape %s\n", e.what()); }
	promise<string> p; auto fu = p.get_future(); thread w([&] { p.set_value("promis"); }); printf("%s\n", fu.get().c_str()); w.join();
	packaged_task<int(int)> pt([](int x) { return x + 1; }); auto fp = pt.get_future(); thread(move(pt), 4).join(); printf("tache %d\n", fp.get());
	future<int> bro; { promise<int> pp; bro = pp.get_future(); } try { bro.get(); } catch (const future_error &e) { printf("casse %d %s\n", e.code() == future_errc::broken_promise, e.code().category().name()); }
	atomic<int> at{0}; thread aw([&] { at.wait(0); printf("reveille %d\n", at.load()); }); this_thread::sleep_for(milliseconds(10)); at = 9; at.notify_all(); aw.join();
	atomic<long long> a64{0}; thread aw2([&] { a64.wait(0); printf("64 %lld\n", a64.load()); }); this_thread::sleep_for(milliseconds(10)); a64 = 3; a64.notify_one(); aw2.join();
	condition_variable_any ca; bool pret = false; thread z([&] { unique_lock<mutex> l(m); ca.wait(l, [&] { return pret; }); printf("any\n"); }); { lock_guard<mutex> l(m); pret = true; } ca.notify_all(); z.join();
	random_device rd; unsigned x = rd(), y = rd(); printf("rd %d %d\n", x != y || x != rd(), (int)rd.entropy() >= 0);
	mt19937 gen(42); uniform_int_distribution<int> di(1, 6); uniform_real_distribution<double> dr(0, 1); normal_distribution<double> nd(0, 1);
	printf("alea %d %d %d %.6f %.6f\n", di(gen), di(gen), di(gen), dr(gen), nd(gen));
	cout << "flux " << (this_thread::get_id() == id) << endl;
	return 0;
}
