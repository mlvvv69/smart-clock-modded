package main

// Wi-Fi without a cable: the dashboard (or the clock's own Wi-Fi page, hotspot.go) hands the
// agent a network and its password. The agent adds it next to the ones it knows, tries it,
// and keeps it only if the clock gets connected and an address; otherwise it removes it and
// goes back to the old network. Known networks stay as backups (a phone's hotspot, say).
//
// It drives wpa_supplicant through wpa_cli. The password never reaches a file or a log: the
// agent stores the WPA key derived from it (PBKDF2, what wpa_passphrase writes).

import (
	"crypto/pbkdf2"
	"crypto/sha1"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"net/http"
	"sort"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"
	"unicode/utf8"
)

const (
	wpaConf        = "/etc/wpa_supplicant/wpa_supplicant.conf"
	wpaCtl         = "/run/wpa_supplicant"
	wifiChangeFile = "/run/clock/wifi-change" // state=trying|ok|failed, ssid=, message=
	wifiFile       = "/run/clock/wifi"        // for the clock face: ssid=, ip=, ap=
	udhcpcPID      = "/run/udhcpc.wlan0.pid"
)

var (
	wifiMu     sync.Mutex // one change at a time
	wifiBusyMu sync.Mutex
	wifiBusyOn bool
)

func wpa(args ...string) (string, error) {
	out, err := run("/sbin/wpa_cli", append([]string{"-p", wpaCtl, "-i", "wlan0"}, args...)...)
	if err == nil && (strings.HasPrefix(out, "FAIL") || strings.HasPrefix(out, "Failed to connect")) {
		err = errors.New(out)
	}
	return out, err
}

func wifiStatus() map[string]string {
	out, err := wpa("status")
	m := map[string]string{}
	if err != nil {
		return m
	}
	for _, line := range strings.Split(out, "\n") {
		if k, v, ok := strings.Cut(line, "="); ok {
			m[k] = v
		}
	}
	return m
}

// currentSSID: the network the clock is connected to, if any
func currentSSID() string {
	st := wifiStatus()
	if st["wpa_state"] != "COMPLETED" {
		return ""
	}
	return st["ssid"]
}

func wlanIP() string {
	st := wifiStatus()
	if st["wpa_state"] != "COMPLETED" {
		return ""
	}
	return st["ip_address"]
}

func wlanPresent() bool { return fileExists("/sys/class/net/wlan0") }

type savedNet struct {
	ID       int    `json:"id"`
	SSID     string `json:"ssid"`
	Current  bool   `json:"current"`
	Disabled bool   `json:"disabled"`
}

func savedNetworks() []savedNet {
	out, err := wpa("list_networks")
	var nets []savedNet
	if err != nil {
		return nets
	}
	for i, line := range strings.Split(out, "\n") {
		f := strings.Split(line, "\t")
		if i == 0 || len(f) < 4 {
			continue // the header
		}
		id, err := strconv.Atoi(f[0])
		if err != nil {
			continue
		}
		nets = append(nets, savedNet{id, f[1], strings.Contains(f[3], "[CURRENT]"),
			strings.Contains(f[3], "[DISABLED]")})
	}
	return nets
}

type seenNet struct {
	SSID   string `json:"ssid"`
	Signal int    `json:"signal"`
	Secure bool   `json:"secure"`
	Band   string `json:"band"`
}

// scanNetworks asks for a scan and returns what's around, strongest first, one line per name
func scanNetworks() []seenNet {
	wpa("scan")
	if root == "" {
		time.Sleep(4 * time.Second)
	}
	out, _ := wpa("scan_results")
	best := map[string]seenNet{}
	for i, line := range strings.Split(out, "\n") {
		f := strings.Split(line, "\t")
		if i == 0 || len(f) < 5 || f[4] == "" || strings.HasPrefix(f[4], `\x00`) {
			continue
		}
		freq, _ := strconv.Atoi(f[1])
		sig, _ := strconv.Atoi(f[2])
		n := seenNet{f[4], sig, strings.Contains(f[3], "WPA") || strings.Contains(f[3], "WEP"), "2,4 GHz"}
		if freq > 4000 {
			n.Band = "5 GHz"
		}
		if old, ok := best[n.SSID]; !ok || sig > old.Signal {
			best[n.SSID] = n
		}
	}
	list := make([]seenNet, 0, len(best))
	for _, n := range best {
		list = append(list, n)
	}
	sort.Slice(list, func(i, j int) bool { return list[i].Signal > list[j].Signal })
	return list
}

