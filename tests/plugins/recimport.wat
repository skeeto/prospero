;; recimport: a plugin without GC types whose imports' types only
;; swashm_importtype makes, for plugin_test: reply's sits in a rec group
;; of two, and input's isn't final. Its one tool replies "rec ok".
;; Build: wasm-tools parse recimport.wat -o recimport.wasm (build.py)
(module
  (rec
    (type $put (func (param i32 i32) (result i32)))
    (type $get (func (param i32 i32 i32) (result i32))))
  (type $in (sub (func (param i32 i32) (result i32))))
  (import "prospero" "input" (func $input (type $in)))
  (import "prospero" "reply" (func $reply (type $put)))
  (memory (export "memory") 1)
  (data (i32.const 16) "rec ok")
  (func (export "prospero_tool") (param $len i32) (result i32)
    (drop (call $input (i32.const 64) (i32.const 0)))
    (drop (call $reply (i32.const 16) (i32.const 6)))
    (i32.const 0)))
