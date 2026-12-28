package main

// The API the dashboard drives the clock with (port 8790). Every request must be signed
// with the key made when the clock was paired; nothing answers before that.

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"io"
	"log"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"syscall"
	"time"

	"smartclock-dashboard/internal/proto"
)

const (
	alarmCtl         = "/usr/local/bin/clock-alarm"
	volumeCtl        = "/usr/local/bin/clock-volume"
	usbCtl           = "/usr/local/bin/clock-usb"
	usbFile          = "/run/clock/usb"
	wakeDir          = "/usr/local/share/clock/wake"
	maxWake          = 4 // the clock face's sound chooser shows four
	radiosConf       = "/etc/clock/radios.conf"
	noticeFile       = "/run/clock/notice"
	screenW, screenH = 800, 480
)

func serve() error {
	os.MkdirAll(p("/run/clock"), 0755)
	os.WriteFile(p(agentPID), []byte(strconv.Itoa(os.Getpid())), 0644)
	s, _ := loadState()
	publishStatus(s)
	go helloLoop()
	go faceWatch()
	go hotspotLoop()
	go bootCheckWatch()
	go func() { // what its USB port does; as a charger, it takes its time as the clock starts
		if out, err := run(usbCtl, "boot"); err != nil {
			log.Printf("clock-usb boot: %v %s", err, out)
		}
	}()

	mux := http.NewServeMux()
	handle := func(pattern string, h func(w http.ResponseWriter, r *http.Request, body []byte) (any, error)) {
		mux.HandleFunc(pattern, func(w http.ResponseWriter, r *http.Request) {
			body, err := io.ReadAll(io.LimitReader(r.Body, 48<<20))
			if err != nil {
				http.Error(w, "read", http.StatusBadRequest)
				return
			}
			s, err := loadState()
			if err != nil || s.Key == "" {
				http.Error(w, "not paired", http.StatusForbidden)
				return
			}
			if err := proto.Verify(r, s.key(), body); err != nil {
				log.Printf("refused %s %s from %s: %v", r.Method, r.URL.Path, r.RemoteAddr, err)
				http.Error(w, err.Error(), http.StatusUnauthorized)
				return
			}
			out, err := h(w, r, body)
			if err != nil {
				log.Printf("%s %s: %v", r.Method, r.URL.Path, err)
				http.Error(w, err.Error(), http.StatusBadRequest)
				return
			}
			if out == nil {
				return // the handler wrote the answer itself
			}
			w.Header().Set("Content-Type", "application/json")
			json.NewEncoder(w).Encode(out)
		})
	}
	handle("GET /status", apiStatus)
	handle("GET /screenshot", apiScreenshot)
	handle("POST /brightness", apiBrightness)
	handle("POST /volume", apiVolume)
	handle("POST /alarm", apiAlarm)
	handle("POST /alarm/setting", apiAlarmSetting)
	handle("POST /alarm/{action}", apiAlarmAction)
	handle("POST /wallpaper", apiWallpaper)
	handle("GET /look", apiLook)
	handle("POST /look", apiLookSet)
	handle("GET /sounds", func(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
		return wakeSounds(), nil
	})
	handle("PUT /sounds", apiSoundPut)
	handle("DELETE /sounds", apiSoundDelete)
	handle("POST /notice", apiNotice)
	handle("POST /find", apiFind)
	handle("POST /restart-face", func(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
		exitRescue("tableau de bord")
		restart("clockface")
		return ok(), nil
	})
	handle("GET /wifi", apiWifi)
	handle("GET /wifi/scan", apiWifiScan)
	handle("POST /wifi", apiWifiAdd)
	handle("DELETE /wifi", apiWifiDelete)
	handle("POST /reboot", apiReboot)
	handle("POST /bluetooth", apiBluetooth)
	handle("POST /usb", apiUSB)
	handle("GET /logs", apiLogs)
	handle("POST /update", apiUpdate)
	handle("POST /rename", apiRename)
	handle("POST /unpair", func(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
		os.Remove(p(stateFile))
		publishStatus(state{})
		log.Printf("unpaired by the dashboard")
		return ok(), nil
	})

	addr := fmt.Sprintf(":%d", proto.AgentPort)
	if a := os.Getenv("AGENT_ADDR"); a != "" {
		addr = a
	}
	log.Printf("clock-agent %s (%s) on %s", serial(), version(), addr)
	srv := &http.Server{Addr: addr, Handler: mux, ReadHeaderTimeout: 10 * time.Second}
	return srv.ListenAndServe()
}

