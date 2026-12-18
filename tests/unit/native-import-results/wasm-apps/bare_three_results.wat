;; Copyright (C) 2026 WAMR Community.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; The import type has three results. The native symbol has no signature.
(module
  (import "host_bare" "three" (func $three (result i32 i32 i32)))
  (func (export "run") (result i32)
    (call $three)
    (drop)
    (drop)))
