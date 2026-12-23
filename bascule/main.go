// Bascule Smart Clock: start the Lenovo Smart Clock (Gen 1) on Linux (slot A) or on Android
// (slot B), from Windows or Linux, through fastboot.
//
// The clock has two systems side by side (docs/11-gen1-slot-a.md): Linux on slot A, the
// stock Android on slot B. Switching only chooses which slot the bootloader starts
// ("fastboot set_active"); nothing is written to either system.
//
//	bascule-smartclock            a menu
//	bascule-smartclock linux      start on Linux from now on
//	bascule-smartclock android    start on Android from now on
//	bascule-smartclock etat       which one it starts
//
// fastboot comes from Google's platform-tools: next to this program (platform-tools/ or the
// same folder), or on the PATH.
//
// Build (from Linux, for both): sh build.sh
package main

import (
	"bufio"
	"context"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"time"
)

const product = "mt8167s" // the Smart Clock Gen 1's SoC, as its bootloader names it

var in = bufio.NewReader(os.Stdin)

func main() {
	fb, err := findFastboot()
	if err != nil {
		fmt.Println(err)
		pause()
		os.Exit(1)
	}
	if len(os.Args) > 1 {
		ok := run(fb, os.Args[1])
		if !ok {
			os.Exit(1)
		}
		return
	}
	for {
		fmt.Println()
		fmt.Println("=== Bascule Smart Clock ===")
		fmt.Println("  1. Passer sous Linux")
		fmt.Println("  2. Passer sous Android")
		fmt.Println("  3. Voir sur quel système l'horloge démarre")
		fmt.Println("  q. Quitter")
		fmt.Print("Ton choix : ")
		switch strings.ToLower(strings.TrimSpace(readLine())) {
		case "1":
			run(fb, "linux")
		case "2":
			run(fb, "android")
		case "3":
			run(fb, "etat")
		case "q", "":
			return
		}
	}
}

func run(fb, what string) bool {
	switch what {
	case "linux", "android", "etat":
	default:
		fmt.Println("usage : bascule-smartclock [linux | android | etat]")
		return false
	}
	if !waitForClock(fb) {
		return false
	}
	slot, err := getvar(fb, "current-slot")
	if err != nil {
		fmt.Println("Impossible de lire l'état de l'horloge :", err)
		return false
	}
	if what == "etat" {
		fmt.Printf("\nL'horloge démarre sur %s (slot %s).\n", systemName(slot), slot)
		fmt.Println("Elle reste en mode fastboot : je la redémarre normalement.")
		return reboot(fb)
	}

	want := "a"
	if what == "android" {
		want = "b"
	}
	fmt.Printf("\nActuellement : %s. Je passe sur %s...\n", systemName(slot), systemName(want))
	if out, err := fastboot(fb, 30*time.Second, "set_active", want); err != nil {
		fmt.Println("Échec du changement de système :", strings.TrimSpace(out))
		return false
	}
	if now, err := getvar(fb, "current-slot"); err != nil || now != want {
		fmt.Println("Le changement n'a pas été pris en compte (slot", now+"). Rien n'a été modifié d'autre.")
		return false
	}
	if !reboot(fb) {
		return false
	}
	fmt.Printf("\nC'est fait : l'horloge redémarre sous %s, et y redémarrera à chaque fois.\n", systemName(want))
	if want == "a" {
		fmt.Println("L'heure apparaît après environ une minute.")
	} else {
		fmt.Println("Android met une à deux minutes à démarrer (la roue Google).")
	}
	return true
}

func systemName(slot string) string {
	switch slot {
	case "a":
		return "Linux"
	case "b":
		return "Android"
	}
	return "un système inconnu"
}

func reboot(fb string) bool {
	if out, err := fastboot(fb, 30*time.Second, "reboot"); err != nil {
		fmt.Println("Le redémarrage a échoué :", strings.TrimSpace(out))
		fmt.Println("Débranche puis rebranche l'alimentation de l'horloge.")
		return false
	}
	return true
}

