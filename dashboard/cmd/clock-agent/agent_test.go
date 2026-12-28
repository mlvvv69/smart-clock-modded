package main

import (
	"encoding/binary"
	"fmt"
	"image/png"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
	"time"
)

// testRoot makes a CLOCK_ROOT for one test, with the fake wpa_cli (tests/fake-wpa_cli)
func testRoot(t *testing.T, world string) string {
	t.Helper()
	dir := t.TempDir()
	root = dir
	t.Setenv("CLOCK_ROOT", dir)
	t.Cleanup(func() { root = "" })
	for _, d := range []string{"/run/clock", "/sbin", "/var/lib/clock/update", "/etc/clock", "/dev"} {
		os.MkdirAll(dir+d, 0755)
	}
	fake, _ := filepath.Abs("../../../tests/fake-wpa_cli")
	if err := os.Symlink(fake, dir+"/sbin/wpa_cli"); err != nil {
		t.Fatal(err)
	}
	os.WriteFile(dir+"/wpa-world.json", []byte(world), 0644)
	os.WriteFile(dir+"/etc/clock/version", []byte("2026.12.01-1000\n"), 0644)
	return dir
}

func TestWifiChange(t *testing.T) {
	dir := testRoot(t, `{"OldBox":"oldpass123","NewBox":"newpass123","Café ouvert":""}`)
	// the clock starts on OldBox
	if err := wifiConnect("OldBox", "oldpass123"); err != nil {
		t.Fatal(err)
	}
	if currentSSID() != "OldBox" || wlanIP() == "" {
		t.Fatalf("not on OldBox: %v", wifiStatus())
	}

	if err := wifiConnect("NewBox", "wrongpass1"); err == nil || !strings.Contains(err.Error(), "mot de passe") {
		t.Fatalf("wrong password: %v", err)
	}
	if currentSSID() != "OldBox" {
		t.Fatalf("not back on OldBox after a wrong password: %v", wifiStatus())
	}
	if err := wifiConnect("Absent", "whatever12"); err == nil || !strings.Contains(err.Error(), "introuvable") {
		t.Fatalf("absent network: %v", err)
	}
	if len(savedNetworks()) != 1 {
		t.Fatalf("failed tries left networks behind: %v", savedNetworks())
	}

	if err := wifiConnect("NewBox", "newpass123"); err != nil {
		t.Fatal(err)
	}
	if currentSSID() != "NewBox" {
		t.Fatalf("not on NewBox: %v", wifiStatus())
	}
	nets := savedNetworks()
	if len(nets) != 2 || nets[0].Disabled || nets[1].Disabled {
		t.Fatalf("OldBox should stay as a backup, enabled: %+v", nets)
	}
	conf, _ := os.ReadFile(dir + wpaConf)
	if !strings.Contains(string(conf), "psk=") || strings.Contains(string(conf), "newpass123") {
		t.Fatalf("saved config: want the derived key, never the password:\n%s", conf)
	}
	if kv := readKV(wifiChangeFile); kv["state"] != "ok" || kv["ssid"] != "NewBox" {
		t.Fatalf("change file: %v", kv)
	}
	// the same network again replaces its entry; an open one needs no password
	if err := wifiConnect("NewBox", "newpass123"); err != nil || len(savedNetworks()) != 2 {
		t.Fatalf("again: %v %v", err, savedNetworks())
	}
	if err := wifiConnect("Café ouvert", ""); err != nil || currentSSID() != "Café ouvert" {
		t.Fatalf("open network: %v %v", err, wifiStatus())
	}
	if err := checkNetwork("x", "short"); err == nil {
		t.Fatal("a 5-character password went through")
	}
	if list := scanNetworks(); len(list) != 3 || list[0].Signal < list[1].Signal {
		t.Fatalf("scan: %+v", list)
	}
}

