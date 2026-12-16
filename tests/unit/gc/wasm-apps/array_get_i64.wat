;; Regression test for #5286: fast-interp truncated the upper 16 bits of an
;; i64 element returned by array.get when the array.get result was part of a
;; multi-value return whose other value was a constant.
(module
  (type $a (array (mut i64)))
  (func (export "array_get_i64") (result i64 i64)
    i64.const 0x123456789abcdef0
    i32.const 1
    array.new $a
    i32.const 0
    array.get $a
    i64.const 0))
