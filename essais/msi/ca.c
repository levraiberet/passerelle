// Actions personnalisees DLL : essaient les fonctions de session de msi.dll.
#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <stdio.h>
#ifdef _MSC_VER
#define ACTION(n) __pragma(comment(linker, "/export:" #n "=_" #n "@4")) UINT __stdcall n(MSIHANDLE h)
#else
#define ACTION(n) __declspec(dllexport) UINT __stdcall n(MSIHANDLE h)
#endif
ACTION(Immediate) {
	char name[128] = "", dir[MAX_PATH] = "", q[256] = "", out[512] = "", court[2];
	DWORD n = sizeof name, m = sizeof dir, k = sizeof q, o = sizeof out, z = sizeof court;
	int faux = 0;
	faux += MsiGetPropertyA(h, "ProductName", name, &n) != 0 || n != strlen(name);
	faux += MsiGetPropertyA(h, "ProductName", court, &z) != ERROR_MORE_DATA || z != n;
	faux += MsiEvaluateConditionA(h, "VersionNT >= 600 AND NOT Installed") != MSICONDITION_TRUE;
	faux += MsiEvaluateConditionA(h, "1 = ") != MSICONDITION_ERROR;
	MSIHANDLE db = MsiGetActiveDatabase(h), v = 0, r = 0, fr = MsiCreateRecord(1);
	faux += !db || MsiDatabaseOpenViewA(db, "SELECT `Value` FROM `Property` WHERE `Property` = ?", &v);
	MsiRecordSetStringA(fr, 1, "SALUT");
	faux += MsiViewExecute(v, fr) || MsiViewFetch(v, &r) || MsiRecordGetStringA(r, 1, q, &k) || strcmp(q, "bonjour");
	MsiCloseHandle(r); MsiCloseHandle(v); MsiCloseHandle(db);
	MsiRecordSetStringA(fr, 0, "[1] de [ProductName]"); MsiRecordSetStringA(fr, 1, "salut");
	faux += MsiFormatRecordA(h, fr, out, &o) || strcmp(out, "salut de Essai Beret");
	MsiRecordSetStringA(fr, 0, "essai : message d'une action");
	MsiProcessMessage(h, INSTALLMESSAGE_INFO, fr);
	MsiCloseHandle(fr);
	o = sizeof out;
	faux += MsiGetSummaryInformationA(0, "inexistant.msi", 0, &r) == 0;
	(void)dir; (void)m;
	snprintf(out, sizeof out, "dll %s faux=%d", name, faux);
	return MsiSetPropertyA(h, "FROMDLL", out);
}
ACTION(Differe) {
	char data[MAX_PATH] = "";
	DWORD n = sizeof data;
	if (MsiGetPropertyA(h, "CustomActionData", data, &n)) return ERROR_INSTALL_FAILURE;
	FILE *f = fopen(data, "w");
	if (!f) return ERROR_INSTALL_FAILURE;
	fprintf(f, "differe=%d retour=%d\n", MsiGetMode(h, MSIRUNMODE_SCHEDULED) != 0, MsiGetMode(h, MSIRUNMODE_ROLLBACK) != 0);
	fclose(f);
	return ERROR_SUCCESS;
}
ACTION(Echoue) { (void)h; return ERROR_INSTALL_FAILURE; }
