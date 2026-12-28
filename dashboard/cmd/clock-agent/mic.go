package main

// What the clock's microphones hear, for the dashboard's À distance page. Never by default: it has to
// be allowed on this clock, the switch at its back has to be on, and while anyone listens the clock
// face says so on the screen ("m", told every second through touchFile). If it can't, nothing is sent.
//
// The two microphones (docs/07-audio.md) are read by arecord, mixed, brought down to a voice's 16 kHz
// and made louder when they're quiet. They're only open while a page asks for more, and nothing is kept.

import (
	"bytes"
	"encoding/binary"
	"errors"
	"io"
	"log"
	"math"
	"net/http"
	"os/exec"
	"strconv"
	"strings"
	"sync"
	"time"
)

const (
	micSwitch = "/run/clock/mic" // clockkeys: "on" or "off"
	micRate   = 16000            // what's sent: one voice, 16 bits
	micBlock  = 480 * 2 * 4      // what's read at once: 10 ms at 48 kHz, two microphones, 32 bits
	micPiece  = micRate / 10     // what a page is given at least
	micKept   = micRate / 2      // for a page that's late
	micSettle = 30               // blocks thrown away at the start: the converter clicks
)

var (
	micIdle  = 3 * time.Second // nobody has asked for that long: closed
	micCheck = time.Second

	mic struct {
		sync.Mutex
		on    bool
		asked time.Time
		pcm   []int16       // the last of it
		end   int           // how many samples there have been, those of the times before too
		err   error         // why it stopped
		news  chan struct{} // closed when there's more, or when it stops
	}
)

func micRefused() error {
	if readKV(choicesFile)["mic"] != "1" {
		return errors.New("écoute du micro interdite sur cette horloge")
	}
	if readTrim(micSwitch) != "on" {
		return errors.New("micro coupé par l'interrupteur à l'arrière de l'horloge")
	}
	return nil
}

// micTell has the clock face say that the microphones are listened to
func micTell() error {
	if err := micRefused(); err != nil {
		return err
	}
	return tellFace("m\n")
}

// micOpen (mic locked) starts listening, unless it's on already
func micOpen() error {
	mic.asked = time.Now()
	if mic.on {
		return nil
	}
	if err := micTell(); err != nil {
		return err
	}
	cmd := exec.Command(p("/usr/bin/arecord"), "-q", "-D", "hw:0,1", "-f", "S32_LE", "-c", "2", "-r", "48000",
		"-t", "raw", "--period-time=40000", "--buffer-time=400000")
	var says bytes.Buffer
	cmd.Stderr = &says
	cmd.WaitDelay = time.Second
	out, err := cmd.StdoutPipe()
	if err != nil {
		return err
	}
	if err := cmd.Start(); err != nil {
		return err
	}
	log.Printf("microphones: listened to")
	mic.on, mic.err, mic.pcm, mic.news = true, nil, nil, make(chan struct{})
	over, watched := make(chan struct{}), make(chan error, 1)
	go func() { watched <- micWatch(cmd, over) }()
	go func() {
		micRead(out)
		close(over)
		why := <-watched
		if err := cmd.Wait(); why == nil && err != nil {
			line := strings.TrimSpace(says.String())
			why = errors.New("le micro ne s'ouvre pas : " + line[strings.LastIndex(line, "\n")+1:])
		}
		log.Printf("microphones: closed (%v)", why)
		mic.Lock()
		mic.on, mic.err, mic.pcm = false, why, nil
		close(mic.news)
		mic.Unlock()
	}()
	return nil
}

var errMicIdle = errors.New("plus personne n'écoute")

// micWatch closes the microphones when nobody listens any more, or when it isn't allowed any more
func micWatch(cmd *exec.Cmd, over chan struct{}) error {
	for tick := time.NewTicker(micCheck); ; {
		select {
		case <-over:
			tick.Stop()
			return nil
		case <-tick.C:
		}
		mic.Lock()
		idle := time.Since(mic.asked) > micIdle
		mic.Unlock()
		err := errMicIdle
		if !idle {
			err = micTell()
		}
		if err != nil {
			tick.Stop()
			cmd.Process.Kill()
			return err
		}
	}
}

func micRead(from io.Reader) {
	v, raw := newVoice(), make([]byte, micBlock)
	for n := 0; ; n++ {
		if _, err := io.ReadFull(from, raw); err != nil {
			return
		}
		if n < micSettle {
			continue
		}
		mic.Lock()
		was := len(mic.pcm)
		mic.pcm = v.add(mic.pcm, raw)
		mic.end += len(mic.pcm) - was
		if len(mic.pcm) > 2*micKept {
			mic.pcm = append([]int16(nil), mic.pcm[len(mic.pcm)-micKept:]...)
		}
		close(mic.news)
		mic.news = make(chan struct{})
		mic.Unlock()
	}
}

