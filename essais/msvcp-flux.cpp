// Essai de notre msvcp140 : meme sortie que sous Windows (msvc.cmd construit et note la sortie, msvc.sh compare).
#include <iostream>
#include <iomanip>
#include <sstream>
#include <fstream>
#include <string>
#include <vector>
#include <cstdio>
using namespace std;
struct P { int x, y; };
ostream &operator<<(ostream &o, const P &p) { return o << '(' << p.x << ',' << p.y << ')'; }
int main() {
	cout << "bonjour" << endl;
	cout << 1 << ' ' << -2 << ' ' << 3u << ' ' << 4l << ' ' << 5ul << ' ' << -6ll << ' ' << 7ull << '\n';
	cout << 3.5 << ' ' << 1e20 << ' ' << 1.0/3 << ' ' << 2.5f << ' ' << 100.0 << ' ' << 1.25L << endl;
	cout << true << ' ' << boolalpha << true << ' ' << false << noboolalpha << endl;
	cout << hex << 255 << ' ' << showbase << 255 << ' ' << uppercase << 255 << nouppercase << noshowbase << ' ' << oct << 8 << dec << endl;
	cout << setw(6) << 42 << '|' << left << setw(6) << 42 << '|' << internal << setw(6) << -42 << '|' << right << setfill('*') << setw(8) << "ab" << setfill(' ') << endl;
	cout << fixed << setprecision(2) << 3.14159 << ' ' << scientific << 3.14159 << ' ' << defaultfloat << setprecision(6) << 3.14159 << endl;
	cout << showpos << 5 << noshowpos << ' ' << showpoint << 2.0 << noshowpoint << endl;
	cout << setw(5) << 'c' << '|' << setw(10) << string("str") << '|' << P{1,2} << endl;
	cout.put('x').write("yz", 2) << flush; cout << '\n';
	void *p = (void*)0x1234; cout << p << endl;
	short s = -1; cout << hex << s << dec << ' ' << (unsigned char)'A' << endl;
	cout << -1.0/3 << ' ' << 1e-10 << ' ' << 123456789.0 << endl;
	cerr << "erreur " << 12 << endl; clog << "log\n";
	printf("printf melange\n"); cout << "apres" << endl;
	ostringstream os; os << "a=" << 10 << " b=" << 2.5; cout << os.str() << ' ' << os.str().size() << ' ' << os.tellp() << endl;
	os.str(""); os << 77; cout << os.str() << endl;
	istringstream is("12 3.5 mot  autre\nligne deux\n0x1F 100"); int i; double d; string w, w2, l;
	is >> i >> d >> w >> w2; getline(is, l); getline(is, l);
	cout << i << ' ' << d << ' ' << w << ' ' << w2 << " [" << l << "]" << endl;
	int h, n; is >> hex >> h >> dec >> n; cout << h << ' ' << n << ' ' << is.eof() << ' ' << is.fail() << endl;
	is >> n; cout << is.fail() << ' ' << is.good() << endl;
	stringstream ss; ss << 1 << " " << 2 << " " << 3; int a, somme = 0; while (ss >> a) somme += a; cout << somme << endl;
	ss.clear(); ss.seekg(0); ss >> a; cout << a << ' ' << ss.tellg() << endl;
	{
		ofstream f("essai.txt"); f << "ligne 1\nligne 2\n" << 42 << endl; cout << f.good() << f.is_open() << endl;
	}
	{
		ifstream f("essai.txt"); string x; int c = 0; while (getline(f, x)) cout << ++c << ':' << x << endl;
		f.clear(); f.seekg(0, ios::end); cout << "taille " << f.tellg() << endl;
		f.seekg(6); char ch; f.get(ch); cout << ch << ' ' << (char)f.peek() << endl;
	}
	{
		ofstream f("essai.bin", ios::binary); int v[4] = {1,2,3,4}; f.write((char*)v, sizeof v); f.close();
		ifstream g("essai.bin", ios::binary); int r[4] = {0}; g.read((char*)r, sizeof r); cout << g.gcount() << ' ' << r[3] << endl;
		g.read((char*)r, 4); cout << g.gcount() << ' ' << g.eof() << g.fail() << endl;
	}
	{
		fstream f("essai.txt", ios::in | ios::out | ios::app); f << "fin" << endl; f.seekg(0); string x; f >> x; cout << x << endl;
	}
	ifstream abs("nexiste.pas"); cout << !abs << ' ' << abs.is_open() << endl;
	string nom; int age;
	cin >> nom >> age; cout << "nom=" << nom << " age=" << age << endl;
	cin.ignore(100, '\n'); getline(cin, nom); cout << "ligne=" << nom << endl;
	int t, tot = 0; while (cin >> t) tot += t; cout << "total " << tot << endl;
	wcout << L"large " << 12 << L' ' << 2.5 << L' ' << wstring(L"texte") << endl;
	wostringstream wo; wo << L"w" << setw(4) << 7; wcout << wo.str() << endl;
	wistringstream wi(L"5 six"); int q; wstring ws; wi >> q >> ws; wcout << q << L' ' << ws << endl;
	remove("essai.txt"); remove("essai.bin");
	return 0;
}
