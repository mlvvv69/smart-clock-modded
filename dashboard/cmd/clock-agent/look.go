package main

// The clock's look (its Réglages: the face, its colour, the background, the glass...), for the
// dashboard's Cadran page. The clock face says what's in use and what there is to choose from in
// lookFile; a choice made on the page goes into choicesFile, the one the clock face keeps its own
// in, and which it applies within half a second (userspace/clockface/main.c: publish_look,
// watch_choices). An older clock face has no lookFile: no such page then.

import (
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"os"
	"regexp"
	"sort"
	"strings"
	"sync"
)

const (
	lookFile    = "/run/clock/look"
	choicesFile = "/var/lib/clock/face"
)

type faceInfo struct {
	Key    string `json:"key"`
	Name   string `json:"name"`
	Colour bool   `json:"colour"` // takes the colour chosen
	Back   bool   `json:"back"`   // the background shows behind it
}

type backInfo struct {
	Key  string `json:"key"`
	Name string `json:"name"`
}

type look struct {
	Face       string     `json:"face"`
	Colour     string     `json:"colour"` // rrggbb; "": the face's own
	Background string     `json:"background"`
	Glass      string     `json:"glass"`
	Icons      string     `json:"icons"`
	Night      string     `json:"night"` // "22:00-07:00" or "off"
	Sky        bool       `json:"sky"`
	Rain       bool       `json:"rain"`
	Summary    bool       `json:"summary"`
	Stars      *bool      `json:"stars,omitempty"`     // the night screen is the sky; nil: a face without it
	StarLight  string     `json:"starlight,omitempty"` // how bright: low, medium, high
	Remote     *bool      `json:"remote,omitempty"`    // may be used from the dashboard; nil: a face that can't
	Mic        *bool      `json:"mic,omitempty"`       // its microphones may be listened to; nil: the same
	Picture    bool       `json:"picture"`             // there's a wallpaper
	Colours    []string   `json:"colours"`
	Backs      []backInfo `json:"backgrounds"`
	Faces      []faceInfo `json:"faces"`
}

// nil: the clock face doesn't say (an older one, or not started yet)
func readLook() *look {
	kv := readKV(lookFile)
	if kv["face"] == "" || kv["faces"] == "" {
		return nil
	}
	l := &look{Face: kv["face"], Colour: kv["colour"], Background: kv["background"], Glass: kv["glass"],
		Icons: kv["icons"], Night: kv["night"], Sky: kv["sky"] == "1", Rain: kv["rain"] == "1",
		Summary: kv["summary"] == "1", Picture: kv["picture"] == "1"}
	if v, ok := kv["stars"]; ok {
		on := v == "1"
		l.Stars, l.StarLight = &on, kv["starlight"]
	}
	if v, ok := kv["remote"]; ok {
		on := v == "1"
		l.Remote = &on
	}
	if v, ok := kv["mic"]; ok {
		on := v == "1"
		l.Mic = &on
	}
	if kv["colours"] != "" {
		l.Colours = strings.Split(kv["colours"], ",")
	}
	for _, b := range strings.Split(kv["backgrounds"], ";") {
		if key, name, ok := strings.Cut(b, "|"); ok {
			l.Backs = append(l.Backs, backInfo{key, name})
		}
	}
	for _, f := range strings.Split(kv["faces"], ";") {
		if p := strings.Split(f, "|"); len(p) >= 4 {
			l.Faces = append(l.Faces, faceInfo{p[0], p[1], p[2] == "1", p[3] == "1"})
		}
	}
	return l
}

func apiLook(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	l := readLook()
	if l == nil {
		return nil, errOldFace
	}
	return l, nil
}

var (
	errOldFace = errors.New("ce cadran ne se règle pas d'ici : mets l'horloge à jour")
	nightRe    = regexp.MustCompile(`^([01][0-9]|2[0-3]):[0-5][0-9]-([01][0-9]|2[0-3]):[0-5][0-9]$`)
	colourRe   = regexp.MustCompile(`^[0-9a-f]{6}$`)
	lookValues = map[string][]string{
		"glass":     {"liquid", "frosted"},
		"icons":     {"line", "ha"},
		"starlight": {"low", "medium", "high"},
	}
)

func oneOf(v string, all []string) bool {
	for _, a := range all {
		if a == v {
			return true
		}
	}
	return false
}

// {"face":"titan"}, {"colour":"ff9f0a"}, {"sky":false}...: one or several, only what changes
func apiLookSet(w http.ResponseWriter, r *http.Request, b []byte) (any, error) {
	var in map[string]any
	if err := json.Unmarshal(b, &in); err != nil {
		return nil, err
	}
	l := readLook()
	if l == nil {
		return nil, errOldFace
	}
	set := map[string]string{}
	for k, val := range in {
		v, isText := val.(string)
		good := false
		switch k {
		case "face":
			for _, f := range l.Faces {
				good = good || isText && f.Key == v
			}
		case "colour":
			good = isText && (v == "" || colourRe.MatchString(v))
		case "background":
			if v == "wallpaper" && !l.Picture {
				return nil, errors.New("pas encore de photo : envoie-la depuis Fonds et sonneries")
			}
			for _, b := range l.Backs {
				good = good || isText && b.Key == v
			}
		case "glass", "icons", "starlight":
			good = isText && oneOf(v, lookValues[k]) && (k != "starlight" || l.Stars != nil)
		case "night":
			good = v == "off" || nightRe.MatchString(v) && v[:5] != v[6:]
		case "sky", "rain", "summary", "stars", "remote", "mic":
			var on bool
			on, good = val.(bool)
			good = good && (k != "stars" || l.Stars != nil) && (k != "remote" || l.Remote != nil) && (k != "mic" || l.Mic != nil)
			v = "0"
			if on {
				v = "1"
			}
		}
		if !good {
			return nil, fmt.Errorf("réglage refusé : %s", k)
		}
		set[k] = v
	}
	return ok(), setChoices(set)
}

var choicesMu sync.Mutex

// setChoices changes these in the clock face's file, and leaves the others ("" takes one out)
func setChoices(set map[string]string) error {
	choicesMu.Lock()
	defer choicesMu.Unlock()
	old, err := os.ReadFile(p(choicesFile))
	if err != nil && !os.IsNotExist(err) {
		return err
	}
	var out []string
	for _, line := range strings.Split(string(old), "\n") {
		k, _, _ := strings.Cut(line, "=")
		if _, changes := set[k]; line != "" && !changes {
			out = append(out, line)
		}
	}
	keys := make([]string, 0, len(set))
	for k := range set {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	for _, k := range keys {
		if set[k] != "" {
			out = append(out, k+"="+set[k])
		}
	}
	return writeAtomic(p(choicesFile), []byte(strings.Join(out, "\n")+"\n"), 0644)
}
