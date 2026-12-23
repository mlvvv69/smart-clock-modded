package main

// Pictures and sounds from the page, made into what the clock takes: an 800 x 480 PPM
// (cropped to fill, like the clock face does), and a WAV (MP3s decoded here).

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"image"
	_ "image/gif"
	_ "image/jpeg"
	_ "image/png"
	"io"
	"net/http"
	"regexp"
	"strconv"
	"strings"
	"time"

	"github.com/hajimehoshi/go-mp3"
	"golang.org/x/image/draw"
	_ "golang.org/x/image/webp"
)

const screenW, screenH = 800, 480

// toPPM crops a picture to the screen's shape (centred) and scales it to 800 x 480
func toPPM(data []byte) ([]byte, error) {
	src, _, err := image.Decode(bytes.NewReader(data))
	if err != nil {
		return nil, errors.New("image illisible (JPEG, PNG, WebP ou GIF)")
	}
	b := src.Bounds()
	w, h := b.Dx(), b.Dy()
	crop := b
	if w*screenH > h*screenW { // wider than the screen: crop the sides
		cw := h * screenW / screenH
		crop = image.Rect(b.Min.X+(w-cw)/2, b.Min.Y, b.Min.X+(w-cw)/2+cw, b.Max.Y)
	} else {
		ch := w * screenH / screenW
		crop = image.Rect(b.Min.X, b.Min.Y+(h-ch)/2, b.Max.X, b.Min.Y+(h-ch)/2+ch)
	}
	dst := image.NewRGBA(image.Rect(0, 0, screenW, screenH))
	draw.CatmullRom.Scale(dst, dst.Bounds(), src, crop, draw.Src, nil)
	out := bytes.NewBufferString(fmt.Sprintf("P6\n%d %d\n255\n", screenW, screenH))
	for i := 0; i < len(dst.Pix); i += 4 {
		out.Write(dst.Pix[i : i+3])
	}
	return out.Bytes(), nil
}

func apiWallpaperUpload(w http.ResponseWriter, r *http.Request) {
	c := getClock(w, r)
	if c == nil {
		return
	}
	which := r.URL.Query().Get("which")
	if which != "day" && which != "night" {
		fail(w, 400, "which=day ou night")
		return
	}
	data, err := readBody(r, 40<<20)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	ppm, err := toPPM(data)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	resp, err := agent(c, "POST", "/wallpaper?which="+which, ppm, 30*time.Second)
	if err != nil {
		fail(w, 502, "horloge injoignable")
		return
	}
	defer resp.Body.Close()
	if resp.StatusCode != 200 {
		msg, _ := io.ReadAll(resp.Body)
		fail(w, resp.StatusCode, strings.TrimSpace(string(msg)))
		return
	}
	writeJSON(w, map[string]bool{"ok": true})
}

const maxSoundSeconds = 240 // a WAV the clock agent accepts (48 MB at most)

// mp3ToWAV decodes an MP3 to 16-bit stereo PCM in a WAV, the first 4 minutes at most
func mp3ToWAV(data []byte) ([]byte, error) {
	d, err := mp3.NewDecoder(bytes.NewReader(data))
	if err != nil {
		return nil, errors.New("MP3 illisible")
	}
	rate := d.SampleRate()
	pcm, err := io.ReadAll(io.LimitReader(d, int64(rate*4*maxSoundSeconds)))
	if err != nil && len(pcm) == 0 {
		return nil, errors.New("MP3 illisible")
	}
	return wav(pcm, rate), nil
}

func wav(pcm []byte, rate int) []byte {
	var b bytes.Buffer
	b.WriteString("RIFF")
	binary.Write(&b, binary.LittleEndian, uint32(36+len(pcm)))
	b.WriteString("WAVEfmt ")
	for _, v := range []any{uint32(16), uint16(1), uint16(2), uint32(rate), uint32(rate * 4),
		uint16(4), uint16(16)} {
		binary.Write(&b, binary.LittleEndian, v)
	}
	b.WriteString("data")
	binary.Write(&b, binary.LittleEndian, uint32(len(pcm)))
	b.Write(pcm)
	return b.Bytes()
}

var cleanName = regexp.MustCompile(`[^\p{L}\p{N} '’_.()-]+`)
var numbered = regexp.MustCompile(`^([0-9]+)-`)

// a wake sound for a clock: ?name=Réveil doux; the number in front (the order "Toutes"
// plays them in) is the next free one
func apiSoundUpload(w http.ResponseWriter, r *http.Request) {
	c := getClock(w, r)
	if c == nil {
		return
	}
	name := strings.TrimSpace(cleanName.ReplaceAllString(r.URL.Query().Get("name"), ""))
	name = strings.TrimSuffix(strings.TrimSuffix(name, ".mp3"), ".wav")
	if name == "" || len([]rune(name)) > 50 {
		fail(w, 400, "donne un nom à la sonnerie")
		return
	}
	data, err := readBody(r, 60<<20)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	switch {
	case len(data) > 12 && string(data[0:4]) == "RIFF" && string(data[8:12]) == "WAVE":
	default:
		if data, err = mp3ToWAV(data); err != nil {
			fail(w, 400, "WAV ou MP3 attendu")
			return
		}
	}
	if len(data) > 47<<20 {
		fail(w, 400, "sonnerie trop longue (4 minutes au plus)")
		return
	}
	// the next number after the clock's sounds
	next := 1
	if resp, err := agent(c, "GET", "/sounds", nil, 10*time.Second); err == nil {
		var names []string
		json.NewDecoder(resp.Body).Decode(&names)
		resp.Body.Close()
		for _, n := range names {
			if m := numbered.FindStringSubmatch(n); m != nil {
				if v, _ := strconv.Atoi(m[1]); v >= next {
					next = v + 1
				}
			}
		}
	}
	full := fmt.Sprintf("%d-%s", next, name)
	resp, err := agent(c, "PUT", "/sounds?name="+urlQuery(full), data, 60*time.Second)
	if err != nil {
		fail(w, 502, "horloge injoignable")
		return
	}
	defer resp.Body.Close()
	if resp.StatusCode != 200 {
		msg, _ := io.ReadAll(resp.Body)
		fail(w, resp.StatusCode, strings.TrimSpace(string(msg)))
		return
	}
	writeJSON(w, map[string]string{"name": full})
}

func urlQuery(s string) string {
	var b strings.Builder
	for _, c := range []byte(s) {
		if (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' {
			b.WriteByte(c)
		} else {
			fmt.Fprintf(&b, "%%%02X", c)
		}
	}
	return b.String()
}
