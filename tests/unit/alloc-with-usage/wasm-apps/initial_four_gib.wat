;; Copyright (C) 2026 WAMR Community.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; 65536 pages: 4 GiB.
(module
  (memory (export "memory") 65536 65536))