func ok() map[string]any { return map[string]any{"ok": true} }

// hello at start (once the network is up) and when the address changes: never a poll for
// updates, only "here I am"
func helloLoop() {
	lastIP, lastVer, done := "", "", false
	for {
		s, err := loadState()
		ip := localIP()
		if err == nil && s.Key != "" && ip != "" && (!done || ip != lastIP || version() != lastVer) {
			if err := hello(s); err != nil {
				log.Printf("hello: %v", err)
			} else {
				done, lastIP, lastVer = true, ip, version()
			}
		}
		if done {
			time.Sleep(60 * time.Second)
		} else {
			time.Sleep(20 * time.Second)
		}
	}
}

// ---- status --------------------------------------------------------------------------------

func readKV(path string) map[string]string {
	m := map[string]string{}
	b, _ := os.ReadFile(p(path))
	for _, line := range strings.Split(string(b), "\n") {
		if k, v, found := strings.Cut(line, "="); found {
			m[strings.TrimSpace(k)] = strings.TrimSpace(v)
		}
	}
	return m
}

func readTrim(path string) string {
	b, _ := os.ReadFile(p(path))
	return strings.TrimSpace(string(b))
}

// Sound: all, a wake sound's name, music or radio:ID (clock-alarm's wakeN=, else wake=)
type alarm struct {
	N     int    `json:"n"`
	On    bool   `json:"on"`
	Time  string `json:"time"`
	Days  string `json:"days"`
	Sound string `json:"sound,omitempty"`
}

func alarms() ([]alarm, map[string]string) {
	kv := readKV("/var/lib/clock/alarms")
	var out []alarm
	for i := 1; i <= 3; i++ {
		f := strings.Fields(kv[fmt.Sprintf("alarm%d", i)])
		a := alarm{N: i, Time: "07:00", Days: "Every_day", Sound: kv[fmt.Sprintf("wake%d", i)]}
		if len(f) >= 3 {
			a.On, a.Time, a.Days = f[0] == "on", f[1], f[2]
		}
		if a.Sound == "" {
			a.Sound = kv["wake"]
		}
		// a radio turned off since (radios.conf): clock-alarm plays every wake sound
		if a.Sound == "" || strings.HasPrefix(a.Sound, "radio:") && !validSound(a.Sound) {
			a.Sound = "all"
		}
		out = append(out, a)
	}
	return out, kv
}

type radio struct {
	ID       string `json:"id"`
	Category string `json:"category"`
	Name     string `json:"name"`
}

var radioIDRe = regexp.MustCompile(`^[A-Za-z0-9]{1,39}$`)

// the radios of radios.conf (id|category|name|stream), in its order
func radios() []radio {
	b, _ := os.ReadFile(p(radiosConf))
	out := []radio{}
	for _, line := range strings.Split(string(b), "\n") {
		f := strings.Split(strings.TrimRight(line, "\r"), "|")
		if strings.HasPrefix(line, "#") || len(f) < 4 || !radioIDRe.MatchString(f[0]) ||
			f[1] == "" || f[2] == "" || f[3] == "" {
			continue
		}
		out = append(out, radio{f[0], f[1], f[2]})
	}
	return out
}

// a sound clock-alarm can play
func validSound(s string) bool {
	switch {
	case s == "all" || s == "music":
		return true
	case strings.HasPrefix(s, "radio:"):
		for _, r := range radios() {
			if "radio:"+r.ID == s {
				return true
			}
		}
		return false
	default:
		return validSoundName(s) && fileExists(wakeDir+"/"+s+".wav")
	}
}

func wakeSounds() []string {
	m, _ := filepath.Glob(p(wakeDir) + "/*.wav")
	out := []string{}
	for _, f := range m {
		out = append(out, strings.TrimSuffix(filepath.Base(f), ".wav"))
	}
	sort.Strings(out)
	return out
}

