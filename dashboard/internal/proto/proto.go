// Package proto is what the clock agent and the dashboard agree on: ports, the discovery
// packet, request signing and the update package format.
//
// Every request between a paired clock and the dashboard, both ways, carries
//
//	X-Clock-Serial: SC1-XXXX-XXXX
//	X-Clock-Time:   unix seconds
//	X-Clock-Sig:    hex HMAC-SHA256(key, METHOD "\n" PATH?QUERY "\n" TIME "\n" hex SHA256(body))
//
// with the clock's own 32-byte key, made by the clock when it's paired and known only to it
// and the dashboard. A request more than MaxSkew away from the receiver's clock is refused.
package proto

import (
	"crypto/hmac"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"net/http"
	"strconv"
	"time"
)

const (
	DashboardPort = 8780 // web page and the clocks' API
	DiscoveryPort = 8781 // UDP: "SMARTCLOCK-DASH?" -> "SMARTCLOCK-DASH 8780"
	AgentPort     = 8790 // the clock agent's API, for the dashboard
	DiscoveryAsk  = "SMARTCLOCK-DASH?"
	DiscoveryTell = "SMARTCLOCK-DASH"
	MaxSkew       = 10 * time.Minute
	KeyLen        = 32
)

// Sign returns the signature of a request
func Sign(key []byte, method, pathQuery string, ts int64, body []byte) string {
	sum := sha256.Sum256(body)
	m := hmac.New(sha256.New, key)
	fmt.Fprintf(m, "%s\n%s\n%d\n%s", method, pathQuery, ts, hex.EncodeToString(sum[:]))
	return hex.EncodeToString(m.Sum(nil))
}

// SignRequest adds the serial, time and signature headers
func SignRequest(r *http.Request, serial string, key, body []byte) {
	ts := time.Now().Unix()
	r.Header.Set("X-Clock-Serial", serial)
	r.Header.Set("X-Clock-Time", strconv.FormatInt(ts, 10))
	r.Header.Set("X-Clock-Sig", Sign(key, r.Method, r.URL.RequestURI(), ts, body))
}

// Verify checks a request's signature and time with key
func Verify(r *http.Request, key, body []byte) error {
	ts, err := strconv.ParseInt(r.Header.Get("X-Clock-Time"), 10, 64)
	if err != nil {
		return fmt.Errorf("no time")
	}
	if d := time.Since(time.Unix(ts, 0)); d > MaxSkew || d < -MaxSkew {
		return fmt.Errorf("time off by %v", d.Round(time.Second))
	}
	want := Sign(key, r.Method, r.URL.RequestURI(), ts, body)
	if !hmac.Equal([]byte(want), []byte(r.Header.Get("X-Clock-Sig"))) {
		return fmt.Errorf("bad signature")
	}
	return nil
}

// CodeMAC binds the pairing code shown on the clock's screen to its key: the dashboard
// accepts the clock only when the code typed in matches.
func CodeMAC(key []byte, code string) string {
	m := hmac.New(sha256.New, key)
	fmt.Fprintf(m, "pair\n%s", code)
	return hex.EncodeToString(m.Sum(nil))
}

// PackageMAC proves to the clock that the dashboard (holder of its key) served this package
func PackageMAC(key []byte, version, sha256hex string) string {
	m := hmac.New(sha256.New, key)
	fmt.Fprintf(m, "package\n%s\n%s", version, sha256hex)
	return hex.EncodeToString(m.Sum(nil))
}

// Manifest is manifest.json at the top of an update package (a .tar.gz). The files are
// under root/ in the archive, at their path on the clock.
type Manifest struct {
	Version  string   `json:"version"`
	Notes    string   `json:"notes"`
	Built    string   `json:"built"`
	Files    []string `json:"files"`    // absolute paths on the clock
	Packages []string `json:"packages"` // Alpine packages the files need (installed if missing)
	// the package also has sim/clockface.wasm, for the dashboard's simulator, that speaks this
	// version of its language (SIM_API in web/sim.js); 0: it hasn't. Clocks take no notice.
	Sim int `json:"sim,omitempty"`
}

// Allowed reports whether an update may write path on the clock: only the project's own
// files, never the system's or the clock's data (wallpapers and wake sounds are the
// dashboard's, ha.conf holds a token).
func Allowed(path string) bool {
	switch path {
	case "/etc/asound.conf", "/etc/inittab":
		return true
	case "/etc/clock/ha.conf", "/etc/clock/dashboard.conf",
		"/etc/clock/wallpaper.ppm", "/etc/clock/wallpaper-night.ppm":
		return false
	}
	for _, p := range []string{"/etc/clock/", "/usr/local/bin/", "/usr/local/sbin/",
		"/usr/local/share/clock/", "/usr/share/fonts/clock/"} {
		if len(path) > len(p) && path[:len(p)] == p {
			if p == "/usr/local/share/clock/" && len(path) > len(p)+5 && path[len(p):len(p)+5] == "wake/" {
				return false
			}
			return !containsDotDot(path)
		}
	}
	return false
}

func containsDotDot(p string) bool {
	for i := 0; i+1 < len(p); i++ {
		if p[i] == '.' && p[i+1] == '.' && (i == 0 || p[i-1] == '/') && (i+2 == len(p) || p[i+2] == '/') {
			return true
		}
	}
	return false
}

// CompareVersions orders "2026.12.14-1803" style versions (numeric parts, left to right)
func CompareVersions(a, b string) int {
	pa, pb := splitNums(a), splitNums(b)
	for i := 0; i < len(pa) || i < len(pb); i++ {
		var x, y int
		if i < len(pa) {
			x = pa[i]
		}
		if i < len(pb) {
			y = pb[i]
		}
		if x != y {
			if x < y {
				return -1
			}
			return 1
		}
	}
	return 0
}

func splitNums(s string) []int {
	var out []int
	n, in := 0, false
	for _, c := range s {
		if c >= '0' && c <= '9' {
			n = n*10 + int(c-'0')
			in = true
		} else if in {
			out = append(out, n)
			n, in = 0, false
		}
	}
	if in {
		out = append(out, n)
	}
	return out
}
