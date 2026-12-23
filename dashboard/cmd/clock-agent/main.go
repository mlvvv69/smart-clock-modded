// clock-agent: the Smart Clock's link to the dashboard (dashboard/, on the home server).
//
//	clock-agent serve                 (inittab) the API the dashboard drives the clock with,
//	                                  on port 8790; says hello to the dashboard at start and
//	                                  when the address changes. It never polls for updates.
//	                                  It also watches the clock face (rescue mode, rescue.go),
//	                                  the Wi-Fi (its own Wi-Fi when lost, hotspot.go) and
//	                                  the first start after an update (bootcheck.go).
//	clock-agent pair [cancel]         pair with the dashboard: shows a code on the clock face
//	                                  (Appareil) to type into the dashboard
//	clock-agent unpair                forget the dashboard
//	clock-agent update check          ask the dashboard for a newer version (the Appareil
//	                                  screen's button)
//	clock-agent update install        download, check and install it (rolled back if the clock
//	                                  face doesn't come back up)
//	clock-agent update rollback       put the previous version back
//	clock-agent hotspot on|off        open / close the clock's own Wi-Fi (hotspot.go)
//	clock-agent rescue [on REASON|off] rescue mode by hand (rescue.go)
//	clock-agent serial | status       print the serial number / the state
//
// The serial number (SC1-XXXX-XXXX) comes from the eMMC's CID, so it stays the same after a
// reflash. For the clock face, the agent writes /run/clock/agent (serial, version, dashboard,
// name), /run/clock/agent-pair and /run/clock/agent-update (key=value lines).
//
// CLOCK_ROOT (tests on a PC) prefixes every file and command path, and turns restarting
// services into log lines.
package main

import (
	"bytes"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base32"
	"encoding/base64"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"smartclock-dashboard/internal/proto"
)

var root = os.Getenv("CLOCK_ROOT")

func p(path string) string { return root + path }

const (
	stateFile   = "/var/lib/clock/agent.json" // dashboard URL, key, name (mode 600)
	statusFile  = "/run/clock/agent"
	pairFile    = "/run/clock/agent-pair"
	updateFile  = "/run/clock/agent-update"
	pairCancel  = "/run/clock/agent-pair.cancel"
	versionFile = "/etc/clock/version"
	confFile    = "/etc/clock/dashboard.conf" // DASHBOARD_URL=http://host:8780 (optional)
	logFile     = "/var/log/clock-agent.log"
	model       = "Lenovo Smart Clock (CD-24501F)"
)

type state struct {
	Dashboard string `json:"dashboard"`
	Key       string `json:"key"` // base64
	Name      string `json:"name"`
	Paired    string `json:"paired"`
}

func loadState() (state, error) {
	var s state
	b, err := os.ReadFile(p(stateFile))
	if err != nil {
		return s, err
	}
	err = json.Unmarshal(b, &s)
	return s, err
}

func (s state) key() []byte {
	k, _ := base64.StdEncoding.DecodeString(s.Key)
	return k
}

func saveState(s state) error {
	old, _ := loadState()
	b, _ := json.MarshalIndent(s, "", "  ")
	if err := writeAtomic(p(stateFile), b, 0600); err != nil {
		return err
	}
	if s.Name != old.Name {
		restart("squeezelite") // the music player takes the clock's name (music-player)
	}
	return nil
}

func writeAtomic(path string, data []byte, mode os.FileMode) error {
	if err := os.MkdirAll(filepath.Dir(path), 0755); err != nil {
		return err
	}
	tmp := path + ".new"
	if err := os.WriteFile(tmp, data, mode); err != nil {
		return err
	}
	if err := os.Chmod(tmp, mode); err != nil {
		return err
	}
	return os.Rename(tmp, path)
}

// writeKV writes key=value lines for the clock face
func writeKV(path string, kv ...string) {
	var b strings.Builder
	for i := 0; i+1 < len(kv); i += 2 {
		fmt.Fprintf(&b, "%s=%s\n", kv[i], strings.ReplaceAll(kv[i+1], "\n", " "))
	}
	if err := writeAtomic(p(path), []byte(b.String()), 0644); err != nil {
		log.Printf("%s: %v", path, err)
	}
}

