;; Copyright (C) 2026 Google LLC.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; func 0 (export "recurse", (i32) -> i32): fib(n) = n <= 1 ? n : f(n-1) + f(n-2).
;; Not tail recursive, so a large n overflows the native stack.
(module
  (func $fib (param i32) (result i32)
    local.get 0
    i32.const 1
    i32.le_s
    if (result i32)
      local.get 0
    else
      local.get 0
      i32.const 1
      i32.sub
      call $fib
      local.get 0
      i32.const 2
      i32.sub
      call $fib
      i32.add
    end)
  (export "recurse" (func $fib)))
