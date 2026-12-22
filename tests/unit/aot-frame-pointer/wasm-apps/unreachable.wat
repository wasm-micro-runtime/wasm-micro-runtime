;; Copyright (C) 2026 Google LLC.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; func 0 (export "go") calls func 1, which traps on `unreachable`.
;; Both functions have i32 locals so standard frames have lp_size > 0.
(module
  (func $go (local i32 i32)
    local.get 0
    drop
    call $trap)
  (func $trap (local i32 i32)
    local.get 0
    drop
    unreachable)
  (export "go" (func $go)))
