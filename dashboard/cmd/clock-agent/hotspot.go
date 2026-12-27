package main

// The clock's own Wi-Fi, for when it has lost its network (a new box, a move): after five
// minutes without a known network, or when asked (Réglages, Appareil, "Changer"), it opens
// "SmartClock-XXXX", protected by a password; the screen shows a QR code that a phone's camera joins
// it from, and the password to type (clockface's wifi_qr_show). A phone that joins it gets
// the clock's Wi-Fi page (192.168.4.1, which also pops up as a sign-in page), picks the new
// network, types its password; the clock tries it (wifi.go) and closes its own Wi-Fi once
// connected.
//
// The MT7668 driver makes the access point interface (ap0) when told "AP_START 1" through its
// private ioctl (kernel/patches/0005 fixes that command); hostapd runs it. The agent itself
// hands out addresses (DHCP) and answers every name with its own address (DNS), so phones
// show the page by themselves.

import (
	"context"
	"crypto/rand"
	_ "embed"
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"math/big"
	"net"
	"net/http"
	"os"
	"runtime"
	"strings"
	"sync"
	"syscall"
	"time"
	"unsafe"
)

const (
	apFile          = "/run/clock/wifi-ap" // ssid=, pass=, ip=, manual=: the clock's own Wi-Fi is on
	apRequestFile   = "/run/clock/wifi-ap.request"
	apIP            = "192.168.4.1"
	apIface         = "ap0"
	hostapdConf     = "/run/clock/hostapd.conf"
	hostapdPID      = "/run/clock/hostapd.pid"
	apManualTimeout = 20 * time.Minute
	apNoticePrefix  = "Wi-Fi perdu"
)

//go:embed wifi.html
var wifiPage string

var ap struct {
	sync.Mutex
	on      bool
	manual  bool
	since   time.Time
	closers []io.Closer
	scan    []seenNet
	scanAt  time.Time
}

func apActive() bool {
	ap.Lock()
	defer ap.Unlock()
	return ap.on
}

// apAfter: how long without a known network before the clock opens its own (AP_AFTER
// seconds, for tests)
func apAfter() time.Duration {
	if s := atoi(os.Getenv("AP_AFTER")); s > 0 {
		return time.Duration(s) * time.Second
	}
	return 5 * time.Minute
}

// hotspotLoop (serve) watches the connection, opens and closes the clock's own Wi-Fi, and
// keeps /run/clock/wifi up to date for the clock face
func hotspotLoop() {
	var offline, online, lastTry time.Time
	lastCheck := time.Time{}
	for {
		if req := readTrim(apRequestFile); req != "" {
			os.Remove(p(apRequestFile))
			switch req {
			case "on":
				if !apActive() {
					startAP(true)
				}
			case "off":
				stopAP("arrêté à la demande")
			}
		}
		if time.Since(lastCheck) >= 10*time.Second {
			lastCheck = time.Now()
			ensureWifi()
			ssid, ip := currentSSID(), wlanIP()
			writeKV(wifiFile, "ssid", ssid, "ip", ip, "ap", boolStr(apActive()))
			connected := ssid != "" && ip != ""
			ap.Lock()
			on, manual, since := ap.on, ap.manual, ap.since
			ap.Unlock()
			switch {
			case !wlanPresent() && root == "":
				// no Wi-Fi chip (driver not loaded): nothing to do
			case connected:
				offline = time.Time{}
				if online.IsZero() {
					online = time.Now()
				}
				if on && !wifiBusy() && (!manual || changedSince(since)) && time.Since(online) > 30*time.Second {
					stopAP("connectée à " + ssid)
				}
			default:
				online = time.Time{}
				if offline.IsZero() {
					offline = time.Now()
				}
				if !on && !wifiBusy() && time.Since(offline) >= apAfter() && time.Since(lastTry) > 10*time.Minute {
					lastTry = time.Now()
					startAP(false)
				}
			}
			if on && manual && time.Since(since) > apManualTimeout && !wifiBusy() {
				stopAP("pas utilisé")
			}
		}
		time.Sleep(2 * time.Second)
	}
}

// changedSince: a Wi-Fi change succeeded after the clock's own Wi-Fi was opened by hand
func changedSince(t time.Time) bool {
	c := readKV(wifiChangeFile)
	return c["state"] == "ok" && int64(atoi(c["at"])) >= t.Unix()
}

func apSSID() string { return "SmartClock-" + strings.ReplaceAll(serial(), "-", "")[3:7] }

