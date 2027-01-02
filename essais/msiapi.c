// Essais de msi.dll, du registre ecrit par un paquet et des services. Usage : msiapi etat|reg|svc|base|installe|retire ...
#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <stdio.h>
static void info(const char *code, const char *prop) {
	char v[MAX_PATH] = "";
	DWORD n = sizeof v;
	UINT r = MsiGetProductInfoA(code, prop, v, &n);
	printf("%s=%s (%u)\n", prop, r ? "" : v, r);
}
static void reg(HKEY root, const char *key, const char *name) {
	HKEY k;
	BYTE v[1024] = {0};
	DWORD n = sizeof v - 2, type = 0;
	if (RegOpenKeyExA(root, key, 0, KEY_READ, &k)) { printf("%s : absent\n", key); return; }
	if (RegQueryValueExA(k, name, NULL, &type, v, &n)) printf("%s [%s] : absent\n", key, name ? name : "");
	else if (type == REG_DWORD) printf("%s [%s] = dword %lu\n", key, name, *(DWORD *)v);
	else if (type == REG_MULTI_SZ) { printf("%s [%s] = multi", key, name); for (char *p = (char *)v; *p; p += strlen(p) + 1) printf(" <%s>", p); printf("\n"); }
	else printf("%s [%s] = %s\n", key, name ? name : "", v);
	RegCloseKey(k);
}
int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	const char *what = argc > 1 ? argv[1] : "";
	if (!strcmp(what, "etat") && argc > 2) {
		const char *code = argv[2];
		printf("etat=%d\n", MsiQueryProductStateA(code));
		info(code, "ProductName"); info(code, "VersionString"); info(code, "Publisher"); info(code, "InstallLocation");
		char p[64];
		for (DWORD i = 0; !MsiEnumProductsA(i, p); i++) printf("produit %s\n", p);
		printf("fonction Base=%d Plus=%d\n", MsiQueryFeatureStateA(code, "Base"), MsiQueryFeatureStateA(code, "Plus"));
		char up[64];
		for (DWORD i = 0; !MsiEnumRelatedProductsA("{00000000-0000-0000-0000-000000000000}", 0, i, up); i++) printf("apparente %s\n", up);
		return 0;
	}
	if (!strcmp(what, "reg")) {
		reg(HKEY_LOCAL_MACHINE, "Software\\BeretEssai", "Chemin");
		reg(HKEY_LOCAL_MACHINE, "Software\\BeretEssai", "Nombre");
		reg(HKEY_LOCAL_MACHINE, "Software\\BeretEssai", "Liste");
		reg(HKEY_LOCAL_MACHINE, "Software\\BeretEssai", "DeLaDll");
		reg(HKEY_CURRENT_USER, "Software\\BeretEssai\\Essai Beret", "Salut");
		reg(HKEY_CLASSES_ROOT, ".beretessai", NULL);
		reg(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "BERET_ESSAI");
		return 0;
	}
	if (!strcmp(what, "svc")) {
		SC_HANDLE m = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS), s = OpenServiceA(m, "BeretEssaiSvc", SERVICE_ALL_ACCESS);
		if (!s) { printf("service absent (%lu)\n", GetLastError()); return 1; }
		SERVICE_STATUS st = {0};
		QueryServiceStatus(s, &st);
		printf("service etat=%lu\n", st.dwCurrentState);
		if (argc > 2 && !strcmp(argv[2], "arret")) { BOOL ok = ControlService(s, SERVICE_CONTROL_STOP, &st); for (int i = 0; i < 50 && st.dwCurrentState != SERVICE_STOPPED; i++) { Sleep(100); QueryServiceStatus(s, &st); } printf("arret=%d etat=%lu\n", ok, st.dwCurrentState); }
		if (argc > 2 && !strcmp(argv[2], "marche")) { BOOL ok = StartServiceA(s, 0, NULL); for (int i = 0; i < 50; i++) { QueryServiceStatus(s, &st); if (st.dwCurrentState == SERVICE_RUNNING) break; Sleep(100); } printf("marche=%d etat=%lu\n", ok, st.dwCurrentState); }
		CloseServiceHandle(s); CloseServiceHandle(m);
		return 0;
	}
	if (!strcmp(what, "base") && argc > 2) {
		MSIHANDLE db = 0, v = 0, r = 0, si = 0;
		UINT e = MsiOpenDatabaseA(argv[2], MSIDBOPEN_READONLY, &db);
		printf("ouvre=%u\n", e);
		if (e) return 1;
		e = MsiDatabaseOpenViewA(db, "SELECT `File`.`File`, `File`.`FileName`, `Component`.`Directory_` FROM `File`, `Component` WHERE `File`.`Component_` = `Component`.`Component` AND `File`.`Sequence` < 5 ORDER BY `File`.`File`", &v);
		printf("vue=%u execute=%u\n", e, MsiViewExecute(v, 0));
		while (!MsiViewFetch(v, &r)) {
			char a[100] = "", b[100] = "", c[100] = "";
			DWORD na = 100, nb = 100, nc = 100;
			MsiRecordGetStringA(r, 1, a, &na); MsiRecordGetStringA(r, 2, b, &nb); MsiRecordGetStringA(r, 3, c, &nc);
			printf("fichier %s | %s | %s (%u champs)\n", a, b, c, MsiRecordGetFieldCount(r));
			MsiCloseHandle(r);
		}
		MsiCloseHandle(v);
		if (!MsiGetSummaryInformationA(db, NULL, 0, &si)) {
			char t[100] = "";
			DWORD n = 100;
			UINT type = 0;
			INT num = 0;
			MsiSummaryInfoGetPropertyA(si, 7, &type, &num, NULL, t, &n);
			printf("modele=%s type=%u\n", t, type);
			MsiCloseHandle(si);
		}
		MsiCloseHandle(db);
		return 0;
	}
	if (!strcmp(what, "installe") && argc > 2) {
		MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
		printf("installe=%u\n", MsiInstallProductA(argv[2], argc > 3 ? argv[3] : ""));
		return 0;
	}
	if (!strcmp(what, "retire") && argc > 2) {
		MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
		printf("retire=%u\n", MsiConfigureProductA(argv[2], 0, INSTALLSTATE_ABSENT));
		return 0;
	}
	return 2;
}