func version() string {
	b, _ := os.ReadFile(p(versionFile))
	if v := strings.TrimSpace(string(b)); v != "" {
		return v
	}
	return "0"
}

// SC1-XXXX-XXXX from the eMMC's CID (else the Wi-Fi MAC address)
func serial() string {
	var id []byte
	for _, f := range []string{"/sys/block/mmcblk0/device/cid", "/sys/class/net/wlan0/address"} {
		if b, err := os.ReadFile(p(f)); err == nil && len(bytes.TrimSpace(b)) > 0 {
			id = bytes.TrimSpace(b)
			break
		}
	}
	if id == nil {
		id = []byte("unknown")
	}
	sum := sha256.Sum256(append([]byte("smartclock-serial:"), id...))
	enc := base32.NewEncoding("0123456789ABCDEFGHJKMNPQRSTVWXYZ").WithPadding(base32.NoPadding)
	s := enc.EncodeToString(sum[:])[:8]
	return "SC1-" + s[:4] + "-" + s[4:]
}

func publishStatus(s state) {
	writeKV(statusFile, "serial", serial(), "version", version(), "dashboard", s.Dashboard,
		"name", s.Name, "paired", boolStr(s.Key != ""))
}

func boolStr(b bool) string {
	if b {
		return "1"
	}
	return "0"
}

// ---- finding and talking to the dashboard ------------------------------------------------

func confURL() string {
	b, err := os.ReadFile(p(confFile))
	if err != nil {
		return ""
	}
	for _, line := range strings.Split(string(b), "\n") {
		line = strings.TrimSpace(line)
		if strings.HasPrefix(line, "DASHBOARD_URL=") {
			return strings.Trim(strings.TrimPrefix(line, "DASHBOARD_URL="), `"'`)
		}
	}
	return ""
}

// discover: dashboard.conf, else a UDP broadcast the dashboard answers
func discover() (string, error) {
	if u := confURL(); u != "" {
		return strings.TrimRight(u, "/"), nil
	}
	if u := os.Getenv("DASHBOARD_URL"); u != "" {
		return strings.TrimRight(u, "/"), nil
	}
	c, err := net.ListenUDP("udp4", &net.UDPAddr{})
	if err != nil {
		return "", err
	}
	defer c.Close()
	buf := make([]byte, 256)
	for try := 0; try < 4; try++ {
		c.WriteToUDP([]byte(proto.DiscoveryAsk), &net.UDPAddr{IP: net.IPv4bcast, Port: proto.DiscoveryPort})
		c.SetReadDeadline(time.Now().Add(1500 * time.Millisecond))
		n, from, err := c.ReadFromUDP(buf)
		if err != nil {
			continue
		}
		f := strings.Fields(string(buf[:n]))
		if len(f) == 2 && f[0] == proto.DiscoveryTell {
			return fmt.Sprintf("http://%s:%s", from.IP, f[1]), nil
		}
	}
	return "", errors.New("pas de tableau de bord sur le réseau")
}

var client = &http.Client{Timeout: 20 * time.Second}

// call the dashboard, signed with the clock's key; out may be nil
func call(s state, method, path string, in, out any) error {
	var body []byte
	if in != nil {
		body, _ = json.Marshal(in)
	}
	req, err := http.NewRequest(method, s.Dashboard+path, bytes.NewReader(body))
	if err != nil {
		return err
	}
	req.Header.Set("Content-Type", "application/json")
	proto.SignRequest(req, serial(), s.key(), body)
	resp, err := client.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	data, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<20))
	if resp.StatusCode == http.StatusUnauthorized || resp.StatusCode == http.StatusForbidden {
		return fmt.Errorf("le tableau de bord ne reconnaît pas cette horloge (%s)", strings.TrimSpace(string(data)))
	}
	if resp.StatusCode != http.StatusOK {
		return fmt.Errorf("tableau de bord : %s %s", resp.Status, strings.TrimSpace(string(data)))
	}
	if out != nil {
		return json.Unmarshal(data, out)
	}
	return nil
}

