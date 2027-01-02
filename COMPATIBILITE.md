# Compatibilité de `passerelle` (25 décembre 2026)

Seuls les programmes réellement lancés figurent ici. Essais sur un serveur x86-64 sous Ubuntu 22.04 et, pour les fenêtres, dans le bureau BeretOS lancé sur cette machine.

## Sur le mini PC (25 décembre 2026)

| Programme | Résultat constaté |
|---|---|
| sqlite3 | marche |
| ripgrep | marche |
| PuTTY | affiche sa fenêtre de réglages (utilisateur 1000, 8 Mo) ; connexion non essayée |

## Sur un serveur de construction

### Programmes Go et C++ (1er janvier 2027)

Sortie comparée ligne à ligne à celle d'un vrai Windows, en 64 et 32 bits.

| Programme | Résultat constaté | Manque |
|---|---|---|
| Go 1.25, `essais/go` | identique : fichiers, dossiers, `os.Root`, processus, serveur et client HTTP, HTTPS, cartes réseau, fils | recherches DNS MX, TXT et SRV : `DnsQuery` existe maintenant (`essais/dns.c`), pas réessayé avec Go |
| Go, HTTPS vers de vrais sites | accepte et refuse comme Windows : expiré, mauvais nom, autorité inconnue | révocation non consultée, et signalée au programme |
| C++ de Visual Studio, `/MD` et `/MT` | identique : flux, exceptions, fils, DLL | |
| ripgrep | 15.0.0, marche | |

### Programmes libres officiels, 64 bits

| Programme | Version | Résultat constaté | Manque |
|---|---|---|---|
| jq | 1.8.1 | marche : version, filtre sur un fichier JSON | |
| ripgrep | 14.1.1 | marche : recherche dans un fichier et un dossier | |
| sqlite3 | 3.50.4 | marche : création d'une base, insertion, somme | |
| sqldiff | 3.50.4 | marche : différence entre deux bases | |
| sqlite3_rsync | 3.50.4 | démarre et affiche son aide ; synchronisation non essayée | |
| yq | 4.47.1 | marche : version, lecture d'un champ YAML | |
| trurl | non indiquée dans le fichier | marche : découpage d'une URL | |
| curl | 8.24.0 | marche : HTTP, et HTTPS avec `--cacert /etc/ssl/certs/ca-certificates.crt` (code 200) | |
| PuTTY | 0.85 | marche en partie : fenêtre de réglages, connexion brute (couleurs, accents, saisie) ; SSH non essayé | |
| sqlite3_analyzer | 3.50.4 | non : refusé par `--analyse` | 23 fonctions, dont `NETAPI32.dll!NetGetDCName` |

### Programmes 32 bits (`passerelle32`, lancé automatiquement ; après la 0.6, pas encore essayé sur le mini PC)

| Programme | Version | Résultat constaté | Manque |
|---|---|---|---|
| 7zr | 26.04 | marche : création et test d'une archive | |
| PuTTY | non relevée | marche en partie : connexion brute (couleurs, accents, saisie, curseur) ; SSH non essayé | |
| Installateur NSIS | 3.11 | marche : assistant complet, fichiers dans `C:\Program Files (x86)\NSIS`, « Finish » ferme et ouvre « NSIS Menu », raccourci et icône dans le menu Démarrer, désinstallation complète (essayé sur le mini PC, en root dans le bac à sable) | liste détaillée de l'installation vide (`SysListView32`) |
| Installateur Inno Setup | 6.4.3 | marche : langue, licence, dossiers, cases à cocher, copie, six raccourcis du menu Démarrer, puis désinstallation complète | aucun défaut connu |
| Inno Setup installé (`Compil32`) | 6.4.3 | marche (vu sur le serveur) : éditeur en couleurs, barre d'outils, un exemple ouvert, compilé avec F9, puis son installateur lancé sous débogage | aide (.chm) absente ; le reste des menus n'a pas été essayé |
| Installateur Inno Setup | 6.5.4 | marche : s'installe, le compilateur en ligne de commande (`ISCC`) produit un installateur qui s'installe à son tour | éditeur de cette version non essayé |

