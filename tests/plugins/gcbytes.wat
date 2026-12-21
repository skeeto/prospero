;; gcbytes: a Wasm GC plugin whose imports take its bytes as GC arrays of
;; mutable i8, as a wasm-gc language passes them (MoonBit's Bytes), for
;; plugin_test. Its one tool's input mode, by its first letter:
;;   echo   replies its whole input, copied in and out through arrays
;;   heap   holds 64 arrays of 1 MiB at once, then replies "heap ok"
;;   null   replies with a null array, which traps
;;   past   replies 5 bytes of a 4-byte array, which traps
;;   short  copies its input to an array too small for it, which gets its
;;          length and not a byte, then replies "short ok"
;;   raw    replies /input/x as JSON (json_raw, its doc a null array)
;; json_text's doc is an i32, as MoonBit declares it, beside its arrays.
;; Under a [plugin] memory of 16 MiB, heap runs out of memory.
;; Build: wasm-tools parse gcbytes.wat -o gcbytes.wasm (build.py)
(module
  ;; A rec group, as Kotlin's and Dart's put their types, which input's
  ;; type then names: only swashm_importtype makes it
  (rec
    (type $bytes (array (mut i8)))
    (type $in (func (param (ref $bytes) i32) (result i32))))
  (type $node (struct (field (ref null $node)) (field (ref $bytes))))
  (import "prospero" "input" (func $input (type $in)))
  (import "prospero" "reply" (func $reply (param (ref null $bytes) i32) (result i32)))
  (import "prospero" "json_text"
    (func $text (param i32 i32 (ref $bytes) i32 (ref $bytes) i32) (result i32)))
  (import "prospero" "json_raw"
    (func $raw (param (ref null $bytes) i32 (ref $bytes) i32 (ref $bytes) i32) (result i32)))
  (data $mode "/input/mode")
  (data $x "/input/x")
  (data $heap "heap ok")
  (data $short "short ok")

  (func $mode (result (ref $bytes)) (array.new_data $bytes $mode (i32.const 0) (i32.const 11)))
  (func $x (result (ref $bytes)) (array.new_data $bytes $x (i32.const 0) (i32.const 8)))
  (func $heapok (result (ref $bytes)) (array.new_data $bytes $heap (i32.const 0) (i32.const 7)))
  (func $shortok (result (ref $bytes)) (array.new_data $bytes $short (i32.const 0) (i32.const 8)))

  (func (export "prospero_tool") (param $len i32) (result i32)
    (local $m (ref $bytes)) (local $buf (ref $bytes)) (local $n i32)
    (local $head (ref null $node)) (local $i i32) (local $c i32)
    (local.set $m (array.new_default $bytes (i32.const 16)))
    (drop (call $text (i32.const 0) (i32.const -1) (call $mode) (i32.const 11)
                      (local.get $m) (i32.const 16)))
    (local.set $c (array.get_u $bytes (local.get $m) (i32.const 0)))

    (if (i32.eq (local.get $c) (i32.const 0x65))  ;; e: echo
      (then
        (local.set $buf (array.new_default $bytes (local.get $len)))
        (drop (call $input (local.get $buf) (local.get $len)))
        (drop (call $reply (local.get $buf) (local.get $len)))
        (return (i32.const 0))))

    (if (i32.eq (local.get $c) (i32.const 0x68))  ;; h: heap
      (then
        (block $done (loop $l
          (br_if $done (i32.ge_u (local.get $i) (i32.const 64)))
          (local.set $head (struct.new $node (local.get $head)
                             (array.new_default $bytes (i32.const 1048576))))
          (local.set $i (i32.add (local.get $i) (i32.const 1)))
          (br $l)))
        (drop (call $reply (call $heapok) (i32.const 7)))
        (return (i32.const 0))))

    (if (i32.eq (local.get $c) (i32.const 0x6e))  ;; n: null
      (then (drop (call $reply (ref.null $bytes) (i32.const 0))) (return (i32.const 0))))

    (if (i32.eq (local.get $c) (i32.const 0x70))  ;; p: past
      (then (drop (call $reply (array.new_default $bytes (i32.const 4)) (i32.const 5)))
            (return (i32.const 0))))

    (if (i32.eq (local.get $c) (i32.const 0x73))  ;; s: short
      (then
        (local.set $buf (array.new_default $bytes (i32.const 4)))
        (local.set $n (call $input (local.get $buf) (i32.const 4)))
        (if (i32.and (i32.eq (local.get $n) (local.get $len))
                     (i32.eqz (array.get_u $bytes (local.get $buf) (i32.const 0))))
          (then (drop (call $reply (call $shortok) (i32.const 8)))))
        (return (i32.const 0))))

    (if (i32.eq (local.get $c) (i32.const 0x72))  ;; r: raw
      (then
        (local.set $buf (array.new_default $bytes (i32.const 32)))
        (local.set $n (call $raw (ref.null $bytes) (i32.const -1)
                                 (call $x) (i32.const 8)
                                 (local.get $buf) (i32.const 32)))
        (drop (call $reply (local.get $buf) (local.get $n)))
        (return (i32.const 0))))
    (i32.const 1)))
