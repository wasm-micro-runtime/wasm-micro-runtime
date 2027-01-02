;; Shared linear memory with 1 initial page and a maximum of 3 pages.
(module
  (memory 1 3 shared)
  (func (export "grow") (param i32) (result i32)
    local.get 0
    memory.grow)
  (func (export "size") (result i32)
    memory.size)
)
