// rust: a plugin for Prospero's tests written in Rust, with its std on
// WASI preview 1 (wasm32-wasip1), which offers one tool:
//
//     rust {mode, dir, host, port}
//       print    println! and eprintln!: replies "printed"
//       sleep    thread::sleep 20 ms, timed by Instant: "slept MS ms"
//       time     "time T", SystemTime's seconds since the epoch
//       map      a HashMap, its hasher's keys from random_get: "map SUM"
//       panic    panics
//       exit     println!, then process::exit(2)
//       files    writes, reads, renames, lists and removes files in its own
//                folder, by relative paths, and in dir, a folder it was
//                granted, by absolute ones; and opens what it may not
//       links    lists dir/tree, and clears it with remove_dir_all:
//                "tree: a dir/ ..., removed"
//       net      speaks to the server of lines at host and port, those of
//                tests/fake_provider.py, over a TcpStream
//
// Build with tests/plugins/build.py, which needs rustc and its std for
// wasm32-wasip1 (rustup's, or Debian's and Ubuntu's libstd-rust-dev-wasm32).
//
// This is free and unencumbered software released into the public domain.
use std::collections::HashMap;
use std::fs;
use std::io::{BufRead, BufReader, ErrorKind, Read, Seek, SeekFrom, Write};
use std::net::{Shutdown, TcpStream};
use std::os::fd::FromRawFd;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

#[link(wasm_import_module = "prospero")]
extern "C" {
    fn json_text(doc: *const u8, len: i32, ptr: *const u8, ptrlen: i32,
                 dst: *mut u8, cap: i32) -> i32;
    fn reply(src: *const u8, len: i32) -> i32;
    fn net_open(host: *const u8, len: i32, port: i32, flags: i32) -> i32;
}

// The manifest, as the custom section "prospero"
#[link_section = "prospero"]
#[used]
static MANIFEST: [u8; include_bytes!("rust.json").len()] = *include_bytes!("rust.json");

fn answer(s: &str) {
    unsafe { reply(s.as_ptr(), s.len() as i32) };
}

// A string of the call's input, empty for none.
fn input(ptr: &str) -> String {
    let mut b = [0u8; 400];
    let n = unsafe {
        json_text(std::ptr::null(), -1, ptr.as_ptr(), ptr.len() as i32,
                  b.as_mut_ptr(), b.len() as i32)
    };
    let n = if n > 0 && n as usize <= b.len() { n as usize } else { 0 };
    String::from_utf8_lossy(&b[..n]).into_owned()
}

// A folder's entries, sorted: "/" after a folder's name, "@" after a link's.
fn list(dir: &str) -> std::io::Result<String> {
    let mut v = Vec::new();
    for e in fs::read_dir(dir)? {
        let e    = e?;
        let kind = e.file_type()?;
        let mark = if kind.is_dir() { "/" } else if kind.is_symlink() { "@" } else { "" };
        v.push(format!(" {}{}", e.file_name().to_string_lossy(), mark));
    }
    v.sort();
    Ok(v.concat())
}

// How it went: "ok", or the errno.
fn how<T>(r: std::io::Result<T>) -> String {
    match r {
        Ok(_) => String::from("ok"),
        Err(e) => e.raw_os_error().map_or(e.to_string(), |n| n.to_string()),
    }
}

fn files(dir: &str) -> std::io::Result<String> {
    fs::write("rust.txt", "relative")?;
    let mut s = format!("read {}", fs::read_to_string("rust.txt")?);
    let mut f = fs::OpenOptions::new().append(true).open("rust.txt")?;
    f.write_all(b", appended")?;
    f.sync_all()?;
    drop(f);

    let path  = format!("{dir}/rust.txt");
    let mut f = fs::OpenOptions::new().read(true).write(true).create(true).open(&path)?;
    f.write_all(b"by its path")?;
    f.set_len(9)?;
    f.seek(SeekFrom::Start(3))?;
    let mut rest = String::new();
    f.read_to_string(&mut rest)?;
    s += &format!(", absolute {rest}");

    fs::create_dir_all("d/e")?;
    fs::rename("rust.txt", "d/e/rust.txt")?;
    let m = fs::metadata("d/e/rust.txt")?;
    s += &format!(", moved {} {}, list{}", m.len(), m.is_file(), list("d/e")?);
    fs::remove_dir_all("d")?;
    s += &format!(", removed {}", !fs::exists("d")?);

    s += &format!(", outside {}", how(fs::read("/etc/hosts")));
    s += &format!(" {}", how(fs::read("../x.wasm")));
    s += &format!(" {}", how(fs::read(format!("{dir}/../elsewhere.txt"))));
    Ok(s)
}

