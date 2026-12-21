;; Copyright (C) 2026 WAMR Community.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; The import type has the one result that the native symbol "()i" returns.
(module
  (import "host" "one" (func $one (result i32)))
  (func (export "run") (result i32)
    (call $one)))