func randomDigits(n int) string {
	var b strings.Builder
	for i := 0; i < n; i++ {
		d, _ := rand.Int(rand.Reader, big.NewInt(10))
		b.WriteString(d.String())
	}
	return b.String()
}

func startAP(manual bool) {
	ap.Lock()
	defer ap.Unlock()
	if ap.on {
		return
	}
	ap.scan, ap.scanAt = scanNetworks(), time.Now() // before: the radio is free
	ssid, pass := apSSID(), randomDigits(8)
	log.Printf("hotspot: opening %s (manual %v)", ssid, manual)
	listen := apIP
	if root == "" {
		if err := apUp(ssid, pass); err != nil {
			log.Printf("hotspot: %v", err)
			writeKV(apFile+".error", "message", err.Error())
			apDown()
			return
		}
	} else if a := os.Getenv("AP_TEST_ADDR"); a != "" {
		listen = a // a PC test: only the page, on that address
	}
	var closers []io.Closer
	if root == "" {
		if c, err := serveDHCP(apIface, net.ParseIP(apIP).To4()); err != nil {
			log.Printf("hotspot: dhcp: %v", err)
		} else {
			closers = append(closers, c)
		}
		if c, err := serveDNS(apIP+":53", net.ParseIP(apIP).To4()); err != nil {
			log.Printf("hotspot: dns: %v", err)
		} else {
			closers = append(closers, c)
		}
	}
	addr := listen
	if !strings.Contains(addr, ":") {
		addr += ":80"
	}
	srv := &http.Server{Addr: addr, Handler: wifiPageHandler(), ReadHeaderTimeout: 10 * time.Second}
	ln, err := net.Listen("tcp4", addr)
	if err != nil {
		log.Printf("hotspot: page: %v", err)
	} else {
		go srv.Serve(ln)
		closers = append(closers, srv)
	}
	ap.on, ap.manual, ap.since, ap.closers = true, manual, time.Now(), closers
	os.Remove(p(apFile + ".error"))
	writeKV(apFile, "ssid", ssid, "pass", pass, "ip", apIP, "manual", boolStr(manual),
		"since", fmt.Sprint(time.Now().Unix()))
	if !manual { // asked for: the clock's screen shows its QR code already, and what to type
		notice(apNoticePrefix+" : touche ici pour le QR code qui reconnecte l'horloge.", 86400)
	}
}

func stopAP(why string) {
	ap.Lock()
	defer ap.Unlock()
	if !ap.on {
		return
	}
	log.Printf("hotspot: closing (%s)", why)
	for _, c := range ap.closers {
		c.Close()
	}
	ap.on, ap.closers = false, nil
	if root == "" {
		apDown()
	}
	os.Remove(p(apFile))
	if strings.HasPrefix(readKV(noticeFile)["text"], apNoticePrefix) {
		os.Remove(p(noticeFile))
	}
}

// apUp: the ap0 interface (asking the driver for it), hostapd, the address
func apUp(ssid, pass string) error {
	if !fileExists("/sys/class/net/" + apIface) {
		if err := driverCmd("wlan0", "AP_START 1"); err != nil {
			return fmt.Errorf("AP_START: %v", err)
		}
		if !waitFor(8*time.Second, func() bool { return fileExists("/sys/class/net/" + apIface) }) {
			return errors.New("le pilote n'a pas créé ap0")
		}
	}
	channel := 6
	conf := fmt.Sprintf(`interface=%s
driver=nl80211
ctrl_interface=/run/hostapd
ssid=%s
country_code=FR
hw_mode=g
channel=%d
ieee80211n=1
wpa=2
wpa_key_mgmt=WPA-PSK
rsn_pairwise=CCMP
wpa_passphrase=%s
`, apIface, ssid, channel, pass)
	if err := writeAtomic(p(hostapdConf), []byte(conf), 0600); err != nil {
		return err
	}
	run("ip", "link", "set", apIface, "up")
	if out, err := run("hostapd", "-B", "-P", hostapdPID, hostapdConf); err != nil {
		return fmt.Errorf("hostapd : %v %s", err, out)
	}
	run("ip", "addr", "flush", "dev", apIface)
	if out, err := run("ip", "addr", "add", apIP+"/24", "dev", apIface); err != nil {
		return fmt.Errorf("adresse : %v %s", err, out)
	}
	return nil
}

func apDown() {
	if pid := atoi(readTrim(hostapdPID)); pid > 1 {
		syscall.Kill(pid, syscall.SIGTERM)
	}
	os.Remove(p(hostapdPID))
	os.Remove(p(hostapdConf))
	run("ip", "addr", "flush", "dev", apIface)
	run("ip", "link", "set", apIface, "down")
}

