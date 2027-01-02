// Donnees des langues (relevees sur Windows avec strftime et localeconv) et mise en forme des dates.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdbool.h>
#include "langue.h"

#define ANGLAIS_J {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"}
#define ANGLAIS_M {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec", "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"}
const Langue langue_c = {'.', "", 0, "", "", "", 127, {127, 127, 127, 127, 127, 127, 127}, ANGLAIS_J, ANGLAIS_M, "AM", "PM", "%m/%d/%y", "%A, %B %d, %Y", "%H:%M:%S"};
static const Langue francais = {',', " ", 0x202f, "€", "EUR", "-", 2, {2, 0, 1, 0, 1, 1, 1},
	{"dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam.", "dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi"},
	{"janv.", "févr.", "mars", "avr.", "mai", "juin", "juil.", "août", "sept.", "oct.", "nov.", "déc.", "janvier", "février", "mars", "avril", "mai", "juin", "juillet", "août", "septembre", "octobre", "novembre", "décembre"},
	"", "", "%d/%m/%Y", "%A %#d %B %Y", "%H:%M:%S"};
static const Langue americain = {'.', ",", ',', "$", "USD", "-", 2, {2, 1, 0, 1, 0, 3, 0}, ANGLAIS_J, ANGLAIS_M, "AM", "PM", "%#m/%#d/%Y", "%A, %B %#d, %Y", "%#I:%M:%S %p"};
static const Langue britannique = {'.', ",", ',', "£", "GBP", "-", 2, {2, 1, 0, 1, 0, 3, 3}, ANGLAIS_J, ANGLAIS_M, "AM", "PM", "%d/%m/%Y", "%d %B %Y", "%H:%M:%S"};
static const Langue allemand = {',', ".", '.', "€", "EUR", "-", 2, {2, 0, 1, 0, 1, 1, 1},
	{"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa", "Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"},
	{"Jan", "Feb", "Mrz", "Apr", "Mai", "Jun", "Jul", "Aug", "Sep", "Okt", "Nov", "Dez", "Januar", "Februar", "März", "April", "Mai", "Juni", "Juli", "August", "September", "Oktober", "November", "Dezember"},
	"", "", "%d.%m.%Y", "%A, %#d. %B %Y", "%H:%M:%S"};
static const Langue espagnol = {',', ".", '.', "€", "EUR", "-", 2, {2, 0, 1, 0, 1, 1, 1},
	{"do.", "lu.", "ma.", "mi.", "ju.", "vi.", "sá.", "domingo", "lunes", "martes", "miércoles", "jueves", "viernes", "sábado"},
	{"ene.", "feb.", "mar.", "abr.", "may.", "jun.", "jul.", "ago.", "sep.", "oct.", "nov.", "dic.", "enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre", "noviembre", "diciembre"},
	"", "", "%d/%m/%Y", "%A, %#d de %B de %Y", "%#H:%M:%S"};
static const Langue italien = {',', ".", '.', "€", "EUR", "-", 2, {2, 0, 1, 0, 1, 1, 1},
	{"dom", "lun", "mar", "mer", "gio", "ven", "sab", "domenica", "lunedì", "martedì", "mercoledì", "giovedì", "venerdì", "sabato"},
	{"gen", "feb", "mar", "apr", "mag", "giu", "lug", "ago", "set", "ott", "nov", "dic", "gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno", "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"},
	"", "", "%d/%m/%Y", "%A %#d %B %Y", "%H:%M:%S"};

// Langues ajoutees (reglages connus de Windows) : portugais du Bresil, neerlandais, polonais, japonais, chinois, russe
static const Langue portugais = {',', ".", '.', "R$", "BRL", "-", 2, {2, 1, 1, 1, 1, 1, 1},
	{"dom", "seg", "ter", "qua", "qui", "sex", "sáb", "domingo", "segunda-feira", "terça-feira", "quarta-feira", "quinta-feira", "sexta-feira", "sábado"},
	{"jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez", "janeiro", "fevereiro", "março", "abril", "maio", "junho", "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"},
	"", "", "%d/%m/%Y", "%A, %#d de %B de %Y", "%H:%M:%S"};
