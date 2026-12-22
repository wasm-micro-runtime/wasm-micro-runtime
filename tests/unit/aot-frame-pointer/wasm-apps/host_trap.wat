;; Copyright (C) 2026 Google LLC.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; func 1 (export "go") -> func 2 -> import func 0 ("env" "fail"), which the
;; test implements as a host function that returns a trap.
(module
  (import "env" "fail" (func $fail))
  (func $go
    call $mid)
  (func $mid
    call $fail)
  (export "go" (func $go)))
