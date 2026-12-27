// The iPhone widget (web/widget.js, run by the Scriptable app): what it shows, in one answer:
// this server (disk, memory, processor, temperature), a clock, and whether the sites that run
// on this server answer.
//
// It has a key of its own, made on the page (Réglages), that opens GET /api/widget and nothing
// else: a phone that's lost can't drive a clock. Only the key's SHA-256 is kept.
package main

import (
	"context"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"html"
	"io"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"
)

type site struct {
	Name string `json:"name"`
	Port int    `json:"port"`
}

// kept in state.json
type widgetConf struct {
	KeyHash string `json:"key_hash,omitempty"`
	Sites   []site `json:"sites,omitempty"`
}

const maxSites = 4 // what the widget has room for

// where /proc and /sys are: the server's own, even from the container (the tests make one up)
var hostRoot = os.Getenv("DASH_ROOT")

func hostFile(path string) string {
	b, _ := os.ReadFile(hostRoot + path)
	return strings.TrimSpace(string(b))
}

// ---- this server ----------------------------------------------------------------------------

type nasView struct {
	DiskTotal uint64  `json:"disk_total"`
	DiskFree  uint64  `json:"disk_free"`
	MemTotal  uint64  `json:"mem_total"`
	MemUsed   uint64  `json:"mem_used"`
	CPU       int     `json:"cpu"`  // %, over the last few seconds
	Temp      float64 `json:"temp"` // °C, 0 when the server doesn't say
	Uptime    int64   `json:"uptime_s"`
}

// busy and total time of the processor since the start, from /proc/stat
func cpuTimes() (busy, total uint64) {
	line, _, _ := strings.Cut(hostFile("/proc/stat"), "\n")
	f := strings.Fields(line)
	if len(f) < 5 || f[0] != "cpu" {
		return 0, 0
	}
	for i, s := range f[1:] {
		if i >= 8 { // guest time is already in user time
			break
		}
		n, _ := strconv.ParseUint(s, 10, 64)
		total += n
		if i != 3 && i != 4 { // idle, iowait
			busy += n
		}
	}
	return busy, total
}

var cpu struct {
	sync.Mutex
	busy, total uint64
	pct         int
}

func cpuSample() {
	busy, total := cpuTimes()
	cpu.Lock()
	defer cpu.Unlock()
	if total > cpu.total && busy >= cpu.busy {
		cpu.pct = int((100*(busy-cpu.busy) + (total-cpu.total)/2) / (total - cpu.total))
	}
	cpu.busy, cpu.total = busy, total
}

// memory, bytes, from /proc/meminfo: used is what programs can't get
func memory() (total, used uint64) {
	kb := map[string]uint64{}
	for _, line := range strings.Split(hostFile("/proc/meminfo"), "\n") {
		if f := strings.Fields(line); len(f) >= 2 {
			kb[f[0]], _ = strconv.ParseUint(f[1], 10, 64)
		}
	}
	total = kb["MemTotal:"] * 1024
	if free := kb["MemAvailable:"] * 1024; free <= total {
		used = total - free
	}
	return total, used
}

// the processor's temperature: its own sensor if there's one, else the hottest zone
func temperature() float64 {
	degrees := func(path string) float64 {
		n, _ := strconv.ParseFloat(hostFile(path), 64)
		if n /= 1000; n > 0 && n < 130 {
			return n
		}
		return 0
	}
	rel := func(p string) string { return strings.TrimPrefix(p, hostRoot) }
	chips, _ := filepath.Glob(hostRoot + "/sys/class/hwmon/hwmon*")
	for _, c := range chips {
		switch hostFile(rel(c) + "/name") {
		case "coretemp", "k10temp", "zenpower", "cpu_thermal":
			if t := degrees(rel(c) + "/temp1_input"); t > 0 {
				return t
			}
		}
	}
	hottest := 0.0
	zones, _ := filepath.Glob(hostRoot + "/sys/class/thermal/thermal_zone*")
	for _, z := range zones {
		t := degrees(rel(z) + "/temp")
		switch hostFile(rel(z) + "/type") {
		case "x86_pkg_temp", "cpu-thermal", "cpu_thermal", "soc-thermal":
			if t > 0 {
				return t
			}
		}
		hottest = max(hottest, t)
	}
	return hottest
}