static const Langue neerlandais = {',', ".", '.', "€", "EUR", "-", 2, {2, 1, 1, 1, 1, 2, 2},
	{"zo", "ma", "di", "wo", "do", "vr", "za", "zondag", "maandag", "dinsdag", "woensdag", "donderdag", "vrijdag", "zaterdag"},
	{"jan", "feb", "mrt", "apr", "mei", "jun", "jul", "aug", "sep", "okt", "nov", "dec", "januari", "februari", "maart", "april", "mei", "juni", "juli", "augustus", "september", "oktober", "november", "december"},
	"", "", "%#d-%#m-%Y", "%A %#d %B %Y", "%H:%M:%S"};
static const Langue polonais = {',', " ", 0x00a0, "zł", "PLN", "-", 2, {2, 0, 1, 0, 1, 1, 1},
	{"niedz.", "pon.", "wt.", "śr.", "czw.", "pt.", "sob.", "niedziela", "poniedziałek", "wtorek", "środa", "czwartek", "piątek", "sobota"},
	{"sty", "lut", "mar", "kwi", "maj", "cze", "lip", "sie", "wrz", "paź", "lis", "gru", "styczeń", "luty", "marzec", "kwiecień", "maj", "czerwiec", "lipiec", "sierpień", "wrzesień", "październik", "listopad", "grudzień"},
	"", "", "%d.%m.%Y", "%A, %#d %B %Y", "%H:%M:%S"};
