package main

import (
	"encoding/binary"
	"math"
	"net/http/httptest"
	"os"
	"strconv"
	"strings"
	"syscall"
	"testing"
	"time"
)

// tone: a piece of what the microphones give (48 kHz, two of them, 32 bits), these frequencies
// each at this level, on a constant that isn't sound
func tone(seconds, level, constant float64, hertz ...float64) []byte {
	var out []byte
	for i := 0; i < int(seconds*48000); i++ {
		v := constant
		for _, f := range hertz {
			v += level * math.Sin(2*math.Pi*f*float64(i)/48000)
		}
		s := uint32(int32(v * math.MaxInt32))
		out = binary.LittleEndian.AppendUint32(out, s)
		out = binary.LittleEndian.AppendUint32(out, s)
	}
	return out
}

// how strong this frequency is in a piece at 16 kHz
func strength(pcm []int16, hertz float64) float64 {
	var a, b float64
	for i, v := range pcm {
		s, c := math.Sincos(2 * math.Pi * hertz * float64(i) / 16000)
		a, b = a+float64(v)/32768*s, b+float64(v)/32768*c
	}
	return 2 * math.Hypot(a, b) / float64(len(pcm))
}

func through(raw []byte) []int16 {
	v := newVoice()
	var out []int16
	for ; len(raw) >= micBlock; raw = raw[micBlock:] {
		out = v.add(out, raw[:micBlock])
	}
	return out
}

func TestVoice(t *testing.T) {
	// someone who speaks far from it: heard, without the constant, nor what 16 kHz can't hold
	out := through(tone(3, 0.003, 0.05, 1000, 10000))
	if len(out) != 3*16000 {
		t.Fatalf("%d samples for 3 seconds", len(out))
	}
	last := out[2*16000:]
	voice, ghost, still, power := strength(last, 1000), strength(last, 6000), 0.0, 0.0
	for _, v := range last {
		still += float64(v) / 32768 / float64(len(last))
		power += float64(v) / 32768 * float64(v) / 32768 / float64(len(last))
	}
	if rest := math.Sqrt(max(0, power-voice*voice/2)); rest > voice/30 {
		t.Errorf("noise of its own: %.4f, beside %.3f", rest, voice)
	}
	if voice < 0.05 || voice > 0.3 {
		t.Errorf("a far voice comes out at %.3f", voice)
	}
	if ghost > voice/50 {
		t.Errorf("10 kHz comes back as 6 kHz: %.4f, beside %.3f", ghost, voice)
	}
	if math.Abs(still) > 0.003 {
		t.Errorf("the constant is still there: %.4f", still)
	}
	// a loud one, just after a quiet moment: it's never cut
	out = through(append(tone(2, 0.001, 0, 500), tone(1, 0.9, 0, 500)...))
	cut := 0
	for _, v := range out {
		if v > 32000 || v < -32000 {
			cut++
		}
	}
	if cut > 0 {
		t.Errorf("a loud sound is cut %d times", cut)
	}
	// a room with nothing to hear isn't made loud
	for _, v := range through(tone(2, 0.00005, 0, 300)) {
		if v > 330 || v < -330 {
			t.Fatalf("silence comes out at %d", v)
		}
	}
}

func BenchmarkVoice(b *testing.B) { // a second of sound
	raw := tone(1, 0.01, 0, 440)
	for i := 0; i < b.N; i++ {
		through(raw)
	}
}

// a clock with microphones: an arecord that gives a tone and says how it was called
func micClock(t *testing.T) (dir string, heard func() string, recording func() bool) {
	t.Helper()
	dir, heard = faceListens(t)
	os.MkdirAll(dir+"/usr/bin", 0755)
	os.WriteFile(dir+"/tone", tone(0.05, 0.01, 0, 1000), 0644)
	os.WriteFile(dir+"/usr/bin/arecord", []byte("#!/bin/sh\necho \"$*\" >> "+dir+"/called; echo $$ > "+dir+"/pid\n"+
		"while cat "+dir+"/tone; do sleep 0.04; done\n"), 0755)
	os.WriteFile(dir+choicesFile, []byte("face=titan\nmic=1\n"), 0644)
	os.WriteFile(dir+micSwitch, []byte("on\n"), 0644)
	was := [2]time.Duration{micIdle, micCheck}
	micIdle, micCheck = 400*time.Millisecond, 100*time.Millisecond
	recording = func() bool {
		pid := atoi(readTrim("/pid"))
		return pid != 0 && syscall.Kill(pid, 0) == nil
	}
	t.Cleanup(func() {
		for i := 0; i < 50 && recording(); i++ {
			time.Sleep(50 * time.Millisecond)
		}
		micIdle, micCheck = was[0], was[1]
	})
	return
}

func askMic(from string) (pcm []byte, next string, err error) {
	w := httptest.NewRecorder()
	_, err = apiMic(w, httptest.NewRequest("GET", "/mic?from="+from, nil), nil)
	return w.Body.Bytes(), w.Header().Get("X-Sound"), err
}

