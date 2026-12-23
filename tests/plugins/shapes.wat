;; Shapes of code for the debugger's tests, which lay rows of their own
;; over it: they know each instruction of $shapes by its byte, from the
;; first. Built with tests/plugins/build.py.
(module
  (memory (export "memory") 1)
  (func $before
    nop)
  (func $shapes (param i32)
    nop                ;; 0
    block              ;; 1
      loop             ;; 3
        local.get 0    ;; 5
        br_if 1        ;; 7
        nop            ;; 9
        br 0           ;; 10
      end              ;; 12
    end                ;; 13
    local.get 0        ;; 14
    if                 ;; 16
      block            ;; 18
        nop            ;; 20
      end              ;; 21
    else               ;; 22
      nop              ;; 23
    end                ;; 24
    nop                ;; 25
    block              ;; 26
      br 0             ;; 28
    end                ;; 30
    nop)               ;; 31, and its end 32
  (func (export "prospero_on_tool_call") (param i32) (result i32)
    i32.const 1))