func wifiBusy() bool {
	wifiBusyMu.Lock()
	defer wifiBusyMu.Unlock()
	return wifiBusyOn
}

func setWifiBusy(b bool) {
	wifiBusyMu.Lock()
	wifiBusyOn = b
	wifiBusyMu.Unlock()
}

func checkNetwork(ssid, pass string) error {
	if ssid == "" || len(ssid) > 32 {
		return errors.New("nom de réseau vide ou trop long (32 octets au plus)")
	}
	if pass != "" && (len(pass) < 8 || len(pass) > 63 || !utf8.ValidString(pass)) {
		return errors.New("mot de passe Wi-Fi : 8 à 63 caractères (vide pour un réseau ouvert)")
	}
	return nil
}

// wifiConnect tries a network and keeps it only if it works; the old ones are kept either
// way. It blocks for up to about a minute.
func wifiConnect(ssid, pass string) error {
	if err := checkNetwork(ssid, pass); err != nil {
		return err
	}
	if !wifiMu.TryLock() {
		return errors.New("un changement de Wi-Fi est déjà en cours")
	}
	defer wifiMu.Unlock()
	setWifiBusy(true)
	defer setWifiBusy(false)
	writeKV(wifiChangeFile, "state", "trying", "ssid", ssid, "at", fmt.Sprint(time.Now().Unix()))
	log.Printf("wifi: trying %q", ssid)

	err := tryNetwork(ssid, pass)
	if err != nil {
		log.Printf("wifi: %q failed: %v", ssid, err)
		writeKV(wifiChangeFile, "state", "failed", "ssid", ssid, "message", err.Error(),
			"at", fmt.Sprint(time.Now().Unix()))
		notice(fmt.Sprintf("Wi-Fi « %s » : %s", ssid, err.Error()), 120)
		return err
	}
	log.Printf("wifi: connected to %q", ssid)
	writeKV(wifiChangeFile, "state", "ok", "ssid", ssid, "at", fmt.Sprint(time.Now().Unix()))
	notice(fmt.Sprintf("Wi-Fi : connectée à « %s »", ssid), 60)
	if s, err := loadState(); err == nil && s.Key != "" {
		go func() {
			time.Sleep(5 * time.Second)
			report(s, "wifi", "", "connectée à « "+ssid+" »")
		}()
	}
	return nil
}

func tryNetwork(ssid, pass string) error {
	before := savedNetworks()
	maxPrio := 0
	for _, n := range before {
		if pr := atoi(firstLine(wpa("get_network", strconv.Itoa(n.ID), "priority"))); pr > maxPrio {
			maxPrio = pr
		}
	}
	out, err := wpa("add_network")
	if err != nil {
		return errors.New("wpa_supplicant ne répond pas")
	}
	id := strconv.Itoa(atoi(firstLine(out, nil)))
	undo := func() {
		wpa("remove_network", id)
		wpa("enable_network", "all")
		wpa("reassociate")
		renewDHCP()
	}
	set := func(k, v string) error {
		_, err := wpa("set_network", id, k, v)
		return err
	}
	// the name in hex, so any character goes through; the key derived like wpa_passphrase
	errs := []error{set("ssid", hex.EncodeToString([]byte(ssid))), set("scan_ssid", "1"),
		set("priority", strconv.Itoa(maxPrio+1))}
	if pass == "" {
		errs = append(errs, set("key_mgmt", "NONE"))
	} else {
		psk, _ := pbkdf2.Key(sha1.New, pass, []byte(ssid), 4096, 32)
		errs = append(errs, set("psk", hex.EncodeToString(psk)))
	}
	if err := errors.Join(errs...); err != nil {
		undo()
		return errors.New("réglage refusé par wpa_supplicant")
	}
	wpa("select_network", id) // only this one for now

	handshake := false
	associated := waitFor(30*time.Second, func() bool {
		st := wifiStatus()
		if strings.Contains(st["wpa_state"], "4WAY") || strings.Contains(st["wpa_state"], "GROUP") {
			handshake = true
		}
		return st["wpa_state"] == "COMPLETED" && st["ssid"] == ssid
	})
	if !associated {
		undo()
		if handshake {
			return errors.New("mot de passe refusé, ancien réseau remis")
		}
		return errors.New("réseau introuvable, ancien réseau remis")
	}
	renewDHCP()
	if !waitFor(25*time.Second, func() bool { return wifiStatus()["ip_address"] != "" }) {
		undo()
		return errors.New("pas d'adresse IP sur ce réseau, ancien réseau remis")
	}
	// it works: keep it, drop older entries with the same name, and let the others back
	for _, n := range before {
		if n.SSID == ssid {
			wpa("remove_network", strconv.Itoa(n.ID))
		}
	}
	wpa("enable_network", "all")
	if _, err := wpa("save_config"); err != nil {
		log.Printf("wifi: save_config: %v", err)
	}
	return nil
}

