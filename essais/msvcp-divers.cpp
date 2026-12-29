// Essai de notre msvcp140 : meme sortie que sous Windows (msvc.cmd construit et note la sortie, msvc.sh compare).
#include <iostream>
#include <sstream>
#include <fstream>
#include <locale>
#include <codecvt>
#include <filesystem>
#include <string>
#include <regex>
#include <charconv>
#include <algorithm>
#include <cctype>
#include <ctime>
#include <iomanip>
#include <chrono>
#include <map>
#include <unordered_map>
#include <complex>
#include <valarray>
using namespace std;
namespace fs = std::filesystem;
int main() {
	locale l; cout << l.name() << ' ' << locale::classic().name() << endl;
	auto &ct = use_facet<ctype<char>>(l); cout << ct.toupper('a') << ct.tolower('Q') << ct.is(ctype_base::digit, '5') << ct.is(ctype_base::space, 'x') << endl;
	cout << toupper('b', l) << isalpha('c', l) << isspace(' ', l) << endl;
	auto &np = use_facet<numpunct<char>>(l); cout << np.decimal_point() << ' ' << np.truename() << ' ' << np.grouping().size() << endl;
	string s = "MiXte"; transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)tolower(c); }); cout << s << endl;
	wstring_convert<codecvt_utf8<wchar_t>> conv; wstring w = conv.from_bytes("h\xc3\xa9llo"); cout << w.size() << ' ' << conv.to_bytes(w).size() << endl;
	wstring_convert<codecvt_utf8_utf16<wchar_t>> c16; cout << c16.from_bytes("\xf0\x9f\x98\x80").size() << endl;
	regex re("(\\w+)@(\\w+)"); smatch mm; string t = "a: jo@ex, b: al@ye"; cout << regex_search(t, mm, re) << ' ' << mm[1] << ' ' << mm[2] << endl;
	cout << regex_replace(t, re, "$2:$1") << endl;
	cout << regex_match("ABC123", regex("[a-z]+[0-9]+", regex::icase)) << endl;
	char buf[64]; auto r = to_chars(buf, buf + 64, 3.14159265); cout << string(buf, r.ptr) << ' '; double dv; from_chars("2.75", "2.75" + 4, dv); cout << dv << endl;
	cout << to_string(12) << ' ' << to_string(2.5) << ' ' << stoi("17") << ' ' << stod("1.5e2") << ' ' << stoll("-9000000000") << endl;
	tm tmv = {}; tmv.tm_year = 126; tmv.tm_mon = 11; tmv.tm_mday = 25; tmv.tm_hour = 13; tmv.tm_min = 5; tmv.tm_sec = 9; tmv.tm_wday = 5; tmv.tm_yday = 358;
	cout << put_time(&tmv, "%Y-%m-%d %H:%M:%S %a %B") << endl;
	istringstream it("2024-03-09"); tm g = {}; it >> get_time(&g, "%Y-%m-%d"); cout << g.tm_year << ' ' << g.tm_mon << ' ' << g.tm_mday << ' ' << it.fail() << endl;
	ostringstream o; o.imbue(locale::classic()); o << 1234567.5; cout << o.str() << endl;
	complex<double> z(1, 2); cout << z * z << endl;
	fs::remove_all("fsd");
	cout << fs::create_directories("fsd/a/b") << fs::exists("fsd/a") << fs::is_directory("fsd") << fs::exists("zzz") << endl;
	ofstream("fsd/a/f.txt") << "12345";
	cout << fs::file_size("fsd/a/f.txt") << ' ' << fs::is_regular_file("fsd/a/f.txt") << endl;
	fs::copy_file("fsd/a/f.txt", "fsd/a/g.txt"); fs::rename("fsd/a/g.txt", "fsd/h.txt");
	map<string, bool> vus; for (auto &e : fs::recursive_directory_iterator("fsd")) vus[e.path().generic_string()] = e.is_directory();
	for (auto &kv : vus) cout << kv.first << ' ' << kv.second << endl;
	int n = 0; for (auto &e : fs::directory_iterator("fsd")) { n++; (void)e; } cout << n << endl;
	fs::path p = "C:/x/y/z.tar.gz"; cout << p.filename().string() << ' ' << p.extension().string() << ' ' << p.stem().string() << ' ' << p.parent_path().string() << ' ' << (p / "k").string() << endl;
	cout << !fs::current_path().filename().empty() << ' ' << fs::temp_directory_path().is_absolute() << ' ' << fs::absolute("fsd").is_absolute() << endl;
	cout << fs::remove("fsd/h.txt") << fs::remove("fsd/h.txt") << ' ' << fs::remove_all("fsd") << endl;
	error_code ec; fs::file_size("nexiste", ec); cout << ec.value() << ' ' << (ec == errc::no_such_file_or_directory) << endl;
	try { fs::file_size("nexiste"); } catch (const fs::filesystem_error &e) { cout << "fs " << e.code().value() << ' ' << e.path1().string() << endl; }
	auto ft = fs::file_time_type::clock::now(); cout << (ft.time_since_epoch().count() > 0) << endl;
	unordered_map<string,int> um; for (int i = 0; i < 100; i++) um[to_string(i)] = i; cout << um.size() << ' ' << um["42"] << endl;
	valarray<int> va = {1,2,3}; cout << va.sum() << endl;
	return 0;
}
