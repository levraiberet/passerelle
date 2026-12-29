// Essai de notre msvcp140 : meme sortie que sous Windows (msvc.cmd construit et note la sortie, msvc.sh compare).
#include <cstdio>
#include <string>
#include <vector>
#include <map>
#include <deque>
#include <array>
#include <bitset>
#include <stdexcept>
#include <exception>
#include <system_error>
#include <functional>
#include <memory>
#include <optional>
#include <variant>
#include <future>
#include <fstream>
#include <iostream>
#include <any>
#include <regex>
#define T(x) try { x; printf("rien\n"); } catch (const std::out_of_range &e) { printf("out_of_range %s\n", e.what()); } \
	catch (const std::length_error &e) { printf("length_error %s\n", e.what()); } catch (const std::invalid_argument &e) { printf("invalid_argument %s\n", e.what()); } \
	catch (const std::overflow_error &e) { printf("overflow %s\n", e.what()); } catch (const std::logic_error &e) { printf("logic %s\n", e.what()); } \
	catch (const std::system_error &e) { printf("system %d %s\n", e.code().value(), e.code().category().name()); } \
	catch (const std::runtime_error &e) { printf("runtime %s\n", e.what()); } catch (const std::exception &e) { printf("exception %s\n", e.what()); }
int main() {
	setvbuf(stdout, 0, _IONBF, 0);
	std::vector<int> v(3); std::string s("abc"); std::map<int,int> m; std::deque<int> d; std::array<int,3> ar{};
	T(v.at(10)) T(s.at(10)) T(s.substr(10)) T(m.at(5)) T(d.at(1)) T(ar.at(7))
	T(v.reserve((size_t)-1)) T(s.resize((size_t)-1))
	T(std::stoi("abc")) T(std::stoi("999999999999")) T(std::stod("x"))
	T(std::bitset<40>(std::string("12"))) T(std::bitset<70>().set().to_ulong())
	T(std::function<void()>()())
	T(std::optional<int>().value()) T((std::get<1>(std::variant<int,char>(3)))) T(std::any_cast<int>(std::any(2.0)))
	T(std::regex r("(["))
	T((std::shared_ptr<int>{std::weak_ptr<int>{}}))
	T(throw std::system_error(std::make_error_code(std::errc::permission_denied), "ici"))
	T(throw std::runtime_error("maison"))
	T(std::promise<int> p; p.get_future(); p.get_future())
	T(std::ifstream f; f.exceptions(std::ios::failbit); f.open("nexiste.pas"))
	auto ec = std::error_code(2, std::generic_category()); printf("%s\n", ec.message().c_str());
	auto es = std::error_code(5, std::system_category()); printf("%d %s %s\n", (int)es.message().size() > 0, es.category().name(), std::iostream_category().name());
	std::exception_ptr p, q;
	printf("%d %d\n", (bool)p, p == nullptr);
	try { throw std::runtime_error("garde"); } catch (...) { p = std::current_exception(); }
	printf("%d\n", (bool)p);
	q = p; printf("%d\n", p == q);
	T(std::rethrow_exception(p))
	T(std::rethrow_exception(q))
	p = std::make_exception_ptr(std::out_of_range("fabrique")); T(std::rethrow_exception(p))
	try { throw 7; } catch (...) { p = std::current_exception(); }
	try { std::rethrow_exception(p); } catch (int i) { printf("int %d\n", i); }
	q = std::current_exception(); printf("%d\n", (bool)q);
	printf("%d\n", std::uncaught_exceptions());
	struct U { ~U() { printf("dans ~U %d\n", std::uncaught_exceptions()); } };
	try { U u; throw 1; } catch (int) { printf("%d\n", std::uncaught_exceptions()); }
	try { try { throw std::logic_error("dedans"); } catch (...) { std::throw_with_nested(std::runtime_error("dehors")); } }
	catch (const std::exception &e) { printf("%s\n", e.what()); try { std::rethrow_if_nested(e); } catch (const std::exception &f) { printf("imbrique %s\n", f.what()); } }
	std::printf("fin\n");
	return 0;
}