fn links(dir: &str) -> std::io::Result<String> {
    let tree = format!("{dir}/tree");
    let s    = format!("tree:{}", list(&tree)?);
    fs::remove_dir_all(&tree)?;
    Ok(s + ", removed")
}

fn dial(host: &str, port: i32) -> std::io::Result<TcpStream> {
    let fd = unsafe { net_open(host.as_ptr(), host.len() as i32, port, 0) };
    if fd < 0 {
        return Err(std::io::Error::other(format!("net_open: {fd}")));
    }
    let mut s = unsafe { TcpStream::from_raw_fd(fd) };
    s.write_all(b"GET /fake/lines HTTP/1.1\r\n\r\n")?;
    Ok(s)
}

fn net(host: &str, port: &str) -> std::io::Result<String> {
    let port  = port.parse().unwrap_or(0);
    let mut r = BufReader::new(dial(host, port)?);
    let mut l = String::new();
    r.read_line(&mut l)?;
    let mut s = format!("read {}", l.trim());

    r.get_mut().write_all(b"echo one\r\necho two\r\n")?;
    for _ in 0..2 {
        l.clear();
        r.read_line(&mut l)?;
        s += &format!(", {}", l.trim());
    }
    let mut c = r.into_inner();
    c.set_nonblocking(true)?;
    let mut b = [0u8; 64];
    let e = c.read(&mut b).map_err(|e| e.kind() == ErrorKind::WouldBlock);
    s += &format!(", nonblocking {e:?}");
    c.set_nonblocking(false)?;

    c.write_all(b"count\r\n")?;
    c.write_all(&vec![b'x'; 100000])?;
    c.shutdown(Shutdown::Write)?;
    let mut rest = String::new();
    c.read_to_string(&mut rest)?;
    s += &format!(", {}", rest.trim());
    s += &format!(", timeout {}", c.set_read_timeout(Some(Duration::from_millis(9))).is_ok());
    drop(c);

    // Closed, its number is had again
    let mut c = dial(host, port)?;
    c.write_all(b"quit\r\n")?;
    rest.clear();
    c.read_to_string(&mut rest)?;
    s += &format!(", again {}", rest.lines().collect::<Vec<_>>().join(" "));
    Ok(s)
}

#[no_mangle]
pub extern "C" fn prospero_tool(_len: i32) -> i32 {
    let mode = input("/input/mode");
    let out = match mode.as_bytes() {
        b"print" => {
            println!("rust: println {}", 1);
            eprintln!("rust: eprintln, {} {}", "in", "pieces");
            String::from("printed")
        }
        b"sleep" => {
            let t0 = Instant::now();
            std::thread::sleep(Duration::from_millis(20));
            format!("slept {} ms", t0.elapsed().as_millis())
        }
        b"time" => {
            let t = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs());
            format!("time {}", t.unwrap_or(0))
        }
        b"map" => {
            let mut m = HashMap::new();
            for i in 0..100 {
                m.insert(i, i*i);
            }
            format!("map {}", m.values().sum::<i32>())
        }
        b"files" => files(&input("/input/dir")).unwrap_or_else(|e| format!("failed: {e}")),
        b"links" => links(&input("/input/dir")).unwrap_or_else(|e| format!("failed: {e}")),
        b"net" => net(&input("/input/host"), &input("/input/port"))
            .unwrap_or_else(|e| format!("failed: {e}")),
        b"panic" => panic!("rust: panicking, as asked"),
        b"exit" => {
            println!("rust: exiting");
            std::process::exit(2)
        }
        _ => {
            answer("rust has no such mode");
            return 1;
        }
    };
    answer(&out);
    0
}
