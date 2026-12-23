package main

// Rescue mode: when the clock face keeps crashing (or isn't running at all), the agent stops
// it and draws a plain screen itself, straight into the framebuffer: the serial number, the
// address, the Wi-Fi and what to do. The dashboard keeps working, so the clock can be fixed
// from there (an update, the previous version, restarting the face). Touching the screen, or
// any button, tries the clock face again.
//
// inittab starts the face through a little loop that writes each start's time into
// /run/clock/face-starts, and waits while /run/clock/rescue exists.

import (
	"encoding/binary"
	"fmt"
	"image"
	"image/color"
	"image/draw"
	"io"
	"log"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"

	"golang.org/x/image/font"
	"golang.org/x/image/font/basicfont"
	"golang.org/x/image/font/gofont/gobold"
	"golang.org/x/image/font/gofont/goregular"
	"golang.org/x/image/font/opentype"
	"golang.org/x/image/math/fixed"
)

const (
	rescueFile     = "/run/clock/rescue"      // reason=, since=: the face is held back
	faceStartsFile = "/run/clock/face-starts" // one unix time per start (inittab)
	fontDir        = "/usr/share/fonts/clock"
	crashStarts    = 5               // this many starts ...
	crashWindow    = 3 * time.Minute // ... this close together: crashing
	faceGoneAfter  = 90 * time.Second
)

var rescueMu sync.Mutex

func inRescue() (string, bool) {
	if !fileExists(rescueFile) {
		return "", false
	}
	return readKV(rescueFile)["reason"], true
}

// recentStarts counts the clock face's starts within d
func recentStarts(d time.Duration) int {
	b, err := os.ReadFile(p(faceStartsFile))
	if err != nil {
		return 0
	}
	if len(b) > 4096 { // only the last ones matter
		lines := strings.Split(strings.TrimSpace(string(b)), "\n")
		if len(lines) > 20 {
			lines = lines[len(lines)-20:]
		}
		writeAtomic(p(faceStartsFile), []byte(strings.Join(lines, "\n")+"\n"), 0644)
		b = []byte(strings.Join(lines, "\n"))
	}
	n, now := 0, time.Now().Unix()
	for _, f := range strings.Fields(string(b)) {
		if t := int64(atoi(f)); t > 0 && now-t <= int64(d/time.Second) {
			n++
		}
	}
	return n
}

func enterRescue(reason string) {
	rescueMu.Lock()
	defer rescueMu.Unlock()
	if _, on := inRescue(); on {
		return
	}
	log.Printf("rescue mode: %s", reason)
	writeKV(rescueFile, "reason", reason, "since", fmt.Sprint(time.Now().Unix()))
	restart("clockface") // the inittab loop now waits instead of starting it again
	time.Sleep(1500 * time.Millisecond)
	drawRescue(reason)
	if s, err := loadState(); err == nil && s.Key != "" {
		go report(s, "rescue", version(), reason)
	}
}

// exitRescue lets inittab start the clock face again
func exitRescue(why string) {
	rescueMu.Lock()
	defer rescueMu.Unlock()
	if _, on := inRescue(); !on {
		return
	}
	log.Printf("leaving rescue mode (%s)", why)
	os.Remove(p(rescueFile))
	os.WriteFile(p(faceStartsFile), nil, 0644)
}

// faceWatch (serve): rescue mode when the face crashes in a loop or isn't there at all, and
// the rescue screen kept up to date (the address can change)
func faceWatch() {
	var drawn time.Time
	var goneSince time.Time
	touch := make(chan struct{}, 1) // a watchTouch is running
	for {
		if reason, on := inRescue(); on {
			if time.Since(drawn) > 20*time.Second {
				drawRescue(reason)
				drawn = time.Now()
			}
			select { // also for rescue mode asked by hand (clock-agent rescue)
			case touch <- struct{}{}:
				go func() { watchTouch(); <-touch }()
			default:
			}
		} else {
			drawn = time.Time{}
			if recentStarts(crashWindow) >= crashStarts {
				enterRescue("Le cadran redémarre en boucle")
				drawn = time.Now()
			} else if !faceRunning() && uptime() > 120 {
				if goneSince.IsZero() {
					goneSince = time.Now()
				} else if time.Since(goneSince) > faceGoneAfter {
					enterRescue("Le cadran ne démarre pas")
					drawn = time.Now()
					goneSince = time.Time{}
				}
			} else {
				goneSince = time.Time{}
			}
		}
		time.Sleep(3 * time.Second)
	}
}

func uptime() float64 {
	var up float64
	fmt.Sscan(readTrim("/proc/uptime"), &up)
	return up
}