func TestMic(t *testing.T) {
	dir, heard, recording := micClock(t)
	pcm, next, err := askMic("")
	if err != nil {
		t.Fatal(err)
	}
	if len(pcm) < 2*1600 || len(pcm)%2 != 0 {
		t.Fatalf("%d bytes", len(pcm))
	}
	if got := heard(); !strings.HasPrefix(got, "m\n") {
		t.Fatalf("listened to, and the clock face doesn't know: %q", got)
	}
	if got := readTrim("/called"); !strings.Contains(got, "hw:0,1") || !strings.Contains(got, "S32_LE") {
		t.Errorf("arecord %s", got)
	}
	for i := 0; i < 5; i++ { // one piece after another, nothing between them
		var then string
		if pcm, then, err = askMic(next); err != nil {
			t.Fatal(err)
		}
		a, _ := strconv.Atoi(next)
		b, _ := strconv.Atoi(then)
		if b-a != len(pcm)/2 {
			t.Fatalf("from %d to %d: %d samples", a, b, len(pcm)/2)
		}
		next = then
	}
	if strings.Count(readTrim("/called"), "\n") != 0 {
		t.Error("the microphones opened more than once")
	}
	if !strings.Contains(heard(), "m\n") {
		t.Error("the clock face isn't told that it goes on")
	}
	// nobody asks any more: closed
	for i := 0; recording(); i++ {
		if i > 30 {
			t.Fatal("still recording, with nobody listening")
		}
		time.Sleep(50 * time.Millisecond)
	}
	heard()
	time.Sleep(3 * micCheck)
	if got := heard(); got != "" {
		t.Errorf("closed, and the clock face is told %q", got)
	}
	// and opened again, whatever the page remembers
	if pcm, _, err = askMic(next); err != nil || len(pcm) == 0 {
		t.Errorf("listened to again: %d bytes, %v", len(pcm), err)
	}
	os.Remove(dir + "/called")
}

// it's no by default; the switch at the back and the sign on the screen have the last word
func TestMicRefused(t *testing.T) {
	dir, _, recording := micClock(t)
	refused := func(why, says string) {
		t.Helper()
		if pcm, _, err := askMic(""); err == nil || !strings.Contains(err.Error(), says) || len(pcm) != 0 {
			t.Errorf("%s: %d bytes, %v", why, len(pcm), err)
		}
		if _, err := os.Stat(dir + "/called"); err == nil {
			t.Fatalf("%s: the microphones were opened", why)
		}
	}
	for _, c := range []string{"face=titan\n", "face=titan\nmic=0\n", ""} {
		os.WriteFile(dir+choicesFile, []byte(c), 0644)
		refused("not allowed "+strconv.Quote(c), "interdite")
	}
	os.WriteFile(dir+choicesFile, []byte("mic=1\n"), 0644)
	os.WriteFile(dir+micSwitch, []byte("off\n"), 0644)
	refused("switched off at the back", "interrupteur")
	os.Remove(dir + micSwitch)
	refused("a switch nobody reads", "interrupteur")
	os.WriteFile(dir+micSwitch, []byte("on\n"), 0644)
	os.Rename(dir+touchFile, dir+"/elsewhere")
	refused("no clock face to say it", "cadran")
	os.Rename(dir+"/elsewhere", dir+touchFile)

	stops := func(why string, stop func()) {
		t.Helper()
		if _, _, err := askMic(""); err != nil {
			t.Fatalf("before %s: %v", why, err)
		}
		stop()
		for i := 0; recording(); i++ {
			if i > 6 {
				t.Fatalf("%s: still recording", why)
			}
			time.Sleep(50 * time.Millisecond)
		}
		if pcm, _, err := askMic(""); err == nil {
			t.Errorf("%s: %d bytes all the same", why, len(pcm))
		}
	}
	micIdle = time.Minute // it's not that nobody listens
	stops("switched off meanwhile", func() { os.WriteFile(dir+micSwitch, []byte("off\n"), 0644) })
	os.WriteFile(dir+micSwitch, []byte("on\n"), 0644)
	stops("the clock face gone meanwhile", func() { os.Rename(dir+touchFile, dir+"/elsewhere") })
	os.Rename(dir+"/elsewhere", dir+touchFile)
	stops("forbidden meanwhile", func() { os.WriteFile(dir+choicesFile, []byte("mic=0\n"), 0644) })
}

// microphones that don't open: said, at once
func TestMicBroken(t *testing.T) {
	dir, _, _ := micClock(t)
	os.WriteFile(dir+"/usr/bin/arecord", []byte("#!/bin/sh\necho 'arecord: main:850: audio open error: Device or resource busy' >&2\nexit 1\n"), 0755)
	from := time.Now()
	if _, _, err := askMic(""); err == nil || !strings.Contains(err.Error(), "busy") {
		t.Errorf("busy: %v", err)
	}
	if took := time.Since(from); took > time.Second {
		t.Errorf("said after %v", took)
	}
}
