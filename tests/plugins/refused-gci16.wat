;; refused-gci16: imports prospero.reply taking an array of i16, as a
;; UTF-16 string, which isn't bytes, so it doesn't load (plugin_test).
(module
  (type $u16 (array (mut i16)))
  (import "prospero" "reply" (func (param (ref $u16) i32) (result i32)))
  (func (export "prospero_tool") (param i32) (result i32) (i32.const 0)))