// GET /mic?from=N: what has been heard since the sample N (without it, or if that's too old: from now
// on), a tenth of a second at least, and where it ends (X-Sound), to ask for what follows
func apiMic(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	if err := micRefused(); err != nil {
		return nil, err
	}
	mic.Lock()
	defer mic.Unlock()
	if err := micOpen(); err != nil {
		return nil, err
	}
	from, err := strconv.Atoi(r.URL.Query().Get("from"))
	if err != nil || from > mic.end || from < mic.end-len(mic.pcm) {
		from = mic.end
	}
	for late := time.After(3 * time.Second); mic.end-from < micPiece; {
		news := mic.news
		mic.Unlock()
		select {
		case <-news:
			err = nil
		case <-r.Context().Done(): // the page is left
			mic.Lock()
			return nil, nil
		case <-late:
			err = errors.New("le micro ne donne aucun son")
		}
		mic.Lock()
		if err == nil && !mic.on {
			if err = mic.err; err == nil {
				err = errors.New("le micro s'est arrêté")
			}
		}
		if err != nil {
			return nil, err
		}
	}
	from = max(from, mic.end-len(mic.pcm))
	out := make([]byte, 0, 2*(mic.end-from))
	for _, s := range mic.pcm[len(mic.pcm)-(mic.end-from):] {
		out = binary.LittleEndian.AppendUint16(out, uint16(s))
	}
	w.Header().Set("X-Sound", strconv.Itoa(mic.end))
	w.Header().Set("Content-Type", "application/octet-stream")
	w.Write(out)
	return nil, nil
}

// ---- the sound -------------------------------------------------------------------------------

// voice turns blocks of what the microphones give into what's sent
type voice struct {
	lowX, lowY float32 // takes out the constant and the rumble, under 80 Hz
	begun      bool
	past       [len(voiceFIR)]float32 // what the filter still needs of the block before
	heard      float32                // how loud it has been lately
	gain       float32
}

const (
	voiceLevel   = 0.1 // where it's brought: -20 dB
	voiceMaxGain = 32  // +30 dB: a quiet room stays quiet
)

// a low-pass at 7 kHz, for 48 kHz: what 16 kHz can't hold is taken out first
var voiceFIR = func() (h [63]float32) {
	sum, f := 0.0, [63]float64{}
	for i := range f {
		x, cut := float64(i-31), 7000.0/48000
		f[i] = 2 * cut
		if x != 0 {
			f[i] = math.Sin(2*math.Pi*cut*x) / (math.Pi * x)
		}
		f[i] *= 0.54 + 0.46*math.Cos(math.Pi*x/31)
		sum += f[i]
	}
	for i := range f {
		h[i] = float32(f[i] / sum)
	}
	return
}()

func newVoice() *voice { return &voice{gain: 1} }

func (v *voice) add(out []int16, raw []byte) []int16 {
	const n = micBlock / 8 // moments in a block
	var in [len(voiceFIR) + n]float32
	copy(in[:], v.past[:])
	for i := 0; i < n; i++ {
		l, r := int32(binary.LittleEndian.Uint32(raw[8*i:])), int32(binary.LittleEndian.Uint32(raw[8*i+4:]))
		x := (float32(l) + float32(r)) / (1 << 32)
		if !v.begun { // the constant isn't a loud sound that begins
			v.begun, v.lowX = true, x
		}
		y := x - v.lowX + 0.9896*v.lowY
		v.lowX, v.lowY = x, y
		in[len(voiceFIR)+i] = y
	}
	copy(v.past[:], in[n:])

	var block [n / 3]float32
	var power, peak float32
	for i := range block {
		at := in[3*i+3:]
		var s float32
		for k, h := range voiceFIR {
			s += h * at[k]
		}
		block[i] = s
		power += s * s
		peak = max(peak, s, -s)
	}
	// it gets quieter at once when something loud comes, and louder little by little (4 dB a second)
	v.heard = max(float32(math.Sqrt(float64(power/(n/3)))), v.heard*0.995)
	most := 0.95 / max(peak, 1e-6)
	gain := min(voiceLevel/max(v.heard, 1e-6), voiceMaxGain, most)
	from := min(v.gain, most)
	for i, s := range block {
		g := from + (gain-from)*float32(i+1)/float32(len(block))
		out = append(out, int16(max(-1, min(1, s*g))*32767))
	}
	v.gain = gain
	return out
}
