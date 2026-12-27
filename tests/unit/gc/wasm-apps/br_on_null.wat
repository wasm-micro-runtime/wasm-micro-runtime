;; Assembled to br_on_null.wasm with `wasm-tools parse`, see the note in
;; CMakeLists.txt.
;; br_on_null and br_on_non_null must keep the ref in the slot it comes from.
;; Local 0 never holds the ref, so reading slot 0 instead gives a wrong result.
(module
  (global $seven i31ref (ref.i31 (i32.const 7)))
  (global $null i31ref (ref.null i31))

  (func $mul_add (param i31ref i32) (result i32)
    (i32.add
      (i32.mul (i31.get_s (local.get 0)) (i32.const 100))
      (local.get 1)))

  ;; Taken, the ref is the block result: 7
  (func (export "non_null_taken") (result i32)
    (block (result i31ref)
      (global.get $seven)
      (br_on_non_null 0)
      (ref.i31 (i32.const 99)))
    (i31.get_s))

  ;; Taken, the ref is the second block result: 3 * 100 + 7
  (func (export "non_null_taken_two_results") (result i32) (local i32)
    (local.set 0 (i32.const 3))
    (block (result i32 i31ref)
      (i32.mul (local.get 0) (i32.const 100))
      (global.get $seven)
      (br_on_non_null 0)
      (ref.i31 (i32.const 99)))
    (i31.get_s)
    (i32.add))

  ;; Not taken, the ref is dropped and the operand below it is kept:
  ;; 10 * 100 + (10 + 224)
  (func (export "non_null_not_taken") (result i32) (local i32)
    (local.set 0 (i32.const 10))
    (block (result i31ref)
      (i32.mul (local.get 0) (i32.const 100))
      (global.get $null)
      (br_on_non_null 0)
      (i32.add (local.get 0) (i32.const 224))
      (i32.add)
      (ref.i31))
    (i31.get_s))

  ;; Not taken, the ref stays on the stack: 5 * 100 + 7
  (func (export "null_not_taken") (result i32) (local i32)
    (local.set 0 (i32.const 5))
    (block (result i32)
      (i32.mul (local.get 0) (i32.const 100))
      (global.get $seven)
      (br_on_null 0)
      (i31.get_s)
      (i32.add)))

  ;; Not taken, the next operand must not reuse the slot of the ref:
  ;; 7 * 100 + (40 + 2)
  (func (export "null_not_taken_push_operand") (result i32) (local i32)
    (local.set 0 (i32.const 40))
    (block
      (global.get $seven)
      (br_on_null 0)
      (i32.add (local.get 0) (i32.const 2))
      (call $mul_add)
      (return))
    (i32.const -1))

  ;; Not taken, the local the ref comes from is overwritten before the ref is
  ;; used: 7
  (func (export "null_not_taken_set_local") (result i32) (local i32 i31ref)
    (local.set 1 (global.get $seven))
    (block
      (local.get 1)
      (br_on_null 0)
      (local.set 1 (ref.i31 (i32.const 99)))
      (i31.get_s)
      (return))
    (i32.const -1))

  ;; Taken, the ref is dropped: 5 * 100
  (func (export "null_taken") (result i32) (local i32)
    (local.set 0 (i32.const 5))
    (block (result i32)
      (i32.mul (local.get 0) (i32.const 100))
      (global.get $null)
      (br_on_null 0)
      (i31.get_s)
      (i32.add)))
)
