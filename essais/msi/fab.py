# Sur le PC (Windows) : fabrique les paquets d'essai avec makecab et msi.dll (ecriture de fichiers seulement,
# rien n'est installe). Usage : python fab.py <dossier qui contient ca.dll, caexe.exe, svc.exe> [sortie]
import ctypes as C, os, shutil, subprocess, sys, uuid
B = os.path.abspath(sys.argv[1]); O = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else sys.argv[1])
msi = C.WinDLL("msi")
H = C.c_ulong
def ok(r, what=""):
    if r: sys.exit(f"msi.dll : erreur {r} {what}")
def ex(db, sql, *vals):
    v = H(); ok(msi.MsiDatabaseOpenViewW(db, sql, C.byref(v)), sql)
    rec = 0
    if vals:
        rec = msi.MsiCreateRecord(len(vals))
        for i, x in enumerate(vals, 1):
            if x is None: continue
            if isinstance(x, int): ok(msi.MsiRecordSetInteger(rec, i, x))
            elif isinstance(x, tuple): ok(msi.MsiRecordSetStreamW(rec, i, x[0]), x[0])
            else: ok(msi.MsiRecordSetStringW(rec, i, x))
    ok(msi.MsiViewExecute(v, rec), sql + repr(vals)); msi.MsiViewClose(v); msi.MsiCloseHandle(v)
    if rec: msi.MsiCloseHandle(rec)
T = {
 "Property": "`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`",
 "Directory": "`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL PRIMARY KEY `Directory`",
 "Component": "`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`",
 "Feature": "`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`",
 "FeatureComponents": "`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`",
 "File": "`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` SHORT NOT NULL PRIMARY KEY `File`",
 "Media": "`DiskId` SHORT NOT NULL, `LastSequence` SHORT NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`",
 "Registry": "`Registry` CHAR(72) NOT NULL, `Root` SHORT NOT NULL, `Key` CHAR(255) NOT NULL, `Name` CHAR(255), `Value` CHAR(0), `Component_` CHAR(72) NOT NULL PRIMARY KEY `Registry`",
 "Shortcut": "`Shortcut` CHAR(72) NOT NULL, `Directory_` CHAR(72) NOT NULL, `Name` CHAR(128) NOT NULL, `Component_` CHAR(72) NOT NULL, `Target` CHAR(72) NOT NULL, `Arguments` CHAR(255), `Description` CHAR(255), `Hotkey` SHORT, `Icon_` CHAR(72), `IconIndex` SHORT, `ShowCmd` SHORT, `WkDir` CHAR(72) PRIMARY KEY `Shortcut`",
 "IniFile": "`IniFile` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL, `DirProperty` CHAR(72), `Section` CHAR(96) NOT NULL, `Key` CHAR(128) NOT NULL, `Value` CHAR(255) NOT NULL, `Action` SHORT NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `IniFile`",
 "Environment": "`Environment` CHAR(72) NOT NULL, `Name` CHAR(255) NOT NULL, `Value` CHAR(255), `Component_` CHAR(72) NOT NULL PRIMARY KEY `Environment`",
 "Binary": "`Name` CHAR(72) NOT NULL, `Data` OBJECT NOT NULL PRIMARY KEY `Name`",
 "CustomAction": "`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255) PRIMARY KEY `Action`",
 "ServiceInstall": "`ServiceInstall` CHAR(72) NOT NULL, `Name` CHAR(255) NOT NULL, `DisplayName` CHAR(255), `ServiceType` LONG NOT NULL, `StartType` LONG NOT NULL, `ErrorControl` LONG NOT NULL, `LoadOrderGroup` CHAR(255), `Dependencies` CHAR(255), `StartName` CHAR(255), `Password` CHAR(255), `Arguments` CHAR(255), `Component_` CHAR(72) NOT NULL, `Description` CHAR(255) PRIMARY KEY `ServiceInstall`",
 "ServiceControl": "`ServiceControl` CHAR(72) NOT NULL, `Name` CHAR(255) NOT NULL, `Event` SHORT NOT NULL, `Arguments` CHAR(255), `Wait` SHORT, `Component_` CHAR(72) NOT NULL PRIMARY KEY `ServiceControl`",
 "LaunchCondition": "`Condition` CHAR(255) NOT NULL, `Description` CHAR(255) NOT NULL PRIMARY KEY `Condition`",
 "AppSearch": "`Property` CHAR(72) NOT NULL, `Signature_` CHAR(72) NOT NULL PRIMARY KEY `Property`, `Signature_`",
 "Upgrade": "`UpgradeCode` CHAR(38) NOT NULL, `VersionMin` CHAR(20), `VersionMax` CHAR(20), `Language` CHAR(255), `Attributes` LONG NOT NULL, `Remove` CHAR(255), `ActionProperty` CHAR(72) NOT NULL PRIMARY KEY `UpgradeCode`, `VersionMin`, `VersionMax`, `Language`, `Attributes`",
 "RegLocator": "`Signature_` CHAR(72) NOT NULL, `Root` SHORT NOT NULL, `Key` CHAR(255) NOT NULL, `Name` CHAR(255), `Type` SHORT PRIMARY KEY `Signature_`",
 "InstallExecuteSequence": "`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`",
 "AdminExecuteSequence": "`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`",
}
def cabinet(path, files, ctype):
    t = os.path.join(O, "tmp"); shutil.rmtree(t, ignore_errors=True); os.makedirs(t)
    d = [".OPTION EXPLICIT", f".Set CabinetNameTemplate={os.path.basename(path)}", f".Set DiskDirectoryTemplate={os.path.dirname(path)}", ".Set Cabinet=on", ".Set Compress=on", f".Set CompressionType={ctype}", ".Set MaxDiskSize=0"]
    if ctype == "LZX": d.append(".Set CompressionMemory=21")
    d += [f'"{src}" "{key}"' for key, src in files]
    open(os.path.join(t, "a.ddf"), "w").write("\n".join(d) + "\n")
    p = subprocess.run(["makecab", "/F", "a.ddf"], cwd=t, capture_output=True)
    if p.returncode: sys.exit(p.stdout.decode(errors="replace"))
    shutil.rmtree(t)
