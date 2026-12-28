// smartclock-dashboard: the web page that manages every Smart Clock in the house, on the
// home server (ZimaOS: a custom app, network "host"; see dashboard/LISEZMOI.md).
//
//	smartclock-dashboard [-data DIR] [-addr :8780]
//
// Clocks pair themselves (the clock's Appareil screen shows a code to type in here), each with
// its own key that signs every request both ways. Updates are packages built on the PC
// (tools/mkupdate.sh) and uploaded here; clocks ask for them themselves. Answers the clocks'
// discovery broadcast on UDP 8781.
//
// Everything is kept in DIR/state.json and DIR/packages/. The page also updates this program
// (site.go).
package main

import (
	"archive/tar"
	"bytes"
	"compress/gzip"
	"context"
	"crypto/rand"
	"crypto/sha256"
	"embed"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"io/fs"
	"log"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"sync"
	"time"

	"golang.org/x/crypto/bcrypt"

	"smartclock-dashboard/internal/proto"
)

//go:embed web
var webFS embed.FS

var dataDir string

type event struct {
	Time    time.Time `json:"time"`
	Kind    string    `json:"kind"`
	Version string    `json:"version,omitempty"`
	Message string    `json:"message,omitempty"`
}

type clock struct {
	Serial   string    `json:"serial"`
	Name     string    `json:"name"`
	Room     string    `json:"room"`
	Key      string    `json:"key"` // base64; never sent to the web page
	Model    string    `json:"model"`
	Version  string    `json:"version"`
	IP       string    `json:"ip"`
	Port     int       `json:"port"`
	LastSeen time.Time `json:"last_seen"`
	PairedAt time.Time `json:"paired_at"`
	Events   []event   `json:"events"`
}

func (c *clock) key() []byte {
	k, _ := base64.StdEncoding.DecodeString(c.Key)
	return k
}

func (c *clock) addEvent(kind, ver, msg string) {
	c.Events = append([]event{{time.Now(), kind, ver, msg}}, c.Events...)
	if len(c.Events) > 60 {
		c.Events = c.Events[:60]
	}
}

type pkg struct {
	Version  string    `json:"version"`
	Notes    string    `json:"notes"`
	Built    string    `json:"built"`
	SHA256   string    `json:"sha256"`
	Size     int64     `json:"size"`
	Files    int       `json:"files"`
	Uploaded time.Time `json:"uploaded"`
	Target   string    `json:"target"`  // all, some, none
	Serials  []string  `json:"serials"` // for "some"
	Sim      int       `json:"sim"`     // proto.Manifest's
}

type store struct {
	AdminHash string            `json:"admin_hash"`
	Clocks    map[string]*clock `json:"clocks"`
	Packages  []*pkg            `json:"packages"`
	// web sessions, by the SHA-256 of their cookie (the cookie itself is never stored), so a
	// restart of the app doesn't log the page out
	Sessions map[string]time.Time `json:"sessions,omitempty"`
	Widget   widgetConf           `json:"widget"` // the iPhone widget (widget.go)
}

var (
	mu sync.Mutex
	st = store{Clocks: map[string]*clock{}}
)

func load() {
	b, err := os.ReadFile(filepath.Join(dataDir, "state.json"))
	if err == nil {
		if err := json.Unmarshal(b, &st); err != nil {
			log.Fatalf("state.json: %v", err)
		}
	}
	if st.Clocks == nil {
		st.Clocks = map[string]*clock{}
	}
	if st.Sessions == nil {
		st.Sessions = map[string]time.Time{}
	}
}

// save, with mu held
func save() {
	b, _ := json.MarshalIndent(&st, "", "  ")
	tmp := filepath.Join(dataDir, "state.json.new")
	if err := os.WriteFile(tmp, b, 0600); err != nil {
		log.Printf("save: %v", err)
		return
	}
	os.Rename(tmp, filepath.Join(dataDir, "state.json"))
}

// ---- pairing requests (in memory: a clock asks again if the dashboard restarted) ---------

type pairReq struct {
	ID       string    `json:"id"`
	Serial   string    `json:"serial"`
	Model    string    `json:"model"`
	Version  string    `json:"version"`
	IP       string    `json:"ip"`
	Port     int       `json:"port"`
	Created  time.Time `json:"created"`
	State    string    `json:"state"` // pending, accepted, refused
	Name     string    `json:"name"`
	Known    bool      `json:"known"` // already paired before (a reflashed clock)
	key      string
	codeMAC  string
	attempts int
}

