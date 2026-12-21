;; Copyright (C) 2026 WAMR Community.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; The import type has two results. The native symbol has no signature.
(module
  (import "host_bare" "two" (func $two (result i32 i32)))
  (func (export "run") (result i32)
    (call $two)
    (i32.add)))
