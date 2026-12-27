// The iPhone widget's side of the dashboard, over a made-up server (/proc and /sys), a made-up
// clock and made-up sites: go test ./cmd/smartclock-dashboard
package main

import (
	"encoding/base64"
	"encoding/json"
	"fmt"
	"net"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
	"time"
)

func put(t *testing.T, path, text string) {
	t.Helper()
	p := filepath.Join(hostRoot, path)
	if err := os.MkdirAll(filepath.Dir(p), 0755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(p, []byte(text), 0644); err != nil {
		t.Fatal(err)
	}
}

// a fresh dashboard, on made-up folders, with its page logged in or not
func setup(t *testing.T) (call func(method, path, body, bearer string, logged bool) *httptest.ResponseRecorder) {
	t.Helper()
	dataDir, hostRoot = t.TempDir(), t.TempDir()
	st = store{Clocks: map[string]*clock{}, Sessions: map[string]time.Time{}}
	seen = map[int]*siteState{}
	cpu.busy, cpu.total, cpu.pct = 0, 0, 0
	mux := http.NewServeMux()
	widgetRoutes(mux, func(h http.HandlerFunc) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			if !loggedIn(r) {
				fail(w, 401, "connexion nécessaire")
				return
			}
			h(w, r)
		}
	})
	login := httptest.NewRecorder()
	newSession(login)
	cookie := login.Result().Cookies()[0]
	return func(method, path, body, bearer string, logged bool) *httptest.ResponseRecorder {
		r := httptest.NewRequest(method, path, strings.NewReader(body))
		if bearer != "" {
			r.Header.Set("Authorization", "Bearer "+bearer)
		}
		if logged {
			r.AddCookie(cookie)
		}
		w := httptest.NewRecorder()
		mux.ServeHTTP(w, r)
		return w
	}
}

func portOf(t *testing.T, s *httptest.Server) int {
	t.Helper()
	_, p, _ := net.SplitHostPort(s.Listener.Addr().String())
	n, err := strconv.Atoi(p)
	if err != nil {
		t.Fatal(err)
	}
	return n
}

func TestServerInfo(t *testing.T) {
	setup(t)
	put(t, "/proc/stat", "cpu  100 0 100 700 100 0 0 0 50 0\ncpu0 1 1 1 1\n")
	put(t, "/proc/meminfo", "MemTotal:       16000000 kB\nMemFree:          100000 kB\nMemAvailable:   12000000 kB\n")
	put(t, "/proc/uptime", "86400.52 100.0")
	put(t, "/sys/class/thermal/thermal_zone0/type", "acpitz")
	put(t, "/sys/class/thermal/thermal_zone0/temp", "27800")
	cpuSample()
	put(t, "/proc/stat", "cpu  125 0 100 775 100 0 0 0 99 0\n") // 25 busy of 100 more
	cpuSample()
	v := nas()
	if v.CPU != 25 || v.MemTotal != 16000000*1024 || v.MemUsed != 4000000*1024 || v.Uptime != 86400 {
		t.Errorf("server: %+v", v)
	}
	if v.DiskTotal == 0 || v.DiskFree == 0 || v.DiskFree > v.DiskTotal {
		t.Errorf("disk: %+v", v)
	}
	if v.Temp != 27.8 {
		t.Errorf("only a zone: %v", v.Temp)
	}
	put(t, "/sys/class/thermal/thermal_zone1/type", "x86_pkg_temp")
	put(t, "/sys/class/thermal/thermal_zone1/temp", "41000")
	if got := temperature(); got != 41 {
		t.Errorf("the processor's zone: %v", got)
	}
	put(t, "/sys/class/hwmon/hwmon0/name", "nvme")
	put(t, "/sys/class/hwmon/hwmon0/temp1_input", "60000")
	put(t, "/sys/class/hwmon/hwmon1/name", "coretemp")
	put(t, "/sys/class/hwmon/hwmon1/temp1_input", "43000")
	if got := temperature(); got != 43 {
		t.Errorf("the processor's sensor: %v", got)
	}
}

func TestNothingToRead(t *testing.T) {
	setup(t)
	cpuSample()
	if v := nas(); v.CPU != 0 || v.Temp != 0 || v.MemTotal != 0 {
		t.Errorf("made up out of nothing: %+v", v)
	}
}