// driverCmd sends one of the MT7668 driver's private commands (SIOCDEVPRIVATE+1, as Android's
// "DRIVER" commands): struct iwreq { char name[16]; { void *pointer; u16 length; ... } },
// the pointer to a buffer the driver reads 2000 bytes from.
var drvBuf [2048]byte // a global: it doesn't move while the kernel reads it

var drvMu sync.Mutex

func driverCmd(ifname, cmd string) error {
	drvMu.Lock()
	defer drvMu.Unlock()
	fd, err := syscall.Socket(syscall.AF_INET, syscall.SOCK_DGRAM, 0)
	if err != nil {
		return err
	}
	defer syscall.Close(fd)
	for i := range drvBuf {
		drvBuf[i] = 0
	}
	copy(drvBuf[:], cmd)
	var req [40]byte // sizeof(struct ifreq) on arm64
	copy(req[:15], ifname)
	binary.LittleEndian.PutUint64(req[16:], uint64(uintptr(unsafe.Pointer(&drvBuf[0]))))
	binary.LittleEndian.PutUint16(req[24:], 2000)
	_, _, e := syscall.Syscall(syscall.SYS_IOCTL, uintptr(fd), 0x89F1, uintptr(unsafe.Pointer(&req[0])))
	runtime.KeepAlive(&req)
	if e != 0 {
		return e
	}
	return nil
}

// ---- the page phones see -----------------------------------------------------------------------

func wifiPageHandler() http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /api/networks", func(w http.ResponseWriter, r *http.Request) {
		ap.Lock()
		list := ap.scan
		ap.Unlock()
		if r.URL.Query().Get("fresh") == "1" {
			if l := scanNetworks(); len(l) > 0 {
				list = l
				ap.Lock()
				ap.scan, ap.scanAt = l, time.Now()
				ap.Unlock()
			}
		}
		if list == nil {
			list = []seenNet{}
		}
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(list)
	})
	mux.HandleFunc("POST /api/connect", func(w http.ResponseWriter, r *http.Request) {
		var in struct{ SSID, Password string }
		if err := json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&in); err != nil {
			http.Error(w, "requête illisible", 400)
			return
		}
		if err := checkNetwork(in.SSID, in.Password); err != nil {
			http.Error(w, err.Error(), 400)
			return
		}
		if wifiBusy() {
			http.Error(w, "un essai est déjà en cours", 409)
			return
		}
		go wifiConnect(in.SSID, in.Password)
		w.Write([]byte(`{"ok":true}`))
	})
	mux.HandleFunc("GET /api/state", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(readKV(wifiChangeFile))
	})
	mux.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/html; charset=utf-8")
		w.Header().Set("Cache-Control", "no-store")
		page := strings.ReplaceAll(wifiPage, "{{SERIAL}}", serial())
		io.WriteString(w, page)
	})
	return mux
}

// ---- DHCP: an address for each phone that joins ------------------------------------------------

type dhcpLeases struct {
	sync.Mutex
	byMAC map[string]net.IP
	next  byte
}

func (l *dhcpLeases) get(mac string, server net.IP) net.IP {
	l.Lock()
	defer l.Unlock()
	if ip, ok := l.byMAC[mac]; ok {
		return ip
	}
	if l.next < 10 || l.next > 200 {
		l.next = 10
	}
	ip := net.IPv4(server[0], server[1], server[2], l.next).To4()
	l.next++
	l.byMAC[mac] = ip
	return ip
}