var pending = map[string]*pairReq{}

func randHex(n int) string {
	b := make([]byte, n)
	rand.Read(b)
	return hex.EncodeToString(b)
}

func expirePending() {
	for id, r := range pending {
		if time.Since(r.Created) > 10*time.Minute {
			delete(pending, id)
		}
	}
}

// ---- web sessions -------------------------------------------------------------------------

func sessionKey(cookie string) string {
	sum := sha256.Sum256([]byte("session:" + cookie))
	return hex.EncodeToString(sum[:])
}

func loggedIn(r *http.Request) bool {
	c, err := r.Cookie("sc_session")
	if err != nil {
		return false
	}
	mu.Lock()
	defer mu.Unlock()
	exp, ok := st.Sessions[sessionKey(c.Value)]
	return ok && time.Now().Before(exp)
}

func newSession(w http.ResponseWriter) {
	id := randHex(32)
	mu.Lock()
	for k, exp := range st.Sessions {
		if time.Now().After(exp) {
			delete(st.Sessions, k)
		}
	}
	st.Sessions[sessionKey(id)] = time.Now().Add(30 * 24 * time.Hour)
	save()
	mu.Unlock()
	http.SetCookie(w, &http.Cookie{Name: "sc_session", Value: id, Path: "/", HttpOnly: true,
		SameSite: http.SameSiteStrictMode, MaxAge: 30 * 24 * 3600})
}

// ---- helpers ------------------------------------------------------------------------------

func writeJSON(w http.ResponseWriter, v any) {
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(v)
}

func fail(w http.ResponseWriter, code int, msg string) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(code)
	json.NewEncoder(w).Encode(map[string]string{"error": msg})
}

func readBody(r *http.Request, max int64) ([]byte, error) {
	b, err := io.ReadAll(io.LimitReader(r.Body, max+1))
	if err != nil {
		return nil, err
	}
	if int64(len(b)) > max {
		return nil, errors.New("trop gros")
	}
	return b, nil
}

func remoteIP(r *http.Request) string {
	h, _, _ := net.SplitHostPort(r.RemoteAddr)
	return h
}

// the clock behind a signed request from it
func signedClock(r *http.Request, body []byte) (*clock, error) {
	mu.Lock()
	c := st.Clocks[r.Header.Get("X-Clock-Serial")]
	mu.Unlock()
	if c == nil {
		return nil, errors.New("horloge inconnue")
	}
	if err := proto.Verify(r, c.key(), body); err != nil {
		return nil, err
	}
	return c, nil
}

// agent calls a clock's agent, signed with its key
func agent(c *clock, method, pathQuery string, body []byte, timeout time.Duration) (*http.Response, error) {
	return agentFor(context.Background(), c, method, pathQuery, body, timeout)
}

// agentFor gives up when ctx does (the page that asked is closed)
func agentFor(ctx context.Context, c *clock, method, pathQuery string, body []byte, timeout time.Duration) (*http.Response, error) {
	mu.Lock()
	url := fmt.Sprintf("http://%s:%d%s", c.IP, c.Port, pathQuery)
	serial, key := c.Serial, c.key()
	mu.Unlock()
	req, err := http.NewRequestWithContext(ctx, method, url, bytes.NewReader(body))
	if err != nil {
		return nil, err
	}
	if body != nil {
		req.Header.Set("Content-Type", "application/json")
	}
	proto.SignRequest(req, serial, key, body)
	return (&http.Client{Timeout: timeout}).Do(req)
}

// ---- the clocks' API ------------------------------------------------------------------------

var serialRe = regexp.MustCompile(`^SC1-[0-9A-Z]{4}-[0-9A-Z]{4}$`)