// watchTouch: a touch or a button press tries the clock face again. Input events on arm64:
// 16 bytes of time, then type, code (16 bits) and value (32 bits).
func watchTouch() {
	if root != "" {
		return
	}
	devs, _ := filepath.Glob("/dev/input/event*")
	start := time.Now()
	hit := make(chan struct{}, 1)
	var files []*os.File
	for _, d := range devs {
		f, err := os.Open(d)
		if err != nil {
			continue
		}
		files = append(files, f)
		go func(f *os.File) {
			ev := make([]byte, 24)
			for {
				if _, err := io.ReadFull(f, ev); err != nil {
					return
				}
				typ, val := binary.LittleEndian.Uint16(ev[16:]), int32(binary.LittleEndian.Uint32(ev[20:]))
				if typ == 1 && val == 1 && time.Since(start) > 3*time.Second { // EV_KEY down
					select {
					case hit <- struct{}{}:
					default:
					}
				}
			}
		}(f)
	}
	defer func() {
		for _, f := range files {
			f.Close()
		}
	}()
	for {
		select {
		case <-hit:
			exitRescue("écran touché")
			return
		case <-time.After(2 * time.Second):
			if _, on := inRescue(); !on {
				return
			}
		}
	}
}

// ---- the rescue screen ------------------------------------------------------------------------

type faces struct{ title, text, small font.Face }

// loadFaces: the clock face's fonts, else (an update broke them?) the Go fonts built into the
// agent
func loadFaces() faces {
	parse := func(b []byte, size float64) font.Face {
		if f, err := opentype.Parse(b); err == nil {
			if face, err := opentype.NewFace(f, &opentype.FaceOptions{Size: size, DPI: 72, Hinting: font.HintingFull}); err == nil {
				return face
			}
		}
		return nil
	}
	load := func(file string, fallback []byte, size float64) font.Face {
		if b, err := os.ReadFile(p(fontDir + "/" + file)); err == nil {
			if face := parse(b, size); face != nil {
				return face
			}
		}
		if face := parse(fallback, size*0.92); face != nil {
			return face
		}
		return basicfont.Face7x13
	}
	return faces{load("Inter-SemiBold.otf", gobold.TTF, 44), load("Inter-Regular.otf", goregular.TTF, 25),
		load("Inter-Regular.otf", goregular.TTF, 20)}
}

var (
	rescueBG    = color.RGBA{0x15, 0x18, 0x1c, 255}
	rescueText  = color.RGBA{0xf2, 0xf2, 0xf0, 255}
	rescueMuted = color.RGBA{0x9a, 0xa2, 0xab, 255}
	rescueWarn  = color.RGBA{0xf0, 0xb3, 0x5a, 255}
)

// rescueImage draws the rescue screen (800 x 480)
func rescueImage(reason string) *image.RGBA {
	img := image.NewRGBA(image.Rect(0, 0, screenW, screenH))
	draw.Draw(img, img.Bounds(), &image.Uniform{rescueBG}, image.Point{}, draw.Src)
	f := loadFaces()
	text := func(face font.Face, c color.Color, x, y int, s string) {
		d := &font.Drawer{Dst: img, Src: &image.Uniform{c}, Face: face, Dot: fixed.P(x, y)}
		d.DrawString(s)
	}
	text(f.title, rescueText, 48, 82, "Mode secours")
	text(f.text, rescueWarn, 48, 124, reason)

	ip := wlanIP()
	if ip == "" {
		ip = "pas de réseau"
	}
	ssid := currentSSID()
	if ssid == "" {
		ssid = "non connecté"
	}
	rows := [][2]string{{"Numéro de série", serial()}, {"Adresse IP", ip}, {"Wi-Fi", ssid}, {"Version", version()}}
	if ap := readKV(apFile); ap["ssid"] != "" {
		rows = append(rows, [2]string{"Wi-Fi de secours", ap["ssid"]},
			[2]string{"Mot de passe", ap["pass"]}, [2]string{"Puis ouvrir", "http://" + apIP})
	}
	y, step := 180, 40
	if len(rows) > 5 {
		y, step = 172, 36
	}
	for _, r := range rows {
		text(f.text, rescueMuted, 48, y, r[0])
		text(f.text, rescueText, 300, y, r[1])
		y += step
	}
	text(f.small, rescueMuted, 48, 432, "Touchez l'écran pour relancer le cadran.")
	text(f.small, rescueMuted, 48, 458, "Le tableau de bord peut toujours réparer l'horloge.")
	return img
}

func drawRescue(reason string) {
	if err := writeFB(rescueImage(reason)); err != nil {
		log.Printf("rescue screen: %v", err)
	}
}

// writeFB puts an 800 x 480 image on the screen: the framebuffer is 480 x 800, turned
// (screen column = framebuffer row), bytes R, G, B, X
func writeFB(img *image.RGBA) error {
	stride := atoi(readTrim("/sys/class/graphics/fb0/stride"))
	if stride == 0 {
		stride = screenH * 4
	}
	buf := make([]byte, stride*screenW)
	for sx := 0; sx < screenW; sx++ {
		row := buf[sx*stride:]
		for sy := 0; sy < screenH; sy++ {
			c := img.RGBAAt(sx, sy)
			o := (screenH - 1 - sy) * 4
			row[o], row[o+1], row[o+2] = c.R, c.G, c.B
		}
	}
	flags := os.O_WRONLY
	if root != "" {
		flags |= os.O_CREATE
	}
	fb, err := os.OpenFile(p("/dev/fb0"), flags, 0644)
	if err != nil {
		return err
	}
	defer fb.Close()
	_, err = fb.WriteAt(buf, 0)
	return err
}