La signature ECDSA P-256 est vraiment vérifiée (`signature.c`, 3 469 cas comparés à openssl, 0 faux) ; une signature fausse est refusée. Signer n'est pas offert. Seuls ces installateurs ont été essayés : un autre peut demander des fonctions absentes.

### Programmes d'essai maison (`essais/`, compilés avec MinGW)

| Programme | Résultat constaté |
|---|---|
| console, fils, excpp, seh | marchent : 11 essais sur 11 en 64 bits et 11 sur 11 en 32 bits (`essais/tous.sh`) |
| gui | marche : contrôles, dessin, menu, boîte de dialogue, message, ouverture de fichier |
| bac, bac32 | sondes du bac à sable, essayées en 32 et 64 bits en root dans une machine virtuelle (noyau 6.18) |

`essais/pile32.py` vérifie que chacune des 1999 fonctions offertes en 32 bits retire de la pile ce que Windows attend (0 erreur).

## Fenêtres et contrôles (essayés sur le serveur de construction, bureau sans écran, pas sur le mini PC)
| Programme | Constaté sur capture |
|---|---|
| 7-Zip `7zFM.exe` | liste (détails, grandes icônes), colonnes, barre d'outils, menus et menu contextuel, barre d'adresse, Options (les onglets) |
| 7-Zip `7zG.exe` | boîte « Ajouter à l'archive », boîte « Extraire », choix d'un dossier, extraction faite |
| `makensisw`, `zip2exe`, `Compil32` | s'ouvrent ; boîte « Ouvrir » de Compil32 |

Feuilles de propriétés, onglets, en-têtes, rebar, `ComboBoxEx32`, `UpDown`, curseur, info-bulles, date avec calendrier, boîtes Ouvrir/Enregistrer/dossier/couleur/police, RichEdit (RTF simple, gras, italique, couleurs, liens, annuler), renommage dans les listes et les arbres sont là. Vus à l'écran avec `essais/vitrine.c` : info-bulle, calendrier, couleur, police, Enregistrer, tri et largeur de colonne, renommage, défilement horizontal, RichEdit ; avec 7-Zip : sélection au rectangle, « Ajouter » puis « Extraire » depuis `7zFM` (contenu identique fichier par fichier).

