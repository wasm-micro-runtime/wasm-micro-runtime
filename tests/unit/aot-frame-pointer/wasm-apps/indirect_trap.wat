;; Copyright (C) 2026 Google LLC.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; func 1 (export "go", (i32) -> i32) does call_indirect table[arg0] + 1.
;; table[0] is func 2 (unreachable), table[1] is null, index 2 is out of
;; bounds.  func 3 is a trailing dummy so the trapping func 2 is not the last
;; function in .text.  The import makes call_indirect go through the C helper
;; aot_call_indirect.
(module
  (type $ret_i32 (func (result i32)))
  (import "env" "fail" (func $fail (type $ret_i32)))
  (func $go (param i32) (result i32)
    local.get 0
    call_indirect (type $ret_i32)
    i32.const 1
    i32.add)
  (func $trap (type $ret_i32)
    unreachable)
  (func $dummy (type $ret_i32)
    i32.const 7)
  (table 2 funcref)
  (export "go" (func $go))
  (elem (i32.const 0) func $trap))
