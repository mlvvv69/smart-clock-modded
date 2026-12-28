package main

import (
	"bytes"
	"context"
	"image/jpeg"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"syscall"
	"testing"
	"time"
)

// a clock whose clock face listens; heard gives what it was told since the last time
func faceListens(t *testing.T) (dir string, heard func() string) {
	t.Helper()
	dir = testRoot(t, `{}`)
	if err := syscall.Mkfifo(dir+touchFile, 0600); err != nil {
		t.Fatal(err)
	}
	fd, err := syscall.Open(dir+touchFile, syscall.O_RDWR|syscall.O_NONBLOCK, 0)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { syscall.Close(fd) })
	return dir, func() string {
		b := make([]byte, 4096)
		n, _ := syscall.Read(fd, b)
		if n < 0 {
			n = 0
		}
		return string(b[:n])
	}
}

func forbid(dir string) { os.WriteFile(dir+choicesFile, []byte("face=titan\nremote=0\n"), 0644) }

func TestTouch(t *testing.T) {
	dir, heard := faceListens(t)
	if _, err := apiTouch(nil, nil, []byte(`{"points":[[400,300,1],[410,300,1],[410,300,0]]}`)); err != nil {
		t.Fatal(err)
	}
	if got := heard(); got != "400 300 1\n410 300 1\n410 300 0\n" {
		t.Fatalf("the clock face heard %q", got)
	}
	for _, bad := range []string{`{}`, `{"points":[]}`, `{"points":[[800,0,1]]}`, `{"points":[[0,480,1]]}`,
		`{"points":[[-1,0,1]]}`, `{"points":[[1,2,2]]}`, `{"points":[[1,2]]}`, `{"points":[["1",2,1]]}`, `[]`, ``,
		`{"points":[` + strings.Repeat(`[1,2,1],`, 100) + `[1,2,0]]}`} {
		if _, err := apiTouch(nil, nil, []byte(bad)); err == nil {
			t.Errorf("accepted: %.60s", bad)
		}
	}
	forbid(dir)
	if _, err := apiTouch(nil, nil, []byte(`{"points":[[400,300,1]]}`)); err == nil || !strings.Contains(err.Error(), "interdit") {
		t.Errorf("forbidden on this clock: %v", err)
	}
	if got := heard(); got != "" {
		t.Errorf("heard all the same: %q", got)
	}
}

// the clock face is stopped (rescue mode), or an older one: said at once, nothing waits
func TestTouchNoFace(t *testing.T) {
	dir := testRoot(t, `{}`)
	touch := []byte(`{"points":[[400,300,1]]}`)
	if _, err := apiTouch(nil, nil, touch); err == nil || !strings.Contains(err.Error(), "cadran") {
		t.Errorf("no clock face: %v", err)
	}
	if _, err := os.Stat(dir + touchFile); err == nil {
		t.Error("a file made in its place")
	}
	syscall.Mkfifo(dir+touchFile, 0600)
	if _, err := apiTouch(nil, nil, touch); err == nil || !strings.Contains(err.Error(), "cadran") {
		t.Errorf("a clock face that stopped: %v", err)
	}
}

func TestButton(t *testing.T) {
	dir, heard := faceListens(t)
	os.WriteFile(dir+keysConf, []byte("# VOLUP=\"no\"\nVOLUP=\"echo up >> "+dir+"/did && true\"\n"+
		"VOLDOWN=\"echo down >> "+dir+"/did\"\nBOTH=\"echo both >> "+dir+"/did\"\n"), 0644)
	for _, b := range []string{"up", "down"} {
		if _, err := apiButton(nil, nil, []byte(`{"button":"`+b+`"}`)); err != nil {
			t.Fatal(err)
		}
	}
	if did := readFile(dir + "/did"); did != "up\ndown\n" {
		t.Fatalf("what the buttons are set to do: %q", did)
	}
	if got := heard(); got != "-\n-\n" { // for its sign
		t.Errorf("the clock face heard %q", got)
	}
	for _, bad := range []string{"", "both", "VOLUP", "up; reboot"} {
		if _, err := apiButton(nil, nil, []byte(`{"button":"`+bad+`"}`)); err == nil {
			t.Errorf("accepted: %q", bad)
		}
	}
	forbid(dir)
	if _, err := apiButton(nil, nil, []byte(`{"button":"up"}`)); err == nil {
		t.Error("forbidden on this clock, and done")
	}
	if did := readFile(dir + "/did"); did != "up\ndown\n" {
		t.Errorf("done all the same: %q", did)
	}
}

