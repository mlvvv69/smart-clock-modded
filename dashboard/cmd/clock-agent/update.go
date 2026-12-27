package main

// Updates, always asked for by the clock (the Appareil screen, or the dashboard asking the
// clock to): check, download, verify, install, and roll back when the clock face doesn't
// come back up. The previous version's files are kept, so "rollback" can put them back.

import (
	"archive/tar"
	"bytes"
	"compress/gzip"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"time"

	"smartclock-dashboard/internal/proto"
)

const (
	updateDir   = "/var/lib/clock/update"
	stagingDir  = updateDir + "/staging"
	rollbackDir = updateDir + "/rollback"
	packageFile = updateDir + "/package.tar.gz"
	lockFile    = "/run/clock/agent-update.lock"
	agentPID    = "/run/clock/agent.pid"
	maxPackage  = 256 << 20
)

type updateInfo struct {
	Available bool   `json:"available"`
	Version   string `json:"version"`
	Notes     string `json:"notes"`
	Size      int64  `json:"size"`
	SHA256    string `json:"sha256"`
}

// services started from inittab, by the file whose change needs them restarted
var restartFor = map[string][]string{
	"/usr/local/bin/clockface":       {"clockface"},
	"/etc/clock/clockface.conf":      {"clockface"},
	"/usr/local/bin/autobright":      {"autobright"},
	"/etc/clock/autobright.conf":     {"autobright"},
	"/usr/local/bin/clockkeys":       {"clockkeys"},
	"/etc/clock/keys.conf":           {"clockkeys"},
	"/usr/local/bin/weather-poll":    {"weather-poll"},
	"/usr/local/bin/ha-poll":         {"weather-poll", "ha-poll"},
	"/etc/clock/weather.conf":        {"weather-poll", "air-poll"},
	"/usr/local/bin/air-poll":        {"air-poll"},
	"/usr/local/bin/bt-media":        {"bt-media"},
	"/usr/local/bin/clock-alarm":     {"clock-alarm"},
	"/usr/local/bin/clock-bt-trust":  {"clock-bt-trust"},
	"/usr/local/bin/squeezelite":     {"squeezelite"},
	"/usr/local/bin/music-player":    {"squeezelite"},
	"/usr/local/sbin/btrelay":        {"btrelay"},
	"/etc/asound.conf":               {"squeezelite", "bluealsa-aplay"},
	"/usr/local/share/clock/sounds/": {},
	"/usr/share/fonts/clock/":        {"clockface"},
	"/usr/local/share/clock/icons/":  {"clockface"},
	"/usr/local/bin/clock-agent":     {}, // handled apart: the agent restarts last
	"/etc/clock/version":             {"clockface"},
	"/usr/local/bin/clock-volume":    {},
	"/usr/local/bin/clock-usb":       {},
}

func setUpdate(kv ...string) { writeKV(updateFile, kv...) }

// The whole update as 0-100, for the clock face's bar: the download 0-60, the install 60-97,
// done 100.
func setProgress(state, ver string, pct int) {
	setUpdate("state", state, "version", ver, "progress", strconv.Itoa(pct))
}

// progressWriter counts the download, and moves the bar from..to (once per percent)
type progressWriter struct {
	ver             string
	total, done     int64
	from, to, shown int
}

func (w *progressWriter) Write(b []byte) (int, error) {
	w.done += int64(len(b))
	if w.total > 0 {
		pct := w.from + int(int64(w.to-w.from)*w.done/w.total)
		if pct > w.to {
			pct = w.to
		}
		if pct != w.shown {
			w.shown = pct
			setProgress("downloading", w.ver, pct)
		}
	}
	return len(b), nil
}

