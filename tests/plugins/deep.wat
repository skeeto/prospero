;; Judges by failing in a host function, for a pointer outside memory,
;; with 16 frames, or 17 for an input of more than 400 bytes. Built with
;; tests/plugins/build.py.
(module
  (import "prospero" "log" (func $log (param i32 i32 i32)))
  (memory (export "memory") 1)
  (func $deep (param i32)
    (if (local.get 0)
      (then (call $deep (i32.sub (local.get 0) (i32.const 1))))
      (else (call $log (i32.const 0) (i32.const 65530) (i32.const 100)))))
  (func (export "prospero_on_tool_call") (param i32) (result i32)
    (call $deep (select (i32.const 14) (i32.const 13)
                        (i32.gt_u (local.get 0) (i32.const 400))))
    (i32.const 0)))