func clockPair(w http.ResponseWriter, r *http.Request) {
	body, err := readBody(r, 8<<10)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	var in struct {
		Serial, Model, Version, IP, Key string
		Port                            int
		CodeMAC                         string `json:"code_mac"`
	}
	if json.Unmarshal(body, &in) != nil || !serialRe.MatchString(in.Serial) || in.CodeMAC == "" {
		fail(w, 400, "demande invalide")
		return
	}
	if k, err := base64.StdEncoding.DecodeString(in.Key); err != nil || len(k) != proto.KeyLen {
		fail(w, 400, "clé invalide")
		return
	}
	if in.IP == "" {
		in.IP = remoteIP(r)
	}
	if in.Port == 0 {
		in.Port = proto.AgentPort
	}
	mu.Lock()
	defer mu.Unlock()
	expirePending()
	for id, p := range pending { // one request per clock: the newest
		if p.Serial == in.Serial {
			delete(pending, id)
		}
	}
	if len(pending) >= 10 {
		fail(w, 429, "trop de demandes en attente")
		return
	}
	req := &pairReq{ID: randHex(12), Serial: in.Serial, Model: in.Model, Version: in.Version,
		IP: in.IP, Port: in.Port, Created: time.Now(), State: "pending", key: in.Key, codeMAC: in.CodeMAC}
	if c := st.Clocks[in.Serial]; c != nil {
		req.Known, req.Name = true, c.Name
	}
	pending[req.ID] = req
	log.Printf("pairing request from %s (%s)", in.Serial, in.IP)
	writeJSON(w, map[string]string{"id": req.ID})
}

func clockPairStatus(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	defer mu.Unlock()
	p := pending[r.PathValue("id")]
	if p == nil {
		writeJSON(w, map[string]string{"state": "expired"})
		return
	}
	writeJSON(w, map[string]string{"state": p.State, "name": p.Name})
}

func clockHello(w http.ResponseWriter, r *http.Request) {
	body, _ := readBody(r, 8<<10)
	c, err := signedClock(r, body)
	if err != nil {
		fail(w, 401, err.Error())
		return
	}
	var in struct {
		Version, IP, Model string
		Port               int
	}
	json.Unmarshal(body, &in)
	mu.Lock()
	if in.IP == "" {
		in.IP = remoteIP(r)
	}
	if c.Version != in.Version && c.Version != "" {
		c.addEvent("version", in.Version, "démarrée en "+in.Version)
	}
	c.Version, c.IP, c.LastSeen = in.Version, in.IP, time.Now()
	if in.Port != 0 {
		c.Port = in.Port
	}
	if in.Model != "" {
		c.Model = in.Model
	}
	name := c.Name
	save()
	mu.Unlock()
	writeJSON(w, map[string]string{"name": name})
}

// the newest package meant for this clock, newer than what it runs
func bestPackage(c *clock, current string) *pkg {
	var best *pkg
	for _, p := range st.Packages {
		meant := p.Target == "all"
		if p.Target == "some" {
			for _, s := range p.Serials {
				meant = meant || s == c.Serial
			}
		}
		if !meant || proto.CompareVersions(p.Version, current) <= 0 {
			continue
		}
		if best == nil || proto.CompareVersions(p.Version, best.Version) > 0 {
			best = p
		}
	}
	return best
}

func clockUpdate(w http.ResponseWriter, r *http.Request) {
	c, err := signedClock(r, nil)
	if err != nil {
		fail(w, 401, err.Error())
		return
	}
	mu.Lock()
	defer mu.Unlock()
	cur := r.URL.Query().Get("version")
	c.LastSeen = time.Now()
	if cur != "" {
		c.Version = cur
	}
	c.addEvent("check", cur, "a cherché une mise à jour")
	p := bestPackage(c, cur)
	save()
	if p == nil {
		writeJSON(w, map[string]any{"available": false})
		return
	}
	writeJSON(w, map[string]any{"available": true, "version": p.Version, "notes": p.Notes,
		"size": p.Size, "sha256": p.SHA256})
}

func clockPackage(w http.ResponseWriter, r *http.Request) {
	c, err := signedClock(r, nil)
	if err != nil {
		fail(w, 401, err.Error())
		return
	}
	ver := r.PathValue("version")
	mu.Lock()
	var p *pkg
	for _, x := range st.Packages {
		if x.Version == ver {
			p = x
		}
	}
	key := c.key()
	mu.Unlock()
	if p == nil {
		fail(w, 404, "version inconnue")
		return
	}
	f, err := os.Open(filepath.Join(dataDir, "packages", p.Version+".tar.gz"))
	if err != nil {
		fail(w, 404, "paquet introuvable")
		return
	}
	defer f.Close()
	w.Header().Set("Content-Type", "application/gzip")
	w.Header().Set("X-Package-Mac", proto.PackageMAC(key, p.Version, p.SHA256))
	w.Header().Set("Content-Length", fmt.Sprint(p.Size))
	io.Copy(w, f)
}