func TestDHCP(t *testing.T) {
	server := net.IPv4(192, 168, 4, 1).To4()
	leases := &dhcpLeases{byMAC: map[string]net.IP{}}
	req := func(msgType byte, asked net.IP) []byte {
		b := make([]byte, 240)
		b[0], b[1], b[2] = 1, 1, 6
		copy(b[4:8], []byte{1, 2, 3, 4})
		copy(b[28:34], []byte{0xaa, 0xbb, 0xcc, 0, 0, 1})
		binary.BigEndian.PutUint32(b[236:], 0x63825363)
		b = append(b, 53, 1, msgType)
		if asked != nil {
			b = append(append(b, 50, 4), asked.To4()...)
		}
		return append(b, 255)
	}
	typeOf := func(r []byte) byte {
		for i := 240; i < len(r) && r[i] != 255; i += 2 + int(r[i+1]) {
			if r[i] == 53 {
				return r[i+2]
			}
		}
		return 0
	}
	offer := dhcpReply(req(1, nil), server, leases)
	if offer == nil || typeOf(offer) != 2 || !net.IP(offer[16:20]).Equal(net.IPv4(192, 168, 4, 10)) {
		t.Fatalf("offer: %v", offer)
	}
	ack := dhcpReply(req(3, net.IPv4(192, 168, 4, 10)), server, leases)
	if typeOf(ack) != 5 || string(ack[4:8]) != "\x01\x02\x03\x04" {
		t.Fatalf("ack: %v", ack)
	}
	if nak := dhcpReply(req(3, net.IPv4(192, 168, 1, 50)), server, leases); typeOf(nak) != 6 {
		t.Fatalf("an address it didn't give: want a NAK, got %d", typeOf(nak))
	}
	if dhcpReply([]byte("junk"), server, leases) != nil {
		t.Fatal("answered junk")
	}
}

func TestDNS(t *testing.T) {
	q := func(name string, qtype uint16) []byte {
		b := []byte{0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0}
		for _, l := range strings.Split(name, ".") {
			b = append(append(b, byte(len(l))), l...)
		}
		return append(b, 0, byte(qtype>>8), byte(qtype), 0, 1)
	}
	r := dnsReply(q("connectivitycheck.gstatic.com", 1), net.IPv4(192, 168, 4, 1))
	if r == nil || r[0] != 0x12 || r[2]&0x80 == 0 || binary.BigEndian.Uint16(r[6:8]) != 1 ||
		!net.IP(r[len(r)-4:]).Equal(net.IPv4(192, 168, 4, 1)) {
		t.Fatalf("A: %v", r)
	}
	if r := dnsReply(q("example.com", 28), net.IPv4(192, 168, 4, 1)); r == nil || binary.BigEndian.Uint16(r[6:8]) != 0 {
		t.Fatalf("AAAA: want no answer, got %v", r)
	}
	if dnsReply([]byte{1, 2, 3}, net.IPv4(192, 168, 4, 1)) != nil {
		t.Fatal("answered junk")
	}
}

func TestRescue(t *testing.T) {
	dir := testRoot(t, `{}`)
	now := time.Now().Unix()
	var b strings.Builder
	for i := 0; i < 5; i++ {
		fmt.Fprintf(&b, "%d\n", now-int64(i*10))
	}
	fmt.Fprintf(&b, "%d\n", now-3600) // an old one doesn't count
	os.WriteFile(dir+faceStartsFile, []byte(b.String()), 0644)
	if n := recentStarts(crashWindow); n != 5 {
		t.Fatalf("recent starts: %d", n)
	}
	writeKV(apFile, "ssid", "SmartClock-7K2Q", "pass", "48213907")
	enterRescue("Le cadran redémarre en boucle")
	if r, on := inRescue(); !on || r != "Le cadran redémarre en boucle" {
		t.Fatalf("not in rescue: %q %v", r, on)
	}
	fb, err := os.ReadFile(dir + "/dev/fb0")
	if err != nil || len(fb) != 480*4*800 {
		t.Fatalf("framebuffer: %d bytes, %v", len(fb), err)
	}
	if out := os.Getenv("RESCUE_PNG"); out != "" { // to look at it: the built-in fonts, then the clock's
		save := func(name string) {
			f, _ := os.Create(strings.Replace(out, ".png", name+".png", 1))
			png.Encode(f, rescueImage("Le cadran redémarre en boucle"))
			f.Close()
		}
		save("-builtin")
		if fonts := os.Getenv("RESCUE_FONTS"); fonts != "" {
			os.MkdirAll(dir+"/usr/share/fonts", 0755)
			os.Symlink(fonts, dir+fontDir)
			save("-inter")
		}
	}
	exitRescue("test")
	if _, on := inRescue(); on || recentStarts(crashWindow) != 0 {
		t.Fatal("still in rescue")
	}
}

