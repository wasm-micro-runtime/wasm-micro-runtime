;; Copyright (C) 2026 Google LLC.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; func 0 (export "f", (i32) -> ()) has two distinct `unreachable` sites that
;; share one got_exception: block in the generated code.
(module
  (func $f (param i32)
    local.get 0
    if
      unreachable
    else
      unreachable
    end)
  (export "f" (func $f)))