func firstLine(s string, _ error) string {
	s, _, _ = strings.Cut(strings.TrimSpace(s), "\n")
	return strings.TrimSpace(s)
}

func waitFor(d time.Duration, ok func() bool) bool {
	step := time.Second
	if root != "" {
		step = 50 * time.Millisecond
		d /= 20
	}
	for end := time.Now().Add(d); time.Now().Before(end); time.Sleep(step) {
		if ok() {
			return true
		}
	}
	return ok()
}

// renewDHCP: a new network needs a new address (busybox udhcpc: USR2 releases, USR1 renews)
func renewDHCP() {
	if root != "" {
		return
	}
	pid := atoi(readTrim(udhcpcPID))
	if pid <= 1 || syscall.Kill(pid, 0) != nil {
		run("udhcpc", "-b", "-i", "wlan0", "-p", udhcpcPID)
		return
	}
	syscall.Kill(pid, syscall.SIGUSR2)
	time.Sleep(500 * time.Millisecond)
	syscall.Kill(pid, syscall.SIGUSR1)
}

// ensureWifi: wpa_supplicant and udhcpc running, even with no network saved yet (rcS
// starts them; this covers a crash)
func ensureWifi() {
	if root != "" || !wlanPresent() {
		return
	}
	if _, err := wpa("ping"); err != nil {
		log.Printf("wifi: starting wpa_supplicant")
		run("wpa_supplicant", "-B", "-i", "wlan0", "-c", wpaConf)
		time.Sleep(2 * time.Second)
	}
	if pid := atoi(readTrim(udhcpcPID)); pid <= 1 || syscall.Kill(pid, 0) != nil {
		run("udhcpc", "-b", "-i", "wlan0", "-p", udhcpcPID)
	}
}

// notice shows a line at the top of the clock face for a while
func notice(text string, seconds int) {
	until := time.Now().Add(time.Duration(seconds) * time.Second).Unix()
	writeAtomic(p(noticeFile), []byte(fmt.Sprintf("until=%d\ntext=%s\n", until, text)), 0644)
}

// ---- the dashboard's side ----------------------------------------------------------------------

func apiWifi(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	st := wifiStatus()
	_, signal := wifiLink()
	ssid := ""
	if st["wpa_state"] == "COMPLETED" {
		ssid = st["ssid"]
	} else {
		signal = 0
	}
	ap := readKV(apFile)
	delete(ap, "pass")
	nets := savedNetworks()
	if nets == nil {
		nets = []savedNet{}
	}
	return map[string]any{
		"ssid": ssid, "signal": signal, "ip": st["ip_address"], "state": st["wpa_state"],
		"saved": nets, "change": readKV(wifiChangeFile), "ap": ap,
	}, nil
}

func apiWifiScan(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	list := scanNetworks()
	if list == nil {
		list = []seenNet{}
	}
	return list, nil
}

// POST /wifi {ssid, password}: answers at once; the change takes up to a minute, during
// which the clock may drop off the network. GET /wifi says how it went.
func apiWifiAdd(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct{ SSID, Password string }
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	if err := checkNetwork(in.SSID, in.Password); err != nil {
		return nil, err
	}
	if wifiBusy() {
		return nil, errors.New("un changement de Wi-Fi est déjà en cours")
	}
	go wifiConnect(in.SSID, in.Password)
	return map[string]any{"ok": true}, nil
}

// DELETE /wifi {id}: forget a saved network (not the one in use, nor the last one)
func apiWifiDelete(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct{ ID int }
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	nets := savedNetworks()
	found := false
	for _, n := range nets {
		if n.ID == in.ID {
			found = true
			if n.Current {
				return nil, errors.New("c'est le réseau utilisé en ce moment")
			}
		}
	}
	if !found {
		return nil, errors.New("réseau inconnu")
	}
	if len(nets) < 2 {
		return nil, errors.New("c'est le seul réseau enregistré")
	}
	if _, err := wpa("remove_network", strconv.Itoa(in.ID)); err != nil {
		return nil, err
	}
	wpa("save_config")
	return ok(), nil
}