func clockReport(w http.ResponseWriter, r *http.Request) {
	body, _ := readBody(r, 16<<10)
	c, err := signedClock(r, body)
	if err != nil {
		fail(w, 401, err.Error())
		return
	}
	var in struct{ Event, Version, Message, Current string }
	json.Unmarshal(body, &in)
	mu.Lock()
	c.addEvent(in.Event, in.Version, in.Message)
	if in.Current != "" {
		c.Version = in.Current
	}
	c.LastSeen = time.Now()
	save()
	mu.Unlock()
	log.Printf("%s: %s %s %s", c.Serial, in.Event, in.Version, in.Message)
	writeJSON(w, map[string]bool{"ok": true})
}

func clockUnpaired(w http.ResponseWriter, r *http.Request) {
	body, _ := readBody(r, 8<<10)
	c, err := signedClock(r, body)
	if err != nil {
		fail(w, 401, err.Error())
		return
	}
	mu.Lock()
	c.addEvent("unpaired", "", "dissociée depuis l'horloge")
	c.Key = ""
	save()
	mu.Unlock()
	writeJSON(w, map[string]bool{"ok": true})
}

// ---- the web page's API ------------------------------------------------------------------

func apiMe(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	setup := st.AdminHash == ""
	mu.Unlock()
	writeJSON(w, map[string]any{"setup_needed": setup, "logged_in": loggedIn(r), "version": version, "boot": bootID})
}

func apiSetup(w http.ResponseWriter, r *http.Request) {
	var in struct{ Password string }
	json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&in)
	if len(in.Password) < 6 {
		fail(w, 400, "6 caractères au moins")
		return
	}
	mu.Lock()
	if st.AdminHash != "" {
		mu.Unlock()
		fail(w, 403, "déjà configuré")
		return
	}
	h, _ := bcrypt.GenerateFromPassword([]byte(in.Password), bcrypt.DefaultCost)
	st.AdminHash = string(h)
	save()
	mu.Unlock()
	newSession(w)
	writeJSON(w, map[string]bool{"ok": true})
}

var loginFails = map[string][]time.Time{}

func apiLogin(w http.ResponseWriter, r *http.Request) {
	var in struct{ Password string }
	json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&in)
	ip := remoteIP(r)
	mu.Lock()
	var recent []time.Time
	for _, t := range loginFails[ip] {
		if time.Since(t) < 10*time.Minute {
			recent = append(recent, t)
		}
	}
	loginFails[ip] = recent
	hash := st.AdminHash
	mu.Unlock()
	if len(recent) >= 8 {
		fail(w, 429, "trop d'essais : attends 10 minutes")
		return
	}
	if bcrypt.CompareHashAndPassword([]byte(hash), []byte(in.Password)) != nil {
		mu.Lock()
		loginFails[ip] = append(loginFails[ip], time.Now())
		mu.Unlock()
		fail(w, 401, "mot de passe incorrect")
		return
	}
	newSession(w)
	writeJSON(w, map[string]bool{"ok": true})
}

func apiLogout(w http.ResponseWriter, r *http.Request) {
	if c, err := r.Cookie("sc_session"); err == nil {
		mu.Lock()
		delete(st.Sessions, sessionKey(c.Value))
		save()
		mu.Unlock()
	}
	http.SetCookie(w, &http.Cookie{Name: "sc_session", Value: "", Path: "/", MaxAge: -1})
	writeJSON(w, map[string]bool{"ok": true})
}

func apiPassword(w http.ResponseWriter, r *http.Request) {
	var in struct{ Old, New string }
	json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&in)
	mu.Lock()
	defer mu.Unlock()
	if bcrypt.CompareHashAndPassword([]byte(st.AdminHash), []byte(in.Old)) != nil {
		fail(w, 401, "ancien mot de passe incorrect")
		return
	}
	if len(in.New) < 6 {
		fail(w, 400, "6 caractères au moins")
		return
	}
	h, _ := bcrypt.GenerateFromPassword([]byte(in.New), bcrypt.DefaultCost)
	st.AdminHash = string(h)
	// a new password logs out every other page; this one keeps its session
	keep := ""
	if c, err := r.Cookie("sc_session"); err == nil {
		keep = sessionKey(c.Value)
	}
	for k := range st.Sessions {
		if k != keep {
			delete(st.Sessions, k)
		}
	}
	save()
	writeJSON(w, map[string]bool{"ok": true})
}