func TestSiteHours(t *testing.T) {
	setup(t)
	now := time.Date(2026, 12, 25, 18, 30, 0, 0, time.UTC)
	noteSite(8100, true, 10, now.Add(-30*time.Hour)) // too old
	noteSite(8100, true, 10, now.Add(-3*time.Hour))
	noteSite(8100, true, 10, now.Add(-2*time.Hour))
	noteSite(8100, false, 0, now.Add(-2*time.Hour))
	noteSite(8100, false, 0, now.Add(-1*time.Hour))
	noteSite(8100, true, 12, now)
	h := siteHours(8100, now)
	if len(h) != 24 || fmt.Sprint(h[19:]) != "[0 1 2 3 1]" || h[0] != 0 {
		t.Errorf("hours: %v", h)
	}
	if n := len(seen[8100].hours); n != 4 {
		t.Errorf("%d hours kept", n)
	}
}

func TestWidget(t *testing.T) {
	call := setup(t)
	page := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { fmt.Fprint(w, "bonjour") }))
	defer page.Close()
	locked := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { http.Redirect(w, r, "/login", 302) }))
	defer locked.Close()
	broken := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { w.WriteHeader(502) }))
	defer broken.Close()
	gone := httptest.NewServer(http.NotFoundHandler())
	gonePort := portOf(t, gone)
	gone.Close()

	// the page's calls need the password
	for _, c := range [][2]string{{"GET", "/api/widget/conf"}, {"POST", "/api/widget/key"}, {"DELETE", "/api/widget/key"},
		{"PUT", "/api/widget/sites"}, {"GET", "/api/widget/scan"}} {
		if w := call(c[0], c[1], "[]", "", false); w.Code != 401 {
			t.Errorf("%s %s without login: %d", c[0], c[1], w.Code)
		}
	}
	// no key made yet: closed, to an empty key too
	for _, k := range []string{"", "x"} {
		if w := call("GET", "/api/widget", "", k, false); w.Code != 401 {
			t.Errorf("no key yet, %q: %d", k, w.Code)
		}
	}
	sites := fmt.Sprintf(`[{"name":" Site ","port":%d},{"name":"Bot","port":%d},{"name":"Panne","port":%d},{"name":"Parti","port":%d}]`,
		portOf(t, page), portOf(t, locked), portOf(t, broken), gonePort)
	if w := call("PUT", "/api/widget/sites", sites, "", true); w.Code != 200 {
		t.Fatalf("sites: %d %s", w.Code, w.Body)
	}
	for _, bad := range []string{`{`, `[{"name":"","port":80}]`, `[{"name":"a","port":0}]`, `[{"name":"a","port":70000}]`,
		`[{"name":"a","port":80},{"name":"b","port":80}]`,
		`[{"name":"a","port":1},{"name":"b","port":2},{"name":"c","port":3},{"name":"d","port":4},{"name":"e","port":5}]`} {
		if w := call("PUT", "/api/widget/sites", bad, "", true); w.Code != 400 {
			t.Errorf("%s: %d", bad, w.Code)
		}
	}
	var made struct{ Key string }
	json.Unmarshal(call("POST", "/api/widget/key", "", "", true).Body.Bytes(), &made)
	if len(made.Key) != 48 {
		t.Fatalf("key %q", made.Key)
	}
	state, _ := os.ReadFile(filepath.Join(dataDir, "state.json"))
	if strings.Contains(string(state), made.Key) || !strings.Contains(string(state), widgetHash(made.Key)) {
		t.Error("state.json must have the key's hash, and not the key")
	}

	// a clock that answers, one that doesn't
	key := base64.StdEncoding.EncodeToString(make([]byte, 32))
	agentSrv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/status" {
			w.WriteHeader(404)
			return
		}
		fmt.Fprint(w, `{"name":"autre","alarm_next":"Sat 07:15","alarm_state":"","alarms":[{"on":true},{"on":false},{"on":true}],
			"brightness":"auto","backlight":140,"volume":40,"temp_c":41.2,"wifi_signal":-54,"wifi_ssid":"secret",
			"media":{"state":"playing","title":"T","artist":"A"},"update":{"state":"none"}}`)
	}))
	defer agentSrv.Close()
	st.Clocks["SC1-AAAA-AAAA"] = &clock{Serial: "SC1-AAAA-AAAA", Name: "Chambre", Key: key, IP: "127.0.0.1", Port: portOf(t, agentSrv)}
	st.Clocks["SC1-BBBB-BBBB"] = &clock{Serial: "SC1-BBBB-BBBB", Name: "Cuisine", Key: key, IP: "127.0.0.1", Port: gonePort,
		LastSeen: time.Unix(1798200000, 0)}

	if w := call("GET", "/api/widget", "", made.Key+"0", false); w.Code != 401 {
		t.Errorf("wrong key: %d", w.Code)
	}
	if w := call("GET", "/api/widget", "", "", true); w.Code != 401 {
		t.Errorf("the page's login isn't the widget's key: %d", w.Code)
	}
	w := call("GET", "/api/widget", "", made.Key, false)
	var got struct {
		At    int64
		Nas   nasView
		Clock widgetClock
		Sites []siteView
	}
	if w.Code != 200 || json.Unmarshal(w.Body.Bytes(), &got) != nil {
		t.Fatalf("widget: %d %s", w.Code, w.Body)
	}
	if strings.Contains(w.Body.String(), "secret") || strings.Contains(w.Body.String(), key) || strings.Contains(w.Body.String(), "SC1-") {
		t.Errorf("says too much: %s", w.Body)
	}
	c := got.Clock
	if !c.Online || c.Name != "Chambre" || c.AlarmNext != "Sat 07:15" || c.AlarmsOn != 2 || c.Volume != 40 || c.Update != "" ||
		c.Media["title"] != "T" || c.Backlight != 140 || c.WifiSignal != -54 {
		t.Errorf("clock: %+v", c)
	}
	up := []bool{}
	for _, s := range got.Sites {
		up = append(up, s.Up)
		if len(s.Hours) != 24 || s.Hours[23] == 0 || s.Up != (s.Ms > 0 && s.Hours[23] == 1) && s.Name != "Panne" {
			t.Errorf("site: %+v", s)
		}
	}
	if fmt.Sprint(up) != "[true true false false]" || got.Sites[0].Name != "Site" {
		t.Errorf("sites: %+v", got.Sites)
	}
	// the other clock, by its name; not there
	json.Unmarshal(call("GET", "/api/widget?clock=cuisine", "", made.Key, false).Body.Bytes(), &got)
	if got.Clock.Name != "Cuisine" || got.Clock.Online || got.Clock.LastSeen != 1798200000 {
		t.Errorf("clock that's off: %+v", got.Clock)
	}

	// the key only reads: nothing else opens with it
	for _, p := range []string{"/api/widget/conf", "/api/widget/scan"} {
		if w := call("GET", p, "", made.Key, false); w.Code != 401 {
			t.Errorf("%s with the widget's key: %d", p, w.Code)
		}
	}
	// a new key ends the old one; cut off, nothing opens
	first := made.Key
	json.Unmarshal(call("POST", "/api/widget/key", "", "", true).Body.Bytes(), &made)
	if call("GET", "/api/widget", "", first, false).Code != 401 || call("GET", "/api/widget", "", made.Key, false).Code != 200 {
		t.Error("the new key must replace the old one")
	}
	call("DELETE", "/api/widget/key", "", "", true)
	if call("GET", "/api/widget", "", made.Key, false).Code != 401 {
		t.Error("cut off, still open")
	}
}

func TestScan(t *testing.T) {
	call := setup(t)
	l, err := net.Listen("tcp", "127.0.0.1:8157")
	if err != nil {
		t.Skip("port 8157 taken")
	}
	s := &http.Server{Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprint(w, "<html><head><title>\n  L&#39;app  &amp; co </title></head>")
	})}
	go s.Serve(l)
	defer s.Close()
	var found []site
	json.Unmarshal(call("GET", "/api/widget/scan", "", "", true).Body.Bytes(), &found)
	ok := false
	for _, f := range found {
		ok = ok || f == site{"L'app & co", 8157}
	}
	if !ok {
		t.Errorf("found %+v", found)
	}
}

// the page fills these two lines in
func TestScriptPlaceholders(t *testing.T) {
	b, err := webFS.ReadFile("web/widget.js")
	if err != nil {
		t.Fatal(err)
	}
	for _, line := range []string{"const ADRESSES = [];", `const CLE = "";`} {
		if strings.Count(string(b), line) != 1 {
			t.Errorf("widget.js: %s", line)
		}
	}
}
