package main

// Updates that touch what runs at boot (rcS, inittab, the amp's registers...) can't be
// checked by restarting a program: the clock restarts, and must then say it came up fine.
//
// Before restarting, the agent writes /var/lib/clock/update/boot-check (tries=0). At each
// boot the initramfs (initramfs/init, in boot_a: no update ever changes it) counts the boot
// in that file; at the third boot without confirmation it puts the previous version's files
// back itself, from the rollback copy (rollback.list says which), and writes result=rolledback.
//
// Once up, the agent confirms when the clock face has been running for a minute, not in
// rescue mode, and the Wi-Fi has an address. Without that after five minutes, it restarts
// the clock (counted again). If the clock hangs, unplugging it and plugging it back in counts
// as a boot too.

import (
	"errors"
	"fmt"
	"log"
	"os"
	"os/exec"
	"strings"
	"time"
)

const (
	bootCheckFile  = updateDir + "/boot-check" // version=, previous=, tries=, result=
	rollbackList   = rollbackDir + "/rollback.list"
	confirmAfter   = 60 * time.Second
	bootCheckLimit = 5 * time.Minute
)

// bootCritical: the files only a restart really tests
func bootCritical(f string) bool {
	switch f {
	case "/etc/inittab", "/etc/clock/rcS", "/etc/clock/rc.shutdown", "/etc/clock/audio-init.sh":
		return true
	}
	return strings.HasPrefix(f, "/etc/clock/") && strings.HasSuffix(f, ".regs")
}

func needsReboot(changed []string) bool {
	for _, f := range changed {
		if bootCritical(f) {
			return true
		}
	}
	return false
}

func bootCheckPending() bool {
	return fileExists(bootCheckFile) && readKV(bootCheckFile)["result"] == ""
}

// linuxOnReboot: slot A is the one the bootloader starts (else this is a trial started from
// the PC, and a restart brings Android back)
func linuxOnReboot() bool {
	if os.Getenv("TEST_SLOT") != "" {
		return os.Getenv("TEST_SLOT") == "_a"
	}
	for _, f := range strings.Fields(readTrim("/proc/cmdline")) {
		if f == "androidboot.slot_suffix=_a" {
			return true
		}
	}
	return false
}

// rebootForCheck: arm the check and restart (after the update's report)
func rebootForCheck(s state, ver, previous string, changed []string) error {
	if err := writeAtomic(p(bootCheckFile), []byte(fmt.Sprintf("version=%s\nprevious=%s\ntries=0\n",
		ver, previous)), 0600); err != nil {
		return err
	}
	if !linuxOnReboot() {
		setUpdate("state", "done", "progress", "100", "version", ver, "message",
			"Installée ; vérifiée au prochain démarrage sous Linux")
		report(s, "installed", ver, fmt.Sprintf("%d fichiers changés ; vérifiée au prochain démarrage (Linux à l'essai)", len(changed)))
		return nil
	}
	setUpdate("state", "rebooting", "progress", "100", "version", ver, "message", "Redémarrage pour vérifier")
	report(s, "installed", ver, fmt.Sprintf("%d fichiers changés ; redémarrage pour vérifier", len(changed)))
	log.Printf("boot check: restarting to check %s", ver)
	reboot()
	return nil
}

// reboot restarts the clock, and returns only once that's asked for: "clock-agent update
// install" ends right after, and would take a goroutine with it.
func reboot() {
	time.Sleep(scaled(2 * time.Second)) // the face and the dashboard show "Redémarrage"
	if root != "" {
		log.Printf("(test) reboot")
		os.WriteFile(p("/run/clock/test-rebooted"), nil, 0644)
		return
	}
	if out, err := exec.Command("reboot").CombinedOutput(); err != nil {
		log.Printf("reboot: %v %s", err, out)
	}
	// init stops everything, this program too. Still here: restart without it.
	time.Sleep(30 * time.Second)
	log.Printf("reboot: still running after 30 s, forcing it")
	exec.Command("sync").Run()
	exec.Command("reboot", "-f").Run()
}

// bootCheckWatch (serve): report what the initramfs did, or confirm this boot
func bootCheckWatch() {
	if !fileExists(bootCheckFile) {
		return
	}
	bc := readKV(bootCheckFile)
	s, _ := loadState()
	if bc["result"] == "rolledback" {
		log.Printf("boot check: the initramfs put %s back after %s boots", bc["previous"], bc["tries"])
		os.Remove(p(bootCheckFile))
		os.RemoveAll(p(rollbackDir))
		msg := fmt.Sprintf("la version %s ne démarrait pas correctement : %s remise", bc["version"], bc["previous"])
		setUpdate("state", "rolledback", "version", version(), "message", msg)
		if s.Key != "" {
			waitFor(2*time.Minute, func() bool { return hello(s) == nil })
			report(s, "rolledback", bc["previous"], msg)
		}
		return
	}
	log.Printf("boot check: checking %s (boot %s)", bc["version"], bc["tries"])
	setUpdate("state", "checking-boot", "progress", "100", "version", bc["version"], "message", "Vérification du démarrage")
	start := time.Now()
	var goodSince time.Time
	for {
		if !bootCheckPending() {
			return // a rollback from the dashboard took it away
		}
		_, rescue := inRescue()
		good := faceRunning() && !rescue && wlanIP() != ""
		if root != "" {
			good = !fileExists("/run/clock/test-boot-bad")
		}
		switch {
		case !good:
			goodSince = time.Time{}
		case goodSince.IsZero():
			goodSince = time.Now()
		case time.Since(goodSince) >= scaled(confirmAfter):
			os.Remove(p(bootCheckFile))
			log.Printf("boot check: %s confirmed", bc["version"])
			setUpdate("state", "done", "progress", "100", "version", version(), "message", "Démarrage vérifié")
			if s.Key != "" {
				report(s, "confirmed", version(), "démarrage vérifié")
			}
			return
		}
		if time.Since(start) > scaled(bootCheckLimit) && !ringing() {
			log.Printf("boot check: %s not confirmed after %v, restarting", bc["version"], bootCheckLimit)
			setUpdate("state", "rebooting", "progress", "100", "version", bc["version"], "message", "Démarrage pas vérifié : nouvel essai")
			reboot()
			return
		}
		time.Sleep(scaled(2 * time.Second))
	}
}

// scaled shortens waits in PC tests (BOOTCHECK_SCALE=0.01)
func scaled(d time.Duration) time.Duration {
	if s := os.Getenv("BOOTCHECK_SCALE"); s != "" {
		var f float64
		fmt.Sscan(s, &f)
		if f > 0 {
			return time.Duration(float64(d) * f)
		}
	}
	return d
}

// writeRollbackList: the rollback copy, in a form the initramfs's shell reads
// (V version / S saved file / C created file)
func writeRollbackList(rb rollbackInfo) error {
	var b strings.Builder
	fmt.Fprintf(&b, "V %s\n", rb.Version)
	for _, f := range rb.Saved {
		if strings.ContainsAny(f, " \t\n") || strings.Contains(f, "..") {
			return errors.New("nom de fichier impossible : " + f)
		}
		fmt.Fprintf(&b, "S %s\n", f)
	}
	for _, f := range rb.Created {
		if strings.ContainsAny(f, " \t\n") || strings.Contains(f, "..") {
			return errors.New("nom de fichier impossible : " + f)
		}
		fmt.Fprintf(&b, "C %s\n", f)
	}
	return writeAtomic(p(rollbackList), []byte(b.String()), 0600)
}