func updateCheck() (updateInfo, error) {
	var info updateInfo
	s, err := loadState()
	if err != nil || s.Key == "" {
		setUpdate("state", "error", "message", "Horloge pas encore associée au tableau de bord")
		return info, errors.New("not paired")
	}
	setUpdate("state", "checking")
	if err := call(s, "GET", "/api/clock/update?version="+version(), nil, &info); err != nil {
		setUpdate("state", "error", "message", short(err))
		return info, err
	}
	if !info.Available {
		setUpdate("state", "none", "version", version())
		return info, nil
	}
	setUpdate("state", "available", "version", info.Version, "notes", info.Notes,
		"size", fmt.Sprint(info.Size))
	return info, nil
}

func short(err error) string {
	m := err.Error()
	if strings.Contains(m, "connection refused") || strings.Contains(m, "no route") ||
		strings.Contains(m, "timeout") || strings.Contains(m, "i/o timeout") {
		return "Tableau de bord injoignable"
	}
	if len(m) > 120 {
		m = m[:120]
	}
	return m
}

func ringing() bool {
	b, _ := os.ReadFile(p("/run/clock/alarm"))
	return strings.Contains(string(b), "state=ringing")
}

func updateInstall() error {
	if st, err := os.Stat(p(lockFile)); err == nil && time.Since(st.ModTime()) > 30*time.Minute {
		os.Remove(p(lockFile)) // left by an install that was killed
	}
	lock, err := os.OpenFile(p(lockFile), os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0644)
	if err != nil {
		return errors.New("une mise à jour est déjà en cours")
	}
	lock.Close()
	defer os.Remove(p(lockFile))

	if ringing() {
		setUpdate("state", "error", "message", "Pas pendant que le réveil sonne")
		return errors.New("ringing")
	}
	if bootCheckPending() {
		setUpdate("state", "error", "message", "Vérification du démarrage en cours : réessaie dans quelques minutes")
		return errors.New("boot check pending")
	}
	info, err := updateCheck()
	if err != nil || !info.Available {
		return err
	}
	s, _ := loadState()
	setProgress("downloading", info.Version, 0)
	if err := download(s, info); err != nil {
		setUpdate("state", "error", "message", "Téléchargement : "+short(err))
		report(s, "failed", info.Version, "téléchargement : "+err.Error())
		return err
	}
	setProgress("installing", info.Version, 60)
	previous := version()
	changed, err := install(info.Version)
	if err != nil {
		setUpdate("state", "error", "message", "Installation : "+short(err))
		report(s, "failed", info.Version, err.Error())
		return err
	}
	log.Printf("installed %s (%d files changed)", info.Version, len(changed))
	if needsReboot(changed) && linuxOnReboot() {
		exitRescue("mise à jour")
		return rebootForCheck(s, info.Version, previous, changed) // checked once restarted
	}
	setProgress("installing", info.Version, 97) // the programs restart: the face too
	if !applyChanges(changed) {
		rollback("le cadran ne redémarrait pas")
		setUpdate("state", "rolledback", "version", version(),
			"message", "Le cadran ne redémarrait pas : ancienne version remise")
		return errors.New("rolled back")
	}
	if needsReboot(changed) { // Linux on trial: checked at its next start
		rebootForCheck(s, info.Version, previous, changed)
		restartAgent(changed)
		return nil
	}
	setProgress("done", info.Version, 100)
	report(s, "installed", info.Version, fmt.Sprintf("%d fichiers changés", len(changed)))
	restartAgent(changed)
	return nil
}

func report(s state, event, ver, msg string) {
	if err := call(s, "POST", "/api/clock/report", map[string]any{
		"event": event, "version": ver, "message": msg, "current": version(),
	}, nil); err != nil {
		log.Printf("report: %v", err)
	}
}

