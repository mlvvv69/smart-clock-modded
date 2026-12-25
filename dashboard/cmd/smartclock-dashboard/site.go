package main

// The dashboard updating itself, from its Site page: a package with its programs (build.sh's
// smartclock-site-VERSION.tar.gz), or one program alone. The new program is first tried next to
// this one, on a copy of the data; only if it answers does it take this one's place, here (this
// process turns into it, so nothing has to start the app again) and in the data folder, where
// the container takes its programs from when it starts.

import (
	"archive/tar"
	"bytes"
	"compress/gzip"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path"
	"path/filepath"
	"runtime"
	"strings"
	"sync"
	"syscall"
	"time"
)

var (
	version string       // set by build.sh
	bootID  = randHex(8) // another one at each start: how the page sees the site came back
	server  *http.Server // the page's, closed before an update takes over
	siteMu  sync.Mutex   // one update at a time
)

const (
	siteName  = "smartclock-dashboard-" // then the machine: amd64, arm64
	siteMax   = 128 << 20
	siteTrial = 15 * time.Second // for the new program to answer
)

func apiSite(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, map[string]string{"version": version, "arch": runtime.GOARCH})
}

func apiSiteUpdate(w http.ResponseWriter, r *http.Request) {
	if !siteMu.TryLock() {
		fail(w, 409, "une mise à jour du site est déjà en cours")
		return
	}
	defer siteMu.Unlock()
	data, err := readBody(r, siteMax)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	programs, err := sitePrograms(data)
	if err != nil {
		fail(w, 400, err.Error())
		return
	}
	exe, err := os.Executable()
	if err != nil {
		fail(w, 500, err.Error())
		return
	}
	// next to this one: a place programs can run from, which the data folder may not be
	fresh := exe + ".new"
	defer os.Remove(fresh)
	if err := writeProgram(fresh, programs[runtime.GOARCH]); err != nil {
		fail(w, 500, err.Error())
		return
	}
	v, err := trySite(fresh)
	if err != nil {
		log.Printf("site update refused: %v", err)
		fail(w, 400, err.Error())
		return
	}
	if err := keepPrograms(programs); err != nil {
		fail(w, 500, err.Error())
		return
	}
	if err := os.Rename(fresh, exe); err != nil {
		fail(w, 500, err.Error())
		return
	}
	log.Printf("site: %s -> %s", version, v)
	writeJSON(w, map[string]string{"version": v})
	go become(exe)
}

// become turns this process into the new program, once the page has its answer
func become(exe string) {
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	server.Shutdown(ctx)
	mu.Lock() // for good: no half-written state.json
	err := syscall.Exec(exe, os.Args, os.Environ())
	log.Fatalf("site: %v", err) // the container starts it again, with the new program
}

// sitePrograms: the programs in what was sent, by machine, with this machine's among them
func sitePrograms(data []byte) (map[string][]byte, error) {
	notOne := errors.New("ce n'est pas une mise à jour du site : dépose le fichier smartclock-site-….tar.gz")
	cut := errors.New("fichier incomplet : télécharge-le ou envoie-le à nouveau")
	programs := map[string][]byte{}
	if a := programArch(data); a != "" {
		programs[a] = data
	} else {
		in := io.Reader(bytes.NewReader(data))
		gz, err := gzip.NewReader(in)
		if err == nil { // else a plain .tar: Safari unpacks what it downloads
			in = gz
		} else {
			in = bytes.NewReader(data)
		}
		tr := tar.NewReader(io.LimitReader(in, 2*siteMax))
		for n := 0; ; n++ {
			h, err := tr.Next()
			if err == io.EOF {
				break
			}
			if err != nil {
				if n == 0 && gz == nil {
					return nil, notOne
				}
				return nil, cut
			}
			name := path.Base(h.Name)
			if name == "manifest.json" {
				return nil, errors.New("c'est une mise à jour des horloges : dépose-la dans l'onglet Mises à jour")
			}
			if h.Typeflag != tar.TypeReg || !strings.HasPrefix(name, siteName) {
				continue
			}
			b, err := io.ReadAll(tr)
			if err != nil {
				return nil, cut
			}
			if a := programArch(b); a != "" {
				programs[a] = b
			}
		}
	}
	if len(programs) == 0 {
		return nil, notOne
	}
	if programs[runtime.GOARCH] == nil {
		return nil, fmt.Errorf("ce fichier est pour une autre machine : il faut %s%s", siteName, runtime.GOARCH)
	}
	return programs, nil
}

// programArch: the machine a Linux program is for, "" for anything else
func programArch(b []byte) string {
	if len(b) < 64 || string(b[:4]) != "\x7fELF" {
		return ""
	}
	return map[int]string{62: "amd64", 183: "arm64"}[int(b[18])|int(b[19])<<8]
}

// trySite starts the program on a copy of the data, seen by nobody else, and gives its version
func trySite(exe string) (string, error) {
	dir, err := os.MkdirTemp("", "site-")
	if err != nil {
		return "", err
	}
	defer os.RemoveAll(dir)
	mu.Lock()
	state, _ := json.Marshal(&st)
	mu.Unlock()
	if err := os.WriteFile(filepath.Join(dir, "state.json"), state, 0600); err != nil {
		return "", err
	}
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return "", err
	}
	addr := l.Addr().String()
	l.Close()

	ctx, cancel := context.WithTimeout(context.Background(), siteTrial)
	defer cancel()
	var said bytes.Buffer
	cmd := exec.CommandContext(ctx, exe, "-data", dir, "-addr", addr)
	cmd.Stdout, cmd.Stderr = &said, &said
	if err := cmd.Start(); err != nil {
		return "", fmt.Errorf("la nouvelle version ne démarre pas : %v. Rien n'a changé", err)
	}
	ended := make(chan struct{})
	go func() { cmd.Wait(); close(ended) }()
	defer func() { cancel(); <-ended }()
	for {
		select {
		case <-ended:
			log.Printf("site: the new program ended: %s", bytes.TrimSpace(said.Bytes()))
			return "", errors.New("la nouvelle version ne démarre pas. Rien n'a changé")
		case <-time.After(100 * time.Millisecond):
		}
		resp, err := (&http.Client{Timeout: 2 * time.Second}).Get("http://" + addr + "/api/me")
		if err != nil {
			continue
		}
		var me struct{ Version string }
		err = json.NewDecoder(io.LimitReader(resp.Body, 4096)).Decode(&me)
		resp.Body.Close()
		if err != nil || me.Version == "" {
			return "", errors.New("ce programme est trop ancien : il n'a pas l'onglet Site. Rien n'a changé")
		}
		return me.Version, nil
	}
}

func writeProgram(name string, b []byte) error {
	f, err := os.OpenFile(name, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0755)
	if err != nil {
		return err
	}
	_, err = f.Write(b)
	return errors.Join(err, f.Chmod(0755), f.Sync(), f.Close())
}

// keepPrograms puts them in the data folder: all written first, so a full disk changes nothing
func keepPrograms(programs map[string][]byte) error {
	for a, b := range programs {
		name := filepath.Join(dataDir, siteName+a)
		defer os.Remove(name + ".new")
		if err := writeProgram(name+".new", b); err != nil {
			return err
		}
	}
	for a := range programs {
		name := filepath.Join(dataDir, siteName+a)
		if err := os.Rename(name+".new", name); err != nil {
			return err
		}
	}
	return nil
}