func apiStatus(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	s, _ := loadState()
	al, kv := alarms()
	st := readKV("/run/clock/status")
	media := readKV("/run/clock/media")
	upd := readKV(updateFile)
	prev, hasPrev := hasRollback()
	var up float64
	fmt.Sscan(readTrim("/proc/uptime"), &up)
	var fs syscall.Statfs_t
	free := int64(-1)
	if syscall.Statfs(p("/"), &fs) == nil {
		free = int64(fs.Bavail) * int64(fs.Bsize)
	}
	temp := atoi(readTrim("/sys/class/thermal/thermal_zone0/temp"))
	_, signal := wifiLink()
	ssid := currentSSID()
	slot := ""
	for _, f := range strings.Fields(readTrim("/proc/cmdline")) {
		if strings.HasPrefix(f, "androidboot.slot_suffix=") {
			slot = strings.TrimPrefix(f, "androidboot.slot_suffix=")
		}
	}
	_, btHidden := os.Stat(p("/var/lib/clock/bt-hidden"))
	return map[string]any{
		"serial": serial(), "version": version(), "name": s.Name, "model": model,
		"ip": localIP(), "uptime_s": int64(up), "disk_free": free, "temp_c": float64(temp) / 1000,
		"wifi_ssid": ssid, "wifi_signal": signal, "slot": slot,
		"brightness": readTrim("/var/lib/clock/brightness"),
		"backlight":  atoi(readTrim("/sys/class/leds/lcd-backlight/brightness")),
		"light":      readTrim("/run/clock/light"),
		"volume":     atoi(readTrim("/var/lib/clock/volume")),
		"alarms":     al, "alarm_state": readKV("/run/clock/alarm")["state"],
		"alarm_next":   readTrim("/run/clock/alarm-next"),
		"alarm_volume": kv["volume"], "wake": kv["wake"], "dawn": atoi(kv["dawn"]),
		"snooze": snoozeMin(kv), "usb": usbPort(),
		"sound": kv["sound"], "media_alarm": kv["media"],
		"wake_sounds": wakeSounds(), "has_music": fileExists("/etc/clock/ha.conf"),
		"radios":    radios(),
		"bluetooth": st["bt"], "bluetooth_visible": btHidden != nil,
		"media": map[string]string{"state": media["state"], "title": media["title"],
			"artist": media["artist"], "source": media["source"]},
		"update": upd, "rollback_version": prev, "has_rollback": hasPrev,
		"face_running": faceRunning(), "rescue": rescueReason(),
		"wifi_ap": readKV(apFile)["ssid"], "boot_check": bootCheckPending(),
		"look": readLook(),
	}, nil
}

// snoozeMin: how long Répéter waits, minutes (clock-alarm's own rule: 9 until it's chosen)
func snoozeMin(kv map[string]string) int {
	if n := atoi(kv["snooze"]); n >= 1 && n <= 60 {
		return n
	}
	return 9
}

// usbPort: what the USB port does (clock-usb); nil when the clock doesn't say. files: this clock
// can send files (the dashboard may be newer than the clock)
func usbPort() map[string]any {
	kv := readKV(usbFile)
	if kv["state"] == "" {
		return nil
	}
	return map[string]any{"mode": kv["mode"], "state": kv["state"], "files": true}
}

func apiUSB(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Mode string `json:"mode"`
	}
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	if in.Mode != "pc" && in.Mode != "charger" && in.Mode != "files" {
		return nil, errors.New("port USB : pc, charger ou files")
	}
	done := make(chan struct{})
	go func() {
		if out, err := run(usbCtl, in.Mode); err != nil {
			log.Printf("clock-usb %s: %v %s", in.Mode, err, out)
		}
		close(done)
	}()
	select { // just after a start it waits: the state says so
	case <-done:
	case <-time.After(3 * time.Second):
	}
	return usbPort(), nil
}

func rescueReason() string {
	r, _ := inRescue()
	return r
}

func fileExists(path string) bool {
	_, err := os.Stat(p(path))
	return err == nil
}

func faceRunning() bool {
	if root != "" {
		return true
	}
	out, _ := run("pidof", "clockface")
	return out != ""
}