// Wait (up to 3 minutes) for one clock in fastboot mode, and check it's a Smart Clock Gen 1
func waitForClock(fb string) bool {
	fmt.Println()
	fmt.Println("Mets l'horloge en mode fastboot :")
	fmt.Println("  1. Relie-la au PC avec le câble USB-A <-> USB-A (port à l'arrière).")
	fmt.Println("  2. Débranche son alimentation.")
	fmt.Println("  3. Maintiens le bouton volume + et rebranche l'alimentation.")
	fmt.Println("  4. Garde le bouton appuyé 20 à 30 s : l'écran reste noir.")
	fmt.Print("J'attends l'horloge")
	deadline := time.Now().Add(3 * time.Minute)
	warned := false
	for time.Now().Before(deadline) {
		out, _ := fastboot(fb, 5*time.Second, "devices")
		var ready, noPerm int
		for _, line := range strings.Split(out, "\n") {
			switch {
			case strings.Contains(line, "no permissions"):
				noPerm++
			case strings.HasSuffix(strings.TrimSpace(line), "fastboot"):
				ready++
			}
		}
		if noPerm > 0 && !warned {
			fmt.Println("\nL'horloge est là, mais Linux ne donne pas le droit d'y accéder.")
			fmt.Println("Installe le paquet des règles USB Android : sudo apt install android-sdk-platform-tools-common")
			fmt.Println("puis débranche et rebranche le câble USB.")
			warned = true
		}
		if ready > 1 {
			fmt.Println("\nPlusieurs appareils en mode fastboot : n'en laisse qu'un branché.")
			return false
		}
		if ready == 1 {
			fmt.Println(" trouvée.")
			p, err := getvar(fb, "product")
			if err != nil || p != product {
				fmt.Printf("Cet appareil n'est pas une Smart Clock Gen 1 (product %q) : je n'y touche pas.\n", p)
				return false
			}
			return true
		}
		fmt.Print(".")
		time.Sleep(2 * time.Second)
	}
	fmt.Println("\nPas d'horloge en mode fastboot après 3 minutes.")
	if runtime.GOOS == "windows" {
		fmt.Println("Sous Windows, il faut un pilote USB pour fastboot (voir LISEZMOI.md).")
	}
	return false
}

// "fastboot getvar NAME" answers on stderr: "NAME: value"
func getvar(fb, name string) (string, error) {
	out, err := fastboot(fb, 15*time.Second, "getvar", name)
	if err != nil {
		return "", fmt.Errorf("%s", strings.TrimSpace(out))
	}
	for _, line := range strings.Split(out, "\n") {
		line = strings.TrimSpace(line)
		if strings.HasPrefix(line, name+":") {
			return strings.TrimSpace(strings.TrimPrefix(line, name+":")), nil
		}
	}
	return "", fmt.Errorf("pas de réponse pour %s", name)
}

func fastboot(fb string, timeout time.Duration, args ...string) (string, error) {
	ctx, cancel := context.WithTimeout(context.Background(), timeout)
	defer cancel()
	out, err := exec.CommandContext(ctx, fb, args...).CombinedOutput()
	return string(out), err
}

// fastboot next to this program (platform-tools/, or the same folder), else on the PATH
func findFastboot() (string, error) {
	name := "fastboot"
	if runtime.GOOS == "windows" {
		name = "fastboot.exe"
	}
	if exe, err := os.Executable(); err == nil {
		dir := filepath.Dir(exe)
		for _, p := range []string{filepath.Join(dir, "platform-tools", name), filepath.Join(dir, name)} {
			if _, err := os.Stat(p); err == nil {
				return p, nil
			}
		}
	}
	if p, err := exec.LookPath(name); err == nil {
		return p, nil
	}
	msg := "fastboot est introuvable.\n"
	if runtime.GOOS == "windows" {
		msg += "Télécharge les « SDK Platform-Tools » pour Windows :\n" +
			"  https://developer.android.com/tools/releases/platform-tools\n" +
			"et décompresse le dossier platform-tools à côté de ce programme."
	} else {
		msg += "Installe-le : sudo apt install fastboot"
	}
	return "", fmt.Errorf("%s", msg)
}

func readLine() string {
	s, _ := in.ReadString('\n')
	return s
}

// On Windows a double-clicked program's window closes at once: wait for Entrée
func pause() {
	if runtime.GOOS == "windows" {
		fmt.Print("\nAppuie sur Entrée pour fermer.")
		readLine()
	}
}
