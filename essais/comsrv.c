// Serveur COM en processus pour com.c : sa classe rend un flux contenant « de la DLL ».
#define COBJMACROS
#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi")
static HRESULT WINAPI f_query(IClassFactory *f, REFIID iid, void **out) { *out = f; return S_OK; }
static ULONG WINAPI f_ref(IClassFactory *f) { return 1; }
static HRESULT WINAPI f_create(IClassFactory *f, IUnknown *o, REFIID iid, void **out) { *out = SHCreateMemStream((const BYTE *)"de la DLL", 9); return *out ? S_OK : E_OUTOFMEMORY; }
static HRESULT WINAPI f_lock(IClassFactory *f, BOOL l) { return S_OK; }
static IClassFactoryVtbl fv = {f_query, f_ref, f_ref, f_create, f_lock};
static IClassFactory factory = {&fv};
#ifndef _WIN64
#pragma comment(linker, "/export:DllGetClassObject=_DllGetClassObject@12,PRIVATE")
#else
#pragma comment(linker, "/export:DllGetClassObject,PRIVATE")
#endif
HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out) { *out = &factory; return S_OK; }
