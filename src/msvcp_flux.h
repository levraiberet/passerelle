// msvcp_io.c, une fois pour char et une fois pour wchar_t.
#define SBN(n) "?" n "@?$basic_streambuf@" T "@std@@"
#define IOSN(n) "?" n "@?$basic_ios@" T "@std@@"
#define OSN(n) "?" n "@?$basic_ostream@" T "@std@@"
#define ISN(n) "?" n "@?$basic_istream@" T "@std@@"
#define SBREF "?$basic_streambuf@" T "@"
#define OSREF "?$basic_ostream@" T "@"

// --- streambuf -----------------------------------------------------------------------------
static __attribute__((unused)) win_i64 ID(sb_gavail)(const Sb *s) { return *s->ignext ? *s->igcount : 0; }
static win_i64 ID(sb_pavail)(const Sb *s) { return *s->ipnext ? *s->ipcount : 0; }
#define GPTR(s) ((CH *)*(s)->ignext)
#define PPTR(s) ((CH *)*(s)->ipnext)
static CH *ID(sb_gninc)(Sb *s) { CH *p = GPTR(s); --*s->igcount; *s->ignext = p + 1; return p; }
static int ID(sb_overflow)(Sb *s, int c) { return virt((Appel){.slot = 3, .s = s, .n = c}) & (W16 ? 0xffff : ~0); }
static int ID(sb_underflow)(Sb *s) { return virt((Appel){.slot = 6, .s = s}) & (W16 ? 0xffff : ~0); }
static int ID(sb_uflow)(Sb *s) { return virt((Appel){.slot = 7, .s = s}) & (W16 ? 0xffff : ~0); }
static int ID(sb_sputc)(Sb *s, CH c) {
	if (ID(sb_pavail)(s) > 0) { CH *p = PPTR(s); --*s->ipcount; *s->ipnext = p + 1; *p = c; return TOINT(c); }
	return ID(sb_overflow)(s, TOINT(c));
}
static __attribute__((unused)) int ID(sb_sgetc)(Sb *s) { return ID(sb_gavail)(s) > 0 ? TOINT(*GPTR(s)) : ID(sb_underflow)(s); }
static __attribute__((unused)) int ID(sb_sbumpc)(Sb *s) { return ID(sb_gavail)(s) > 0 ? TOINT(*ID(sb_gninc)(s)) : ID(sb_uflow)(s); }
static int ID(sb_snextc)(Sb *s) {
	if (ID(sb_gavail)(s) > 1) { --*s->igcount; CH *p = GPTR(s) + 1; *s->ignext = p; return TOINT(*p); }
	return ID(sb_sbumpc)(s) == EOF_ ? EOF_ : ID(sb_sgetc)(s);
}
static win_i64 ID(sb_sputn)(Sb *s, const CH *p, win_i64 n) { return virt((Appel){.slot = 9, .s = s, .p = (void *)p, .n = n}); }

MT(void *, ID(sb_ctor), M("??0?$basic_streambuf@" T "@std@@IAE@XZ", "??0?$basic_streambuf@" T "@std@@IEAA@XZ"), Sb *s);
static METHOD void ID(sb_imbue_)(Sb *s, const Locale *l) {}
static METHOD int ID(sb_eof1)(Sb *s, int c) { return EOF_; }
static METHOD int ID(sb_eof0)(Sb *s) { return EOF_; }
static METHOD int ID(sb_defuflow)(Sb *s) { return ID(sb_underflow)(s) == EOF_ ? EOF_ : TOINT(*ID(sb_gninc)(s)); }
static METHOD win_i64 ID(sb_xsgetn)(Sb *s, CH *p, win_i64 n) {
	win_i64 left = n;
	while (left > 0) {
		win_i64 k = ID(sb_gavail)(s);
		if (k > 0) {
			if (left < k) k = left;
			memcpy(p, GPTR(s), k * sizeof(CH));
			p += k; left -= k;
			*s->igcount -= k; *s->ignext = GPTR(s) + k;
		} else {
			int c = ID(sb_uflow)(s);
			if (c == EOF_) break;
			*p++ = c; left--;
		}
	}
	return n - left;
}
static METHOD win_i64 ID(sb_xsputn)(Sb *s, const CH *p, win_i64 n) {
	win_i64 left = n;
	while (left > 0) {
		win_i64 k = ID(sb_pavail)(s);
		if (k > 0) {
			if (left < k) k = left;
			memcpy(PPTR(s), p, k * sizeof(CH));
			p += k; left -= k;
			*s->ipcount -= k; *s->ipnext = PPTR(s) + k;
		} else {
			if (ID(sb_overflow)(s, TOINT(*p)) == EOF_) break;
			p++; left--;
		}
	}
	return n - left;
}
static METHOD void *ID(sb_delete)(Sb *s, unsigned flags) {
	if (s->ploc) { locale_drop(s->ploc); heap_free(s->ploc); s->ploc = NULL; }
	if (flags & 1) heap_free(s);
	return s;
}
static void *const ID(sb_vft)[] = {(void *)ID(sb_delete), (void *)sb_nothing, (void *)sb_nothing, (void *)ID(sb_eof1), (void *)ID(sb_eof1), (void *)sb_zero64,
	(void *)ID(sb_eof0), (void *)ID(sb_defuflow), (void *)ID(sb_xsgetn), (void *)ID(sb_xsputn), (void *)sb_noseek, (void *)sb_noseekpos, (void *)sb_self, (void *)sb_zero, (void *)ID(sb_imbue_)};
static void ID(sb_setup)(Sb *s) {
	s->vft = ID(sb_vft);
	s->ploc = heap_alloc(sizeof(Locale), true);
	locale_new(s->ploc);
	SB_INIT(s);
}
static METHOD void *ID(sb_ctor)(Sb *s) { ID(sb_setup)(s); return s; }
MT(void, ID(sb_dtor), M("??1?$basic_streambuf@" T "@std@@UAE@XZ", "??1?$basic_streambuf@" T "@std@@UEAA@XZ"), Sb *s) { ID(sb_delete)(s, 0); }
MT(void, ID(sb_init0), M(SBN("_Init") "IAEXXZ", SBN("_Init") "IEAAXXZ"), Sb *s) { SB_INIT(s); }
#define ALIASN(n32, n64, f) EXPORT(M(n32, n64), f)
ALIASN(SBN("_Lock") "UAEXXZ", SBN("_Lock") "UEAAXXZ", sb_nothing)
ALIASN(SBN("_Unlock") "UAEXXZ", SBN("_Unlock") "UEAAXXZ", sb_nothing)
ALIASN(SBN("overflow") "MAE" INT INT "@Z", SBN("overflow") "MEAA" INT INT "@Z", ID(sb_eof1))
ALIASN(SBN("pbackfail") "MAE" INT INT "@Z", SBN("pbackfail") "MEAA" INT INT "@Z", ID(sb_eof1))
ALIASN(SBN("showmanyc") "MAE_JXZ", SBN("showmanyc") "MEAA_JXZ", sb_zero64)
ALIASN(SBN("underflow") "MAE" INT "XZ", SBN("underflow") "MEAA" INT "XZ", ID(sb_eof0))
ALIASN(SBN("uflow") "MAE" INT "XZ", SBN("uflow") "MEAA" INT "XZ", ID(sb_defuflow))
ALIASN(SBN("xsgetn") "MAE_JPA" C "_J@Z", SBN("xsgetn") "MEAA_JPEA" C "_J@Z", ID(sb_xsgetn))
ALIASN(SBN("xsputn") "MAE_JPB" C "_J@Z", SBN("xsputn") "MEAA_JPEB" C "_J@Z", ID(sb_xsputn))
ALIASN(SBN("setbuf") "MAEPAV12@PA" C "_J@Z", SBN("setbuf") "MEAAPEAV12@PEA" C "_J@Z", sb_self)
ALIASN(SBN("sync") "MAEHXZ", SBN("sync") "MEAAHXZ", sb_zero)
ALIASN(SBN("imbue") "MAEXABVlocale@2@@Z", SBN("imbue") "MEAAXAEBVlocale@2@@Z", sb_noimbue)
ALIASN(SBN("seekoff") "MAE?AV?$fpos@U_Mbstatet@@@2@_JHH@Z", SBN("seekoff") "MEAA?AV?$fpos@U_Mbstatet@@@2@_JHH@Z", sb_noseek)
ALIASN(SBN("seekpos") "MAE?AV?$fpos@U_Mbstatet@@@2@V32@H@Z", SBN("seekpos") "MEAA?AV?$fpos@U_Mbstatet@@@2@V32@H@Z", sb_noseekpos)