func localIP() string {
	c, err := net.Dial("udp4", "192.0.2.1:9") // no packet sent: just picks the route
	if err != nil {
		return ""
	}
	defer c.Close()
	return c.LocalAddr().(*net.UDPAddr).IP.String()
}

// the address the dashboard reaches the agent at: this IP, port 8790 (AGENT_ADDR=host:port
// for tests on a PC, several agents side by side)
func advertised() (string, int) {
	ip, port := localIP(), proto.AgentPort
	if a := os.Getenv("AGENT_ADDR"); a != "" {
		if h, pt, err := net.SplitHostPort(a); err == nil {
			if h != "" {
				ip = h
			}
			fmt.Sscan(pt, &port)
		}
	}
	return ip, port
}

func hello(s state) error {
	var out struct {
		Name string `json:"name"`
	}
	ip, port := advertised()
	err := call(s, "POST", "/api/clock/hello", map[string]any{
		"version": version(), "ip": ip, "port": port, "model": model,
	}, &out)
	if err == nil && out.Name != "" && out.Name != s.Name {
		s.Name = out.Name
		saveState(s)
		publishStatus(s)
	}
	return err
}

// ---- pairing --------------------------------------------------------------------------------

func pair() error {
	os.Remove(p(pairCancel))
	writeKV(pairFile, "state", "searching")
	url, err := discover()
	if err != nil {
		writeKV(pairFile, "state", "error", "message", err.Error())
		return err
	}
	key := make([]byte, proto.KeyLen)
	rand.Read(key)
	var n [4]byte
	rand.Read(n[:])
	code := fmt.Sprintf("%06d", (uint32(n[0])<<24|uint32(n[1])<<16|uint32(n[2])<<8|uint32(n[3]))%1000000)
	ip, port := advertised()
	body, _ := json.Marshal(map[string]any{
		"serial": serial(), "model": model, "version": version(), "ip": ip,
		"port": port, "key": base64.StdEncoding.EncodeToString(key),
		"code_mac": proto.CodeMAC(key, code),
	})
	resp, err := client.Post(url+"/api/clock/pair", "application/json", bytes.NewReader(body))
	if err != nil {
		writeKV(pairFile, "state", "error", "message", "tableau de bord injoignable")
		return err
	}
	var req struct {
		ID string `json:"id"`
	}
	json.NewDecoder(resp.Body).Decode(&req)
	resp.Body.Close()
	if resp.StatusCode != http.StatusOK || req.ID == "" {
		writeKV(pairFile, "state", "error", "message", "refusé par le tableau de bord")
		return fmt.Errorf("pair: %s", resp.Status)
	}
	writeKV(pairFile, "state", "code", "code", code, "dashboard", url)
	deadline := time.Now().Add(5 * time.Minute)
	for time.Now().Before(deadline) {
		time.Sleep(2 * time.Second)
		if _, err := os.Stat(p(pairCancel)); err == nil {
			os.Remove(p(pairCancel))
			writeKV(pairFile, "state", "idle")
			return errors.New("annulé")
		}
		r, err := client.Get(url + "/api/clock/pair/" + req.ID)
		if err != nil {
			continue
		}
		var st struct {
			State string `json:"state"`
			Name  string `json:"name"`
		}
		json.NewDecoder(r.Body).Decode(&st)
		r.Body.Close()
		switch st.State {
		case "accepted":
			s := state{Dashboard: url, Key: base64.StdEncoding.EncodeToString(key), Name: st.Name,
				Paired: time.Now().Format(time.RFC3339)}
			if err := saveState(s); err != nil {
				writeKV(pairFile, "state", "error", "message", err.Error())
				return err
			}
			publishStatus(s)
			writeKV(pairFile, "state", "done", "name", st.Name)
			log.Printf("paired with %s as %q", url, st.Name)
			return nil
		case "refused", "expired", "":
			writeKV(pairFile, "state", "error", "message", "association refusée ou expirée")
			return errors.New("refused")
		}
	}
	writeKV(pairFile, "state", "error", "message", "temps écoulé : recommence")
	return errors.New("timeout")
}

