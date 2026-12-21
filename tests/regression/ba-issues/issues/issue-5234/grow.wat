(module
  (memory 1 4)
  (memory 1 4)
  (func (export "t") (result i64)
    i32.const 1
    memory.grow 1
    drop
    i32.const 70000
    i32.load8_u 1
    i64.extend_i32_u))
