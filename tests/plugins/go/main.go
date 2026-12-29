// golang: a plugin for Prospero's tests written in Go, with its os and net on
// WASI preview 1, which offers one tool:
//
//	golang {mode, dir, host, port}
//	  files    writes, reads, renames, walks and removes files in its own
//	           folder, by relative paths, and in dir, a folder it was
//	           granted, by absolute ones; and opens what it may not
//	  links    lists dir/tree, and clears it with os.RemoveAll:
//	           "tree: a dir/ ..., removed"
//	  net      speaks to the server of lines at host and port, those of
//	           tests/fake_provider.py, over a net.Conn, with a deadline and
//	           one goroutine reading as another writes
//	  keep     the same over one that it keeps for the next call: its reply
//	           to a line, and "new" if it had none
//	  hang     reads from that one, which has nothing to say, until the call
//	           is cut off, and prints how it was
//
// Build with tests/plugins/build.py, which needs Go 1.24 or later. It is
// without fmt, which would make the module half as large again.
//
// This is free and unencumbered software released into the public domain.
package main

import (
	"bufio"
	"errors"
	"io"
	"io/fs"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"
)

//go:wasmimport prospero json_text
func json_text(doc *byte, len int32, ptr *byte, ptrlen int32, dst *byte, max int32) int32

//go:wasmimport prospero reply
func reply(src *byte, len int32) int32

//go:wasmimport prospero net_open
func net_open(host *byte, len int32, port int32, flags int32) int32

// A string of the call's input, "" for none.
func input(ptr string) string {
	p := []byte(ptr)
	b := make([]byte, 400)
	n := json_text(nil, -1, &p[0], int32(len(p)), &b[0], int32(len(b)))
	if n < 0 || int(n) > len(b) {
		return ""
	}
	return string(b[:n])
}

// How it went: "ok", or its error as Go has it, without the path.
func how(err error) string {
	var pe *fs.PathError
	var le *os.LinkError
	switch {
	case err == nil:
		return "ok"
	case errors.As(err, &pe):
		return pe.Err.Error()
	case errors.As(err, &le):
		return le.Err.Error()
	}
	return err.Error()
}

func list(dir string) string {
	ents, err := os.ReadDir(dir)
	if err != nil {
		return " " + how(err)
	}
	s := ""
	for _, e := range ents {
		s += " " + e.Name()
		if e.IsDir() {
			s += "/"
		} else if e.Type()&fs.ModeSymlink != 0 {
			s += "@"
		}
	}
	return s
}

func files(dir string) string {
	s := "write " + how(os.WriteFile("go.txt", []byte("relative"), 0o644))
	b, err := os.ReadFile("go.txt")
	s += ", read " + string(b) + " " + how(err)

	f, err := os.OpenFile("go.txt", os.O_APPEND|os.O_WRONLY, 0)
	s += ", append " + how(err)
	if err == nil {
		f.WriteString(", appended")
		s += " " + how(f.Close())
	}

	path := filepath.Join(dir, "go.txt")
	s += ", absolute " + how(os.WriteFile(path, []byte("by its path"), 0o644))
	b, err = os.ReadFile(path)
	s += " " + string(b) + " " + how(err)

	s += ", mkdirall " + how(os.MkdirAll("x/y/z", 0o755))
	s += " rename " + how(os.Rename("go.txt", "x/y/go.txt"))
	s += ", walk"
	filepath.WalkDir("x", func(p string, d fs.DirEntry, err error) error {
		s += " " + filepath.ToSlash(p)
		if !d.IsDir() {
			i, err := d.Info()
			if err != nil {
				return err
			}
			s += ":" + strconv.FormatInt(i.Size(), 10)
		}
		return err
	})
	s += ", removeall " + how(os.RemoveAll("x"))
	_, err = os.Stat("x")
	s += " " + how(err)

	f, err = os.CreateTemp(".", "t*")
	s += ", createtemp " + how(err)
	if err == nil {
		f.Close()
		s += " " + how(os.Remove(f.Name()))
	}

	_, err = os.ReadFile("/etc/hosts")
	s += ", outside " + how(err)
	_, err = os.ReadFile("../x.wasm")
	s += ", " + how(err)
	_, err = os.ReadFile(filepath.Join(dir, "../elsewhere.txt"))
	s += ", " + how(err)
	return s
}