func TestBootCheck(t *testing.T) {
	dir := testRoot(t, `{}`)
	t.Setenv("BOOTCHECK_SCALE", "0.001")
	if !needsReboot([]string{"/usr/local/bin/clockface", "/etc/clock/rcS"}) || needsReboot([]string{"/etc/clock/clockface.conf"}) {
		t.Fatal("bootCritical")
	}
	if !bootCritical("/etc/clock/tas5805m-init.regs") || bootCritical("/etc/clock/weather.conf") {
		t.Fatal("bootCritical .regs")
	}
	if err := writeRollbackList(rollbackInfo{Version: "2026.12.01-1000", Saved: []string{"/etc/clock/rcS"},
		Created: []string{"/usr/local/bin/new"}}); err != nil {
		t.Fatal(err)
	}
	l, _ := os.ReadFile(dir + rollbackList)
	if string(l) != "V 2026.12.01-1000\nS /etc/clock/rcS\nC /usr/local/bin/new\n" {
		t.Fatalf("rollback.list:\n%s", l)
	}
	if writeRollbackList(rollbackInfo{Saved: []string{"/etc/a b"}}) == nil {
		t.Fatal("a name with a space went through")
	}

	// a good boot is confirmed
	os.WriteFile(dir+bootCheckFile, []byte("version=2026.12.14-1900\nprevious=2026.12.01-1000\ntries=1\n"), 0600)
	bootCheckWatch()
	if fileExists(bootCheckFile) || readKV(updateFile)["message"] != "Démarrage vérifié" {
		t.Fatalf("not confirmed: %v", readKV(updateFile))
	}
	// a bad one restarts the clock (a log line here) and stays to be counted
	os.WriteFile(dir+bootCheckFile, []byte("version=2026.12.14-1900\nprevious=2026.12.01-1000\ntries=1\n"), 0600)
	os.WriteFile(dir+"/run/clock/test-boot-bad", nil, 0644)
	bootCheckWatch()
	if !bootCheckPending() || readKV(updateFile)["state"] != "rebooting" {
		t.Fatalf("bad boot: %v", readKV(updateFile))
	}
	// what the initramfs did gets reported
	os.WriteFile(dir+bootCheckFile, []byte("version=2026.12.14-1900\nprevious=2026.12.01-1000\ntries=3\nresult=rolledback\n"), 0600)
	bootCheckWatch()
	if fileExists(bootCheckFile) || readKV(updateFile)["state"] != "rolledback" {
		t.Fatalf("rolled back by the initramfs: %v", readKV(updateFile))
	}
}

// "clock-agent update install" ends as soon as rebootForCheck returns: the restart must have
// been asked for by then (it was left to a goroutine, which went with the program, and the
// clock stayed at "Redémarrage de l'horloge" for ever)
func TestRebootAskedBeforeReturning(t *testing.T) {
	dir := t.TempDir()
	old := root
	root = dir
	defer func() { root = old }()
	t.Setenv("TEST_SLOT", "_a")
	t.Setenv("BOOTCHECK_SCALE", "0.05")
	os.MkdirAll(dir+updateDir, 0755)
	os.MkdirAll(dir+"/run/clock", 0755)
	if err := rebootForCheck(state{Dashboard: "http://127.0.0.1:1"}, "2026.12.24-1000", "2026.12.23-1000", nil); err != nil {
		t.Fatal(err)
	}
	if !fileExists("/run/clock/test-rebooted") {
		t.Fatal("rebootForCheck returned before asking for the restart")
	}
}

