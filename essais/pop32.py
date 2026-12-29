import re, subprocess, sys, os
L = sys.argv[1]
libs = "kernel32 user32 gdi32 advapi32 shell32 ole32 oleaut32 comctl32 comdlg32 ws2_32 wsock32 shlwapi version winmm ntdll psapi iphlpapi bcrypt crypt32 userenv uxtheme dwmapi imm32 setupapi winspool shcore normaliz wldap32 mpr netapi32 rpcrt4 wininet winhttp dbghelp powrprof secur32 msvcrt".split()
# absentes des bibliotheques MinGW utilisees (documentation Microsoft)
t = {"GradientFill": 24, "OpenThemeDataForDpi": 12, "WICConvertBitmapSource": 12, "WICCreateImagingFactory_Proxy": 8, "AdjustWindowRectExForDpi": 20, "AlphaBlend": 44, "TransparentBlt": 44, "FlsGetValue2": 4, "GetDpiForSystem": 0, "GetDpiForWindow": 4, "GetSystemMetricsForDpi": 8, "GetTempPath2W": 8,
     "ProcessPrng": 8, "RtlRestoreContext": 8, "SetProcessDpiAwarenessContext": 4, "SetThreadDpiAwarenessContext": 4, "SystemParametersInfoForDpi": 20, "WaitOnAddress": 16,
     "AreDpiAwarenessContextsEqual": 8, "FlatSB_GetScrollInfo": 12, "FlatSB_GetScrollPos": 8, "FlatSB_GetScrollProp": 12, "FlatSB_SetScrollInfo": 16, "FlatSB_SetScrollPos": 16, "FlatSB_SetScrollProp": 16, "GetFileVersionInfoExW": 20, "GetFileVersionInfoSizeExW": 12, "GetWindowDpiAwarenessContext": 4, "InitializeFlatSB": 4, "UninitializeFlatSB": 4, "WTSRegisterSessionNotification": 8, "WTSUnRegisterSessionNotification": 4, 
     "WakeByAddressAll": 4, "WakeByAddressSingle": 4}
for l in libs:
    f = f"{L}/lib{l}.a"
    if not os.path.exists(f): continue
    for line in subprocess.run(["nm", f], capture_output=True, text=True).stdout.splitlines():
        p = line.split()
        if len(p) != 3 or p[1] != "T" or not p[2].startswith("_"): continue
        m = re.fullmatch(r"_([A-Za-z0-9_?$@]+?)(?:@(\d+))?", p[2])
        if m: t.setdefault(m[1], int(m[2] or 0))
print("// Engendre par essais/pop32.py d'apres les bibliotheques MinGW i686 : octets qu'une fonction 32 bits retire de la pile")
print("// (stdcall ; 0 = cdecl). Trie, pour la recherche dichotomique.")
print("static const struct { const char *name; uint16_t pop; } pop32[] = {")
for k in sorted(t, key=lambda s: s.encode()):
    print('{"%s",%d},' % (k, t[k]))
print("};")
