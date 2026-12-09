(module
  (global $g (mut i32) (i32.const 3))
  (func $f (result v128)
    global.get $g
    global.set $g
    v128.const i64x2 1 2)
  (func (export "t") (result i64)
    call $f
    i64x2.extract_lane 1))