func nas() nasView {
	v := nasView{Temp: temperature()}
	var fs syscall.Statfs_t
	if syscall.Statfs(dataDir, &fs) == nil { // the server's disk: dataDir is a folder of it
		v.DiskTotal = uint64(fs.Blocks) * uint64(fs.Bsize)
		v.DiskFree = uint64(fs.Bavail) * uint64(fs.Bsize)
	}
	v.MemTotal, v.MemUsed = memory()
	var up float64
	fmt.Sscan(hostFile("/proc/uptime"), &up)
	v.Uptime = int64(up)
	cpu.Lock()
	v.CPU = cpu.pct
	cpu.Unlock()
	return v
}

// ---- the sites ------------------------------------------------------------------------------

// what a site did, hour by hour: the tries that went well and the others
type hour struct{ ok, ko int }

type siteState struct {
	up    bool
	ms    int64
	hours map[int64]hour // by hour since 1970
}

var (
	sitesMu sync.Mutex
	seen    = map[int]*siteState{} // by port; in memory: starts again with the dashboard
)

var siteClient = &http.Client{
	CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse },
	Transport:     &http.Transport{DisableKeepAlives: true},
}

func siteURL(port int) string { return fmt.Sprintf("http://127.0.0.1:%d/", port) }

// checkSite: does it answer? A page asking for a password or saying "not found" is an answer; a
// server error isn't.
func checkSite(port int, timeout time.Duration) (up bool, ms int64) {
	ctx, cancel := context.WithTimeout(context.Background(), timeout)
	defer cancel()
	req, err := http.NewRequestWithContext(ctx, "GET", siteURL(port), nil)
	if err != nil {
		return false, 0
	}
	start := time.Now()
	resp, err := siteClient.Do(req)
	if err != nil {
		return false, 0
	}
	resp.Body.Close()
	return resp.StatusCode < 500, max(1, time.Since(start).Milliseconds())
}

func noteSite(port int, up bool, ms int64, now time.Time) {
	sitesMu.Lock()
	defer sitesMu.Unlock()
	s := seen[port]
	if s == nil {
		s = &siteState{hours: map[int64]hour{}}
		seen[port] = s
	}
	s.up, s.ms = up, ms
	h := now.Unix() / 3600
	n := s.hours[h]
	if up {
		n.ok++
	} else {
		n.ko++
	}
	s.hours[h] = n
	for k := range s.hours {
		if k <= h-24 {
			delete(s.hours, k)
		}
	}
}

// the last 24 hours, the oldest first: 0 not known, 1 fine, 2 down at times, 3 down
func siteHours(port int, now time.Time) []int {
	out := make([]int, 24)
	sitesMu.Lock()
	defer sitesMu.Unlock()
	s := seen[port]
	if s == nil {
		return out
	}
	for i := range out {
		n, known := s.hours[now.Unix()/3600-23+int64(i)]
		switch {
		case !known:
		case n.ko == 0:
			out[i] = 1
		case n.ok > 0:
			out[i] = 2
		default:
			out[i] = 3
		}
	}
	return out
}

func checkSites(timeout time.Duration) {
	mu.Lock()
	sites := append([]site{}, st.Widget.Sites...)
	mu.Unlock()
	var wg sync.WaitGroup
	for _, s := range sites {
		wg.Add(1)
		go func() {
			defer wg.Done()
			up, ms := checkSite(s.Port, timeout)
			noteSite(s.Port, up, ms, time.Now())
		}()
	}
	wg.Wait()
}

type siteView struct {
	site
	Up    bool  `json:"up"`
	Ms    int64 `json:"ms"`
	Hours []int `json:"hours"`
}

func siteViews() []siteView {
	mu.Lock()
	sites := append([]site{}, st.Widget.Sites...)
	mu.Unlock()
	out := []siteView{}
	for _, s := range sites {
		v := siteView{site: s, Hours: siteHours(s.Port, time.Now())}
		sitesMu.Lock()
		if x := seen[s.Port]; x != nil {
			v.Up, v.Ms = x.up, x.ms
		}
		sitesMu.Unlock()
		out = append(out, v)
	}
	return out
}

// in the background: the processor every 5 s, the sites every 5 min
func widgetLoop() {
	cpuSample()
	go func() {
		for {
			checkSites(10 * time.Second)
			time.Sleep(5 * time.Minute)
		}
	}()
	for {
		time.Sleep(5 * time.Second)
		cpuSample()
	}
}

// ---- the clock ------------------------------------------------------------------------------

