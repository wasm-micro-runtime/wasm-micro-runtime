;; Copyright (C) 2026 WAMR Community.  All rights reserved.
;; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

;; Scalar f32/f64 rounding operations on a signalling NaN input (#5358).
;; Every operation must return an arithmetic (quiet) NaN.
(module
  (func $f32_ceil (export "f32_ceil") (result i32)
    (i32.reinterpret_f32 (f32.ceil (f32.reinterpret_i32 (i32.const 0x7f800001)))))
  (func $f32_floor (export "f32_floor") (result i32)
    (i32.reinterpret_f32 (f32.floor (f32.reinterpret_i32 (i32.const 0x7f800001)))))
  (func $f32_trunc (export "f32_trunc") (result i32)
    (i32.reinterpret_f32 (f32.trunc (f32.reinterpret_i32 (i32.const 0x7f800001)))))
  (func $f32_nearest (export "f32_nearest") (result i32)
    (i32.reinterpret_f32 (f32.nearest (f32.reinterpret_i32 (i32.const 0x7f800001)))))
  (func $f64_ceil (export "f64_ceil") (result i64)
    (i64.reinterpret_f64 (f64.ceil (f64.reinterpret_i64 (i64.const 0x7ff0000000000001)))))
  (func $f64_floor (export "f64_floor") (result i64)
    (i64.reinterpret_f64 (f64.floor (f64.reinterpret_i64 (i64.const 0x7ff0000000000001)))))
  (func $f64_trunc (export "f64_trunc") (result i64)
    (i64.reinterpret_f64 (f64.trunc (f64.reinterpret_i64 (i64.const 0x7ff0000000000001)))))
  (func $f64_nearest (export "f64_nearest") (result i64)
    (i64.reinterpret_f64 (f64.nearest (f64.reinterpret_i64 (i64.const 0x7ff0000000000001)))))

  ;; 1 when the f32 result is not an arithmetic NaN.
  (func $f32_fail (param $bits i32) (result i32)
    (i32.ne (i32.and (local.get $bits) (i32.const 0x7fc00000))
            (i32.const 0x7fc00000)))

  ;; 1 when the f64 result is not an arithmetic NaN.
  (func $f64_fail (param $bits i64) (result i32)
    (i64.ne (i64.and (local.get $bits) (i64.const 0x7ff8000000000000))
            (i64.const 0x7ff8000000000000)))

  ;; Bit mask of the operations that did not return an arithmetic NaN:
  ;; bit 0 f32.ceil, 1 f32.floor, 2 f32.trunc, 3 f32.nearest,
  ;; bit 4 f64.ceil, 5 f64.floor, 6 f64.trunc, 7 f64.nearest.
  ;; 0 means all eight operations returned an arithmetic NaN.
  (func (export "all_quiet") (result i32)
    (local $failures i32)
    (local.set $failures (call $f32_fail (call $f32_ceil)))
    (local.set $failures
      (i32.or (local.get $failures)
              (i32.shl (call $f32_fail (call $f32_floor)) (i32.const 1))))
    (local.set $failures
      (i32.or (local.get $failures)
              (i32.shl (call $f32_fail (call $f32_trunc)) (i32.const 2))))
    (local.set $failures
      (i32.or (local.get $failures)
              (i32.shl (call $f32_fail (call $f32_nearest)) (i32.const 3))))
    (local.set $failures
      (i32.or (local.get $failures)
              (i32.shl (call $f64_fail (call $f64_ceil)) (i32.const 4))))
    (local.set $failures
      (i32.or (local.get $failures)
              (i32.shl (call $f64_fail (call $f64_floor)) (i32.const 5))))
    (local.set $failures
      (i32.or (local.get $failures)
              (i32.shl (call $f64_fail (call $f64_trunc)) (i32.const 6))))
    (local.set $failures
      (i32.or (local.get $failures)
              (i32.shl (call $f64_fail (call $f64_nearest)) (i32.const 7))))
    (local.get $failures)))
