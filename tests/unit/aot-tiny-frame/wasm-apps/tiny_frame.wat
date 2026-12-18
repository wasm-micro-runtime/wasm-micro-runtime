(module
  ;; Returns its argument, or traps when the argument is non-zero.
  (func (export "maybe_trap") (param i32) (result i32)
    local.get 0
    if
      unreachable
    end
    local.get 0
  )
)