type clockView struct {
	Serial   string    `json:"serial"`
	Name     string    `json:"name"`
	Room     string    `json:"room"`
	Model    string    `json:"model"`
	Version  string    `json:"version"`
	IP       string    `json:"ip"`
	LastSeen time.Time `json:"last_seen"`
	PairedAt time.Time `json:"paired_at"`
	Paired   bool      `json:"paired"`
	Events   []event   `json:"events"`
	Update   string    `json:"update"` // a newer version meant for it, if any
}

func view(c *clock) clockView {
	v := clockView{c.Serial, c.Name, c.Room, c.Model, c.Version, c.IP, c.LastSeen, c.PairedAt,
		c.Key != "", c.Events, ""}
	if p := bestPackage(c, c.Version); p != nil {
		v.Update = p.Version
	}
	return v
}

func apiClocks(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	defer mu.Unlock()
	out := []clockView{}
	for _, c := range st.Clocks {
		out = append(out, view(c))
	}
	sort.Slice(out, func(i, j int) bool {
		if out[i].Name != out[j].Name {
			return out[i].Name < out[j].Name
		}
		return out[i].Serial < out[j].Serial
	})
	writeJSON(w, out)
}

func getClock(w http.ResponseWriter, r *http.Request) *clock {
	mu.Lock()
	c := st.Clocks[r.PathValue("serial")]
	mu.Unlock()
	if c == nil {
		fail(w, 404, "horloge inconnue")
		return nil
	}
	if c.Key == "" {
		fail(w, 409, "horloge dissociée : associe-la de nouveau depuis ses Réglages, Appareil")
		return nil
	}
	return c
}

func apiClockPatch(w http.ResponseWriter, r *http.Request) {
	var in struct{ Name, Room *string }
	json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&in)
	mu.Lock()
	c := st.Clocks[r.PathValue("serial")]
	if c == nil {
		mu.Unlock()
		fail(w, 404, "horloge inconnue")
		return
	}
	if in.Name != nil {
		c.Name = strings.TrimSpace(*in.Name)
	}
	if in.Room != nil {
		c.Room = strings.TrimSpace(*in.Room)
	}
	name, paired := c.Name, c.Key != ""
	save()
	mu.Unlock()
	if paired && in.Name != nil { // the clock shows its name on its Appareil screen
		b, _ := json.Marshal(map[string]string{"name": name})
		if resp, err := agent(c, "POST", "/rename", b, 5*time.Second); err == nil {
			resp.Body.Close()
		}
	}
	writeJSON(w, map[string]bool{"ok": true})
}

func apiClockDelete(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	c := st.Clocks[r.PathValue("serial")]
	mu.Unlock()
	if c == nil {
		fail(w, 404, "horloge inconnue")
		return
	}
	if c.Key != "" {
		if resp, err := agent(c, "POST", "/unpair", []byte("{}"), 5*time.Second); err == nil {
			resp.Body.Close()
		}
	}
	mu.Lock()
	delete(st.Clocks, c.Serial)
	save()
	mu.Unlock()
	writeJSON(w, map[string]bool{"ok": true})
}

// /api/clocks/{serial}/agent/...: the page talks to a clock through here (signed)
func apiAgentProxy(w http.ResponseWriter, r *http.Request) {
	c := getClock(w, r)
	if c == nil {
		return
	}
	body, err := readBody(r, 48<<20)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	path := "/" + r.PathValue("path")
	if r.URL.RawQuery != "" {
		path += "?" + r.URL.RawQuery
	}
	if len(body) == 0 {
		body = nil
	}
	ctx := context.Background() // what a page has asked of a clock is done, even if it's closed
	if r.Method == "GET" {
		ctx = r.Context()
	}
	resp, err := agentFor(ctx, c, r.Method, path, body, 30*time.Second)
	if err != nil {
		fail(w, 502, "horloge injoignable")
		return
	}
	defer resp.Body.Close()
	if resp.StatusCode == 200 {
		mu.Lock()
		c.LastSeen = time.Now()
		mu.Unlock()
	}
	w.Header().Set("Content-Type", resp.Header.Get("Content-Type"))
	for _, h := range []string{"X-Picture", "X-Sound"} { // the live screen's, the microphones'
		if v := resp.Header.Get(h); v != "" {
			w.Header().Set(h, v)
		}
	}
	if resp.StatusCode != 200 {
		msg, _ := io.ReadAll(io.LimitReader(resp.Body, 4096))
		fail(w, resp.StatusCode, strings.TrimSpace(string(msg)))
		return
	}
	io.Copy(w, resp.Body)
}