static const Langue japonais = {'.', ",", ',', "¥", "JPY", "-", 0, {0, 1, 0, 1, 0, 1, 1},
	{"日", "月", "火", "水", "木", "金", "土", "日曜日", "月曜日", "火曜日", "水曜日", "木曜日", "金曜日", "土曜日"},
	{"1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "1月", "2月", "3月", "4月", "5月", "6月", "7月", "8月", "9月", "10月", "11月", "12月"},
	"午前", "午後", "%Y/%m/%d", "%Y年%#m月%#d日", "%#H:%M:%S"};
static const Langue chinois = {'.', ",", ',', "¥", "CNY", "-", 2, {2, 1, 0, 1, 0, 4, 4},
	{"周日", "周一", "周二", "周三", "周四", "周五", "周六", "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"},
	{"1月", "2月", "3月", "4月", "5月", "6月", "7月", "8月", "9月", "10月", "11月", "12月", "一月", "二月", "三月", "四月", "五月", "六月", "七月", "八月", "九月", "十月", "十一月", "十二月"},
	"上午", "下午", "%Y/%#m/%#d", "%Y年%#m月%#d日", "%#H:%M:%S"};
static const Langue russe = {',', " ", 0x00a0, "₽", "RUB", "-", 2, {2, 0, 1, 0, 1, 1, 1},
	{"Вс", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "воскресенье", "понедельник", "вторник", "среда", "четверг", "пятница", "суббота"},
	{"янв", "фев", "мар", "апр", "май", "июн", "июл", "авг", "сен", "окт", "ноя", "дек", "Январь", "Февраль", "Март", "Апрель", "Май", "Июнь", "Июль", "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"},
	"", "", "%d.%m.%Y", "%#d %B %Y г.", "%#H:%M:%S"};

// Langue de l'utilisateur, « xx-YY », d'apres LC_ALL, LC_MESSAGES ou LANG ; en-US sinon.
const char *langue_systeme(void) {
	static char nom[8];
	if (*nom) return nom;
	const char *s = NULL;
	static const char *const vars[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
	for (int i = 0; i < 3 && (!s || !*s); i++) s = getenv(vars[i]);
	char r[8] = "en-US";
	if (s && isalpha((uint8_t)s[0]) && isalpha((uint8_t)s[1]) && (!s[2] || s[2] == '.' || s[2] == '@' || s[2] == '_' || s[2] == '-')) {
		static const char *const connues[] = {"fr-FR", "en-US", "de-DE", "es-ES", "it-IT", "pt-BR", "nl-NL", "pl-PL", "ja-JP", "zh-CN", "ru-RU", "en-GB"};
		for (size_t i = 0; i < sizeof connues / sizeof *connues; i++) if (!strncasecmp(s, connues[i], 2)) { memcpy(r, connues[i], 6); break; }
		if ((s[2] == '_' || s[2] == '-') && isalpha((uint8_t)s[3]) && isalpha((uint8_t)s[4]) && (!strncmp(r, "en", 2) ? !strncasecmp(s + 3, "GB", 2) : false)) memcpy(r, "en-GB", 6);
	}
	memcpy(nom, r, sizeof r);
	return nom;
}

// « fr-FR », « fr_FR », « fr », « French_France.1252 », « french », « .UTF-8 », « » (la langue de l'utilisateur)
const Langue *langue_trouver(const char *nom, char *canon, size_t n) {
	static const struct { const char *code, *mot, *long_; const Langue *l; } t[] = {
		{"fr", "french", "French_France", &francais}, {"en", "english", "English_United States", &americain}, {"en", "american", "English_United States", &americain},
		{"de", "german", "German_Germany", &allemand}, {"es", "spanish", "Spanish_Spain", &espagnol}, {"it", "italian", "Italian_Italy", &italien},
		{"pt", "portuguese", "Portuguese_Brazil", &portugais}, {"nl", "dutch", "Dutch_Netherlands", &neerlandais}, {"pl", "polish", "Polish_Poland", &polonais},
		{"ja", "japanese", "Japanese_Japan", &japonais}, {"zh", "chinese", "Chinese_China", &chinois}, {"ru", "russian", "Russian_Russia", &russe}};
	// langues acceptees mais sans donnees : elles se comportent comme « C »
	static const char *const autres = " ko sv da nb nn fi cs sk hu el tr he ar th uk ro bg hr sl et lv lt id vi ca eu gl is ga ";
	char base[64];
	const char *point = strchr(nom, '.');
	size_t k = point ? (size_t)(point - nom) : strlen(nom);
	if (k >= sizeof base) return NULL;
	memcpy(base, nom, k);
	base[k] = 0;
	bool utf8 = point && (!strcasecmp(point, ".utf-8") || !strcasecmp(point, ".utf8"));
	if (!strcmp(nom, "C")) { snprintf(canon, n, "C"); return &langue_c; }
	if (!*base) { // la langue du systeme
		const char *u = langue_systeme();
		const Langue *l = &francais;
		const char *long_ = "French_France";
		for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (!strncmp(u, t[i].code, 2)) { l = t[i].l; long_ = t[i].long_; break; }
		if (!strcmp(u, "en-GB")) l = &britannique, long_ = "English_United Kingdom";
		if (!point || utf8) snprintf(canon, n, "%s.utf8", long_);
		else snprintf(canon, n, "%s.%s", long_, isdigit((uint8_t)point[1]) ? point + 1 : "1252");
		return l;
	}
	if (strlen(base) == 2 || (strlen(base) == 5 && (base[2] == '-' || base[2] == '_'))) {
		const char *pays = base[2] ? base + 3 : "";
		snprintf(canon, n, "%s", nom);
		for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (!strncasecmp(base, t[i].code, 2))
			return t[i].l == &americain && !strcasecmp(pays, "GB") ? &britannique : t[i].l;
		char c[5] = {' ', (char)tolower((uint8_t)base[0]), (char)tolower((uint8_t)base[1]), ' ', 0};
		return strstr(autres, c) ? &langue_c : NULL;
	}
	for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
		size_t m = strlen(t[i].mot);
		if (strncasecmp(base, t[i].mot, m) || (base[m] && base[m] != '_')) continue;
		const Langue *l = t[i].l;
		const char *long_ = t[i].long_;
		if (l == &americain && !strcasecmp(base, "english_united kingdom")) l = &britannique, long_ = "English_United Kingdom";
		else if (l == &francais && !strcasecmp(base, "french_canada")) long_ = "French_Canada";
		snprintf(canon, n, "%s.%s", long_, !point ? "1252" : utf8 ? "utf8" : point + 1);
		return l;
	}
	return NULL;
}

static void ajoute(char *d, size_t n, size_t *o, const char *s) { while (*s) { if (*o + 1 < n) d[*o] = *s; (*o)++; s++; } }
static void nombre(char *d, size_t n, size_t *o, int v, int chiffres, char remplissage) {
	char b[16];
	snprintf(b, sizeof b, remplissage == '0' ? "%0*d" : "%*d", chiffres, v);
	ajoute(d, n, o, b);
}
static void forme(const Langue *l, char *d, size_t n, size_t *o, const char *f, const LTm *t) {
	while (*f) {
		if (*f != '%') { char c[2] = {*f++, 0}; ajoute(d, n, o, c); continue; }
		f++;
		bool sans = *f == '#'; // « %#d » : sans zeros ; « %#x » : date longue
		if (sans) f++;
		char s = *f ? *f++ : 0;
		int an = t->year + 1900, w = (unsigned)t->wday % 7, m = (unsigned)t->mon % 12;
#define NUM(v, c) nombre(d, n, o, v, sans ? 1 : c, '0')
		switch (s) {
		case 'a': ajoute(d, n, o, l->jours[w]); break;
		case 'A': ajoute(d, n, o, l->jours[7 + w]); break;
		case 'b': case 'h': ajoute(d, n, o, l->mois[m]); break;
		case 'B': ajoute(d, n, o, l->mois[12 + m]); break;
		case 'c': // « %c » : date courte et heure ; « C » a sa propre forme
			if (sans) { forme(l, d, n, o, l == &langue_c ? "%A, %B %d, %Y %H:%M:%S" : l->longue, t); if (l != &langue_c) { ajoute(d, n, o, " "); forme(l, d, n, o, l->heure, t); } }
			else if (l == &langue_c) forme(l, d, n, o, "%a %b %e %H:%M:%S %Y", t);
			else { forme(l, d, n, o, l->court, t); ajoute(d, n, o, " "); forme(l, d, n, o, l->heure, t); }
			break;
		case 'x': forme(l, d, n, o, sans ? l->longue : l->court, t); break;
		case 'X': forme(l, d, n, o, l->heure, t); break;
		case 'p': ajoute(d, n, o, t->hour < 12 ? l->am : l->pm); break;
		case 'd': NUM(t->mday, 2); break;
		case 'e': nombre(d, n, o, t->mday, sans ? 1 : 2, ' '); break;
		case 'H': NUM(t->hour, 2); break;
		case 'I': NUM(t->hour % 12 ? t->hour % 12 : 12, 2); break;
		case 'm': NUM(t->mon + 1, 2); break;
		case 'M': NUM(t->min, 2); break;
		case 'S': NUM(t->sec, 2); break;
		case 'j': NUM(t->yday + 1, 3); break;
		case 'y': NUM(an % 100, 2); break;
		case 'Y': NUM(an, 4); break;
		case 'C': NUM(an / 100, 2); break;
		case 'u': NUM(w ? w : 7, 1); break;
		case 'w': NUM(w, 1); break;
		case 'U': NUM((t->yday + 7 - w) / 7, 2); break;
		case 'W': NUM((t->yday + 7 - (w + 6) % 7) / 7, 2); break;
		case 'D': forme(l, d, n, o, "%m/%d/%y", t); break;
		case 'F': forme(l, d, n, o, "%Y-%m-%d", t); break;
		case 'R': forme(l, d, n, o, "%H:%M", t); break;
		case 'T': forme(l, d, n, o, "%H:%M:%S", t); break;
		case 'r': forme(l, d, n, o, l == &langue_c ? "%I:%M:%S %p" : l->heure, t); break;
		case 'n': ajoute(d, n, o, "\n"); break;
		case 't': ajoute(d, n, o, "\t"); break;
		case '%': ajoute(d, n, o, "%"); break;
		}
#undef NUM
	}
}
size_t langue_date(const Langue *l, char *d, size_t n, const char *fmt, const LTm *t) {
	size_t o = 0;
	forme(l, d, n, &o, fmt, t);
	if (o >= n) { if (n) *d = 0; return 0; }
	d[o] = 0;
	return o;
}