// the initramfs's boot_check(), run by sh on a fake root
func TestInitramfsBootCheck(t *testing.T) {
	src, err := os.ReadFile("../../../initramfs/init")
	if err != nil {
		t.Fatal(err)
	}
	s := string(src)
	start := strings.Index(s, "boot_check() {")
	end := strings.Index(s[start:], "\n}\n")
	fn := s[start : start+end+3]
	r := t.TempDir()
	files := map[string]string{
		"/etc/clock/rcS":                               "new rcS\n",
		"/etc/clock/version":                           "2026.12.14-1900\n",
		"/usr/local/bin/new":                           "added\n",
		"/var/lib/clock/update/rollback/etc/clock/rcS": "old rcS\n",
		"/var/lib/clock/update/rollback/rollback.list": "V 2026.12.01-1000\nS /etc/clock/rcS\nC /usr/local/bin/new\nS ../../etc/passwd\n",
		"/var/lib/clock/update/boot-check":             "version=2026.12.14-1900\nprevious=2026.12.01-1000\ntries=0\n",
	}
	for f, c := range files {
		os.MkdirAll(filepath.Dir(r+f), 0755)
		os.WriteFile(r+f, []byte(c), 0644)
	}
	shells := []string{"sh"}
	if bb := os.Getenv("ARM_BUSYBOX"); bb != "" { // the initramfs's own busybox, through qemu
		shells = append(shells, bb+" sh")
	}
	for _, sh := range shells {
		for f, c := range files { // back to the start
			os.WriteFile(r+f, []byte(c), 0644)
		}
		for boot := 1; boot <= 3; boot++ {
			args := append(strings.Fields(sh), "-c", "log() { echo \"$*\"; }\n"+fn+"boot_check \"$1\"", "sh", r)
			out, err := exec.Command(args[0], args[1:]...).CombinedOutput()
			if err != nil {
				t.Fatalf("%s boot %d: %v %s", sh, boot, err, out)
			}
			bc := readFile(r + "/var/lib/clock/update/boot-check")
			rcs := readFile(r + "/etc/clock/rcS")
			if boot < 3 && (!strings.Contains(bc, fmt.Sprintf("tries=%d", boot)) || rcs != "new rcS\n") {
				t.Fatalf("%s boot %d: %q %q", sh, boot, bc, rcs)
			}
			if boot == 3 {
				if !strings.Contains(bc, "result=rolledback") || rcs != "old rcS\n" ||
					readFile(r+"/etc/clock/version") != "2026.12.01-1000\n" || fileExistsAbs(r+"/usr/local/bin/new") {
					t.Fatalf("%s restore: %q %q %q", sh, bc, rcs, readFile(r+"/etc/clock/version"))
				}
			}
		}
		// once done, further boots leave it alone
		exec.Command(append(strings.Fields(sh), "-c", "log() { :; }\n"+fn+"boot_check \"$1\"", "sh", r)[0],
			append(strings.Fields(sh), "-c", "log() { :; }\n"+fn+"boot_check \"$1\"", "sh", r)[1:]...).Run()
		if !strings.Contains(readFile(r+"/var/lib/clock/update/boot-check"), "tries=3") {
			t.Fatalf("%s: counted after the restore", sh)
		}
	}
}

func readFile(f string) string { b, _ := os.ReadFile(f); return string(b) }

func fileExistsAbs(f string) bool { _, err := os.Stat(f); return err == nil }

// The download moves the clock face's bar from 0 to 60, once per percent, never back
func TestUpdateProgress(t *testing.T) {
	testRoot(t, `{}`)
	setProgress("downloading", "2026.12.15-2200", 0) // as updateInstall does first
	pw := &progressWriter{ver: "2026.12.15-2200", total: 1000, to: 60}
	var seen []int
	for i := 0; i < 100; i++ {
		pw.Write(make([]byte, 10))
		kv := readKV(updateFile)
		n, err := strconv.Atoi(kv["progress"])
		if err != nil || kv["state"] != "downloading" || kv["version"] != "2026.12.15-2200" {
			t.Fatalf("after %d bytes: %v", (i+1)*10, kv)
		}
		if len(seen) > 0 && n < seen[len(seen)-1] {
			t.Fatalf("went back: %v then %d", seen, n)
		}
		seen = append(seen, n)
	}
	if seen[0] != 0 || seen[49] != 30 || seen[99] != 60 {
		t.Fatalf("progress %d, %d, %d (want 0, 30, 60)", seen[0], seen[49], seen[99])
	}
	pw.Write(make([]byte, 500)) // more than announced: stays at 60
	if readKV(updateFile)["progress"] != "60" {
		t.Fatalf("past the end: %v", readKV(updateFile))
	}
}