func apiPending(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	defer mu.Unlock()
	expirePending()
	out := []*pairReq{}
	for _, p := range pending {
		if p.State == "pending" {
			out = append(out, p)
		}
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Created.Before(out[j].Created) })
	writeJSON(w, out)
}

func apiPendingAccept(w http.ResponseWriter, r *http.Request) {
	var in struct{ Code, Name, Room string }
	json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&in)
	mu.Lock()
	defer mu.Unlock()
	p := pending[r.PathValue("id")]
	if p == nil || p.State != "pending" {
		fail(w, 404, "demande expirée : relance l'association sur l'horloge")
		return
	}
	key, _ := base64.StdEncoding.DecodeString(p.key)
	code := strings.ReplaceAll(strings.TrimSpace(in.Code), " ", "")
	if proto.CodeMAC(key, code) != p.codeMAC {
		p.attempts++
		if p.attempts >= 5 {
			p.State = "refused"
			fail(w, 403, "code faux 5 fois : demande annulée")
			return
		}
		fail(w, 403, "code incorrect")
		return
	}
	c := st.Clocks[p.Serial]
	if c == nil {
		c = &clock{Serial: p.Serial}
		st.Clocks[p.Serial] = c
	}
	if n := strings.TrimSpace(in.Name); n != "" {
		c.Name = n
	}
	if c.Name == "" {
		c.Name = "Smart Clock " + p.Serial[len(p.Serial)-4:]
	}
	if rm := strings.TrimSpace(in.Room); rm != "" {
		c.Room = rm
	}
	c.Key, c.Model, c.Version, c.IP, c.Port = p.key, p.Model, p.Version, p.IP, p.Port
	c.PairedAt, c.LastSeen = time.Now(), time.Now()
	c.addEvent("paired", p.Version, "associée")
	p.State, p.Name = "accepted", c.Name
	save()
	log.Printf("paired %s as %q", c.Serial, c.Name)
	writeJSON(w, view(c))
}

func apiPendingRefuse(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	defer mu.Unlock()
	if p := pending[r.PathValue("id")]; p != nil {
		p.State = "refused"
	}
	writeJSON(w, map[string]bool{"ok": true})
}

// ---- packages -----------------------------------------------------------------------------

func readManifest(data []byte) (proto.Manifest, error) {
	var m proto.Manifest
	gz, err := gzip.NewReader(bytes.NewReader(data))
	if err != nil {
		return m, errors.New("ce n'est pas un paquet .tar.gz")
	}
	tr := tar.NewReader(gz)
	site := false
	for {
		h, err := tr.Next()
		if err != nil {
			break
		}
		site = site || strings.HasPrefix(filepath.Base(h.Name), siteName)
		if strings.TrimPrefix(h.Name, "./") == "manifest.json" {
			b, _ := io.ReadAll(io.LimitReader(tr, 1<<20))
			if err := json.Unmarshal(b, &m); err != nil {
				return m, err
			}
		}
	}
	if m.Version == "" && site {
		return m, errors.New("c'est une mise à jour du site : dépose-la dans l'onglet Site")
	}
	if m.Version == "" {
		return m, errors.New("pas de manifest.json : fais le paquet avec tools/mkupdate.sh")
	}
	for _, f := range m.Files {
		if !proto.Allowed(f) {
			return m, fmt.Errorf("fichier interdit : %s", f)
		}
	}
	return m, nil
}

var versionRe = regexp.MustCompile(`^[0-9][0-9A-Za-z.\-]{0,40}$`)

func apiPackageUpload(w http.ResponseWriter, r *http.Request) {
	data, err := readBody(r, 256<<20)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	m, err := readManifest(data)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	if !versionRe.MatchString(m.Version) {
		fail(w, 400, "version invalide")
		return
	}
	sum := sha256.Sum256(data)
	os.MkdirAll(filepath.Join(dataDir, "packages"), 0755)
	if err := os.WriteFile(filepath.Join(dataDir, "packages", m.Version+".tar.gz"), data, 0644); err != nil {
		fail(w, 500, err.Error())
		return
	}
	notes := m.Notes
	if n := strings.TrimSpace(r.URL.Query().Get("notes")); n != "" {
		notes = n
	}
	mu.Lock()
	var kept []*pkg
	for _, p := range st.Packages {
		if p.Version != m.Version {
			kept = append(kept, p)
		}
	}
	p := &pkg{Version: m.Version, Notes: notes, Built: m.Built, SHA256: hex.EncodeToString(sum[:]),
		Size: int64(len(data)), Files: len(m.Files), Uploaded: time.Now(), Target: "all", Sim: m.Sim}
	st.Packages = append(kept, p)
	save()
	mu.Unlock()
	log.Printf("package %s uploaded (%d bytes)", m.Version, len(data))
	writeJSON(w, p)
}