def guid(s): return "{%s}" % str(uuid.uuid5(uuid.NAMESPACE_OID, "beret-essai-" + s)).upper()
def paquet(name, x64, product="Essai Beret", version="1.2.3", loose=False):
    src = os.path.join(O, name + "-src"); shutil.rmtree(src, ignore_errors=True); os.makedirs(src)
    def f(n, b):
        p = os.path.join(src, n); open(p, "wb").write(b); return p
    # cle, composant, nom court|long, source, media
    files = [("app.exe", "Principal", "app.exe", os.path.join(B, "caexe.exe"), 1),
             ("lisez", "Principal", "lisez.txt|Lisez moi.txt", f("lisez", ("Bonjour " + version + "\r\n").encode() * 200), 1),
             ("svc.exe", "Service", "svc.exe", os.path.join(B, "svc.exe"), 1),
             ("donnees", "Sous", "donnees.bin", f("donnees", bytes(range(256)) * 900), 1),
             ("opt", "Optionnel", "option.txt", f("opt", b"option\n"), 2),
             ("cond", "Conditionnel", "cond.txt", f("cond", b"conditionnel\n"), 2),
             ("ext", "Sous", "externe.txt|fichier externe.txt", f("ext", b"cabinet externe\n" * 50), 2)]
    path = os.path.join(O, name + ".msi")
    if os.path.exists(path): os.remove(path)
    db = H(); ok(msi.MsiOpenDatabaseW(path, C.c_wchar_p(3), C.byref(db)), path)  # MSIDBOPEN_CREATE
    for t, cols in T.items(): ex(db, f"CREATE TABLE `{t}` ({cols})")
    def ins(t, *rows):
        cols = [c.split("`")[1] for c in T[t].split(" PRIMARY KEY ")[0].split(", ")]
        sql = f"INSERT INTO `{t}` ({', '.join('`%s`' % c for c in cols)}) VALUES ({', '.join('?' * len(cols))})"
        for r in rows: ex(db, sql, *(r + (None,) * (len(cols) - len(r))))
    code = guid(name + version)
    ins("Property", ("ProductCode", code), ("ProductName", product), ("ProductVersion", version), ("Manufacturer", "Essai"),
        ("UpgradeCode", guid("famille" + name.split("-")[0])), ("ProductLanguage", "1036"), ("SecureCustomProperties", "OPTION;ECHEC;ANCIEN"), ("SALUT", "bonjour"))
    pf = "ProgramFiles64Folder" if x64 else "ProgramFilesFolder"
    ins("Directory", ("TARGETDIR", None, "SourceDir"), (pf, "TARGETDIR", "."), ("INSTALLDIR", pf, "ESSAI|Essai Beret"),
        ("SOUS", "INSTALLDIR", "sous|Sous dossier"), ("ProgramMenuFolder", "TARGETDIR", "."), ("MENU", "ProgramMenuFolder", "ESSAI|Essai Beret"))
    a = 256 if x64 else 0
    ins("Component", ("Principal", guid("c1" + name), "INSTALLDIR", a, None, "app.exe"), ("Sous", guid("c2" + name), "SOUS", a, None, "donnees"),
        ("Service", guid("c3" + name), "INSTALLDIR", a, None, "svc.exe"), ("Optionnel", guid("c4" + name), "INSTALLDIR", a, None, "opt"),
        ("Conditionnel", guid("c5" + name), "INSTALLDIR", a, 'OPTION="oui"', "cond"), ("Registre", guid("c6" + name), "INSTALLDIR", a | 4, None, "r1"))
    ins("Feature", ("Base", None, "Base", None, 1, 1, "INSTALLDIR", 0), ("Plus", "Base", "En plus", None, 2, 100, None, 0))
    ins("FeatureComponents", ("Base", "Principal"), ("Base", "Sous"), ("Base", "Service"), ("Base", "Conditionnel"), ("Base", "Registre"), ("Plus", "Optionnel"))
    for seq, (key, comp, fname, s, m) in enumerate(files, 1):
        ins("File", (key, comp, fname, os.path.getsize(s), None, None, 0 if loose else 16384, seq))
    if loose:  # fichiers non compresses, ranges comme les dossiers sources
        ins("Media", (1, len(files)))
        where = {"Principal": "", "Service": "", "Optionnel": "", "Conditionnel": "", "Sous": "Sous dossier"}
        shutil.rmtree(os.path.join(O, "Essai Beret"), ignore_errors=True)
        for key, comp, fname, s, m in files:
            d = os.path.join(O, "Essai Beret", where[comp]); os.makedirs(d, exist_ok=True)
            shutil.copy(s, os.path.join(d, fname.split("|")[-1]))
    else:
        ins("Media", (1, 4, None, "#" + name + ".cab"), (2, len(files), None, name + "-ext.cab"))
        cabinet(os.path.join(O, name + ".cab"), [(k, s) for k, c, n, s, m in files if m == 1], "LZX")
        cabinet(os.path.join(O, name + "-ext.cab"), [(k, s) for k, c, n, s, m in files if m == 2], "MSZIP")
        ex(db, "INSERT INTO `_Streams` (`Name`, `Data`) VALUES (?, ?)", name + ".cab", (os.path.join(O, name + ".cab"),))
        os.remove(os.path.join(O, name + ".cab"))
    ins("Upgrade", (guid("famille" + name.split("-")[0]), None, version, None, 0, None, "ANCIEN"))
    ins("Registry", ("r1", 2, r"Software\BeretEssai", "Chemin", "[INSTALLDIR]", "Registre"), ("r2", 2, r"Software\BeretEssai", "Nombre", "#42", "Registre"),
        ("r3", 2, r"Software\BeretEssai", "Liste", "un[~]deux", "Registre"), ("r4", 2, r"Software\BeretEssai", "DeLaDll", "[FROMDLL]", "Registre"),
        ("r5", 1, r"Software\BeretEssai\[ProductName]", "Salut", "[SALUT] [#lisez]", "Registre"), ("r6", 0, ".beretessai", None, "BeretEssai.doc", "Registre"))
    ins("Shortcut", ("s1", "MENU", "ESSAI|Essai Beret", "Principal", "[#app.exe]", "--salut [SALUT]", "Raccourci d'essai", None, None, None, None, "INSTALLDIR"))
    ins("IniFile", ("i1", "essai.ini", "INSTALLDIR", "Reglages", "Dossier", "[INSTALLDIR]", 0, "Principal"), ("i2", "essai.ini", "INSTALLDIR", "Reglages", "Version", "[ProductVersion]", 0, "Principal"))
    ins("Environment", ("e1", "=-*BERET_ESSAI", "[INSTALLDIR]", "Principal"))
    ins("Binary", ("cadll", (os.path.join(B, "ca.dll"),)), ("caexe", (os.path.join(B, "caexe.exe"),)))
    ins("CustomAction", ("PoseProp", 51, "CALCULE", "[ProductName] [ProductVersion]"), ("DllImmediate", 1, "cadll", "Immediate"),
        ("DataDiffere", 51, "DllDiffere", "[INSTALLDIR]differe.txt"), ("DllDiffere", 1025, "cadll", "Differe"),
        ("DataRetour", 51, "Retour", "[INSTALLDIR]annule.txt"), ("Retour", 1025 + 256, "cadll", "Differe"),
        ("ExeBinaire", 1026, "caexe", '"[INSTALLDIR]exe-binaire.txt" [SALUT]'), ("ExeInstalle", 1042, "app.exe", '"[INSTALLDIR]exe-installe.txt" installe'),
        ("Echec", 19, None, "Echec voulu pour l'essai"), ("DllEchec", 1025, "cadll", "Echoue"))
    ins("ServiceInstall", ("si", "BeretEssaiSvc", "Service d'essai Beret", 16, 3, 1, None, None, None, None, '"[INSTALLDIR]svc.log"', "Service", "Pour l'essai"))
    ins("ServiceControl", ("sc", "BeretEssaiSvc", 1 | 2 | 32 | 128, None, 1, "Service"))  # demarrer, arreter avant, retirer
    ins("LaunchCondition", ("VersionNT >= 600", "Windows trop ancien"), ('NOT INTERDIT', "Installation interdite par propriete"))
    ins("AppSearch", ("DEJALA", "sig"))
    ins("RegLocator", ("sig", 2, r"Software\BeretEssai", "Nombre", 2))
    seq = [("AppSearch", None, 50), ("LaunchConditions", None, 100), ("PoseProp", None, 500), ("DllImmediate", None, 600), ("ValidateProductID", None, 700),
           ("CostInitialize", None, 800), ("FileCost", None, 900), ("CostFinalize", None, 1000), ("InstallValidate", None, 1400), ("InstallInitialize", None, 1500), ("FindRelatedProducts", None, 200),
           ("RemoveExistingProducts", None, 1510), ("ProcessComponents", None, 1600), ("UnpublishFeatures", None, 1800), ("StopServices", None, 1900), ("DeleteServices", None, 2000),
           ("RemoveRegistryValues", None, 2600), ("RemoveShortcuts", None, 3200), ("RemoveEnvironmentStrings", None, 3300), ("RemoveIniValues", None, 3100),
           ("RemoveFiles", None, 3500), ("RemoveFolders", None, 3600), ("CreateFolders", None, 3700), ("InstallFiles", None, 4000), ("CreateShortcuts", None, 4500),
           ("WriteRegistryValues", None, 5000), ("WriteIniValues", None, 5100), ("WriteEnvironmentStrings", None, 5200), ("DataRetour", "NOT Installed", 5300),
           ("Retour", "NOT Installed", 5301), ("DataDiffere", "NOT Installed", 5302), ("DllDiffere", "NOT Installed", 5303), ("ExeBinaire", "NOT Installed", 5400),
           ("ExeInstalle", "NOT Installed", 5401), ("InstallServices", None, 5800), ("StartServices", None, 5900), ("Echec", 'ECHEC="19"', 5950),
           ("DllEchec", 'ECHEC="dll"', 5951), ("RegisterProduct", None, 6100), ("PublishFeatures", None, 6300), ("PublishProduct", None, 6400), ("InstallFinalize", None, 6600)]
    ins("InstallExecuteSequence", *seq)
    ins("AdminExecuteSequence", ("CostInitialize", None, 800), ("FileCost", None, 900), ("CostFinalize", None, 1000), ("InstallValidate", None, 1400),
        ("InstallInitialize", None, 1500), ("InstallAdminPackage", None, 3900), ("InstallFiles", None, 4000), ("InstallFinalize", None, 6600))
    s = H(); ok(msi.MsiGetSummaryInformationW(db, None, 20, C.byref(s)))
    for pid, val in ((1, 1252), (2, "Installation Database"), (3, product), (4, "Essai"), (7, ("x64" if x64 else "Intel") + ";1036"), (9, guid("paquet" + name + version)), (14, 200), (15, 0 if loose else 2), (19, 2)):
        if isinstance(val, int): ok(msi.MsiSummaryInfoSetPropertyW(s, pid, 2 if pid == 1 else 3, val, None, None), str(pid))
        else: ok(msi.MsiSummaryInfoSetPropertyW(s, pid, 30, 0, None, val), str(pid))
    ok(msi.MsiSummaryInfoPersist(s)); msi.MsiCloseHandle(s)
    ok(msi.MsiDatabaseCommit(db), "commit"); msi.MsiCloseHandle(db)
    shutil.rmtree(src)
    return code
