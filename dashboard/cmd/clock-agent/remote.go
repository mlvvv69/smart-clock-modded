package main

// The clock used from the dashboard's À distance page: its screen, live, and a finger on it. The
// clock face listens on touchFile, a pipe, and takes what it reads there as it takes the touch
// screen (userspace/clockface/main.c: remote_read_cb). The clock's own Réglages can forbid it.

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"hash/maphash"
	"image"
	"image/jpeg"
	"io"
	"net/http"
	"os"
	"strings"
	"sync"
	"syscall"
	"time"
)

const (
	touchFile = "/run/clock/touch"
	keysConf  = "/etc/clock/keys.conf"
	maxPoints = 64 // in one go: two seconds of a moving finger
)

var errForbidden = errors.New("contrôle à distance interdit sur cette horloge")

func remoteForbidden() bool { return readKV(choicesFile)["remote"] == "0" }

// tellFace writes these lines, whole (they're less than a pipe takes at once), to the clock face
func tellFace(lines string) error {
	f, err := os.OpenFile(p(touchFile), os.O_WRONLY|syscall.O_NONBLOCK, 0)
	if err != nil { // no pipe, or nobody at the other end
		return errors.New("le cadran ne répond pas")
	}
	defer f.Close()
	if _, err := io.WriteString(f, lines); err != nil {
		return errors.New("le cadran ne suit pas")
	}
	return nil
}

// {"points":[[x,y,down],...]}: where the finger went since the last time, oldest first
func apiTouch(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Points [][]int `json:"points"`
	}
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	if len(in.Points) == 0 || len(in.Points) > maxPoints {
		return nil, errors.New("toucher refusé")
	}
	var lines strings.Builder
	for _, pt := range in.Points {
		if len(pt) != 3 || pt[0] < 0 || pt[0] >= screenW || pt[1] < 0 || pt[1] >= screenH || pt[2] < 0 || pt[2] > 1 {
			return nil, errors.New("toucher refusé")
		}
		fmt.Fprintf(&lines, "%d %d %d\n", pt[0], pt[1], pt[2])
	}
	if remoteForbidden() {
		return nil, errForbidden
	}
	return ok(), tellFace(lines.String())
}

// {"button":"up"} or "down": + and - on the clock's top, doing what keys.conf says (clockkeys)
func apiButton(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in struct {
		Button string `json:"button"`
	}
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	key := map[string]string{"up": "VOLUP", "down": "VOLDOWN"}[in.Button]
	if key == "" {
		return nil, errors.New("touche : up ou down")
	}
	if remoteForbidden() {
		return nil, errForbidden
	}
	tellFace("-\n") // someone's there: its sign; the button works without it
	if do := strings.Trim(readKV(keysConf)[key], `"`); do != "" {
		if out, err := run("sh", "-c", do); err != nil {
			return nil, fmt.Errorf("%v %s", err, out)
		}
	}
	return ok(), nil
}

// ---- the screen ------------------------------------------------------------------------------

// readScreen fills buf with the framebuffer, and gives its rows' length
func readScreen(buf []byte) ([]byte, int, error) {
	stride := atoi(readTrim("/sys/class/graphics/fb0/stride"))
	if stride == 0 {
		stride = screenH * 4
	}
	if len(buf) != stride*screenW {
		buf = make([]byte, stride*screenW)
	}
	f, err := os.Open(p("/dev/fb0"))
	if err != nil {
		return buf, stride, err
	}
	defer f.Close()
	_, err = io.ReadFull(f, buf)
	return buf, stride, err
}

// picture: the framebuffer is 480 x 800, turned (screen column = framebuffer row), bytes R, G, B, X
func picture(fb []byte, stride int, img *image.RGBA) {
	for sx := 0; sx < screenW; sx++ {
		row := fb[sx*stride : sx*stride+screenH*4]
		for sy := 0; sy < screenH; sy++ {
			s, d := row[(screenH-1-sy)*4:][:3], img.Pix[sy*img.Stride+sx*4:][:4]
			d[0], d[1], d[2], d[3] = s[0], s[1], s[2], 255
		}
	}
}

var (
	liveWait = 10 * time.Second // how long a page waits for the screen to change, then asks again
	liveSeed = maphash.MakeSeed()
	live     struct { // one look at the screen at a time, however many pages watch
		sync.Mutex
		after time.Time // the next look
		fb    []byte
		img   *image.RGBA
		id    string
		jpg   []byte
	}
)

// lookLive gives the screen as it is now, or no picture if it's still the one called last. A look
// is followed by a rest twice as long: at most a third of one of the clock's four cores is spent
// here, even when the whole screen moves, and nothing at all when nobody watches.
func lookLive(last string) (id string, jpg []byte, err error) {
	live.Lock()
	defer live.Unlock()
	time.Sleep(time.Until(live.after))
	from := time.Now()
	defer func() { live.after = time.Now().Add(max(2*time.Since(from), 70*time.Millisecond)) }()
	var stride int
	if live.fb, stride, err = readScreen(live.fb); err != nil {
		return "", nil, err
	}
	id = fmt.Sprintf("%x", maphash.Bytes(liveSeed, live.fb))
	if id == last {
		return id, nil, nil
	}
	if id != live.id {
		if live.img == nil {
			live.img = image.NewRGBA(image.Rect(0, 0, screenW, screenH))
		}
		picture(live.fb, stride, live.img)
		var out bytes.Buffer
		if err := jpeg.Encode(&out, live.img, &jpeg.Options{Quality: 78}); err != nil {
			return "", nil, err
		}
		live.id, live.jpg = id, out.Bytes()
	}
	return id, live.jpg, nil
}

// GET /live?last=ID: the screen as a JPEG as soon as it isn't the picture called ID any more, and
// what this one is called (X-Picture); an empty answer if nothing has changed for liveWait
func apiLive(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	last := r.URL.Query().Get("last")
	for end := time.Now().Add(liveWait); ; {
		id, jpg, err := lookLive(last)
		if err != nil {
			return nil, err
		}
		if jpg != nil || time.Now().After(end) {
			w.Header().Set("X-Picture", id)
			w.Header().Set("Content-Type", "image/jpeg")
			w.Write(jpg)
			return nil, nil
		}
		if r.Context().Err() != nil {
			return nil, nil
		}
	}
}