#define SBM(ret, id, name, q32, q64, ...) MT(ret, ID(id), M(SBN(name) q32, SBN(name) q64), __VA_ARGS__)
SBM(CH *, eback, "eback", "IBEPA" C "XZ", "IEBAPEA" C "XZ", const Sb *s) { return *s->igfirst; }
SBM(CH *, gptr, "gptr", "IBEPA" C "XZ", "IEBAPEA" C "XZ", const Sb *s) { return GPTR(s); }
SBM(CH *, egptr, "egptr", "IBEPA" C "XZ", "IEBAPEA" C "XZ", const Sb *s) { return GPTR(s) + *s->igcount; }
SBM(CH *, pbase, "pbase", "IBEPA" C "XZ", "IEBAPEA" C "XZ", const Sb *s) { return *s->ipfirst; }
SBM(CH *, pptr, "pptr", "IBEPA" C "XZ", "IEBAPEA" C "XZ", const Sb *s) { return PPTR(s); }
SBM(CH *, epptr, "epptr", "IBEPA" C "XZ", "IEBAPEA" C "XZ", const Sb *s) { return PPTR(s) + *s->ipcount; }
SBM(void, gbump, "gbump", "IAEXH@Z", "IEAAXH@Z", Sb *s, int n) { *s->igcount -= n; *s->ignext = GPTR(s) + n; }
SBM(void, pbump, "pbump", "IAEXH@Z", "IEAAXH@Z", Sb *s, int n) { *s->ipcount -= n; *s->ipnext = PPTR(s) + n; }
SBM(void, setg, "setg", "IAEXPA" C "00@Z", "IEAAXPEA" C "00@Z", Sb *s, CH *a, CH *n, CH *e) { *s->igfirst = a; *s->ignext = n; *s->igcount = (int)(e - n); }
SBM(void, setp2, "setp", "IAEXPA" C "0@Z", "IEAAXPEA" C "0@Z", Sb *s, CH *a, CH *e) { *s->ipfirst = a; *s->ipnext = a; *s->ipcount = (int)(e - a); }
SBM(void, setp3, "setp", "IAEXPA" C "00@Z", "IEAAXPEA" C "00@Z", Sb *s, CH *a, CH *n, CH *e) { *s->ipfirst = a; *s->ipnext = n; *s->ipcount = (int)(e - n); }
SBM(CH *, gndec, "_Gndec", "IAEPA" C "XZ", "IEAAPEA" C "XZ", Sb *s) { ++*s->igcount; CH *p = GPTR(s) - 1; *s->ignext = p; return p; }
SBM(CH *, gninc, "_Gninc", "IAEPA" C "XZ", "IEAAPEA" C "XZ", Sb *s) { return ID(sb_gninc)(s); }
SBM(CH *, gnpreinc, "_Gnpreinc", "IAEPA" C "XZ", "IEAAPEA" C "XZ", Sb *s) { --*s->igcount; CH *p = GPTR(s) + 1; *s->ignext = p; return p; }
SBM(CH *, pninc, "_Pninc", "IAEPA" C "XZ", "IEAAPEA" C "XZ", Sb *s) { CH *p = PPTR(s); --*s->ipcount; *s->ipnext = p + 1; return p; }
SBM(win_i64, gnavail, "_Gnavail", "IBE_JXZ", "IEBA_JXZ", const Sb *s) { return ID(sb_gavail)(s); }
SBM(win_i64, pnavail, "_Pnavail", "IBE_JXZ", "IEBA_JXZ", const Sb *s) { return ID(sb_pavail)(s); }
SBM(int, sgetc, "sgetc", "QAE" INT "XZ", "QEAA" INT "XZ", Sb *s) { return ID(sb_sgetc)(s); }
SBM(int, sbumpc, "sbumpc", "QAE" INT "XZ", "QEAA" INT "XZ", Sb *s) { return ID(sb_sbumpc)(s); }
SBM(int, snextc, "snextc", "QAE" INT "XZ", "QEAA" INT "XZ", Sb *s) { return ID(sb_snextc)(s); }
SBM(int, sputc, "sputc", "QAE" INT C "@Z", "QEAA" INT C "@Z", Sb *s, int c) { return ID(sb_sputc)(s, c); }
SBM(win_i64, sputn, "sputn", "QAE_JPB" C "_J@Z", "QEAA_JPEB" C "_J@Z", Sb *s, const CH *p, win_i64 n) { return ID(sb_sputn)(s, p, n); }
SBM(win_i64, sgetn, "sgetn", "QAE_JPA" C "_J@Z", "QEAA_JPEA" C "_J@Z", Sb *s, CH *p, win_i64 n) { return SBV(s, 8, win_i64 (*)(Sb *, CH *, win_i64))(s, p, n); }
static int ID(sb_putback)(Sb *s, CH c) {
	if (GPTR(s) && (CH *)*s->igfirst < GPTR(s) && GPTR(s)[-1] == c) { ++*s->igcount; *s->ignext = GPTR(s) - 1; return TOINT(c); }
	return virt((Appel){.slot = 4, .s = s, .n = TOINT(c)}) & (W16 ? 0xffff : ~0);
}
static int ID(sb_unget)(Sb *s) {
	if (GPTR(s) && (CH *)*s->igfirst < GPTR(s)) { ++*s->igcount; CH *p = GPTR(s) - 1; *s->ignext = p; return TOINT(*p); }
	return virt((Appel){.slot = 4, .s = s, .n = EOF_}) & (W16 ? 0xffff : ~0);
}
SBM(int, sputbackc, "sputbackc", "QAE" INT C "@Z", "QEAA" INT C "@Z", Sb *s, int c) { return ID(sb_putback)(s, c); }
SBM(int, sungetc, "sungetc", "QAE" INT "XZ", "QEAA" INT "XZ", Sb *s) { return ID(sb_unget)(s); }
SBM(win_i64, in_avail, "in_avail", "QAE_JXZ", "QEAA_JXZ", Sb *s) { win_i64 n = ID(sb_gavail)(s); return n > 0 ? n : SBV(s, 5, win_i64 (*)(Sb *))(s); }
SBM(int, pubsync, "pubsync", "QAEHXZ", "QEAAHXZ", Sb *s) { return sb_sync(s); }
SBM(Sb *, pubsetbuf, "pubsetbuf", "QAEPAV12@PA" C "_J@Z", "QEAAPEAV12@PEA" C "_J@Z", Sb *s, CH *p, win_i64 n) { return SBV(s, 12, Sb *(*)(Sb *, CH *, win_i64))(s, p, n); }
SBM(Locale *, getloc, "getloc", "QBE?AVlocale@2@XZ", "QEBA?AVlocale@2@XZ", const Sb *s, Locale *r) { locale_copy(r, s->ploc); return r; }
static void ID(sb_pubimbue)(Sb *s, const Locale *l) { SBV(s, 14, void (*)(Sb *, const Locale *))(s, l); locale_assign(s->ploc, l); }
SBM(Locale *, pubimbue, "pubimbue", "QAE?AVlocale@2@ABV32@@Z", "QEAA?AVlocale@2@AEBV32@@Z", Sb *s, Locale *r, const Locale *l) { locale_copy(r, s->ploc); ID(sb_pubimbue)(s, l); return r; }
SBM(Fpos *, pubseekoff, "pubseekoff", "QAE?AV?$fpos@U_Mbstatet@@@2@_JHH@Z", "QEAA?AV?$fpos@U_Mbstatet@@@2@_JHH@Z", Sb *s, Fpos *r, win_i64 off, int way, int mode) { sb_seekoff(s, r, off, way, mode); return r; }