func wifiLink() (string, int) {
	if root != "" {
		return "test", -50
	}
	out, _ := run("iw", "dev", "wlan0", "link")
	ssid, signal := "", 0
	for _, line := range strings.Split(out, "\n") {
		line = strings.TrimSpace(line)
		if strings.HasPrefix(line, "SSID:") {
			ssid = strings.TrimSpace(strings.TrimPrefix(line, "SSID:"))
		}
		if strings.HasPrefix(line, "signal:") {
			fmt.Sscan(strings.TrimPrefix(line, "signal:"), &signal)
		}
	}
	return ssid, signal
}

// the screen as a PNG: the framebuffer is 480 x 800, turned (screen column = framebuffer
// row), bytes R, G, B, X
func apiScreenshot(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	stride := atoi(readTrim("/sys/class/graphics/fb0/stride"))
	if stride == 0 {
		stride = 480 * 4
	}
	f, err := os.Open(p("/dev/fb0"))
	if err != nil {
		return nil, err
	}
	defer f.Close()
	fb := make([]byte, stride*screenW)
	if _, err := io.ReadFull(f, fb); err != nil {
		return nil, err
	}
	img := image.NewRGBA(image.Rect(0, 0, screenW, screenH))
	for sx := 0; sx < screenW; sx++ {
		row := fb[sx*stride:]
		for sy := 0; sy < screenH; sy++ {
			o := (screenH - 1 - sy) * 4
			img.SetRGBA(sx, sy, color.RGBA{row[o], row[o+1], row[o+2], 255})
		}
	}
	w.Header().Set("Content-Type", "image/png")
	return nil, png.Encode(w, img)
}

// ---- settings --------------------------------------------------------------------------------

func apiBrightness(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Value string `json:"value"` // "auto" or 1-100
	}
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	v := in.Value
	if v != "auto" {
		n := atoi(v)
		if n < 1 || n > 100 {
			return nil, errors.New("luminosité : auto ou 1 à 100")
		}
		v = strconv.Itoa(n)
	}
	return ok(), writeAtomic(p("/var/lib/clock/brightness"), []byte(v+"\n"), 0644)
}

func apiVolume(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Value int `json:"value"`
	}
	if err := json.Unmarshal(b, &in); err != nil || in.Value < 0 || in.Value > 100 {
		return nil, errors.New("volume : 0 à 100")
	}
	out, err := run(volumeCtl, "set", strconv.Itoa(in.Value))
	if err != nil {
		return nil, fmt.Errorf("%v %s", err, out)
	}
	return ok(), nil
}

var timeRe = regexp.MustCompile(`^([01][0-9]|2[0-3]):[0-5][0-9]$`)

func apiAlarm(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in alarm
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	if in.N < 1 || in.N > 3 || !timeRe.MatchString(in.Time) {
		return nil, errors.New("réveil 1 à 3, heure HH:MM")
	}
	switch in.Days {
	case "Every_day", "Weekdays", "Weekends", "Once":
	default:
		return nil, errors.New("jours : Every_day, Weekdays, Weekends ou Once")
	}
	if in.Sound != "" && !validSound(in.Sound) {
		return nil, errors.New("son inconnu")
	}
	onoff := "off"
	if in.On {
		onoff = "on"
	}
	args := []string{"set", strconv.Itoa(in.N), onoff, in.Time, in.Days}
	if in.Sound != "" {
		args = append(args, in.Sound)
	}
	out, err := run(alarmCtl, args...)
	if err != nil {
		return nil, fmt.Errorf("%v %s", err, out)
	}
	return ok(), nil
}

func apiAlarmSetting(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Key   string `json:"key"`
		Value string `json:"value"`
	}
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	switch in.Key {
	case "dawn":
		if n := atoi(in.Value); n < 0 || n > 60 {
			return nil, errors.New("aube : 0 à 60 min")
		}
	case "snooze":
		n, err := strconv.Atoi(in.Value)
		if err != nil || n < 1 || n > 60 {
			return nil, errors.New("répéter : 1 à 60 min")
		}
		in.Key, in.Value = "snooze-min", strconv.Itoa(n)
	case "wake":
		if !validSound(in.Value) {
			return nil, errors.New("sonnerie inconnue")
		}
	default:
		return nil, errors.New("réglage inconnu")
	}
	out, err := run(alarmCtl, in.Key, in.Value)
	if err != nil {
		return nil, fmt.Errorf("%v %s", err, out)
	}
	return ok(), nil
}

