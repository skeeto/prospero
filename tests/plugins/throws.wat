;; Judges after an exception that it catches, and for an input of more
;; than 400 bytes, after one that nothing does. Built with
;; tests/plugins/build.py.
(module
  (memory (export "memory") 1)
  (tag $e (param i32))
  (func $throws (throw $e (i32.const 7)))
  (func (export "prospero_on_tool_call") (param i32) (result i32)
    (block $caught (result i32)
      (try_table (catch $e $caught) (call $throws))
      (i32.const 0))
    (drop)
    (if (i32.gt_u (local.get 0) (i32.const 400)) (then (call $throws)))
    (i32.const 1)))
