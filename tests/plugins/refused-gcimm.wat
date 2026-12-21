;; refused-gcimm: imports prospero.reply taking an immutable i8 array,
;; which Prospero can't write through, so it doesn't load (plugin_test).
(module
  (type $imm (array i8))
  (import "prospero" "reply" (func (param (ref $imm) i32) (result i32)))
  (func (export "prospero_tool") (param i32) (result i32) (i32.const 0)))