// ---- running commands and services -------------------------------------------------------

// run a command (under CLOCK_ROOT when testing), for at most a minute
func run(name string, args ...string) (string, error) {
	if strings.HasPrefix(name, "/") {
		name = p(name)
	}
	cmd := exec.Command(name, args...)
	done := make(chan struct{})
	var out []byte
	var err error
	go func() { out, err = cmd.CombinedOutput(); close(done) }()
	select {
	case <-done:
	case <-time.After(time.Minute):
		if cmd.Process != nil {
			cmd.Process.Kill()
		}
		<-done
		err = errors.New("timeout")
	}
	return strings.TrimSpace(string(out)), err
}

// restart programs started from inittab (busybox init starts them again): on a PC, a log line
func restart(names ...string) {
	if root != "" {
		log.Printf("(test) restart %v", names)
		return
	}
	exec.Command("kill", "-HUP", "1").Run() // inittab may have changed
	for _, n := range names {
		exec.Command("killall", "-q", n).Run()
	}
}

func main() {
	log.SetFlags(log.LstdFlags)
	if st, err := os.Stat(p(logFile)); err == nil && st.Size() > 512<<10 { // keep it small
		os.Rename(p(logFile), p(logFile)+".1")
	}
	if f, err := os.OpenFile(p(logFile), os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0644); err == nil {
		log.SetOutput(io.MultiWriter(f, os.Stderr))
	}
	args := os.Args[1:]
	if len(args) == 0 {
		args = []string{"status"}
	}
	var err error
	switch args[0] {
	case "serve":
		err = serve()
	case "pair":
		if len(args) > 1 && args[1] == "cancel" {
			err = os.WriteFile(p(pairCancel), nil, 0644)
		} else {
			err = pair()
		}
	case "unpair":
		err = unpair()
	case "update":
		sub := ""
		if len(args) > 1 {
			sub = args[1]
		}
		switch sub {
		case "check":
			_, err = updateCheck()
		case "install":
			err = updateInstall()
		case "rollback":
			err = rollback("à la demande")
		default:
			err = errors.New("usage: clock-agent update check|install|rollback")
		}
	case "hotspot": // the clock's own Wi-Fi (the Appareil screen): on | off
		if len(args) < 2 || (args[1] != "on" && args[1] != "off") {
			err = errors.New("usage: clock-agent hotspot on|off")
		} else {
			err = writeAtomic(p(apRequestFile), []byte(args[1]), 0644)
		}
	case "rescue": // rescue mode by hand: on [reason] | off
		if len(args) > 1 && args[1] == "off" {
			exitRescue("à la main")
		} else {
			reason := "Mode secours demandé"
			if len(args) > 2 {
				reason = strings.Join(args[2:], " ")
			}
			enterRescue(reason)
		}
	case "serial":
		fmt.Println(serial())
	case "status":
		s, _ := loadState()
		fmt.Printf("serial %s\nversion %s\ndashboard %s\nname %s\npaired %v\n",
			serial(), version(), s.Dashboard, s.Name, s.Key != "")
	default:
		err = errors.New("usage: clock-agent serve|pair|unpair|update|serial|status")
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, "clock-agent:", err)
		os.Exit(1)
	}
}

func unpair() error {
	s, _ := loadState()
	if s.Key != "" {
		call(s, "POST", "/api/clock/unpaired", map[string]any{}, nil) // tell it, if it's there
	}
	os.Remove(p(stateFile))
	publishStatus(state{})
	writeKV(pairFile, "state", "idle")
	return nil
}

func atoi(s string) int {
	n, _ := strconv.Atoi(strings.TrimSpace(s))
	return n
}
