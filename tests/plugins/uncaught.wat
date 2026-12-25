;; Judges by throwing an exception of 1 KiB that nothing catches: after
;; computing for as long as its input is, or for an input under 1000
;; bytes, once a table has taken all the room that its store has left.
;; Built with tests/plugins/build.py.
(module
  (memory (export "memory") 1)
  (table $t 0 funcref)
  (tag $e (param v128 v128 v128 v128 v128 v128 v128 v128
                 v128 v128 v128 v128 v128 v128 v128 v128
                 v128 v128 v128 v128 v128 v128 v128 v128
                 v128 v128 v128 v128 v128 v128 v128 v128
                 v128 v128 v128 v128 v128 v128 v128 v128
                 v128 v128 v128 v128 v128 v128 v128 v128
                 v128 v128 v128 v128 v128 v128 v128 v128
                 v128 v128 v128 v128 v128 v128 v128 v128))
  (func $v4 (result v128 v128 v128 v128)
    (v128.const i64x2 1 2) (v128.const i64x2 3 4)
    (v128.const i64x2 5 6) (v128.const i64x2 7 8))
  (func $v16 (result v128 v128 v128 v128 v128 v128 v128 v128
                     v128 v128 v128 v128 v128 v128 v128 v128)
    (call $v4) (call $v4) (call $v4) (call $v4))
  (func $throws
    (throw $e (call $v16) (call $v16) (call $v16) (call $v16)))
  (func $fill
    (loop $more
      (br_if $more (i32.ne (table.grow $t (ref.null func) (i32.const 1))
                           (i32.const -1)))))
  (func $spin (param $n i32)
    (loop $more
      (br_if $more (local.tee $n (i32.sub (local.get $n) (i32.const 1))))))
  (func (export "prospero_on_tool_call") (param $len i32) (result i32)
    (if (i32.lt_u (local.get $len) (i32.const 1000))
      (then (call $fill))
      (else (call $spin (i32.mul (local.get $len) (i32.const 4)))))
    (call $throws)
    (i32.const 1)))
