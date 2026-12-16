// rust: a plugin for Prospero's tests written in Rust, with its std on
// WASI preview 1 (wasm32-wasip1), which offers one tool:
//
//     rust {mode}
//       print    println! and eprintln!: replies "printed"
//       sleep    thread::sleep 20 ms, timed by Instant: "slept MS ms"
//       time     "time T", SystemTime's seconds since the epoch
//       map      a HashMap, its hasher's keys from random_get: "map SUM"
//       panic    panics
//       exit     println!, then process::exit(2)
//
// Build with tests/plugins/build.py, which needs rustc and its std for
// wasm32-wasip1 (rustup's, or Debian's and Ubuntu's libstd-rust-dev-wasm32).
//
// This is free and unencumbered software released into the public domain.
use std::collections::HashMap;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

#[link(wasm_import_module = "prospero")]
extern "C" {
    fn json_text(doc: *const u8, len: i32, ptr: *const u8, ptrlen: i32,
                 dst: *mut u8, cap: i32) -> i32;
    fn reply(src: *const u8, len: i32) -> i32;
}

// The manifest, as the custom section "prospero"
#[link_section = "prospero"]
#[used]
static MANIFEST: [u8; include_bytes!("rust.json").len()] = *include_bytes!("rust.json");

fn answer(s: &str) {
    unsafe { reply(s.as_ptr(), s.len() as i32) };
}

#[no_mangle]
pub extern "C" fn prospero_tool(_len: i32) -> i32 {
    let ptr      = b"/input/mode";
    let mut mode = [0u8; 16];
    let n = unsafe {
        json_text(std::ptr::null(), -1, ptr.as_ptr(), ptr.len() as i32,
                  mode.as_mut_ptr(), mode.len() as i32)
    };
    let mode = if n > 0 && n as usize <= mode.len() { &mode[..n as usize] } else { &[][..] };
    let out = match mode {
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
