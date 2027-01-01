// Fichiers, dossiers, processus, HTTP, HTTPS, cartes reseau et fils, par la bibliotheque standard de Go.
package main

import (
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"net/http/httptest"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
)

func v(n string, e error) { // sans chemin : il change d'une machine a l'autre
	if p, ok := e.(*os.PathError); ok {
		e = p.Err
	} else if p, ok := e.(*os.LinkError); ok {
		e = p.Err
	}
	fmt.Println(n, ":", os.IsNotExist(e), os.IsExist(e), e == nil)
}
func main() {
	if os.Getenv("X") == "ok" {
		b, _ := io.ReadAll(os.Stdin)
		fmt.Print("enfant ", os.Args[1:], " ", strings.ToUpper(string(b)), os.Getenv("X"))
		os.Exit(3)
	}
	d, e := os.MkdirTemp("", "go")
	v("temp", e)
	j := func(s string) string { return filepath.Join(d, s) }
	v("mkdirall", os.MkdirAll(j("a/b/c"), 0o755))
	for i := 0; i < 150; i++ {
		os.WriteFile(j(fmt.Sprintf("a/f%03d.txt", i)), []byte(strings.Repeat("x", i)), 0o644)
	}
	l, e := os.ReadDir(j("a"))
	v("readdir", e)
	t := int64(0)
	for _, x := range l {
		i, _ := x.Info()
		if !x.IsDir() {
			t += i.Size()
		}
	}
	fmt.Println(len(l), t, l[0], l[150])
	r, e := os.OpenRoot(d)
	v("root", e)
	v("sortie", func() error { _, e := r.Open("../x"); return e }())
	v("root mkdir", r.Mkdir("z", 0o755))
	v("root mkdir 2", r.Mkdir("z", 0o755))
	f, e := r.Create("z/q")
	v("root create", e)
	f.WriteString("salut")
	f.Close()
	b, e := r.ReadFile("z/q")
	v("root lire "+string(b), e)
	v("root rename", r.Rename("z/q", "z/r"))
	v("root remove", r.Remove("z/r"))
	v("absent", func() error { _, e := os.Stat(j("rien")); return e }())
	v("rename", os.Rename(j("a/f001.txt"), j("g")))
	v("chmod", os.Chmod(j("g"), 0o444))
	s, e := os.Stat(j("g"))
	v("stat", e)
	fmt.Println(s.Mode(), s.Size())
	os.Chtimes(j("g"), time.Unix(1e9, 0), time.Unix(1e9, 0))
	s, _ = os.Stat(j("g"))
	fmt.Println(s.ModTime().Unix())
	r.Close()
	v("removeall", os.RemoveAll(d))
	v("parti", func() error { _, e := os.Stat(d); return e }())
	x, _ := os.Executable()
	c := exec.Command(x, "un", "deux trois")
	c.Stdin = strings.NewReader("texte ")
	c.Env = append(os.Environ(), "X=ok")
	o, e := c.CombinedOutput()
	fmt.Println(string(o), e)
	n, e := net.Listen("tcp", "127.0.0.1:0")
	v("ecoute", e)
	go http.Serve(n, http.HandlerFunc(func(w http.ResponseWriter, q *http.Request) { b, _ := io.ReadAll(q.Body); w.Write(b) }))
	for i := 0; i < 20; i++ {
		p, e := http.Post("http://"+n.Addr().String(), "text/plain", strings.NewReader(strings.Repeat("y", 100000)))
		if e != nil {
			fmt.Println("http", e)
			break
		}
		b, _ := io.ReadAll(p.Body)
		p.Body.Close()
		if len(b) != 100000 {
			fmt.Println("court", len(b))
		}
	}
	g, _ := os.CreateTemp("", "gros")
	g.Write(make([]byte, 3_000_000))
	g.Close()
	go http.ListenAndServe("127.0.0.1:0", nil)
	n2, _ := net.Listen("tcp", "127.0.0.1:0")
	go http.Serve(n2, http.HandlerFunc(func(w http.ResponseWriter, q *http.Request) { http.ServeFile(w, q, g.Name()) }))
	if p, e := http.Get("http://" + n2.Addr().String() + "/"); e == nil {
		b, e := io.ReadAll(p.Body)
		fmt.Println("fichier servi", len(b), e)
	} else {
		fmt.Println("fichier servi", e)
	}
	os.Remove(g.Name())
	ifs, e := net.Interfaces()
	lo := false
	for _, x := range ifs {
		ad, _ := x.Addrs()
		for _, y := range ad {
			lo = lo || y.String() == "127.0.0.1/8" && x.Flags&net.FlagLoopback != 0
		}
	}
	fmt.Println("cartes", len(ifs) > 0, lo, e)
	ts := httptest.NewTLSServer(http.HandlerFunc(func(w http.ResponseWriter, q *http.Request) { io.WriteString(w, "secret") }))
	log.SetOutput(io.Discard)
	ts.Config.ErrorLog = log.Default()
	_, e = http.Get(ts.URL)
	fmt.Println("autorite inconnue", strings.Contains(fmt.Sprint(e), "x509: certificate signed by unknown authority"))
	if p, e := ts.Client().Get(ts.URL); e == nil {
		b, _ := io.ReadAll(p.Body)
		fmt.Println("autorite donnee", string(b))
	}
	a := time.Now()
	time.Sleep(50 * time.Millisecond)
	fmt.Println("fin", time.Since(a) >= 50*time.Millisecond, time.Since(a) < 500*time.Millisecond)
}