func apiPackages(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	defer mu.Unlock()
	out := append([]*pkg{}, st.Packages...)
	sort.Slice(out, func(i, j int) bool { return proto.CompareVersions(out[i].Version, out[j].Version) > 0 })
	writeJSON(w, out)
}

func apiPackagePatch(w http.ResponseWriter, r *http.Request) {
	var in struct {
		Target  *string
		Serials []string
		Notes   *string
	}
	json.NewDecoder(io.LimitReader(r.Body, 16<<10)).Decode(&in)
	mu.Lock()
	defer mu.Unlock()
	for _, p := range st.Packages {
		if p.Version == r.PathValue("version") {
			if in.Target != nil {
				switch *in.Target {
				case "all", "some", "none":
					p.Target = *in.Target
				}
			}
			if in.Serials != nil {
				p.Serials = in.Serials
			}
			if in.Notes != nil {
				p.Notes = *in.Notes
			}
			save()
			writeJSON(w, p)
			return
		}
	}
	fail(w, 404, "version inconnue")
}

func apiPackageDelete(w http.ResponseWriter, r *http.Request) {
	v := r.PathValue("version")
	mu.Lock()
	defer mu.Unlock()
	var kept []*pkg
	for _, p := range st.Packages {
		if p.Version != v {
			kept = append(kept, p)
		}
	}
	st.Packages = kept
	os.Remove(filepath.Join(dataDir, "packages", v+".tar.gz"))
	save()
	writeJSON(w, map[string]bool{"ok": true})
}

// What the simulator (web/sim.js) needs of a package, as a tar: the clock face made for a
// browser, and the files it reads on a clock (its fonts and settings).
func apiPackageSim(w http.ResponseWriter, r *http.Request) {
	v := r.PathValue("version")
	mu.Lock()
	known := false
	for _, p := range st.Packages {
		known = known || p.Version == v && p.Sim > 0
	}
	mu.Unlock()
	if !known {
		fail(w, 404, "cette version n'a pas de simulateur")
		return
	}
	out, err := simFiles(filepath.Join(dataDir, "packages", v+".tar.gz"))
	if err != nil {
		log.Printf("simulator %s: %v", v, err)
		fail(w, 500, "paquet illisible")
		return
	}
	w.Header().Set("Content-Type", "application/x-tar")
	w.Header().Set("Content-Encoding", "gzip")
	w.Header().Set("Cache-Control", "no-store")
	w.Write(out)
}

func simFiles(path string) ([]byte, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	in, err := gzip.NewReader(f)
	if err != nil {
		return nil, err
	}
	var out bytes.Buffer
	gz, _ := gzip.NewWriterLevel(&out, gzip.BestSpeed)
	tr, tw := tar.NewReader(io.LimitReader(in, 256<<20)), tar.NewWriter(gz)
	for {
		h, err := tr.Next()
		if err == io.EOF {
			break
		}
		if err != nil {
			return nil, err
		}
		name := strings.TrimPrefix(h.Name, "./")
		if h.Typeflag != tar.TypeReg || !strings.HasPrefix(name, "sim/") &&
			!strings.HasPrefix(name, "root/etc/clock/") && !strings.HasPrefix(name, "root/usr/share/") {
			continue
		}
		if err := tw.WriteHeader(&tar.Header{Name: name, Size: h.Size, Mode: 0644}); err != nil {
			return nil, err
		}
		if _, err := io.Copy(tw, tr); err != nil {
			return nil, err
		}
	}
	if err := errors.Join(tw.Close(), gz.Close()); err != nil {
		return nil, err
	}
	return out.Bytes(), nil
}

// a copy of the dashboard's data (keys included: keep it safe)
func apiBackup(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	backup := st
	backup.Sessions = nil // logins stay on this server
	b, _ := json.MarshalIndent(&backup, "", "  ")
	mu.Unlock()
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Content-Disposition", `attachment; filename="smartclock-dashboard-`+time.Now().Format("2006-01-02")+`.json"`)
	w.Write(b)
}

