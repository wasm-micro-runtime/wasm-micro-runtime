(module
  (import "wasi" "thread-spawn" (func $spawn (param i32) (result i32)))
  (memory (export "memory") 1 1 shared)

  ;; address 0 is the wait address, the results start at address 64

  ;; wait, then store the wait result plus 1 in the slot of this waiter
  (func (export "wasi_thread_start") (param $tid i32) (param $waiter i32)
    (i32.atomic.store offset=64
      (i32.mul (local.get $waiter) (i32.const 4))
      (i32.add
        (memory.atomic.wait32
          (i32.const 0) (i32.const 0) (i64.const 10000000000)) ;; 10 s
        (i32.const 1))))

  (func (export "spawn") (param $waiter i32) (result i32)
    (call $spawn (local.get $waiter)))
  ;; the wait result of the waiter, -1 while it is still waiting
  (func (export "result") (param $waiter i32) (result i32)
    (i32.sub
      (i32.atomic.load offset=64 (i32.mul (local.get $waiter) (i32.const 4)))
      (i32.const 1)))
  (func (export "notify") (param $count i32) (result i32)
    (memory.atomic.notify (i32.const 0) (local.get $count)))
  ;; $times notifies with count 1 in a row, returns the sum of their results
  (func (export "notify_one_by_one") (param $times i32) (result i32)
    (local $sum i32)
    (loop $again
      (local.set $sum
        (i32.add
          (local.get $sum)
          (memory.atomic.notify (i32.const 0) (i32.const 1))))
      (br_if $again
        (local.tee $times (i32.sub (local.get $times) (i32.const 1)))))
    (local.get $sum))
)