func apiAlarmAction(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	a := r.PathValue("action")
	switch a {
	case "ring", "stop", "snooze":
	default:
		return nil, errors.New("ring, stop ou snooze")
	}
	if a == "ring" { // ring in the background: clock-alarm ring returns at once anyway
		args := []string{"ring"}
		if n := atoi(r.URL.Query().Get("n")); n >= 1 && n <= 3 { // with alarm n's sound
			args = append(args, strconv.Itoa(n))
		}
		out, err := run(alarmCtl, args...)
		if err != nil {
			return nil, fmt.Errorf("%v %s", err, out)
		}
		return ok(), nil
	}
	out, err := run(alarmCtl, a)
	if err != nil {
		return nil, fmt.Errorf("%v %s", err, out)
	}
	return ok(), nil
}

// a PPM, 800 x 480 (the dashboard converts pictures)
func apiWallpaper(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	which := r.URL.Query().Get("which")
	path := map[string]string{"day": "/etc/clock/wallpaper.ppm", "night": "/etc/clock/wallpaper-night.ppm"}[which]
	if path == "" {
		return nil, errors.New("which=day ou night")
	}
	if !bytes.HasPrefix(b, []byte("P6\n800 480\n255\n")) || len(b) != 15+800*480*3 {
		return nil, errors.New("image attendue : PPM 800 x 480")
	}
	if err := writeAtomic(p(path), b, 0644); err != nil {
		return nil, err
	}
	if which == "day" { // to be seen, even if another background was chosen before
		if err := setChoices(map[string]string{"background": "wallpaper"}); err != nil {
			return nil, err
		}
	}
	restart("clockface")
	return ok(), nil
}

var soundNameRe = regexp.MustCompile(`^[0-9]+-[\p{L}\p{N} '’_.()-]{1,60}$`)

func validSoundName(n string) bool { return soundNameRe.MatchString(n) && !strings.Contains(n, "..") }

func apiSoundPut(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	name := r.URL.Query().Get("name")
	if !validSoundName(name) {
		return nil, errors.New("nom : N-Nom (lettres, chiffres, espaces)")
	}
	if len(b) < 44 || string(b[0:4]) != "RIFF" || string(b[8:12]) != "WAVE" {
		return nil, errors.New("fichier WAV attendu")
	}
	if len(wakeSounds()) >= maxWake && !fileExists(wakeDir+"/"+name+".wav") {
		return nil, fmt.Errorf("%d sonneries au plus : supprimes-en une", maxWake)
	}
	if err := writeAtomic(p(wakeDir+"/"+name+".wav"), b, 0644); err != nil {
		return nil, err
	}
	restart("clockface") // its settings list the sounds at start
	return ok(), nil
}

func apiSoundDelete(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	name := r.URL.Query().Get("name")
	if !validSoundName(name) {
		return nil, errors.New("nom invalide")
	}
	if err := os.Remove(p(wakeDir + "/" + name + ".wav")); err != nil {
		return nil, err
	}
	restart("clockface")
	return ok(), nil
}

func apiNotice(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Text    string `json:"text"`
		Seconds int    `json:"seconds"`
	}
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	in.Text = strings.TrimSpace(strings.ReplaceAll(in.Text, "\n", " "))
	if in.Text == "" {
		os.Remove(p(noticeFile))
		return ok(), nil
	}
	if len([]rune(in.Text)) > 140 {
		return nil, errors.New("140 caractères au plus")
	}
	if in.Seconds <= 0 || in.Seconds > 86400 {
		in.Seconds = 600
	}
	until := time.Now().Add(time.Duration(in.Seconds) * time.Second).Unix()
	return ok(), writeAtomic(p(noticeFile), []byte(fmt.Sprintf("until=%d\ntext=%s\n", until, in.Text)), 0644)
}