// the live picture: a light one, turned the right way; nothing while nothing changes
func TestLive(t *testing.T) {
	dir := testRoot(t, `{}`)
	defer func(was time.Duration) { liveWait = was }(liveWait)
	liveWait = 400 * time.Millisecond
	const stride = 480 * 4
	fb := make([]byte, stride*screenW)
	paint := func(r, g, b byte) { // the screen's top left quarter
		for sx := 0; sx < screenW/2; sx++ {
			for sy := 0; sy < screenH/2; sy++ {
				copy(fb[sx*stride+(screenH-1-sy)*4:], []byte{r, g, b, 255})
			}
		}
		os.WriteFile(dir+"/dev/fb0", fb, 0644)
	}
	get := func(last string) (id string, pic []byte, took time.Duration) {
		t.Helper()
		w, from := httptest.NewRecorder(), time.Now()
		if out, err := apiLive(w, httptest.NewRequest("GET", "/live?last="+last, nil), nil); err != nil || out != nil {
			t.Fatalf("%v %v", out, err)
		}
		return w.Header().Get("X-Picture"), w.Body.Bytes(), time.Since(from)
	}

	paint(200, 40, 20)
	id, pic, took := get("")
	img, err := jpeg.Decode(bytes.NewReader(pic))
	if err != nil || img.Bounds().Dx() != screenW || img.Bounds().Dy() != screenH {
		t.Fatalf("the picture: %v", err)
	}
	if took > liveWait/2 {
		t.Errorf("the first picture took %v", took)
	}
	near := func(x, y int, want [3]uint32) {
		t.Helper()
		r, g, b, _ := img.At(x, y).RGBA()
		for i, v := range [3]uint32{r >> 8, g >> 8, b >> 8} {
			if v+12 < want[i] || v > want[i]+12 {
				t.Errorf("at %d,%d: %d %d %d, not %v", x, y, r>>8, g>>8, b>>8, want)
				return
			}
		}
	}
	near(100, 100, [3]uint32{200, 40, 20})
	near(600, 100, [3]uint32{0, 0, 0})
	near(100, 400, [3]uint32{0, 0, 0})

	same, pic, took := get(id)
	if len(pic) != 0 || same != id || took < liveWait {
		t.Errorf("nothing changed: %d bytes, %q then %q, after %v", len(pic), id, same, took)
	}
	go func() { time.Sleep(100 * time.Millisecond); paint(20, 40, 200) }()
	next, pic, took := get(id)
	if len(pic) == 0 || next == id || took >= liveWait {
		t.Errorf("a change while it waits: %d bytes, %q then %q, after %v", len(pic), id, next, took)
	}
}

// never flat out, however fast the page asks and the screen changes; and nothing once the page is gone
func TestLivePace(t *testing.T) {
	dir := testRoot(t, `{}`)
	fb, n := make([]byte, 480*4*screenW), 0
	for end := time.Now().Add(time.Second); time.Now().Before(end); n++ {
		fb[n]++
		os.WriteFile(dir+"/dev/fb0", fb, 0644)
		if _, err := apiLive(httptest.NewRecorder(), httptest.NewRequest("GET", "/live", nil), nil); err != nil {
			t.Fatal(err)
		}
	}
	if n < 4 || n > 16 {
		t.Errorf("%d pictures in a second", n)
	}
	ctx, gone := context.WithCancel(context.Background())
	w := httptest.NewRecorder()
	apiLive(w, httptest.NewRequest("GET", "/live", nil), nil)
	id, from := w.Header().Get("X-Picture"), time.Now()
	go func() { time.Sleep(100 * time.Millisecond); gone() }()
	r, _ := http.NewRequestWithContext(ctx, "GET", "/live?last="+id, nil)
	apiLive(httptest.NewRecorder(), r, nil)
	if took := time.Since(from); took > time.Second {
		t.Errorf("still looking %v after the page is gone", took)
	}
}