// dhcpReply answers a DISCOVER with an OFFER and a REQUEST with an ACK (or a NAK for an
// address it didn't hand out); nil for anything else
func dhcpReply(req []byte, server net.IP, leases *dhcpLeases) []byte {
	if len(req) < 240 || req[0] != 1 || req[1] != 1 || req[2] != 6 ||
		binary.BigEndian.Uint32(req[236:240]) != 0x63825363 {
		return nil
	}
	var msgType byte
	var asked net.IP
	for i := 240; i < len(req); {
		code := req[i]
		if code == 255 {
			break
		}
		if code == 0 {
			i++
			continue
		}
		if i+1 >= len(req) || i+2+int(req[i+1]) > len(req) {
			break
		}
		val := req[i+2 : i+2+int(req[i+1])]
		switch code {
		case 53:
			if len(val) == 1 {
				msgType = val[0]
			}
		case 50:
			if len(val) == 4 {
				asked = net.IP(append([]byte(nil), val...))
			}
		}
		i += 2 + int(req[i+1])
	}
	mac := net.HardwareAddr(req[28:34]).String()
	ip := leases.get(mac, server)
	var reply byte
	switch msgType {
	case 1: // DISCOVER
		reply = 2 // OFFER
	case 3: // REQUEST
		if asked == nil && !net.IP(req[12:16]).Equal(net.IPv4zero) {
			asked = net.IP(req[12:16])
		}
		if asked != nil && !asked.Equal(ip) {
			reply = 6 // NAK
		} else {
			reply = 5 // ACK
		}
	default:
		return nil
	}
	out := make([]byte, 240, 320)
	out[0], out[1], out[2] = 2, 1, 6
	copy(out[4:8], req[4:8])     // xid
	copy(out[10:12], req[10:12]) // flags
	if reply != 6 {
		copy(out[16:20], ip)
	}
	copy(out[20:24], server)
	copy(out[28:44], req[28:44]) // chaddr
	binary.BigEndian.PutUint32(out[236:240], 0x63825363)
	opt := func(code byte, val ...byte) { out = append(append(out, code, byte(len(val))), val...) }
	opt(53, reply)
	opt(54, server...)
	if reply != 6 {
		opt(51, 0, 0, 0x0e, 0x10) // an hour
		opt(1, 255, 255, 255, 0)
		opt(3, server...)
		opt(6, server...)
	}
	out = append(out, 255)
	for len(out) < 300 {
		out = append(out, 0)
	}
	return out
}

func serveDHCP(iface string, server net.IP) (io.Closer, error) {
	lc := net.ListenConfig{Control: func(network, address string, c syscall.RawConn) error {
		var serr error
		c.Control(func(fd uintptr) {
			syscall.SetsockoptInt(int(fd), syscall.SOL_SOCKET, syscall.SO_REUSEADDR, 1)
			syscall.SetsockoptInt(int(fd), syscall.SOL_SOCKET, syscall.SO_BROADCAST, 1)
			serr = syscall.SetsockoptString(int(fd), syscall.SOL_SOCKET, syscall.SO_BINDTODEVICE, iface)
		})
		return serr
	}}
	pc, err := lc.ListenPacket(context.Background(), "udp4", "0.0.0.0:67")
	if err != nil {
		return nil, err
	}
	leases := &dhcpLeases{byMAC: map[string]net.IP{}}
	go func() {
		buf := make([]byte, 1500)
		bcast := &net.UDPAddr{IP: net.IPv4bcast, Port: 68}
		for {
			n, _, err := pc.ReadFrom(buf)
			if err != nil {
				return
			}
			if out := dhcpReply(buf[:n], server, leases); out != nil {
				pc.WriteTo(out, bcast)
			}
		}
	}()
	return pc, nil
}

// ---- DNS: every name is the clock --------------------------------------------------------------

// dnsReply answers a query with one A record for ip (no record for other types)
func dnsReply(q []byte, ip net.IP) []byte {
	if len(q) < 12 || q[2]&0x80 != 0 || binary.BigEndian.Uint16(q[4:6]) != 1 {
		return nil
	}
	i := 12
	for i < len(q) && q[i] != 0 {
		if q[i]&0xc0 != 0 {
			return nil
		}
		i += int(q[i]) + 1
	}
	if i+5 > len(q) {
		return nil
	}
	qtype := binary.BigEndian.Uint16(q[i+1 : i+3])
	question := q[12 : i+5]
	out := make([]byte, 12, 64+len(question))
	copy(out[0:2], q[0:2])
	out[2] = 0x80 | (q[2] & 0x01) | 0x04 // response, authoritative, RD copied
	out[3] = 0x80                        // RA
	binary.BigEndian.PutUint16(out[4:6], 1)
	out = append(out, question...)
	if qtype == 1 { // A
		binary.BigEndian.PutUint16(out[6:8], 1)
		out = append(out, 0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4)
		out = append(out, ip.To4()...)
	}
	return out
}

func serveDNS(addr string, ip net.IP) (io.Closer, error) {
	pc, err := net.ListenPacket("udp4", addr)
	if err != nil {
		return nil, err
	}
	go func() {
		buf := make([]byte, 512)
		for {
			n, from, err := pc.ReadFrom(buf)
			if err != nil {
				return
			}
			if out := dnsReply(buf[:n], ip); out != nil {
				pc.WriteTo(out, from)
			}
		}
	}()
	return pc, nil
}