// --- basic_ios ----------------------------------------------------------------------------
#define IOSM(ret, id, name, q32, q64, ...) MT(ret, ID(id), M(IOSN(name) q32, IOSN(name) q64), __VA_ARGS__)
#define IOSL(ret, id, name, q32, q64, ...) LANCEUR(METHOD, ret, ID(id), M(IOSN(name) q32, IOSN(name) q64), __VA_ARGS__)
MT(void *, ID(ios_ctor), M("??0?$basic_ios@" T "@std@@IAE@XZ", "??0?$basic_ios@" T "@std@@IEAA@XZ"), Ios *i) {
	memset(i, 0, sizeof *i);
	i->b.vft = (void *const *)ios_vft + 1;
	return i;
}
static void ID(ios_init)(Ios *i, Sb *sb) {
	ios_base_init(&i->b);
	i->sb = sb; i->tie = NULL; i->fill = ' ';
	if (!sb) i->b.state = S_BAD;
}
MT(void, ID(ios_init_), M(IOSN("init") "IAEXPAV" SBREF "2@_N@Z", IOSN("init") "IEAAXPEAV" SBREF "2@_N@Z"), Ios *i, Sb *sb, int isstd) { ID(ios_init)(i, sb); }
MT(void, ID(ios_dtor), M("??1?$basic_ios@" T "@std@@UAE@XZ", "??1?$basic_ios@" T "@std@@UEAA@XZ"), Ios *i) { ios_base_drop(&i->b); }
IOSL(void, clear, "clear", "QAEXH_N@Z", "QEAAXH_N@Z", Ios *i, int s, int reraise) { clear_state(&i->b, s | (i->sb ? 0 : S_BAD)); }
IOSL(void, setstate, "setstate", "QAEXH_N@Z", "QEAAXH_N@Z", Ios *i, int s, int reraise) { clear_state(&i->b, i->b.state | s | (i->sb ? 0 : S_BAD)); }
IOSM(CH, fill, "fill", "QBE" C "XZ", "QEBA" C "XZ", const Ios *i) { return i->fill; }
IOSM(CH, setfill, "fill", "QAE" C C "@Z", "QEAA" C C "@Z", Ios *i, int c) { CH o = i->fill; i->fill = (CH)c; return o; }
IOSM(void *, tie, "tie", "QBEPAV" OSREF "2@XZ", "QEBAPEAV" OSREF "2@XZ", const Ios *i) { return i->tie; }
IOSM(void *, settie, "tie", "QAEPAV" OSREF "2@PAV32@@Z", "QEAAPEAV" OSREF "2@PEAV32@@Z", Ios *i, void *t) { void *o = i->tie; i->tie = t; return o; }
IOSM(Sb *, rdbuf, "rdbuf", "QBEPAV" SBREF "2@XZ", "QEBAPEAV" SBREF "2@XZ", const Ios *i) { return i->sb; }
IOSL(Sb *, setrdbuf, "rdbuf", "QAEPAV" SBREF "2@PAV32@@Z", "QEAAPEAV" SBREF "2@PEAV32@@Z", Ios *i, Sb *sb) { Sb *o = i->sb; i->sb = sb; clear_state(&i->b, sb ? 0 : S_BAD); return o; }
IOSM(void, set_rdbuf, "set_rdbuf", "QAEXPAV" SBREF "2@@Z", "QEAAXPEAV" SBREF "2@@Z", Ios *i, Sb *sb) { i->sb = sb; }
IOSM(Locale *, imbue, "imbue", "QAE?AVlocale@2@ABV32@@Z", "QEAA?AVlocale@2@AEBV32@@Z", Ios *i, Locale *r, const Locale *l) {
	base_imbue(&i->b, r, l);
	if (i->sb) ID(sb_pubimbue)(i->sb, l);
	return r;
}
IOSM(CH, widen, "widen", "QBE" C "D@Z", "QEBA" C "D@Z", const Ios *i, int c) { return (uint8_t)c; }
IOSM(char, narrow, "narrow", "QBED" C "D@Z", "QEBAD" C "D@Z", const Ios *i, int c, int dflt) { return W16 && (uint16_t)c > 255 ? dflt : c; }
IOSL(Ios *, copyfmt, "copyfmt", "QAEAAV12@ABV12@@Z", "QEAAAEAV12@AEBV12@@Z", Ios *d, const Ios *s) {
	if (d != s) { d->tie = s->tie; d->fill = s->fill; copy_base(&d->b, &s->b); clear_state(&d->b, d->b.state); }
	return d;
}