func download(s state, info updateInfo) error {
	req, _ := http.NewRequest("GET", s.Dashboard+"/api/clock/package/"+info.Version, nil)
	proto.SignRequest(req, serial(), s.key(), nil)
	c := &http.Client{Timeout: 10 * time.Minute}
	resp, err := c.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return fmt.Errorf("%s", resp.Status)
	}
	os.MkdirAll(p(updateDir), 0700)
	f, err := os.Create(p(packageFile))
	if err != nil {
		return err
	}
	h := sha256.New()
	total := resp.ContentLength
	if total <= 0 {
		total = info.Size
	}
	pw := &progressWriter{ver: info.Version, total: total, to: 60}
	n, err := io.Copy(io.MultiWriter(f, h, pw), io.LimitReader(resp.Body, maxPackage+1))
	f.Close()
	if err != nil {
		return err
	}
	if n > maxPackage {
		return errors.New("paquet trop gros")
	}
	sum := hex.EncodeToString(h.Sum(nil))
	if sum != info.SHA256 {
		return errors.New("paquet abîmé (empreinte différente)")
	}
	if resp.Header.Get("X-Package-Mac") != proto.PackageMAC(s.key(), info.Version, sum) {
		return errors.New("paquet non signé par le tableau de bord")
	}
	return nil
}

type rollbackInfo struct {
	Version string   `json:"version"` // the version before the update
	Saved   []string `json:"saved"`   // files replaced, copies under rollbackDir
	Created []string `json:"created"` // files the update added
	Changed []string `json:"changed"`
}

// install unpacks the package and puts its files in place; it returns those that changed
func install(want string) ([]string, error) {
	os.RemoveAll(p(stagingDir))
	if err := os.MkdirAll(p(stagingDir), 0700); err != nil {
		return nil, err
	}
	m, err := unpack(p(packageFile), p(stagingDir))
	if err != nil {
		return nil, err
	}
	setProgress("installing", want, 65)
	if m.Version != want {
		return nil, fmt.Errorf("le paquet est la version %s, pas %s", m.Version, want)
	}
	for _, f := range m.Files {
		if !proto.Allowed(f) {
			return nil, fmt.Errorf("fichier interdit dans le paquet : %s", f)
		}
		if _, err := os.Stat(p(stagingDir) + "/root" + f); err != nil {
			return nil, fmt.Errorf("fichier manquant dans le paquet : %s", f)
		}
	}
	if err := installPackages(m.Packages); err != nil {
		return nil, err
	}
	setProgress("installing", want, 72)

	// what changes, and a copy of what it replaces
	rb := rollbackInfo{Version: version()}
	os.RemoveAll(p(rollbackDir))
	os.MkdirAll(p(rollbackDir), 0700)
	for _, f := range m.Files {
		newData, _ := os.ReadFile(p(stagingDir) + "/root" + f)
		old, err := os.ReadFile(p(f))
		if err == nil && bytes.Equal(old, newData) {
			continue
		}
		rb.Changed = append(rb.Changed, f)
		if err == nil {
			if err := copyFile(p(f), p(rollbackDir)+f); err != nil {
				return nil, err
			}
			rb.Saved = append(rb.Saved, f)
		} else {
			rb.Created = append(rb.Created, f)
		}
	}
	b, _ := json.MarshalIndent(rb, "", "  ")
	if err := writeAtomic(p(rollbackDir)+"/rollback.json", b, 0600); err != nil {
		return nil, err
	}
	if err := writeRollbackList(rb); err != nil { // for the initramfs (bootcheck.go)
		return nil, err
	}
	setProgress("installing", want, 80)
	for i, f := range rb.Changed {
		if err := copyFile(p(stagingDir)+"/root"+f, p(f)); err != nil {
			return nil, fmt.Errorf("%s : %v", f, err)
		}
		setProgress("installing", want, 80+15*(i+1)/len(rb.Changed))
	}
	writeAtomic(p(versionFile), []byte(m.Version+"\n"), 0644)
	os.RemoveAll(p(stagingDir))
	os.Remove(p(packageFile))
	return rb.Changed, nil
}