func links(dir string) string {
	tree := filepath.Join(dir, "tree")
	s := "tree:" + list(tree)
	if err := os.RemoveAll(tree); err != nil {
		return s + ", " + how(err)
	}
	return s + ", removed"
}

func dial(host, port string) (net.Conn, error) {
	b := []byte(host + " ")
	n, _ := strconv.Atoi(port)
	fd := net_open(&b[0], int32(len(host)), int32(n), 0)
	if fd < 0 {
		return nil, errors.New("net_open: " + strconv.Itoa(int(fd)))
	}
	// Else a goroutine that reads holds up the others
	syscall.SetNonblock(int(fd), true)
	f := os.NewFile(uintptr(fd), host)
	defer f.Close() // the net.Conn's stays open
	c, err := net.FileConn(f)
	if err == nil {
		_, err = io.WriteString(c, "GET /fake/lines HTTP/1.1\r\n\r\n")
	}
	return c, err
}

func line(r *bufio.Reader) string {
	s, err := r.ReadString('\n')
	if err != nil {
		return "failed: " + err.Error()
	}
	return strings.TrimSpace(s)
}

func talk(host, port string) string {
	c, err := dial(host, port)
	if err != nil {
		return err.Error()
	}
	r := bufio.NewReader(c)
	s := "read " + line(r)

	c.SetReadDeadline(time.Now().Add(30 * time.Millisecond))
	_, err = r.ReadByte()
	var ne net.Error
	s += ", timeout " + strconv.FormatBool(errors.As(err, &ne) && ne.Timeout())
	c.SetReadDeadline(time.Time{})

	done := make(chan string)
	go func() { done <- line(r) }()
	time.Sleep(10 * time.Millisecond)
	io.WriteString(c, "echo meanwhile\r\n")
	s += ", " + <-done

	// More than fits on the way, while its echo is read
	const lines = 20000
	go func() {
		io.WriteString(c, strings.Repeat("echo 0123456789\r\n", lines))
		done <- "written"
	}()
	n := 0
	for ; n < lines && line(r) == "0123456789"; n++ {
	}
	s += ", " + <-done + " " + strconv.Itoa(n)

	io.WriteString(c, "quit\r\n")
	s += ", " + line(r)
	_, err = r.ReadByte()
	s += ", eof " + strconv.FormatBool(err == io.EOF)
	return s + ", close " + how(c.Close())
}

var kept net.Conn
var keptr *bufio.Reader

func keep(host, port string) string {
	s := ""
	if kept == nil {
		c, err := dial(host, port)
		if err != nil {
			return err.Error()
		}
		kept, keptr = c, bufio.NewReader(c)
		s = "new " + line(keptr) + ", "
	}
	io.WriteString(kept, "echo kept\r\n")
	return s + line(keptr)
}

func hang() string {
	if kept == nil {
		return "nothing is kept"
	}
	s := line(keptr)
	println("golang: hung,", s)
	return s
}

//go:wasmexport prospero_tool
func prospero_tool(n int32) int32 {
	s, r := "golang has no such mode", int32(1)
	switch input("/input/mode") {
	case "files":
		s, r = files(input("/input/dir")), 0
	case "links":
		s, r = links(input("/input/dir")), 0
	case "net":
		s, r = talk(input("/input/host"), input("/input/port")), 0
	case "hang":
		s, r = hang(), 0
	case "keep":
		s, r = keep(input("/input/host"), input("/input/port")), 0
	}
	b := []byte(s)
	reply(&b[0], int32(len(b)))
	return r
}

func main() {}
