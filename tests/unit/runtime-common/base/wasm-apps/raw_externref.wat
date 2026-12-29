;; Exercise the raw native callback boundary with a single externref argument.
(module
  (import "env" "host_raw_externref"
    (func $host_raw_externref (param externref) (result i32)))

  (func (export "call_raw_externref") (param externref) (result i32)
    local.get 0
    call $host_raw_externref
  )
)
