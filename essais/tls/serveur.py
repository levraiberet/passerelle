#!/usr/bin/env python3
# Serveur d'essai local (127.0.0.1 seulement) pour essais/web.c. Usage : python3 serveur.py <dossier des certificats>
# Ports : 47430 http, 47431 https bon certificat, 47432 mauvais nom, 47433 expire, 47434 autosigne.
import base64, http.server, os, ssl, sys, threading

recu = {}  # requetes HTTP arrivees, par port : un certificat refuse ne doit rien envoyer

class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def reponse(self, code, corps=b"", entetes=()):
        self.send_response_only(code)
        for k, v in entetes:
            self.send_header(k, v)
        if not any(k == "Transfer-Encoding" for k, _ in entetes):
            self.send_header("Content-Length", str(len(corps)))
        self.send_header("Connection", "close")
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(corps)

    def do_GET(self):
        port = self.server.server_address[1]
        if self.path == "/compte":
            return self.reponse(200, " ".join(str(recu.get(p, 0)) for p in range(47432, 47435)).encode())
        recu[port] = recu.get(port, 0) + 1
        n = int(self.headers.get("Content-Length") or 0)
        corps = self.rfile.read(n) if n else b""
        if self.path == "/ok":
            self.reponse(200, b"bonjour", [("Content-Type", "text/plain"), ("X-Essai", "oui")])
        elif self.path == "/morceaux":
            self.reponse(200, b"5\r\nun et\r\n6\r\n deux\n\r\n0\r\n\r\n", [("Transfer-Encoding", "chunked")])
        elif self.path == "/redirige":
            self.reponse(302, b"", [("Location", "/ok")])
        elif self.path == "/bas":  # https vers http : ne doit pas etre suivi sans permission
            self.reponse(302, b"", [("Location", "http://127.0.0.1:47430/ok")])
        elif self.path == "/poste":
            self.reponse(200, self.command.encode() + b" " + self.headers.get("Content-Type", "-").encode() + b" " + corps)
        elif self.path == "/pose":
            self.reponse(200, b"", [("Set-Cookie", "a=1; Path=/"), ("Set-Cookie", "b=2; Path=/")])
        elif self.path == "/voit":
            self.reponse(200, ("cookies " + self.headers.get("Cookie", "aucun")).encode())
        elif self.path == "/secret":
            if self.headers.get("Authorization") == "Basic " + base64.b64encode(b"moi:mot").decode():
                self.reponse(200, b"entre")
            else:
                self.reponse(401, b"non", [("WWW-Authenticate", 'Basic realm="essai"')])
        elif self.path == "/gros":
            self.reponse(200, bytes(i % 251 for i in range(300000)))
        elif self.path == "/coupe":  # annonce 100 octets, en envoie 3
            self.send_response_only(200)
            self.send_header("Content-Length", "100")
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(b"abc")
            self.close_connection = True
        else:
            self.reponse(404, b"absent")

    do_POST = do_PUT = do_HEAD = do_GET

class Serveur(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        pass  # poignees de main refusees : attendues

def lance(port, cert=None):
    s = Serveur(("127.0.0.1", port), H)
    if cert:
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        c.load_cert_chain(os.path.join(dossier, cert + ".pem"), os.path.join(dossier, cert + ".cle"))
        s.socket = c.wrap_socket(s.socket, server_side=True, do_handshake_on_connect=False)
    threading.Thread(target=s.serve_forever, daemon=True).start()

dossier = sys.argv[1]
lance(47430)
for i, nom in enumerate(["bon", "nom", "expire", "seul"]):
    lance(47431 + i, nom)
print("pret", flush=True)
threading.Event().wait(float(sys.argv[2]) if len(sys.argv) > 2 else None)