// Each alarm's sound: read from wakeN= (else wake=, else all); the radios and the wake sounds
// are the only sounds accepted
func TestAlarmSounds(t *testing.T) {
	dir := testRoot(t, `{}`)
	os.MkdirAll(dir+wakeDir, 0755)
	os.WriteFile(dir+wakeDir+"/1-Réveil calme.wav", nil, 0644)
	os.WriteFile(dir+radiosConf, []byte("# a comment\nskyrock|Rap|Skyrock|https://x.test/s\n"+
		"bad id|Rap|Bad|https://x.test/b\nnostream|Rap|No stream|\nfip|Calme|FIP|https://x.test/f\n"), 0644)
	os.WriteFile(dir+"/var/lib/clock/alarms", []byte("alarm1=on 07:00 Weekdays\nalarm2=off 09:30 Weekends\n"+
		"wake=1-Réveil calme\nwake1=radio:skyrock\n"), 0644)

	r := radios()
	if len(r) != 2 || r[0] != (radio{"skyrock", "Rap", "Skyrock"}) || r[1].ID != "fip" {
		t.Fatalf("radios: %+v", r)
	}
	al, _ := alarms()
	if al[0].Sound != "radio:skyrock" || al[1].Sound != "1-Réveil calme" || al[2].Sound != "1-Réveil calme" {
		t.Fatalf("sounds: %+v", al)
	}
	os.WriteFile(dir+"/var/lib/clock/alarms", []byte("alarm1=on 07:00 Weekdays\n"), 0644)
	if al, _ = alarms(); al[0].Sound != "all" {
		t.Fatalf("no sound set: %+v", al[0])
	}
	// a radio turned off since: what it will ring with
	os.WriteFile(dir+"/var/lib/clock/alarms", []byte("alarm1=on 07:00 Weekdays\nwake=radio:gone\nwake2=radio:gone\n"+
		"wake3=radio:fip\n"), 0644)
	if al, _ = alarms(); al[0].Sound != "all" || al[1].Sound != "all" || al[2].Sound != "radio:fip" {
		t.Fatalf("a radio turned off: %+v", al)
	}
	for s, want := range map[string]bool{"all": true, "music": true, "radio:skyrock": true,
		"radio:fip": true, "1-Réveil calme": true, "radio:nostream": false, "radio:bad id": false,
		"radio:": false, "2-Absent": false, "../x": false, "": false} {
		if validSound(s) != want {
			t.Errorf("validSound(%q) = %v", s, !want)
		}
	}
}

// A package that apk can't add at first (an old package list): apk update, then again
func TestInstallPackagesRetry(t *testing.T) {
	dir := testRoot(t, `{}`)
	script := `#!/bin/sh
echo "$*" >> ` + dir + `/apk.calls
case "$1" in
info) exit 1 ;;
update) : > ` + dir + `/updated; exit 0 ;;
add) [ -e ` + dir + `/updated ] && exit 0
	echo "ERROR: unable to select packages: mpg123 (no such package)"; echo "1 error; 20 MiB in 80 packages"; exit 1 ;;
esac
`
	if err := os.WriteFile(dir+"/sbin/apk", []byte(script), 0755); err != nil {
		t.Fatal(err)
	}
	if err := installPackages([]string{"mpg123"}); err != nil {
		t.Fatalf("not installed after apk update: %v", err)
	}
	calls, _ := os.ReadFile(dir + "/apk.calls")
	if !strings.Contains(string(calls), "update") || strings.Count(string(calls), "add") != 2 {
		t.Fatalf("apk calls: %s", calls)
	}
	// still failing: the error says so
	os.WriteFile(dir+"/sbin/apk", []byte("#!/bin/sh\n[ \"$1\" = info ] && exit 1\necho '1 error'; exit 1\n"), 0755)
	if err := installPackages([]string{"mpg123"}); err == nil || !strings.Contains(err.Error(), "mpg123") {
		t.Fatalf("a failure not reported: %v", err)
	}
}

// apk ends with "1 error" when any package of the clock is marked broken in its list, even one that has
// nothing to do with what's added: the package is there, and the update goes on
func TestInstallPackagesOtherBroken(t *testing.T) {
	dir := testRoot(t, `{}`)
	apk := func(added, said string) {
		os.Remove(dir + "/added")
		os.Remove(dir + "/apk.calls")
		script := `#!/bin/sh
echo "$*" >> ` + dir + `/apk.calls
case "$1" in
info) [ -e ` + dir + `/added ]; exit ;;
add) ` + added + `
	echo "` + said + `"; echo "1 error; 66.5 MiB in 94 packages"; exit 1 ;;
esac
`
		if err := os.WriteFile(dir+"/sbin/apk", []byte(script), 0755); err != nil {
			t.Fatal(err)
		}
	}
	apk(": > "+dir+"/added", "(1/1) Installing umtprd (1.6.8-r4)")
	if err := installPackages([]string{"umtprd"}); err != nil {
		t.Fatalf("there, but the update stops: %v", err)
	}
	if calls, _ := os.ReadFile(dir + "/apk.calls"); strings.Count(string(calls), "add") != 1 {
		t.Fatalf("added again for nothing: %s", calls)
	}
	// the one that's added is the broken one: that's a failure
	apk(": > "+dir+"/added", "ERROR: umtprd-1.6.8-r4: No space left on device")
	if err := installPackages([]string{"umtprd"}); err == nil || !strings.Contains(err.Error(), "No space left") {
		t.Fatalf("a broken package taken for good: %v", err)
	}
}