// ---- discovery ----------------------------------------------------------------------------

func discovery(port int) {
	c, err := net.ListenUDP("udp4", &net.UDPAddr{Port: proto.DiscoveryPort})
	if err != nil {
		log.Printf("discovery: %v (clocks need DASHBOARD_URL then)", err)
		return
	}
	buf := make([]byte, 64)
	for {
		n, from, err := c.ReadFromUDP(buf)
		if err != nil {
			continue
		}
		if string(buf[:n]) == proto.DiscoveryAsk {
			c.WriteToUDP([]byte(fmt.Sprintf("%s %d", proto.DiscoveryTell, port)), from)
		}
	}
}

func main() {
	addr := flag.String("addr", fmt.Sprintf(":%d", proto.DashboardPort), "listen address")
	flag.StringVar(&dataDir, "data", "/data", "data folder")
	flag.Parse()
	if err := os.MkdirAll(filepath.Join(dataDir, "packages"), 0755); err != nil {
		log.Fatal(err)
	}
	load()

	_, port, _ := net.SplitHostPort(*addr)
	var p int
	fmt.Sscan(port, &p)
	go discovery(p)
	go widgetLoop()

	mux := http.NewServeMux()
	// the clocks
	mux.HandleFunc("POST /api/clock/pair", clockPair)
	mux.HandleFunc("GET /api/clock/pair/{id}", clockPairStatus)
	mux.HandleFunc("POST /api/clock/hello", clockHello)
	mux.HandleFunc("GET /api/clock/update", clockUpdate)
	mux.HandleFunc("GET /api/clock/package/{version}", clockPackage)
	mux.HandleFunc("POST /api/clock/report", clockReport)
	mux.HandleFunc("POST /api/clock/unpaired", clockUnpaired)
	// the page
	auth := func(h http.HandlerFunc) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			if !loggedIn(r) {
				fail(w, 401, "connexion nécessaire")
				return
			}
			h(w, r)
		}
	}
	mux.HandleFunc("GET /api/me", apiMe)
	mux.HandleFunc("POST /api/setup", apiSetup)
	mux.HandleFunc("POST /api/login", apiLogin)
	mux.HandleFunc("POST /api/logout", apiLogout)
	mux.HandleFunc("POST /api/password", auth(apiPassword))
	mux.HandleFunc("GET /api/clocks", auth(apiClocks))
	mux.HandleFunc("PATCH /api/clocks/{serial}", auth(apiClockPatch))
	mux.HandleFunc("DELETE /api/clocks/{serial}", auth(apiClockDelete))
	mux.HandleFunc("POST /api/clocks/{serial}/wallpaper", auth(apiWallpaperUpload))
	mux.HandleFunc("POST /api/clocks/{serial}/sound", auth(apiSoundUpload))
	mux.HandleFunc("/api/clocks/{serial}/agent/{path...}", auth(apiAgentProxy))
	mux.HandleFunc("GET /api/pending", auth(apiPending))
	mux.HandleFunc("POST /api/pending/{id}/accept", auth(apiPendingAccept))
	mux.HandleFunc("POST /api/pending/{id}/refuse", auth(apiPendingRefuse))
	mux.HandleFunc("GET /api/packages", auth(apiPackages))
	mux.HandleFunc("POST /api/packages", auth(apiPackageUpload))
	mux.HandleFunc("PATCH /api/packages/{version}", auth(apiPackagePatch))
	mux.HandleFunc("DELETE /api/packages/{version}", auth(apiPackageDelete))
	mux.HandleFunc("GET /api/packages/{version}/sim", auth(apiPackageSim))
	mux.HandleFunc("GET /api/backup", auth(apiBackup))
	mux.HandleFunc("GET /api/site", auth(apiSite))
	mux.HandleFunc("POST /api/site", auth(apiSiteUpdate))
	widgetRoutes(mux, auth)
	web, _ := fs.Sub(webFS, "web")
	files := http.FileServer(http.FS(web))
	mux.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Cache-Control", "no-cache") // the page of before, after an update of the site
		files.ServeHTTP(w, r)
	})

	log.Printf("Smart Clock dashboard %s on %s, data in %s", version, *addr, dataDir)
	server = &http.Server{Addr: *addr, Handler: mux, ReadHeaderTimeout: 10 * time.Second}
	if err := server.ListenAndServe(); err != http.ErrServerClosed {
		log.Fatal(err)
	}
	select {} // an update of the site is taking over (become)
}