for name, x64 in (("essai64", True), ("essai64-maj", True), ("essai64-libre", True), ("essai32", False)):
    if name == "essai32" and not os.path.exists(os.path.join(B, "ca32.dll")): continue
    if name == "essai32":  # memes noms dans le paquet, binaires 32 bits
        b32 = os.path.join(O, "b32"); os.makedirs(b32, exist_ok=True)
        for a in ("ca.dll", "caexe.exe", "svc.exe"): shutil.copy(os.path.join(B, a.replace(".", "32.")), os.path.join(b32, a))
        B = b32
    print(name, paquet(name, x64, version="2.0.0" if name.endswith("maj") else "1.2.3", loose=name.endswith("libre")))
shutil.rmtree(os.path.join(O, "b32"), ignore_errors=True)
# petits cabinets : graines des fichiers abimes, et essai de « expand »
import random
r = random.Random(7)
g = os.path.join(O, "graines"); os.makedirs(g, exist_ok=True)
texte = " ".join(r.choice(("un", "deux", "trois", "beret", "essai")) for _ in range(12000)).encode()
code = b"".join(r.choice((b"\x55\x89\xe5", b"\xe8" + r.randrange(-3000, 3000).to_bytes(4, "little", signed=True), r.randbytes(3))) for _ in range(12000))
for n, b in (("a.txt", texte), ("b.bin", code), ("c.bin", r.randbytes(3000))):
    open(os.path.join(g, n), "wb").write(b)
for n, t in (("lzx", "LZX"), ("mszip", "MSZIP")):
    cabinet(os.path.join(g, n + ".cab"), [(f, os.path.join(g, f)) for f in ("a.txt", "b.bin", "c.bin")], t)
