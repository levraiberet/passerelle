// La langue de l'utilisateur vue par un programme : nom, date, nombre, monnaie. tous.sh le lance avec plusieurs LANG.
#include <windows.h>
#include <locale.h>
#include <stdio.h>
#include <time.h>
static void dit(const char *n, const wchar_t *w) { char u[256]; WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u, NULL, NULL); printf("%s=%s\n", n, u); }
int main(void) {
	wchar_t b[128];
	SYSTEMTIME s = {2026, 3, 0, 5, 14, 7, 9, 0};
	GetUserDefaultLocaleName(b, 128); dit("nom", b);
	printf("lcid=%04lx ui=%04x\n", GetUserDefaultLCID(), GetUserDefaultUILanguage());
	GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE, &s, NULL, b, 128); dit("date", b);
	GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &s, NULL, b, 128); dit("courte", b);
	GetNumberFormatW(LOCALE_USER_DEFAULT, 0, L"1234567.5", NULL, b, 128); dit("nombre", b);
	GetCurrencyFormatW(LOCALE_USER_DEFAULT, 0, L"1234.5", NULL, b, 128); dit("monnaie", b);
	GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SENGLANGUAGE, b, 128); dit("langue", b);
	printf("c=%s\n", setlocale(LC_ALL, "") ? "ok" : "non");
	return 0;
}