func apiFind(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	until := time.Now().Add(30 * time.Second).Unix()
	writeAtomic(p(noticeFile), []byte(fmt.Sprintf("until=%d\ntext=Je suis là !\n", until)), 0644)
	if root == "" { // never on a test PC's speakers
		go func() {
			for i := 0; i < 3; i++ {
				run("aplay", "-q", "/usr/local/share/clock/sounds/chime.wav")
			}
		}()
	}
	return ok(), nil
}

func apiReboot(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	if ringing() {
		return nil, errors.New("pas pendant que le réveil sonne")
	}
	if root != "" {
		log.Printf("(test) reboot")
		return ok(), nil
	}
	go func() {
		time.Sleep(time.Second)
		exec.Command("reboot").Run()
	}()
	return ok(), nil
}

func apiBluetooth(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Visible bool `json:"visible"`
	}
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	if in.Visible {
		os.Remove(p("/var/lib/clock/bt-hidden"))
	} else {
		os.WriteFile(p("/var/lib/clock/bt-hidden"), nil, 0644)
	}
	return ok(), nil
}

func apiLogs(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	tail := func(path string, n int) string {
		data, _ := os.ReadFile(p(path))
		lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
		if len(lines) > n {
			lines = lines[len(lines)-n:]
		}
		return strings.Join(lines, "\n")
	}
	dmesg := ""
	if root == "" {
		out, _ := run("dmesg")
		l := strings.Split(out, "\n")
		if len(l) > 80 {
			l = l[len(l)-80:]
		}
		dmesg = strings.Join(l, "\n")
	}
	// the alarms' log, the screen's state and the USB port's too, after the agent's (a dashboard that only
	// shows "agent" shows them)
	agent := tail(logFile, 200)
	if al := tail("/var/log/clock-alarm.log", 80); al != "" {
		agent += "\n\n--- réveil ---\n" + al
	}
	agent += "\n\n--- écran ---\n" + screenState()
	if usb, err := run(usbCtl, "report"); err == nil {
		agent += "\n\n--- port USB ---\n" + usb
	}
	return map[string]string{"agent": agent, "alarm": tail("/var/log/clock-alarm.log", 80), "kernel": dmesg}, nil
}

// the dashboard asks the clock to check or install: the clock still fetches it itself
func apiUpdate(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Action string `json:"action"`
	}
	json.Unmarshal(b, &in)
	switch in.Action {
	case "check", "install", "rollback":
	default:
		return nil, errors.New("check, install ou rollback")
	}
	self, _ := os.Executable()
	cmd := exec.Command(self, "update", in.Action)
	cmd.Env = os.Environ()
	if err := cmd.Start(); err != nil {
		return nil, err
	}
	go cmd.Wait()
	return ok(), nil
}

func apiRename(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Name string `json:"name"`
	}
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	s, _ := loadState()
	s.Name = strings.TrimSpace(in.Name)
	if err := saveState(s); err != nil {
		return nil, err
	}
	publishStatus(s)
	return ok(), nil
}

// The backlight's state, for the logs: what autobright reads and does, and what the face shows
func screenState() string {
	mode := readTrim("/var/lib/clock/brightness")
	if mode == "" || mode == "auto" {
		mode = "auto"
	} else {
		mode += " % (réglée à la main)"
	}
	yes := func(b bool) string {
		if b {
			return "oui"
		}
		return "non"
	}
	light, ns := "?", "non"
	if st, err := os.Stat(p("/run/clock/light")); err == nil {
		light = fmt.Sprintf("%s (il y a %d s)", readTrim("/run/clock/light"),
			int(time.Since(st.ModTime()).Seconds()))
	}
	if st, err := os.Stat(p("/run/clock/nightscreen")); err == nil && time.Since(st.ModTime()) < 15*time.Second {
		ns = "oui"
	}
	_, autobright := run("pidof", "autobright")
	return fmt.Sprintf("luminosité : %s\nrétroéclairage : %s/255\nlumière de la pièce : %s\n"+
		"autobright tourne : %s\nécran de nuit : %s\nfond de nuit installé : %s\n",
		mode, readTrim("/sys/class/leds/lcd-backlight/brightness"), light,
		yes(autobright == nil), ns, yes(fileExists("/etc/clock/wallpaper-night.ppm")))
}