func installPackages(pkgs []string) error {
	var missing []string
	for _, pk := range pkgs {
		if strings.ContainsAny(pk, " ;&|$`'\"\\") || pk == "" {
			return fmt.Errorf("nom de paquet invalide : %q", pk)
		}
		if _, err := os.Stat(p("/sbin/apk")); err != nil && root != "" {
			continue // a PC test without a fake apk
		}
		if _, err := run("/sbin/apk", "info", "-e", pk); err != nil {
			missing = append(missing, pk)
		}
	}
	if len(missing) == 0 {
		return nil
	}
	log.Printf("apk add %v", missing)
	add := append([]string{"add", "--no-progress"}, missing...)
	out, err := run("/sbin/apk", add...)
	if err != nil && addedAnyway(missing, out) {
		log.Printf("apk add: %v %s; %v there all the same", err, out, missing)
		return nil
	}
	if err != nil {
		// an old package list (a version since replaced on the mirror), or the network
		// hiccuped: fetch the list again and try once more
		log.Printf("apk add: %v %s; apk update, then again", err, out)
		time.Sleep(3 * time.Second)
		run("/sbin/apk", "update", "--no-progress")
		first := out
		if out, err = run("/sbin/apk", add...); err != nil && addedAnyway(missing, first+"\n"+out) {
			log.Printf("apk add: %v %s; %v there all the same", err, out, missing)
			return nil
		}
	}
	if err != nil {
		return fmt.Errorf("paquets Alpine %v : %v %s", missing, err, out)
	}
	return nil
}

// addedAnyway: apk fails each time while any package of the clock is marked broken in its list (dbus may
// be, since the image was made: tools/mkrootfs.sh), whatever is added. What was asked for counts: there, and
// not what apk complained about ("ERROR: umtprd-1.6.8-r4: ...").
func addedAnyway(pkgs []string, said string) bool {
	for _, pk := range pkgs {
		if strings.Contains(said, "ERROR: "+pk+"-") {
			return false
		}
		if _, err := run("/sbin/apk", "info", "-e", pk); err != nil {
			return false
		}
	}
	return true
}

func unpack(pkg, dest string) (proto.Manifest, error) {
	var m proto.Manifest
	f, err := os.Open(pkg)
	if err != nil {
		return m, err
	}
	defer f.Close()
	gz, err := gzip.NewReader(f)
	if err != nil {
		return m, err
	}
	tr := tar.NewReader(gz)
	var total int64
	for {
		h, err := tr.Next()
		if err == io.EOF {
			break
		}
		if err != nil {
			return m, err
		}
		name := strings.TrimPrefix(filepath.Clean("/"+h.Name), "/")
		if name == "manifest.json" {
			b, _ := io.ReadAll(io.LimitReader(tr, 1<<20))
			if err := json.Unmarshal(b, &m); err != nil {
				return m, fmt.Errorf("manifest.json : %v", err)
			}
			continue
		}
		if !strings.HasPrefix(name, "root/") {
			continue
		}
		target := filepath.Join(dest, name)
		switch h.Typeflag {
		case tar.TypeDir:
			os.MkdirAll(target, 0755)
		case tar.TypeReg:
			total += h.Size
			if total > maxPackage*2 {
				return m, errors.New("paquet trop gros une fois décompressé")
			}
			os.MkdirAll(filepath.Dir(target), 0755)
			out, err := os.OpenFile(target, os.O_CREATE|os.O_WRONLY|os.O_TRUNC, os.FileMode(h.Mode)&0755)
			if err != nil {
				return m, err
			}
			_, err = io.Copy(out, tr)
			out.Close()
			if err != nil {
				return m, err
			}
		}
	}
	if m.Version == "" {
		return m, errors.New("pas de manifest.json dans le paquet")
	}
	return m, nil
}

// copyFile copies with the mode, through a temporary file and a rename (a program running
// from the old file keeps it until it restarts)
func copyFile(src, dst string) error {
	in, err := os.Open(src)
	if err != nil {
		return err
	}
	defer in.Close()
	st, err := in.Stat()
	if err != nil {
		return err
	}
	if err := os.MkdirAll(filepath.Dir(dst), 0755); err != nil {
		return err
	}
	tmp := dst + ".new"
	out, err := os.OpenFile(tmp, os.O_CREATE|os.O_WRONLY|os.O_TRUNC, st.Mode().Perm())
	if err != nil {
		return err
	}
	if _, err := io.Copy(out, in); err != nil {
		out.Close()
		return err
	}
	if err := out.Close(); err != nil {
		return err
	}
	os.Chmod(tmp, st.Mode().Perm())
	return os.Rename(tmp, dst)
}