GDI : régions vraies, transformations du repère et texte penché, lecture des métafichiers EMF et WMF (pas d'enregistrement), dégradés en rectangles et triangles, italique. Comparé au vrai Windows par `essais/dessin.c` (régions, transformations, dégradés, métafichiers, RichEdit : 63 vérifications).

## Programmes .NET (`dotnet.c`, essayés sur le serveur de construction seulement, avec des programmes d'essai maison)

Code intermédiaire : il est confié au moteur libre d'Alpine (MIT), installé à la demande par le Magasin dans `/data/magasin/dotnet`, et lancé par `passerelle` dans le même bac à sable.

| Programme | Moteur | Résultat constaté |
|---|---|---|
| console .NET Framework 4 (csc), aussi en `/platform:x86` | .NET 10 ou Mono | sortie identique au vrai Windows, sauf `Environment.NewLine` |
| console .NET 8 : lanceur + DLL, win-x86, fichier unique ; tâches, minuterie, HTTP local, JSON, gzip, SHA-256 | .NET 10 | idem |
| .NET 8 « autonome » (disposition reconstituée à la main), DLL précompilée pour Windows (ReadyToRun) | .NET 10 | marche |
| chemins `C:\`, `\`, majuscules, variables `%APPDATA%`, dossiers spéciaux | .NET 10 | identique, sauf les motifs de recherche (`*.txt` ne trouve pas `Note.TXT`) |
| registre `HKCU` (écrire, relire, effacer) | Mono | identique |
| WinForms : contrôles courants, menu, boîtes de message et de fichiers, 2e fenêtre, minuterie, `async` | Mono + Xwayland | marche : une fenêtre du bureau par fenêtre, boutons en français |
| KeePass 2.47 (paquet signé d'Ubuntu, pas le binaire Windows) : démarrage, nouvelle base jusqu'au choix du fichier | Mono + Xwayland | marche |
| programme Windows natif qui lance une console .NET (`CreateProcess`) | .NET 10 | sortie et code de retour transmis |
| WPF, WinForms .NET 5 et suivants | | refusés avec l'explication |

Fermer une fenêtre envoie `WM_DELETE_WINDOW` : le programme peut proposer d'enregistrer. S'il ne ferme pas et qu'on insiste, le bureau propose « Forcer l'arrêt » ou « Attendre ».

| Composant du Magasin | Paquets | Disque |
|---|---|---|
| .NET | dotnet10-runtime | 123 Mo |
| ASP.NET | aspnetcore10-runtime | 146 Mo (non essayé) |
| .NET pour les fenêtres | mono, libgdiplus, xwayland, xwayland-satellite | environ 580 Mo avec .NET, dont 230 Mo de Mesa/LLVM partagés (liens) avec la racine des applications si elle les a |
| .NET Framework (registre) | mono | |

Mesures (un « salut » en console) : .NET 10 0,15 s et 31 Mo de mémoire ; Mono 0,07 s et 15 Mo. .NET 10 est pris pour les consoles (plus petit sur le disque, et seul à lancer .NET 5 et suivants), Mono pour les fenêtres et pour les programmes qui lisent le registre.

**WinForms de .NET 5 et suivants : hors de portée pour l'instant.** Essai fait avec le `System.Windows.Forms` de Mono sous .NET 10 : il se charge (11 références absentes seulement), mais il manque des API que tout projet neuf appelle (`SetHighDpiMode`, `PlaceholderText`...) et ses types de dessin (`Size`, `Font`...) ne sont pas ceux de .NET. Il faudrait réécrire les assemblies et compléter des centaines d'API : un chantier long et fragile.

Limites : les appels à `kernel32`/`user32` échouent (message clair) ; un programme Windows ne peut pas ouvrir la fenêtre d'un programme .NET, ni le lancer avec Mono ; seuls les boutons et dialogues de Mono sont en français, pas ses menus contextuels ; WPF est hors de portée (moteur graphique propre à Windows). Rien de tout cela n'a encore tourné sur le mini PC.

## 3D (OpenGL, Direct3D 9, 10 et 11)

Programmes 64 et 32 bits, logiciels du SSD nécessaires (Mesa 64 bits seulement). La passerelle détecte `opengl32`, `d3d9`, `d3d10`, `d3d11` ou `dxgi` dans le programme ou ses DLL voisines et passe la main à `/usr/lib/beretos/passerelle-gl` (mêmes sources, liée en dynamique), lancée dans les logiciels. Traduction écrite pour BeretOS vers OpenGL, sans Wine ni DXVK. Sans Mesa, la création du périphérique échoue avec le code d'erreur de Windows : les programmes qui ont un rendu de secours le prennent.

Vérifié sur le serveur de construction avec le rendu logiciel llvmpipe (essais/d3d, images comparées à Windows) : OpenGL et WGL (aussi dans une fenêtre à barre de menus), Direct3D 11 et DXGI, shaders de calcul et de géométrie compris, et Direct3D 10/10.1 (à 2 niveaux près de WARP), Direct3D 9 (pipeline fixe, shaders 2.0 et 3.0, textures cube, blocs d'état, Reset ; moins de 1 % des points s'écartent de plus de 4 niveaux d'une puce Intel). Pas encore essayé sur le mini PC (puce Iris, images partagées dmabuf : `essais/d3d/machine.sh` mesure cadence et mémoire), ni avec de vrais jeux.

Limites : pas de tessellation, de sortie de flux, de tampons à compteur (Append/Consume), d'UAV hors des shaders de calcul, de Direct3D 12, de D3DX ni de d3dcompiler (sauf livrés avec le programme) .

32 bits : le programme garde son processus et écrit ses appels OpenGL dans une mémoire partagée ; un processus compagnon 64 bits (`passerelle-gl --serveur-gl`, lancé au premier contexte) les exécute. Direct3D passe par le même chemin, ses fichiers étant aussi compilés en 32 bits. Vérifié avec llvmpipe : sorties et images identiques au 64 bits (OpenGL, Direct3D 9, 10, 11, calcul compris ; `essais/d3d/essai32.sh`), cadence équivalente en 320x240, un peu moindre en 1920x1080 (image recopiée) ; un appel qui attend une réponse coûte 0,3 à 1,5 µs au lieu de 0,02 à 0,3. Limites : pas de tampon à projection persistante, 239 fonctions OpenGL rares non relayées (`python gl32.py liste`), pas de rappels de débogage. Pas essayé sur une vraie carte graphique, par le lancement depuis les logiciels du SSD, ni avec de vrais jeux.

## Direct2D et DirectWrite

Rendu logiciel dans la passerelle elle-même (64 et 32 bits, sans Mesa), texte avec les polices du système (Segoe UI remplacée par Selawik, mêmes mesures de ligne). Vérifié avec `essais/d3d/d2d.c` : formes, traits, dégradés, images, calques, texte et mesures ; les mesures de mise en page sont celles de Windows, les formes s'écartent de plus de 4 niveaux sur 2 % des points.

Direct2D 1.1 : contexte de périphérique (aussi obtenu d'une cible de fenêtre ou de DC), images 1.1, effets flou gaussien, ombre, matrice de couleurs, saturation, opacité, aplat, composition, rognage et transformation affine, tous calculés par le processeur. Avec `passerelle-gl`, une surface Direct3D 11 (texture ou chaîne d'affichage) se partage avec Direct2D : relue à `BeginDraw`, récrite à `EndDraw`. Sans Mesa, Direct3D 11 refuse et il reste les cibles de fenêtre et de DC, effets compris. Vérifié avec `essais/d3d/d2d11.cpp` face à Windows : 0,2 % des points des effets s'écartent de plus de 4 niveaux (7 au plus), 0,7 % avec la surface partagée (bords lissés). Limites : autres effets absents, pas de listes de commandes, de brosse d'image ni de contexte de couleurs, mode de fusion des primitives ignoré, flou approché au-delà d'un écart type de 6, pas de ClearType en couleurs, pas de polices fournies par le programme, pas d'écritures complexes (arabe, indien).

## Noyau : ce qui est comparé au vrai Windows (essais `essais/systeme.c`, `securite.c`, `ini.c`, `cmd.c`, 64 et 32 bits)

- Objets nommés entre programmes, Toolhelp/psapi, surveillance de dossiers, flux, SID/ACL, empreintes MD5/SHA/HMAC, fichiers .ini : sorties identiques.
- `cmd.exe` minimal (`cmd.c`) pour `system`, `_popen`, `CreateProcess("cmd /c ...")` et les `.bat`/`.cmd` simples. Écarts connus : pas d'espace ajouté en fin de ligne dans un bloc entre parenthèses placé avant un `|` ; `dir` sans `/b` simplifié ; pas d'historique ni de complétion ; `ping` ne sert que de temporisation.
- 7-Zip (`7z.exe`) : archives 7z, zip et tar créées, testées et extraites à l'identique de `7zz` sous Linux.

## Réseau et lancement de programmes (essais `reseau.c`, `web.c`, `webinet.c`, `lance.c`, 64 et 32 bits, sorties identiques au vrai Windows)

- Winsock (imports par ordinal, `WSAAsyncSelect`, `WSAEventSelect`, envois et réceptions superposés, ports d'achèvement, `getaddrinfo`, IPv6) et tubes nommés. Les routines d'achèvement de `WSARecv`/`WSASend` arrivent dans les attentes alertables.
- WinHTTP et WinINet, HTTPS vérifié (chaîne, nom, dates ; autorités de `/etc/ssl/certs/ca-certificates.crt` ; fait par le programme à part `passerelle-tls` avec la libssl du système, lancé à la première connexion HTTPS) : un certificat faux est refusé sauf si le programme demande lui-même de l'ignorer. WinINet asynchrone (`essais/webasync.c`, HTTP sur la machine même) : « en cours » puis les annonces descripteur créé, fermé et requête terminée ; les annonces intermédiaires (résolution, connexion, envoi, réception) ne sont pas envoyées. Manque : la révocation n'est pas consultée (et c'est dit au programme) ; pas de FTP.
- `DnsQuery` : A, AAAA, NS, CNAME, PTR, MX, TXT, SRV, par le résolveur du système (`essais/dns.c`, lancé par `tous.sh` seulement avec `RESEAU_EXTERNE=1`).
- `_spawn`, `_exec`, `start`, `cmd /k`, recherche dans le PATH. Écart : après `_exec`, Windows rend 0 au lanceur aussitôt ; ici le lanceur attend et transmet le code du nouveau programme.

## CMake, Node (libuv) et programmes Rust (essais `ntsys.c`, `afd.c`, 64 et 32 bits, sorties identiques au vrai Windows)

- `ntdll` : tubes anonymes de la bibliothèque standard de Rust (`NtCreateNamedPipeFile`), `NtQueryVolumeInformationFile`, `NtQueryInformationFile` (dont tout d'un coup), `NtQuerySystemInformation` (système, temps par processeur), `NtQueryInformationProcess`, `NtCancelIoFileEx`, sondage AFD de `NtDeviceIoControlFile` (tokio/mio, libuv). `NtQueryKey` refuse.
- Logiciels officiels essayés en 64 bits sur le serveur de construction : CMake 4.5 (`cmake -G Ninja`, construction avec `cmd /c`, `ctest -j4`), ninja 1.13, `fd -x` et `-X`, `rg --pre`, bat en couleurs, uv (`--version`, `cache`, `python list --offline`, téléchargement HTTP local). Node lui-même n'est pas essayé.
- Limites : un CMake lancé hors de `C:` ne voit pas son dossier `share` (le bac à sable ne montre que le dossier du programme) ; une demande AFD ne porte que sur un socket et son délai n'est pris en compte que s'il est nul.

## Appels asynchrones, fonctions de fond, certificats (essais `apc.c`, `fond.c`, `certs.c`, 64 et 32 bits, comparés au vrai Windows)

- APC : `QueueUserAPC`, `NtQueueApcThread`, attentes alertables, `ReadFileEx`/`WriteFileEx` sur les fichiers et les tubes.
- Fonctions les plus demandées par les programmes d'un PC (`outils/manques.py`, qui ne lit que les tables d'imports) : noyau, `shlwapi`, chaînes WinRT, `version`, écran. Sans matériel derrière, elles répondent comme un Windows qui n'en a pas : aucune imprimante, `RoActivateInstance` « classe non enregistrée », `SendInput` refusé (erreur 5), branchements de périphériques jamais annoncés.
- Certificats : recherche dans un magasin, noms, base64 ; `WinVerifyTrust` ne vérifie aucune signature et n'en accepte donc aucune. Manque : l'ancienne CryptoAPI (chiffrement, clés), `CryptProtectData` ; `CryptQueryObject` échoue.
- Autres manques fréquents vus par `manques.py` : GDI+, SSPI (`secur32`), `ncrypt`, `dbghelp` (symboles), les autres fonctions `Nt*` de `ntdll`, presse-papiers OLE.

## COM, dossiers, registre, fils, langues (essais `com.c`, `dossiers.c`, `registre.c`, `pool.c`, `langue.c`, `wow.c`, `stock.c`, 64 et 32 bits, comparés au vrai Windows)

- Sorties identiques, sauf pour les dossiers : ceux que le PC d'essai a redirigés, la casse de `C:\windows` et `PATHEXT`.
- Un programme 32 bits voit un Windows 64 bits (WOW64) : `IsWow64Process`, `Program Files (x86)`, `SysWOW64`, `WOW6432Node`. Ses chemins `System32` mènent à `SysWOW64`, `Sysnative` au vrai `System32`, et `Wow64DisableWow64FsRedirection` coupe la redirection (`essais/redirection.c`). Le registre n'est pas concerné par ce changement.
- Langues : tri, majuscules, `NormalizeString`, nombres, monnaies, dates et heures en fr-FR, en-US, en-GB, de-DE, es-ES, it-IT et invariante (pt-BR, nl-NL, pl-PL, ja-JP, zh-CN, ru-RU : voir plus bas) ; une autre langue reçoit l'anglais des États-Unis. Le tri n'est comparé qu'en fr-FR. La page de code ANSI est UTF-8.
- Fichiers composés (`Stg*`) : écrits ici et relus par Windows, et l'inverse, à l'identique.
- `IShellFolder` de base : un PIDL est ici un chemin, un programme qui lit ses octets ne s'y retrouvera pas.
- Bibliothèques de types (`essais/invoke.c`) : fonctions, paramètres, constantes, `GetIDsOfNames`, `ITypeInfo::Invoke`, `DispCallFunc`, `DispGetParam`, `DispInvoke`, `CreateStdDispatch`. Écarts : les types d'une autre bibliothèque (`stdole2`) ne sont pas suivis ; pas d'enregistrements (`VT_RECORD`) ; une exception rend le code d'erreur sans reprendre le texte d'`IErrorInfo` ; `FindName`, `IsName`, `ITypeComp`, `CreateTypeLib` et `CreateDispTypeInfo` absents.
- `IFileDialog` : ouvrir, enregistrer et choisir un dossier essayés dans le bureau d'essai (`essais/boites.txt`).

`--imports` sur les programmes présents sur ce serveur : rien ne manque, sauf 21 fonctions (MDI, métafichiers, palettes, `ntdll._allshl`) au programme intérieur d'installation d'Inno Setup, qui s'installe quand même.

## Son et manettes (essais `essais/son.c` et `son.py`, 64 et 32 bits, serveur de construction sans carte son)

Aucun son n'a été écouté : les échantillons sont écrits dans un fichier (`PASSERELLE_SON=chemin`, brut 16 bits stéréo 48 kHz ; `non` : aucune sortie) puis analysés (fréquences, niveaux, trous, craquements). Codes de retour et structures comparés au vrai Windows 11 sans démarrer de lecture.

| Interface | État |
|---|---|
| winmm : `waveOut*`, `PlaySound`, `sndPlaySound`, mixer minimal ; `waveIn*` refuse | essayé |
| WASAPI en lecture (`IAudioClient` 1 à 3, horloge, volumes) | essayé ; pas d'enregistrement ni de mode exclusif réel |
| DirectSound 8 (boucles, position, notifications, volume, panoramique, fréquence) | essayé ; ni 3D ni effets |
| XAudio2 2.7, 2.8, 2.9, X3DAudio | 2.9 essayé à la lecture, 2.7 aux codes de retour seulement ; ni effets, ni ADPCM/XMA ; les lots d'opérations s'appliquent tout de suite ; X3DAudio approché |
| XInput 1.1 à 1.4 et 9.1.0, `joyGetPosEx`, DirectInput 8 | essayés avec une manette simulée, jamais avec une vraie |

Sortie : `alsa-lib` (`default`, comme le bureau) pour `passerelle-gl` ; `passerelle` (statique) passe par `atelier passerelle-gl --son`, donc il faut les logiciels du SSD. Ni fil ni périphérique tant que rien ne joue ; rendu après une demi-seconde de silence. La sortie sur une vraie carte son et le passage par `atelier` n'ont pas été essayés.

## Paquets .msi, cabinets, services (2 janvier 2027, serveur de construction seulement, paquets d'essai maison, 64 et 32 bits)

- `.cab` : sans compression, MSZIP, LZX (fenêtres 15 à 21), cabinets enchaînés ; `expand`, `SetupIterateCabinet`, API FDI (ces deux dernières pas essayées par un programme). Quantum est refusé.
- `.msi` : `passerelle paquet.msi` ou `msiexec /i /x /a /f /qn`. Essayés : fichiers (CAB internes, externes, non compressés), registre, raccourcis, `.ini`, variables, fonctionnalités et conditions, actions de type propriété, DLL et EXE (immédiates, différées, d'annulation), services, mise à jour, annulation après échec, désinstallation. L'extraction `/a` est identique à celle de Windows sur les paquets d'essai. Aucun paquet d'éditeur n'a été installé ; la base de 333 paquets réels se lit.
- Pas pris en charge : actions JScript et VBScript (refusées), `.mst` et `.msp`, écriture de bases, assistant graphique du paquet (tables Dialog : seule une barre de progression), TypeLib, assemblies, ODBC. Les variables vont au registre seulement. Une action DLL qui plante arrête `msiexec` sans annulation.
- `msi.dll` : sessions, vues (SELECT, INSERT, UPDATE, DELETE), produits, installation. Une partie seulement est essayée (`essais/msiapi.c`, `essais/msi/ca.c`).
- Services : API du gestionnaire, `sc`. Un service vit tant qu'un programme de la session tourne (sauf lancé par `sc start`, qui reste au premier plan) ; rien ne démarre tout seul. Tâches planifiées : `schtasks` les enregistre et les lance sur demande, jamais toutes seules ; pas d'interface COM `ITaskService`.

## Messages d'erreur, langue, fonctions demandées par des logiciels réels (essais `erreurs.c`, `langues.c`, `ajouts.c`, 64 et 32 bits)

- `FormatMessage` connaît environ 200 erreurs (Win32, sockets, WinINet, HRESULT courants), en anglais et en français selon la langue demandée. Les textes sont courts et ne sont pas mot pour mot ceux de Windows.
- La langue de l'utilisateur vient de `LC_ALL`, `LC_MESSAGES` ou `LANG` (en-US sinon) : fr-FR, en-US, en-GB, de-DE, es-ES, it-IT, pt-BR, nl-NL, pl-PL, ja-JP, zh-CN, ru-RU. Les réglages des six dernières viennent de la documentation, pas d'un relevé sur Windows. Les boîtes « Ouvrir » et « Enregistrer » restent en français.
- Ajouts : AES (ECB, CBC, GCM) et PBKDF2 dans `bcrypt`, `TaskDialogIndirect` (sans choix radio ni volet dépliable), `VerifyVersionInfo`, écran alternatif et `WriteConsoleOutput`, couleurs et chemins de `shlwapi` (`ColorAdjustLuma` à 2 unités près).
- Sans équivalent, une fonction échoue au lieu de faire semblant : coffre d'identifiants (`Cred*`), signature de fichiers et PFX (`crypt32`), chaîne de certificats personnalisée, IME, thèmes, tactile, transactions du registre.

## Non pris en charge

ARM, fenêtres .NET moderne (WinForms et WPF de .NET 5 et suivants), WPF, Direct3D 12, pilotes, anti-triche.

`verdict=executable` de `--analyse` veut dire que toutes les fonctions importées existent, pas que le programme marchera : certaines sont simplifiées. Pour un installateur, l'analyse ne voit que l'installateur, pas le programme qu'il contient. Les fonctions absentes des DLL d'appoint (`d3d12`, `icuuc`, `authz`, `uxtheme`, `imm32`, `powrprof`, `dbghelp`, `wldap32`...) sont listées dans `manque` sans changer le verdict.

## Ce qu'un installateur voit

- Il se croit administrateur de **son** Windows (`C:` est un dossier de l'utilisateur) : aucun droit Linux ne change, il reste l'utilisateur 1000 dans le bac à sable.
- Ses raccourcis `.lnk` sont des fichiers texte : première ligne `BERETLNK`, puis `cible=`, `arguments=`, `dossier=`, `icone=`, `description=` (chemins Windows, UTF-8). `passerelle raccourci.lnk` lance la cible. Le menu Démarrer de BeretOS les montre avec leur icône.
- « Effacer au prochain redémarrage » (`MoveFileEx`, drapeau 4) : noté dans `C:\Windows\a-effacer`, fait par le premier programme lancé après un redémarrage, avec les droits du bac à sable. Rejouable : `essais/installe.sh`.
- Messages entre deux programmes : seulement s'ils tournent dans le même bac à sable (un programme et ceux qu'il lance), et seulement `WM_CLOSE`, `WM_COMMAND`, `WM_COPYDATA` et ceux du programme (`WM_USER` et au-delà). La réponse de `SendMessage` revient.
- Images (WIC) : PNG et BMP en lecture. Ni JPEG, ni GIF, ni écriture. Glisser-déposer vers un autre programme absent (`DoDragDrop` répond « abandonné »). Police de l'interface un peu plus large que Segoe 9 : quelques libellés sont coupés en bout de case.
- Barre d'outils, liste détaillée, listes d'images, PNG et messages : `essais/outils.c` donne 0 faux chez nous (64 et 32 bits) et sur le vrai Windows 11.

## Mémoire et démarrage (2 janvier 2027)

Private_Dirty (mémoire propre à l'instance, non rechargeable), en Kio, sur une machine virtuelle VMware. Rejouer avec `outils/memoire.py` (sortie au format flame graph, `a;b;c valeur`) et `outils/memoire-bureau.sh` pour les fenêtres ; programmes dans `essais/memoire`.

| Programme | Avant 64 / 32 bits | Après 64 / 32 bits |
|---|---|---|
| tas : 200 000 blocs alloués puis tous rendus | 363 664 / 362 832 | 25 464 / 24 680 |
| programme et 8 DLL, une instance | 2 332 / 2 684 | 1 772 / 2 172 |
| fenêtre simple, une instance | environ 3 000 / 2 800 | inchangé |
| sqlite3, une instance | 3 744 / 3 756 | inchangé |

Dix instances lancées en root dans un noyau BeretOS sous QEMU (`essais/memoire/vm.sh`), total de tous les processus de la passerelle :

| Programme | Sans images partagées | Avec, mémoire propre | Plus les images, une fois |
|---|---|---|---|
| programme et 8 DLL (MinGW, 64 bits) | 15 540 | 6 060 | 1 220 |
| programme et 8 DLL (Visual C++, 32 bits, DLL à la même adresse) | 40 680 | 13 160 | 1 752 |
| sqlite3 (64 bits) | 35 528 | 6 772 | 3 780 |

- **Tas** : après 16 Mo rendus, les blocs libres voisins sont réunis et leurs pages rendues au noyau (aussi sur `HeapCompact`). Il peut donc rester jusqu'à 16 Mo non rendus. Le programme d'essai met 2 à 5 % de temps en plus ; un `HeapAlloc`+`HeapFree` ne change pas (13 ns).
- **Images partagées** (`cache_pe.c`) : seulement quand la passerelle part en vrai root, et à partir de la deuxième instance d'un programme ; la première garde sa copie et ne paie rien. Images dans `/run/passerelle-images` (root, 0700), effacées avec la dernière instance ; `PASSERELLE_SANS_IMAGES=1` les coupe. Les DLL déplaçables y sont relogées à une adresse tirée au sort, commune aux instances. Les processus créés par le programme lui-même (`CreateProcess`) et les DLL chargées après le démarrage (`LoadLibrary`) n'en profitent pas. **Pas essayé sur le mini PC.**
- **Chargement** : les pages nulles des sections ne sont plus recopiées, les autres sont peuplées d'un coup. Programme à 8 DLL : 21,8 → 20,0 ms ; sqlite3 : 31,1 → 29,5 ms ; « salut » inchangé (13,6 ms, surtout le bac à sable).
- **Réduire une fenêtre ne libère rien** : la passerelle ne sait pas encore qu'une fenêtre est réduite (`IsIconic` répond toujours faux). Une fenêtre garde sa toile (environ 1,9 Mo pour 800 × 600).

## Analyse (`--analyse`, `--imports`)

Fichiers ouverts d'abord (programme, DLL voisines, icône), puis, avant de lire le premier octet : utilisateur 1000, `no_new_privs`, limites de temps et de mémoire, filtre qui interdit toute ouverture, le réseau, le lancement de programmes et la mémoire exécutable. Droits impossibles à abandonner : pas d'analyse (code 126). Vérifié en root dans une machine virtuelle ; 20 000 fichiers abîmés (`essais/hasard.py`) sans plantage, et 3 000 de plus avec `passerelle32`.

## Bac à sable (lancement en root, comme depuis le bureau)

- Le programme tourne en utilisateur 1000, sans groupes, `no_new_privs`, appels système dangereux refusés, en 32 comme en 64 bits : le filtre couvre les deux tables d'appels Linux, y compris pour un programme 32 bits qui bascule en 64 bits (essayé).
- Il voit : son dossier (lecture seule, ou écriture s'il est dans Téléchargements), son `C:` (`/data/windows`), `/data/Téléchargements`, les fichiers passés en argument, le dossier courant.
- Il ne voit pas : `/data/beretos`, le profil Firefox, les dossiers des applis, `/root`, `/home`, `/atelier`, les conteneurs, les processus du système. `/tmp` est privé.
- Un programme placé dans un dossier protégé n'est pas lancé (code 126).
- Limites : le réseau n'est pas filtré (le programme peut joindre Internet et les services locaux) ; il partage le bureau Wayland et le presse-papiers ; le reste du système en lecture seule pour tous reste lisible. Lancé sans être root, il n'y a aucun isolement de fichiers.