type widgetClock struct {
	Name       string            `json:"name"`
	Online     bool              `json:"online"`
	LastSeen   int64             `json:"last_seen"`
	AlarmNext  string            `json:"alarm_next"`
	AlarmState string            `json:"alarm_state"`
	AlarmsOn   int               `json:"alarms_on"`
	Brightness string            `json:"brightness"`
	Backlight  int               `json:"backlight"`
	Volume     int               `json:"volume"`
	Temp       float64           `json:"temp_c"`
	WifiSignal int               `json:"wifi_signal"`
	Media      map[string]string `json:"media"`
	Update     string            `json:"update"`
}

// the clock of that name, else the first one
func clockFor(name string) *widgetClock {
	mu.Lock()
	var list []*clock
	for _, c := range st.Clocks {
		if c.Key != "" {
			list = append(list, c)
		}
	}
	sort.Slice(list, func(i, j int) bool {
		if list[i].Name != list[j].Name {
			return list[i].Name < list[j].Name
		}
		return list[i].Serial < list[j].Serial
	})
	if len(list) == 0 {
		mu.Unlock()
		return nil
	}
	c := list[0]
	for _, x := range list {
		if strings.EqualFold(x.Name, strings.TrimSpace(name)) {
			c = x
		}
	}
	out := &widgetClock{Name: c.Name, Update: view(c).Update}
	if !c.LastSeen.IsZero() {
		out.LastSeen = c.LastSeen.Unix()
	}
	mu.Unlock()

	resp, err := agent(c, "GET", "/status", nil, 4*time.Second)
	if err != nil {
		return out
	}
	defer resp.Body.Close()
	var s struct {
		widgetClock
		Alarms []struct {
			On bool `json:"on"`
		} `json:"alarms"`
		Update any `json:"update"` // the clock's own idea of it, which isn't a version
	}
	if resp.StatusCode != 200 || json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&s) != nil {
		return out
	}
	mu.Lock()
	c.LastSeen = time.Now()
	mu.Unlock()
	v := s.widgetClock
	v.Name, v.Update, v.Online, v.LastSeen = out.Name, out.Update, true, time.Now().Unix()
	for _, a := range s.Alarms {
		if a.On {
			v.AlarmsOn++
		}
	}
	return &v
}

// ---- the API --------------------------------------------------------------------------------

func widgetHash(key string) string {
	sum := sha256.Sum256([]byte("widget:" + key))
	return hex.EncodeToString(sum[:])
}

// for the phone
func apiWidget(w http.ResponseWriter, r *http.Request) {
	key, bearer := strings.CutPrefix(r.Header.Get("Authorization"), "Bearer ")
	mu.Lock()
	hash := st.Widget.KeyHash
	mu.Unlock()
	if !bearer || hash == "" || subtle.ConstantTimeCompare([]byte(widgetHash(key)), []byte(hash)) != 1 {
		fail(w, 401, "clé refusée")
		return
	}
	var c *widgetClock
	var wg sync.WaitGroup
	wg.Add(2)
	go func() { defer wg.Done(); c = clockFor(r.URL.Query().Get("clock")) }()
	go func() { defer wg.Done(); checkSites(4 * time.Second) }()
	wg.Wait()
	w.Header().Set("Cache-Control", "no-store")
	writeJSON(w, map[string]any{"at": time.Now().Unix(), "nas": nas(), "clock": c, "sites": siteViews()})
}

// for the page
func apiWidgetConf(w http.ResponseWriter, r *http.Request) {
	_, port, _ := net.SplitHostPort(r.Host)
	mu.Lock()
	conf := st.Widget
	mu.Unlock()
	if conf.Sites == nil {
		conf.Sites = []site{}
	}
	writeJSON(w, map[string]any{"has_key": conf.KeyHash != "", "sites": conf.Sites, "max": maxSites,
		"addresses": addresses(port)})
}

// the server's addresses a phone could use: at home, then Tailscale's (100.64.0.0/10)
func addresses(port string) []string {
	home, tail := []string{}, []string{}
	_, cgnat, _ := net.ParseCIDR("100.64.0.0/10")
	ifs, _ := net.Interfaces()
	for _, i := range ifs {
		if i.Flags&net.FlagUp == 0 || i.Flags&net.FlagLoopback != 0 ||
			strings.HasPrefix(i.Name, "docker") || strings.HasPrefix(i.Name, "br-") ||
			strings.HasPrefix(i.Name, "veth") || strings.HasPrefix(i.Name, "virbr") {
			continue
		}
		list, _ := i.Addrs()
		for _, a := range list {
			n, isNet := a.(*net.IPNet)
			if !isNet || n.IP.To4() == nil || n.IP.IsLinkLocalUnicast() {
				continue
			}
			url := "http://" + n.IP.String()
			if port != "" {
				url += ":" + port
			}
			if cgnat.Contains(n.IP) {
				tail = append(tail, url)
			} else if n.IP.IsPrivate() {
				home = append(home, url)
			}
		}
	}
	return append(home, tail...)
}

