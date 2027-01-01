// Echanges entre la passerelle (http.c) et passerelle-tls (aide.c), par des paires SOCK_SEQPACKET.
// Controle (descripteur 3 du programme TLS) : une TlsDemande avec deux descripteurs, la prise du serveur puis
// le bout de la paire de la connexion. Sur celle-ci : une TlsReponse, puis des donnees. Vers la passerelle,
// chaque message commence par sa nature ; vers le serveur, ce sont les octets seuls.
#include <stdint.h>

enum { TLS_BLOC = 16384 };
// bits d'erreur de certificat : les memes que SECURITY_FLAG_IGNORE_*
enum { BAD_CA = 0x100, BAD_USAGE = 0x200, BAD_CN = 0x1000, BAD_DATE = 0x2000 };
enum { TLS_OK, TLS_CERTIFICAT, TLS_CANAL, TLS_DELAI };
enum { TLS_DONNEES = 'D', TLS_FIN = 'F', TLS_ERREUR = 'E' };
typedef struct { uint32_t ignore; int32_t delai; char hote[256]; } TlsDemande; // delai en ms, <= 0 : sans limite
typedef struct { int32_t etat; uint32_t certificat; } TlsReponse;
// Verification de certificats sans connexion (certificats.c) : ignore vaut CERT_VERIFIER et la « prise » est un fichier en
// memoire : une CertDemande, puis n fois une longueur et un DER, celui a verifier d'abord. Avec un nom d'hote, seul le nom est
// compare. Reponse : une TlsReponse (certificat : bits CERT_TRUST_*), la chaine construite remplacant le contenu du fichier.
enum { CERT_MAX = 64, CERT_VERIFIER = 0x40000000, CERT_TOUS = 0x20000000, CERT_INCONNU = 0x10000000 };
typedef struct { int64_t quand; uint32_t usages, n; } CertDemande; // usages : bits serveur, client, code, courrier, horodatage