// applyChanges restarts what the changed files need, and checks the clock face came back
func applyChanges(changed []string) bool {
	exitRescue("mise à jour")
	seen := map[string]bool{}
	var names []string
	face := false
	for _, f := range changed {
		for prefix, svcs := range restartFor {
			if f == prefix || (strings.HasSuffix(prefix, "/") && strings.HasPrefix(f, prefix)) {
				for _, n := range svcs {
					if n == "clock-alarm" && ringing() {
						continue
					}
					if !seen[n] {
						seen[n] = true
						names = append(names, n)
					}
					if n == "clockface" {
						face = true
					}
				}
			}
		}
	}
	sort.Strings(names)
	if !face { // the face shows the version: always restart it, and check it
		names = append(names, "clockface")
	}
	restart(names...)
	return faceHealthy()
}

// the clock face is running, and is still the same process 20 s later
func faceHealthy() bool {
	if root != "" {
		_, err := os.Stat(p("/run/clock/test-face-dies"))
		return err != nil
	}
	time.Sleep(4 * time.Second)
	first, _ := run("pidof", "clockface")
	time.Sleep(20 * time.Second)
	second, _ := run("pidof", "clockface")
	ok := first != "" && first == second
	if !ok {
		log.Printf("clock face not healthy: %q then %q", first, second)
	}
	return ok
}

// a new agent binary: the running server restarts on it (inittab starts it again)
func restartAgent(changed []string) {
	for _, f := range changed {
		if f == "/usr/local/bin/clock-agent" {
			if root != "" {
				log.Printf("(test) restart clock-agent")
				return
			}
			b, _ := os.ReadFile(p(agentPID))
			if pid := atoi(string(b)); pid > 1 {
				if proc, err := os.FindProcess(pid); err == nil {
					proc.Kill()
				}
			}
			return
		}
	}
}

func rollback(reason string) error {
	b, err := os.ReadFile(p(rollbackDir) + "/rollback.json")
	if err != nil {
		setUpdate("state", "error", "message", "Pas de version précédente gardée")
		return errors.New("nothing to roll back")
	}
	var rb rollbackInfo
	if err := json.Unmarshal(b, &rb); err != nil {
		return err
	}
	os.Remove(p(bootCheckFile))
	exitRescue("version précédente")
	for _, f := range rb.Saved {
		if err := copyFile(p(rollbackDir)+f, p(f)); err != nil {
			log.Printf("rollback %s: %v", f, err)
		}
	}
	for _, f := range rb.Created {
		os.Remove(p(f))
	}
	writeAtomic(p(versionFile), []byte(rb.Version+"\n"), 0644)
	log.Printf("rolled back to %s (%s)", rb.Version, reason)
	names := map[string]bool{"clockface": true}
	var list []string
	for _, f := range rb.Changed {
		for prefix, svcs := range restartFor {
			if f == prefix || (strings.HasSuffix(prefix, "/") && strings.HasPrefix(f, prefix)) {
				for _, n := range svcs {
					names[n] = true
				}
			}
		}
	}
	for n := range names {
		list = append(list, n)
	}
	restart(list...)
	os.RemoveAll(p(rollbackDir)) // one step back only
	if s, err := loadState(); err == nil && s.Key != "" {
		report(s, "rolledback", rb.Version, reason)
	}
	setUpdate("state", "rolledback", "version", rb.Version)
	restartAgent(rb.Changed)
	return nil
}

// hasRollback: a previous version is kept
func hasRollback() (string, bool) {
	b, err := os.ReadFile(p(rollbackDir) + "/rollback.json")
	if err != nil {
		return "", false
	}
	var rb rollbackInfo
	json.Unmarshal(b, &rb)
	return rb.Version, true
}