// --- ostream ------------------------------------------------------------------------------
typedef void ID(Os);
static void ID(flush_)(ID(Os) *o);
static bool ID(opfx)(ID(Os) *o) {
	Ios *i = IOS(o);
	sb_lock(i->sb);
	if (i->b.state) return false;
	if (i->tie && i->tie != o) ID(flush_)(i->tie);
	return !i->b.state;
}
static void ID(osfx_flush)(Ios *i) { if (!i->b.state && i->b.fmtfl & F_UNITBUF && i->sb && sb_sync(i->sb) == -1) set_bits(i, S_BAD); }
static void ID(opost)(ID(Os) *o, int state) {
	Ios *i = IOS(o);
	if (!state && !msvcp_prise) ID(osfx_flush)(i);
	sb_unlock(i->sb);
	set_bits(i, state);
}
static void ID(flush_)(ID(Os) *o) {
	Ios *i = IOS(o);
	if (!i->sb) return;
	int s = 0;
	if (ID(opfx)(o) && sb_sync(i->sb) == -1) s = S_BAD;
	ID(opost)(o, s);
}
static bool ID(fill_out)(Sb *sb, int c, win_i64 n) { while (n-- > 0) if (ID(sb_sputc)(sb, c) == EOF_) return false; return true; }
static int ID(padded)(Ios *i, const CH *s, int n, int prefix) { // renvoie l'etat a ajouter
	win_i64 pad = i->b.wide > n ? i->b.wide - n : 0;
	int adj = i->b.fmtfl & F_ADJUST, before = adj == F_LEFT ? n : adj == F_INTERNAL ? prefix : 0;
	i->b.wide = 0;
	bool ok = true; // caractere par caractere, comme num_put de Microsoft (un streambuf maison le voit)
	for (int k = 0; k < before && ok; k++) ok = ID(sb_sputc)(i->sb, s[k]) != EOF_;
	ok = ok && ID(fill_out)(i->sb, i->fill, pad);
	for (int k = before; k < n && ok; k++) ok = ID(sb_sputc)(i->sb, s[k]) != EOF_;
	return ok ? 0 : S_BAD;
}
static int ID(padded_a)(Ios *i, const char *s, int n, int prefix) {
#if W16
	CH w[600];
	if (n > 600) n = 600;
	for (int k = 0; k < n; k++) w[k] = s[k] == 1 ? sep_large : (uint8_t)s[k];
	return ID(padded)(i, w, n, prefix);
#else
	return ID(padded)(i, s, n, prefix);
#endif
}
static void ID(put_int)(ID(Os) *o, uint64_t v, bool neg, bool sign) {
	int state = 0;
	if (ID(opfx)(o)) {
		Ios *i = IOS(o);
		char s[128];
		int prefix, n = format_int(s, sizeof s, v, neg, sign, i->b.fmtfl, &prefix);
		n = group(&i->b, W16, s, n, sizeof s, prefix);
		state = ID(padded_a)(i, s, n, prefix);
	}
	ID(opost)(o, state);
}
static void ID(put_double)(ID(Os) *o, double v) {
	int state = 0;
	if (ID(opfx)(o)) {
		Ios *i = IOS(o);
		char s[900];
		int prefix, n = format_float(s, 600, v, i->b.fmtfl, i->b.prec, &prefix);
		if (isfinite(v)) {
			int point = numpunct_char(&i->b, NUMPUNCT, 3, '.');
			char *p = strchr(s, '.'); // avant de grouper : le separateur peut etre « . »
			if (p) *p = point;
			n = group(&i->b, W16, s, n, sizeof s, prefix);
		}
		state = ID(padded_a)(i, s, n, prefix);
	}
	ID(opost)(o, state);
}
#define OSL(ret, id, name, q32, q64, ...) LANCEUR(METHOD, ret, ID(id), M(OSN(name) q32, OSN(name) q64), __VA_ARGS__)
#define INS(id, code32, code64, type, ...) LANCEUR(METHOD, void *, ID(id), M("??6?$basic_ostream@" T "@std@@QAEAAV01@" code32 "@Z", "??6?$basic_ostream@" T "@std@@QEAAAEAV01@" code64 "@Z"), ID(Os) *o, type v) { __VA_ARGS__; return o; }
#define DECIMAL(o) ((IOS(o)->b.fmtfl & F_BASE) != F_HEX && (IOS(o)->b.fmtfl & F_BASE) != F_OCT)
#define SIGNED(utype, v) (DECIMAL(o) ? ID(put_int)(o, (v) < 0 ? -(uint64_t)(v) : (uint64_t)(v), (v) < 0, true) : ID(put_int)(o, (utype)(v), false, false))
INS(ins_short, "F", "F", int, SIGNED(uint16_t, (int64_t)(int16_t)v))
INS(ins_ushort, "G", "G", int, ID(put_int)(o, (uint16_t)v, false, false))
INS(ins_int, "H", "H", int, SIGNED(uint32_t, (int64_t)v))
INS(ins_uint, "I", "I", unsigned, ID(put_int)(o, v, false, false))
INS(ins_long, "J", "J", int, SIGNED(uint32_t, (int64_t)v))
INS(ins_ulong, "K", "K", unsigned, ID(put_int)(o, v, false, false))
INS(ins_ll, "_J", "_J", win_i64, SIGNED(uint64_t, v))
INS(ins_ull, "_K", "_K", win_u64, ID(put_int)(o, v, false, false))
INS(ins_float, "M", "M", float, ID(put_double)(o, v))
INS(ins_double, "N", "N", double, ID(put_double)(o, v))
INS(ins_ldouble, "O", "O", double, ID(put_double)(o, v))
INS(ins_ptr, "PBX", "PEBX", const void *, {
	int state = 0;
	if (ID(opfx)(o)) {
		char s[20];
		int n = snprintf(s, sizeof s, "%0*llX", (int)sizeof(void *) * 2, (unsigned long long)(uintptr_t)v);
		state = ID(padded_a)(IOS(o), s, n, 0);
	}
	ID(opost)(o, state);
})
INS(ins_bool, "_N", "_N", int, {
	Ios *i = IOS(o);
	if (i->b.fmtfl & F_ALPHA) {
		int state = 0;
		if (ID(opfx)(o)) {
			char s[64];
			int n = numpunct_str(&i->b, NUMPUNCT, v & 0xff ? 7 : 6, s, sizeof s, W16);
			if (n < 0) n = snprintf(s, sizeof s, "%s", v & 0xff ? "true" : "false");
			state = ID(padded_a)(i, s, n, 0);
		}
		ID(opost)(o, state);
	} else ID(put_int)(o, (v & 0xff) != 0, false, true);
})
typedef CRTAPI void *ID(Manip)(void *);
INS(ins_manip, "P6AAAV01@AAV01@@Z", "P6AAEAV01@AEAV01@@Z", ID(Manip) *, v(o))
INS(ins_manip_ios, "P6AAAV?$basic_ios@" T "@1@AAV21@@Z", "P6AAEAV?$basic_ios@" T "@1@AEAV21@@Z", ID(Manip) *, v(IOS(o)))
INS(ins_manip_base, "P6AAAVios_base@1@AAV21@@Z", "P6AAEAVios_base@1@AEAV21@@Z", ID(Manip) *, v(IOS(o)))
INS(ins_sb, "PAV?$basic_streambuf@" T "@1@", "PEAV?$basic_streambuf@" T "@1@", Sb *, {
	int state = 0;
	bool any = false;
	if (ID(opfx)(o) && v) for (int c = ID(sb_sgetc)(v); c != EOF_; c = ID(sb_snextc)(v)) {
		if (ID(sb_sputc)(IOS(o)->sb, c) == EOF_) { state = S_BAD; break; }
		any = true;
	}
	IOS(o)->b.wide = 0;
	if (!any) state |= v ? S_FAIL : S_BAD;
	ID(opost)(o, state);
})
OSL(void *, put, "put", "QAEAAV12@" C "@Z", "QEAAAEAV12@" C "@Z", ID(Os) *o, int c) {
	int state = 0;
	if (ID(opfx)(o)) { if (ID(sb_sputc)(IOS(o)->sb, c) == EOF_) state = S_BAD; }
	else state = S_BAD;
	ID(opost)(o, state);
	return o;
}
OSL(void *, write, "write", "QAEAAV12@PB" C "_J@Z", "QEAAAEAV12@PEB" C "_J@Z", ID(Os) *o, const CH *p, win_i64 n) {
	int state = 0;
	if (ID(opfx)(o)) { if (n > 0 && ID(sb_sputn)(IOS(o)->sb, p, n) != n) state = S_BAD; }
	else state = S_BAD;
	ID(opost)(o, state);
	return o;
}
OSL(void *, flush, "flush", "QAEAAV12@XZ", "QEAAAEAV12@XZ", ID(Os) *o) { ID(flush_)(o); return o; }
OSL(void, osfx, "_Osfx", "QAEXXZ", "QEAAXXZ", ID(Os) *o) { ID(osfx_flush)(IOS(o)); }
ALIASN(OSN("osfx") "QAEXXZ", OSN("osfx") "QEAAXXZ", ID(osfx))
OSL(bool, opfx_, "opfx", "QAE_NXZ", "QEAA_NXZ", ID(Os) *o) { Ios *i = IOS(o); if (i->b.state) return false; if (i->tie && i->tie != o) ID(flush_)(i->tie); return !i->b.state; }
OSL(void *, seekp, "seekp", "QAEAAV12@_JH@Z", "QEAAAEAV12@_JH@Z", ID(Os) *o, win_i64 off, int way) {
	Ios *i = IOS(o);
	if (!(i->b.state & (S_FAIL | S_BAD))) { Fpos r; sb_seekoff(i->sb, &r, off, way, 2); if (r.off + r.pos == -1) set_bits(i, S_FAIL); }
	return o;
}
#ifdef __i386__
OSL(void *, seekpos, "seekp", "QAEAAV12@V?$fpos@U_Mbstatet@@@2@@Z", "", ID(Os) *o, Fpos p) {
	Fpos *pp = &p;
#else
OSL(void *, seekpos, "seekp", "", "QEAAAEAV12@V?$fpos@U_Mbstatet@@@2@@Z", ID(Os) *o, Fpos *pp) {
#endif
	Ios *i = IOS(o);
	if (!(i->b.state & (S_FAIL | S_BAD))) { Fpos r; sb_seekpos(i->sb, &r, pp, 2); if (r.off + r.pos == -1) set_bits(i, S_FAIL); }
	return o;
}
MT(Fpos *, ID(tellp), M(OSN("tellp") "QAE?AV?$fpos@U_Mbstatet@@@2@XZ", OSN("tellp") "QEAA?AV?$fpos@U_Mbstatet@@@2@XZ"), ID(Os) *o, Fpos *r) {
	Ios *i = IOS(o);
	if (i->b.state & (S_FAIL | S_BAD)) { memset(r, 0, sizeof *r); r->off = -1; }
	else sb_seekoff(i->sb, r, 0, 1, 2);
	return r;
}

// vbtables et tables virtuelles de la base ios : une par sorte d'objet (le destructeur retrouve le debut)
static const int ID(os_vbt)[2] = {0, M(8, 16)}, ID(is_vbt)[2] = {0, 24}, ID(ios_is_vbt)[2] = {0, 32}, ID(ios_os_vbt)[2] = {0, 16};
#define OBJ_DELETE(kind, off) static METHOD void *ID(kind)(Ios *i, unsigned flags) { ios_base_drop(&i->b); if (flags & 1) heap_free((char *)i - (off)); return i; }
OBJ_DELETE(os_delete, M(8, 16)) OBJ_DELETE(is_delete, 24) OBJ_DELETE(ios_delete_, 32)
static const void *ID(os_vft)[2], *ID(is_vft)[2], *ID(iost_vft)[2];
static void ID(os_build)(void *o, Sb *sb, bool most) {
	Ios *i;
	if (most) { *(const int **)o = ID(os_vbt); i = IOS(o); ID(ios_ctor)(i); }
	else i = IOS(o);
	i->b.vft = (void *const *)ID(os_vft) + 1;
	*(int *)((char *)i - 4) = 0; // vtordisp
	ID(ios_init)(i, sb);
}
MT(void *, ID(os_ctor), M("??0?$basic_ostream@" T "@std@@QAE@PAV?$basic_streambuf@" T "@1@_N@Z", "??0?$basic_ostream@" T "@std@@QEAA@PEAV?$basic_streambuf@" T "@1@_N@Z"), void *o, Sb *sb, int isstd, int most) {
	ID(os_build)(o, sb, most);
	return o;
}
MT(void, ID(os_dtor), M("??1?$basic_ostream@" T "@std@@UAE@XZ", "??1?$basic_ostream@" T "@std@@UEAA@XZ"), void *self) {}
MT(void, ID(os_vbd), M("??_D?$basic_ostream@" T "@std@@QAEXXZ", "??_D?$basic_ostream@" T "@std@@QEAAXXZ"), void *o) { ios_base_drop(&IOS(o)->b); } // objet complet

// --- istream ------------------------------------------------------------------------------
typedef void ID(Is);
static bool ID(isspace)(Ios *i, int c) {
#if !W16
	const Facet *f = locale_facet(i->b.ploc, id_ctype_c); // table posee par le programme (decoupage sur mesure)
	if (f) return ((const short *const *)(f + 1))[1][(uint8_t)c] & (SPACE_BITS);
#endif
	return c == ' ' || (c >= 9 && c <= 13);
}
static bool ID(ipfx)(ID(Is) *s, bool noskip) {
	Ios *i = IOS(s);
	if (i->b.state) { set_bits(i, S_FAIL); return false; }
	if (i->tie) ID(flush_)(i->tie);
	if (!noskip && i->b.fmtfl & F_SKIPWS) {
		int c = ID(sb_sgetc)(i->sb);
		while (c != EOF_ && ID(isspace)(i, c)) c = ID(sb_snextc)(i->sb);
		if (c == EOF_) set_bits(i, S_EOF | S_FAIL);
	}
	return !i->b.state;
}
#define ISL(ret, id, name, q32, q64, ...) LANCEUR(METHOD, ret, ID(id), M(ISN(name) q32, ISN(name) q64), __VA_ARGS__)
ISL(bool, ipfx_, "_Ipfx", "QAE_N_N@Z", "QEAA_N_N@Z", ID(Is) *s, int noskip) { return ID(ipfx)(s, noskip & 0xff); }
ALIASN(ISN("ipfx") "QAE_N_N@Z", ISN("ipfx") "QEAA_N_N@Z", ID(ipfx_))
#define ENTER(noskip) Ios *i = IOS(s); sb_lock(i->sb); bool ok = ID(ipfx)(s, noskip); int state = 0
#define LEAVE() do { sb_unlock(i->sb); set_bits(i, state); } while (0)
// lit un nombre : les caracteres acceptables sont ramasses puis convertis
typedef struct { char b[400]; int n; bool mal; } ID(Num); // mal : milliers mal groupes
static int ID(cur)(Ios *i) { return ID(sb_sgetc)(i->sb); }
static void ID(take)(Ios *i, ID(Num) *m, int c) { if (m->n < 398) m->b[m->n++] = c; ID(sb_snextc)(i->sb); }
static int ID(digit)(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99; }
static int ID(sep)(Ios *i) { // separateur de milliers d'une facette posee qui groupe, sinon -1
	char g[16];
	if (numpunct_str(&i->b, NUMPUNCT, 5, g, sizeof g, 0) <= 0) return -1;
	int sep = numpunct_char(&i->b, NUMPUNCT, 4, ',');
	// en francais l'espace des milliers n'est pas lu : « 12 345 » reste deux nombres (Windows ecrit une espace insecable)
	return sep == ' ' && locale_langue(i->b.ploc) != &langue_c ? -1 : sep;
}
static bool ID(scan_int)(Ios *i, ID(Num) *m, int *base) {
	int sep = ID(sep)(i);
	int b = (i->b.fmtfl & F_BASE) == F_HEX ? 16 : (i->b.fmtfl & F_BASE) == F_OCT ? 8 : (i->b.fmtfl & F_BASE) == F_DEC ? 10 : 0;
	int c = ID(cur)(i);
	bool any = false;
	int g[40], ng = 0, chiffres = 0;
	if (c == '+' || c == '-') { ID(take)(i, m, c); c = ID(cur)(i); }
	if (c == '0') {
		ID(take)(i, m, c); c = ID(cur)(i); any = true; chiffres = 1;
		if ((c == 'x' || c == 'X') && (b == 0 || b == 16)) { ID(take)(i, m, c); c = ID(cur)(i); b = 16; any = false; chiffres = 0; }
		else if (!b) b = 8;
	}
	if (!b) b = 10;
	while (c != EOF_ && (ID(digit)(c) < b || (any && c == sep))) {
		if (c == sep) { ID(sb_snextc)(i->sb); if (ng < 39) g[ng++] = chiffres; chiffres = 0; } else { ID(take)(i, m, c); chiffres++; }
		c = ID(cur)(i); any = true;
	}
	g[ng++] = chiffres;
	m->mal = !groupes_ok(&i->b, NUMPUNCT, g, ng);
	m->b[m->n] = 0;
	*base = b;
	return any;
}
static int ID(get_signed)(Ios *i, int64_t *v, int64_t lo, int64_t hi) {
	ID(Num) m = {.n = 0};
	int base, st = 0;
	if (!ID(scan_int)(i, &m, &base)) { *v = 0; st = S_FAIL; }
	else {
		errno = 0;
		long long x = strtoll(m.b, NULL, base);
		if (errno || x < lo || x > hi) { st = S_FAIL; x = m.b[0] == '-' ? lo : hi; }
		*v = x;
		if (m.mal) st |= S_FAIL;
	}
	if (ID(cur)(i) == EOF_) st |= S_EOF;
	return st;
}
static int ID(get_unsigned)(Ios *i, uint64_t *v, uint64_t max) {
	ID(Num) m = {.n = 0};
	int base, st = 0;
	if (!ID(scan_int)(i, &m, &base)) { *v = 0; st = S_FAIL; }
	else {
		bool neg = m.b[0] == '-';
		errno = 0;
		unsigned long long x = strtoull(m.b + (neg || m.b[0] == '+'), NULL, base);
		if (errno || x > max) { st = S_FAIL; x = max; }
		else if (neg) x = (0 - x) & max;
		*v = x;
		if (m.mal) st |= S_FAIL;
	}
	if (ID(cur)(i) == EOF_) st |= S_EOF;
	return st;
}
static int ID(get_float)(Ios *i, double *v, bool single) {
	ID(Num) m = {.n = 0};
	int c = ID(cur)(i), st = 0, point = numpunct_char(&i->b, NUMPUNCT, 3, '.');
	bool any = false, dot = false;
	int sep = ID(sep)(i);
	int g[40], ng = 0, chiffres = 0;
	if (c == '+' || c == '-') { ID(take)(i, &m, c); c = ID(cur)(i); }
	while (c != EOF_ && ((c >= '0' && c <= '9') || (c == point && !dot) || (c == sep && any && !dot))) {
		if (c == point) { dot = true; ID(take)(i, &m, '.'); }
		else if (c == sep) { ID(sb_snextc)(i->sb); if (ng < 39) g[ng++] = chiffres; chiffres = 0; }
		else { any = true; ID(take)(i, &m, c); if (!dot) chiffres++; }
		c = ID(cur)(i);
	}
	bool bad = !any;
	if (any && (c == 'e' || c == 'E')) {
		ID(take)(i, &m, c); c = ID(cur)(i);
		if (c == '+' || c == '-') { ID(take)(i, &m, c); c = ID(cur)(i); }
		if (!(c >= '0' && c <= '9')) bad = true;
		while (c != EOF_ && c >= '0' && c <= '9') { ID(take)(i, &m, c); c = ID(cur)(i); }
	}
	m.b[m.n] = 0;
	if (bad) { *v = 0; st = S_FAIL; }
	else {
		double x = strtod(m.b, NULL);
		if (single) x = strtof(m.b, NULL);
		if (isinf(x)) { st = S_FAIL; x = x < 0 ? -1.7976931348623157e308 : 1.7976931348623157e308; }
		*v = x;
		g[ng++] = chiffres;
		if (!groupes_ok(&i->b, NUMPUNCT, g, ng)) st |= S_FAIL;
	}
	if (c == EOF_) st |= S_EOF;
	return st;
}
#define EXT(id, code32, code64, type, ...) LANCEUR(METHOD, void *, ID(id), M("??5?$basic_istream@" T "@std@@QAEAAV01@" code32 "@Z", "??5?$basic_istream@" T "@std@@QEAAAEAV01@" code64 "@Z"), ID(Is) *s, type v) { __VA_ARGS__; return s; }
#define EXTNUM(...) do { ENTER(false); if (ok) { __VA_ARGS__; } LEAVE(); } while (0)
#define SIGNED_EXT(T_, lo, hi) EXTNUM(int64_t x; state = ID(get_signed)(i, &x, lo, hi); if (!msvcp_prise) *v = (T_)x)
#define UNSIGNED_EXT(T_, max) EXTNUM(uint64_t x; state = ID(get_unsigned)(i, &x, max); if (!msvcp_prise) *v = (T_)x)
EXT(ext_short, "AAF", "AEAF", int16_t *, SIGNED_EXT(int16_t, INT16_MIN, INT16_MAX))
EXT(ext_ushort, "AAG", "AEAG", uint16_t *, UNSIGNED_EXT(uint16_t, UINT16_MAX))
EXT(ext_int, "AAH", "AEAH", int *, SIGNED_EXT(int, INT32_MIN, INT32_MAX))
EXT(ext_uint, "AAI", "AEAI", unsigned *, UNSIGNED_EXT(unsigned, UINT32_MAX))
EXT(ext_long, "AAJ", "AEAJ", int *, SIGNED_EXT(int, INT32_MIN, INT32_MAX))
EXT(ext_ulong, "AAK", "AEAK", unsigned *, UNSIGNED_EXT(unsigned, UINT32_MAX))
EXT(ext_ll, "AA_J", "AEA_J", win_i64 *, SIGNED_EXT(int64_t, INT64_MIN, INT64_MAX))
EXT(ext_ull, "AA_K", "AEA_K", win_u64 *, UNSIGNED_EXT(uint64_t, UINT64_MAX))
EXT(ext_ptr, "AAPAX", "AEAPEAX", void **, EXTNUM(uint64_t x; i->b.fmtfl = (i->b.fmtfl & ~F_BASE) | F_HEX; state = ID(get_unsigned)(i, &x, UINTPTR_MAX); *v = (void *)(uintptr_t)x))
EXT(ext_float, "AAM", "AEAM", float *, EXTNUM(double x; state = ID(get_float)(i, &x, true); if (!msvcp_prise) *v = x))
EXT(ext_double, "AAN", "AEAN", double *, EXTNUM(state = ID(get_float)(i, v, false)))
EXT(ext_ldouble, "AAO", "AEAO", double *, EXTNUM(state = ID(get_float)(i, v, false)))
EXT(ext_bool, "AA_N", "AEA_N", bool *, EXTNUM(
	if (i->b.fmtfl & F_ALPHA) {
		char t[2][64];
		for (int k = 0; k < 2; k++) if (numpunct_str(&i->b, NUMPUNCT, 6 + k, t[k], 64, W16) < 0) strcpy(t[k], k ? "true" : "false");
		int n = 0, c = ID(cur)(i);
		int found = -1;
		while (found < 0 && c != EOF_) {
			bool more = false;
			for (int k = 0; k < 2; k++) if ((int)strlen(t[k]) > n && (uint8_t)t[k][n] == c) more = true;
			if (!more) break;
			char ch = c;
			n++;
			c = ID(sb_snextc)(i->sb);
			for (int k = 0; k < 2; k++) if ((int)strlen(t[k]) == n && t[k][n - 1] == ch) found = k;
		}
		if (found < 0) state = S_FAIL;
		*v = found == 1;
		if (c == EOF_) state |= S_EOF;
	} else {
		int64_t x;
		state = ID(get_signed)(i, &x, INT32_MIN, INT32_MAX);
		*v = x != 0;
		if (x != 0 && x != 1) state |= S_FAIL;
	}))
EXT(ext_manip, "P6AAAV01@AAV01@@Z", "P6AAEAV01@AEAV01@@Z", ID(Manip) *, v(s))
EXT(ext_manip_ios, "P6AAAV?$basic_ios@" T "@1@AAV21@@Z", "P6AAEAV?$basic_ios@" T "@1@AEAV21@@Z", ID(Manip) *, v(IOS(s)))
EXT(ext_manip_base, "P6AAAVios_base@1@AAV21@@Z", "P6AAEAVios_base@1@AEAV21@@Z", ID(Manip) *, v(IOS(s)))
EXT(ext_sb, "PAV?$basic_streambuf@" T "@1@", "PEAV?$basic_streambuf@" T "@1@", Sb *, {
	GCOUNT(s) = 0;
	ENTER(true);
	if (ok && v) for (int c = ID(sb_sgetc)(i->sb);; c = ID(sb_snextc)(i->sb)) {
		if (c == EOF_) { state |= S_EOF; break; }
		if (ID(sb_sputc)(v, c) == EOF_) break;
		GCOUNT(s)++;
	}
	if (!GCOUNT(s)) state |= S_FAIL;
	LEAVE();
})
static int ID(get1)(ID(Is) *s) {
	int c = 0;
	GCOUNT(s) = 0;
	ENTER(true);
	if (!ok) c = EOF_;
	else if ((c = ID(sb_sgetc)(i->sb)) == EOF_) state = S_EOF | S_FAIL;
	else { ID(sb_sbumpc)(i->sb); GCOUNT(s) = 1; }
	if (msvcp_prise) c = 0; // Windows rend 0 quand le streambuf a lance
	LEAVE();
	return c;
}
ISL(int, get, "get", "QAE" INT "XZ", "QEAA" INT "XZ", ID(Is) *s) { return ID(get1)(s); }
ISL(void *, getc, "get", "QAEAAV12@AA" C "@Z", "QEAAAEAV12@AEA" C "@Z", ID(Is) *s, CH *out) {
	int c = ID(get1)(s);
	if (c != EOF_) *out = c;
	return s;
}
ISL(void *, getn, "get", "QAEAAV12@PA" C "_J" C "@Z", "QEAAAEAV12@PEA" C "_J" C "@Z", ID(Is) *s, CH *p, win_i64 n, int delim) {
	GCOUNT(s) = 0;
	ENTER(true);
	if (ok && n > 0) for (int c = ID(sb_sgetc)(i->sb); --n > 0; c = ID(sb_snextc)(i->sb)) {
		if (c == EOF_) { state |= S_EOF; break; }
		if (c == TOINT((CH)delim)) break;
		*p++ = c; GCOUNT(s)++;
	}
	if (n >= 0) *p = 0;
	if (!GCOUNT(s)) state |= S_FAIL;
	LEAVE();
	return s;
}
ISL(void *, getline, "getline", "QAEAAV12@PA" C "_J" C "@Z", "QEAAAEAV12@PEA" C "_J" C "@Z", ID(Is) *s, CH *p, win_i64 n, int delim) {
	GCOUNT(s) = 0;
	bool room = n > 0;
	ENTER(true);
	if (ok && n > 0) for (int c = ID(sb_sgetc)(i->sb);; c = ID(sb_snextc)(i->sb)) {
		if (c == EOF_) { state |= S_EOF; break; }
		if (c == TOINT((CH)delim)) { GCOUNT(s)++; ID(sb_sbumpc)(i->sb); break; }
		if (--n <= 0) { state |= S_FAIL; break; }
		*p++ = c; GCOUNT(s)++;
	}
	if (room) *p = 0;
	if (!GCOUNT(s)) state |= S_FAIL;
	LEAVE();
	return s;
}
ISL(void *, ignore, "ignore", "QAEAAV12@_J" INT "@Z", "QEAAAEAV12@_J" INT "@Z", ID(Is) *s, win_i64 n, int delim) {
	GCOUNT(s) = 0;
	ENTER(true);
	if (ok && n > 0) for (;;) {
		int c;
		if (n != INT64_MAX && --n < 0) break;
		if ((c = ID(sb_sbumpc)(i->sb)) == EOF_) { state |= S_EOF; break; }
		GCOUNT(s)++;
		if (c == (delim & (W16 ? 0xffff : ~0))) break;
	}
	LEAVE();
	return s;
}
ISL(void *, read, "read", "QAEAAV12@PA" C "_J@Z", "QEAAAEAV12@PEA" C "_J@Z", ID(Is) *s, CH *p, win_i64 n) {
	GCOUNT(s) = 0;
	ENTER(true);
	if (ok && n > 0) {
		win_i64 k = virt((Appel){.slot = 8, .s = i->sb, .p = p, .n = n});
		GCOUNT(s) = k;
		if (k != n) state = S_EOF | S_FAIL;
	}
	LEAVE();
	return s;
}
ISL(win_i64, readsome, "readsome", "QAE_JPA" C "_J@Z", "QEAA_JPEA" C "_J@Z", ID(Is) *s, CH *p, win_i64 n) {
	GCOUNT(s) = 0;
	ENTER(true);
	win_i64 k;
	if (!ok) state = S_FAIL;
	else if ((k = ID(sb_gavail)(i->sb) > 0 ? ID(sb_gavail)(i->sb) : virt((Appel){.slot = 5, .s = i->sb})) < 0) state = S_EOF;
	else if (k > 0 && n > 0) GCOUNT(s) = virt((Appel){.slot = 8, .s = i->sb, .p = p, .n = k < n ? k : n});
	LEAVE();
	return GCOUNT(s);
}
ISL(int, peek, "peek", "QAE" INT "XZ", "QEAA" INT "XZ", ID(Is) *s) {
	GCOUNT(s) = 0;
	ENTER(true);
	int c = EOF_;
	if (ok && (c = ID(sb_sgetc)(i->sb)) == EOF_) state = S_EOF;
	if (msvcp_prise) c = 0;
	LEAVE();
	return c;
}
static void *ID(back)(ID(Is) *s, int c, bool unget) {
	GCOUNT(s) = 0;
	IOS(s)->b.state &= ~S_EOF;
	ENTER(true);
	if (ok && (unget ? ID(sb_unget)(i->sb) : ID(sb_putback)(i->sb, c)) == EOF_) state = S_BAD;
	LEAVE();
	return s;
}
ISL(void *, putback, "putback", "QAEAAV12@" C "@Z", "QEAAAEAV12@" C "@Z", ID(Is) *s, int c) { return ID(back)(s, c, false); }
ISL(void *, unget, "unget", "QAEAAV12@XZ", "QEAAAEAV12@XZ", ID(Is) *s) { return ID(back)(s, 0, true); }
ISL(int, sync, "sync", "QAEHXZ", "QEAAHXZ", ID(Is) *s) {
	ENTER(true);
	int r = 0;
	if (!i->sb) r = -1;
	else if (ok && sb_sync(i->sb) == -1) { state = S_BAD; r = -1; }
	LEAVE();
	return r;
}
static void *ID(seek)(ID(Is) *s, win_i64 off, int way, const Fpos *p) {
	Ios *i = IOS(s);
	i->b.state &= ~S_EOF;
	sb_lock(i->sb);
	ID(ipfx)(s, true);
	if (!(i->b.state & (S_FAIL | S_BAD))) {
		Fpos r;
		if (p) sb_seekpos(i->sb, &r, p, 1);
		else sb_seekoff(i->sb, &r, off, way, 1);
		if (r.off + r.pos == -1) set_bits(i, S_FAIL);
	}
	sb_unlock(i->sb);
	return s;
}
ISL(void *, seekg, "seekg", "QAEAAV12@_JH@Z", "QEAAAEAV12@_JH@Z", ID(Is) *s, win_i64 off, int way) { return ID(seek)(s, off, way, NULL); }
#ifdef __i386__
ISL(void *, seekgpos, "seekg", "QAEAAV12@V?$fpos@U_Mbstatet@@@2@@Z", "", ID(Is) *s, Fpos p) { return ID(seek)(s, 0, 0, &p); }
#else
ISL(void *, seekgpos, "seekg", "", "QEAAAEAV12@V?$fpos@U_Mbstatet@@@2@@Z", ID(Is) *s, Fpos *p) { return ID(seek)(s, 0, 0, p); }
#endif
ISL(Fpos *, tellg, "tellg", "QAE?AV?$fpos@U_Mbstatet@@@2@XZ", "QEAA?AV?$fpos@U_Mbstatet@@@2@XZ", ID(Is) *s, Fpos *r) {
	Ios *i = IOS(s);
	sb_lock(i->sb);
	ID(ipfx)(s, true);
	if (i->b.state & (S_FAIL | S_BAD)) { memset(r, 0, sizeof *r); r->off = -1; }
	else sb_seekoff(i->sb, r, 0, 1, 1);
	sb_unlock(i->sb);
	return r;
}
MT(win_i64, ID(gcount), M(ISN("gcount") "QBE_JXZ", ISN("gcount") "QEBA_JXZ"), const void *s) { return GCOUNT(s); }
static void ID(is_build)(void *s, Sb *sb, bool most, bool init) {
	Ios *i;
	if (most) { *(const int **)s = ID(is_vbt); i = IOS(s); ID(ios_ctor)(i); }
	else i = IOS(s);
	i->b.vft = (void *const *)ID(is_vft) + 1;
	*(int *)((char *)i - 4) = 0;
	GCOUNT(s) = 0;
	if (init) ID(ios_init)(i, sb);
}
MT(void *, ID(is_ctor), M("??0?$basic_istream@" T "@std@@QAE@PAV?$basic_streambuf@" T "@1@_N@Z", "??0?$basic_istream@" T "@std@@QEAA@PEAV?$basic_streambuf@" T "@1@_N@Z"), void *s, Sb *sb, int isstd, int most) {
	ID(is_build)(s, sb, most, true);
	return s;
}
MT(void, ID(is_dtor), M("??1?$basic_istream@" T "@std@@UAE@XZ", "??1?$basic_istream@" T "@std@@UEAA@XZ"), void *self) {}
MT(void, ID(is_vbd), M("??_D?$basic_istream@" T "@std@@QAEXXZ", "??_D?$basic_istream@" T "@std@@QEAAXXZ"), void *o) { ios_base_drop(&IOS(o)->b); } // objet complet
MT(void *, ID(iost_ctor), M("??0?$basic_iostream@" T "@std@@QAE@PAV?$basic_streambuf@" T "@1@@Z", "??0?$basic_iostream@" T "@std@@QEAA@PEAV?$basic_streambuf@" T "@1@@Z"), void *s, Sb *sb, int most) {
	if (most) {
		*(const int **)s = ID(ios_is_vbt);
		*(const int **)((char *)s + 16) = ID(ios_os_vbt);
		ID(ios_ctor)(IOS(s));
	}
	Ios *i = IOS(s);
	i->b.vft = (void *const *)ID(iost_vft) + 1;
	*(int *)((char *)i - 4) = 0;
	GCOUNT(s) = 0;
	ID(ios_init)(i, sb);
	return s;
}
MT(void, ID(iost_dtor), M("??1?$basic_iostream@" T "@std@@UAE@XZ", "??1?$basic_iostream@" T "@std@@UEAA@XZ"), void *self) {}
MT(void, ID(iost_vbd), M("??_D?$basic_iostream@" T "@std@@QAEXXZ", "??_D?$basic_iostream@" T "@std@@QEAAXXZ"), void *o) { ios_base_drop(&IOS(o)->b); } // objet complet

// --- cin, cout, cerr, clog ----------------------------------------------------------------
static METHOD int ID(std_overflow)(StdSb *s, int c) {
	if (c == EOF_) return 0;
#if W16
	return crt_putwc(s->f, c) ? c : EOF_;
#else
	char b = c;
	return crt_fwrite(&b, 1, s->f) == 1 ? c : EOF_;
#endif
}
static METHOD win_i64 ID(std_xsputn)(StdSb *s, const CH *p, win_i64 n) {
#if W16
	for (win_i64 k = 0; k < n; k++) if (!crt_putwc(s->f, p[k])) return k;
	return n;
#else
	return crt_fwrite(p, n, s->f);
#endif
}
static METHOD int ID(std_uflow)(StdSb *s) { int c = crt_getc(s->f); return c < 0 ? EOF_ : c; }
static METHOD int ID(std_underflow)(StdSb *s) { int c = crt_getc(s->f); if (c < 0) return EOF_; ungetc(c, s->f); return c; }
static METHOD int ID(std_pbackfail)(StdSb *s, int c) { return c == EOF_ || ungetc(c, s->f) < 0 ? EOF_ : c; }
static void *const ID(std_vft)[] = {(void *)ID(sb_delete), (void *)sb_nothing, (void *)sb_nothing, (void *)ID(std_overflow), (void *)ID(std_pbackfail), (void *)sb_zero64,
	(void *)ID(std_underflow), (void *)ID(std_uflow), (void *)ID(sb_xsgetn), (void *)ID(std_xsputn), (void *)sb_noseek, (void *)sb_noseekpos, (void *)sb_self, (void *)std_sync, (void *)ID(sb_imbue_)};
static union { char o[M(80, 112)]; win_i64 align; } ID(cout_), ID(cerr_), ID(clog_);
static union { char o[M(96, 120)]; win_i64 align; } ID(cin_);
static StdSb ID(sbin), ID(sbout), ID(sberr), ID(sblog);
DATA("?" W_ "cout@std@@3V?$basic_ostream@" T "@1@A", ID(cout_))
DATA("?" W_ "cerr@std@@3V?$basic_ostream@" T "@1@A", ID(cerr_))
DATA("?" W_ "clog@std@@3V?$basic_ostream@" T "@1@A", ID(clog_))
DATA("?" W_ "cin@std@@3V?$basic_istream@" T "@1@A", ID(cin_))
static void ID(std_sb)(StdSb *s, FILE *f) {
	ID(sb_setup)(&s->sb);
	s->sb.vft = ID(std_vft);
	s->f = f;
}
static void ID(std_init)(void) {
	ID(os_vft)[1] = (void *)ID(os_delete); ID(is_vft)[1] = (void *)ID(is_delete); ID(iost_vft)[1] = (void *)ID(ios_delete_);
	ID(os_vft)[0] = ID(is_vft)[0] = ID(iost_vft)[0] = ios_vft[0];
	ID(std_sb)(&ID(sbin), stdin); ID(std_sb)(&ID(sbout), stdout); ID(std_sb)(&ID(sberr), stderr); ID(std_sb)(&ID(sblog), stderr);
	ID(os_build)(ID(cout_).o, &ID(sbout).sb, true);
	ID(os_build)(ID(cerr_).o, &ID(sberr).sb, true);
	ID(os_build)(ID(clog_).o, &ID(sblog).sb, true);
	ID(is_build)(ID(cin_).o, &ID(sbin).sb, true, true);
	IOS(ID(cerr_).o)->b.fmtfl |= F_UNITBUF;
	IOS(ID(cerr_).o)->tie = ID(cout_).o;
	IOS(ID(cin_).o)->tie = ID(cout_).o;
	Ios *all[] = {IOS(ID(cout_).o), IOS(ID(cerr_).o), IOS(ID(clog_).o), IOS(ID(cin_).o)};
	for (int k = 0; k < 4; k++) all[k]->b.stdstr = k + 1; // jamais detruits
}
#undef SBN
#undef IOSN
#undef OSN
#undef ISN
#undef SBREF
#undef OSREF
#undef GPTR
#undef PPTR
#undef ENTER
#undef LEAVE
#undef ALIASN
#undef SBM
#undef IOSM
#undef IOSL
#undef OSL
#undef ISL
#undef INS
#undef EXT
#undef EXTNUM
#undef DECIMAL
#undef SIGNED
#undef SIGNED_EXT
#undef UNSIGNED_EXT
#undef OBJ_DELETE
