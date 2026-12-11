;; Copyright (C) 2026 WAMR Community.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; 65535 pages: 4 GiB - 64 KiB.
(module
  (memory (export "memory") 65535 65535))
