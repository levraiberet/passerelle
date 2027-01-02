// DnsQuery : enregistrements MX, TXT, SRV, A d'un domaine public stable, et les erreurs. Il faut le reseau.
#include <windows.h>
#include <windns.h>
#include <stdio.h>
#include <string.h>

static void erreurs(const char *nom, WORD type) {
	DNS_RECORDA *r = 0;
	DNS_STATUS s = DnsQuery_A(nom, type, DNS_QUERY_STANDARD, 0, (void *)&r, 0);
	printf("erreur %s type %d : %ld %d\n", nom, type, s, r == 0);
}
int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	DNS_RECORDW *r = 0, *p;
	DNS_STATUS s = DnsQuery_W(L"gmail.com", DNS_TYPE_MX, DNS_QUERY_STANDARD, 0, (void *)&r, 0);
	int vu = 0, n = 0;
	for (p = r; p; p = p->pNext)
		if (p->wType == DNS_TYPE_MX && p->Flags.S.Section == 1) {
			n++;
			if (!lstrcmpiW(p->Data.MX.pNameExchange, L"gmail-smtp-in.l.google.com")) vu = p->Data.MX.wPreference;
		}
	printf("MX %ld, plusieurs %d, principal %d, nom %d\n", s, n > 1, vu, r && DnsNameCompare_W(r->pName, L"GMAIL.COM."));
	DnsRecordListFree((void *)r, DnsFreeRecordList);
	r = 0;
	s = DnsQuery_W(L"google.com", DNS_TYPE_TEXT, DNS_QUERY_STANDARD, 0, (void *)&r, 0);
	vu = 0;
	for (p = r; p; p = p->pNext)
		if (p->wType == DNS_TYPE_TEXT && p->Data.TXT.dwStringCount == 1 && !lstrcmpW(p->Data.TXT.pStringArray[0], L"v=spf1 include:_spf.google.com ~all")) vu = 1;
	printf("TXT %ld, spf %d\n", s, vu);
	DnsRecordListFree((void *)r, DnsFreeRecordList);
	DNS_RECORDA *a = 0, *q;
	s = DnsQuery_A("_imaps._tcp.gmail.com", DNS_TYPE_SRV, DNS_QUERY_STANDARD, 0, (void *)&a, 0);
	for (q = a; q; q = q->pNext)
		if (q->wType == DNS_TYPE_SRV) printf("SRV %ld : %s port %d priorite %d\n", s, q->Data.SRV.pNameTarget, q->Data.SRV.wPort, q->Data.SRV.wPriority);
	DnsRecordListFree((void *)a, DnsFreeRecordList);
	a = 0;
	s = DnsQuery_A("dns.google", DNS_TYPE_A, DNS_QUERY_STANDARD, 0, (void *)&a, 0);
	vu = 0;
	for (q = a; q; q = q->pNext)
		if (q->wType == DNS_TYPE_A && q->wDataLength == 4 && (q->Data.A.IpAddress == 0x08080808 || q->Data.A.IpAddress == 0x04040808)) vu++;
	printf("A %ld, adresses %d\n", s, vu);
	DnsRecordListFree((void *)a, DnsFreeRecordList);
	erreurs("rien.invalid", DNS_TYPE_MX);
	erreurs("dns.google", DNS_TYPE_SRV);
	return 0;
}