func apiWidgetKey(w http.ResponseWriter, r *http.Request) {
	key := randHex(24)
	mu.Lock()
	st.Widget.KeyHash = widgetHash(key)
	save()
	mu.Unlock()
	w.Header().Set("Cache-Control", "no-store")
	writeJSON(w, map[string]string{"key": key})
}

func apiWidgetKeyDelete(w http.ResponseWriter, r *http.Request) {
	mu.Lock()
	st.Widget.KeyHash = ""
	save()
	mu.Unlock()
	writeJSON(w, map[string]bool{"ok": true})
}

func apiWidgetSites(w http.ResponseWriter, r *http.Request) {
	var in []site
	if json.NewDecoder(io.LimitReader(r.Body, 8<<10)).Decode(&in) != nil {
		fail(w, 400, "demande invalide")
		return
	}
	if len(in) > maxSites {
		fail(w, 400, fmt.Sprintf("%d sites au plus", maxSites))
		return
	}
	ports := map[int]bool{}
	for i := range in {
		in[i].Name = strings.TrimSpace(in[i].Name)
		if in[i].Name == "" || len([]rune(in[i].Name)) > 40 {
			fail(w, 400, "chaque site a besoin d'un nom (40 lettres au plus)")
			return
		}
		if in[i].Port < 1 || in[i].Port > 65535 || ports[in[i].Port] {
			fail(w, 400, "port invalide ou en double : "+in[i].Name)
			return
		}
		ports[in[i].Port] = true
	}
	mu.Lock()
	st.Widget.Sites = in
	save()
	mu.Unlock()
	go checkSites(10 * time.Second)
	writeJSON(w, map[string]bool{"ok": true})
}

// NAS Deploy gives its projects a port from 8100 to 8199
const scanFrom, scanTo = 8100, 8199

var titleRe = regexp.MustCompile(`(?is)<title[^>]*>(.*?)</title>`)

// the sites found on this server, by the title of their page
func apiWidgetScan(w http.ResponseWriter, r *http.Request) {
	found := make([]*site, scanTo-scanFrom+1)
	var wg sync.WaitGroup
	for i := range found {
		wg.Add(1)
		go func() {
			defer wg.Done()
			port := scanFrom + i
			ctx, cancel := context.WithTimeout(r.Context(), 6*time.Second)
			defer cancel()
			req, err := http.NewRequestWithContext(ctx, "GET", siteURL(port), nil)
			if err != nil {
				return
			}
			resp, err := siteClient.Do(req)
			if err != nil {
				return
			}
			defer resp.Body.Close()
			b, _ := io.ReadAll(io.LimitReader(resp.Body, 256<<10))
			name := ""
			if m := titleRe.FindSubmatch(b); m != nil {
				name = strings.Join(strings.Fields(html.UnescapeString(string(m[1]))), " ")
			}
			if name == "" {
				name = fmt.Sprintf("Site %d", port)
			}
			if n := []rune(name); len(n) > 40 {
				name = string(n[:40])
			}
			found[i] = &site{name, port}
		}()
	}
	wg.Wait()
	out := []site{}
	for _, s := range found {
		if s != nil {
			out = append(out, *s)
		}
	}
	writeJSON(w, out)
}

func widgetRoutes(mux *http.ServeMux, auth func(http.HandlerFunc) http.HandlerFunc) {
	mux.HandleFunc("GET /api/widget", apiWidget) // its own key
	mux.HandleFunc("GET /api/widget/conf", auth(apiWidgetConf))
	mux.HandleFunc("POST /api/widget/key", auth(apiWidgetKey))
	mux.HandleFunc("DELETE /api/widget/key", auth(apiWidgetKeyDelete))
	mux.HandleFunc("PUT /api/widget/sites", auth(apiWidgetSites))
	mux.HandleFunc("GET /api/widget/scan", auth(apiWidgetScan))
}
