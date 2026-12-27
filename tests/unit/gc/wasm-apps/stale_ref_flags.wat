;; Assembled to stale_ref_flags.wasm with `wasm-tools parse`, see the note in
;; CMakeLists.txt.
;; The ref flag of an operand must be cleared when `drop` or a taken branch
;; discards the operand, and a number which a branch returns must not be flagged
;; as a ref. Otherwise the GC reads a number as a pointer. The numbers here are
;; aligned like pointers, since the GC ignores the other ones, and `churn`
;; allocates enough garbage to trigger the GC while they are on the stack.
(module
  (type $s (struct (field i32)))
  (type $big (struct (field i64 i64 i64 i64)))

  (func $churn (param $n i32)
    (loop $next
      (drop (struct.new_default $big))
      (br_if $next
        (local.tee $n (i32.sub (local.get $n) (i32.const 1))))))

  ;; Every function returns x * 3.
  ;; The i32.eqz is on the stack first where a cell has to be reused, since the
  ;; loader never reuses the first operand cell of a function.

  (func (export "drop") (param $x i32) (result i32) (local $r i32)
    (i32.eqz (local.get $x))
    (drop (struct.new $s (i32.const 1)))
    (i32.mul (local.get $x) (i32.const 3))
    (call $churn (i32.const 5000))
    (local.set $r)
    (drop)
    (local.get $r))

  (func (export "br_if") (param $x i32) (result i32) (local $r i32)
    (i32.eqz (local.get $x))
    (block
      (struct.new $s (i32.const 1))
      (br_if 0 (local.get $x))
      (drop))
    (i32.mul (local.get $x) (i32.const 3))
    (call $churn (i32.const 5000))
    (local.set $r)
    (drop)
    (local.get $r))

  ;; The discarded ref is a param of the block
  (func (export "br_if_block_param") (param $x i32) (result i32) (local $r i32)
    (i32.eqz (local.get $x))
    (struct.new $s (i32.const 1))
    (block (param (ref $s))
      (br_if 0 (local.get $x))
      (drop))
    (i32.mul (local.get $x) (i32.const 3))
    (call $churn (i32.const 5000))
    (local.set $r)
    (drop)
    (local.get $r))

  ;; The refs are discarded by the branch back to the loop
  (func (export "br_if_loop") (param $x i32) (result i32)
    (local $r i32) (local $i i32)
    (loop $again
      (i32.eqz (local.get $i))
      (i32.mul (local.get $x) (i32.const 3))
      (call $churn (i32.const 5000))
      (local.set $r)
      (struct.new $s (i32.const 1))
      (struct.new $s (i32.const 2))
      (br_if $again
        (i32.lt_u
          (local.tee $i (i32.add (local.get $i) (i32.const 1)))
          (i32.const 3)))
      (drop)
      (drop)
      (drop))
    (local.get $r))

  ;; The branch result takes the cell of the discarded ref
  (func (export "br_result_over_ref") (param $x i32) (result i32)
    (block (result i32)
      (struct.new $s (i32.const 1))
      (br 0 (i32.mul (local.get $x) (i32.const 3))))
    (call $churn (i32.const 5000)))

  ;; No ref at all: the branch result was flagged as a ref
  (func (export "br_i64_result") (param $x i32) (result i32)
    (block (result i64)
      (br 0 (i64.mul (i64.extend_i32_u (local.get $x)) (i64.const 3))))
    (call $churn (i32.const 5000))
    (i32.wrap_i64))

  ;; The refs which are still in use must survive

  (func (export "live_results") (param $x i32) (result i32) (local $r i32)
    (block (result (ref $s) (ref $s))
      (struct.new $s (i32.const 1))
      (struct.new $s (local.get $x))
      (struct.new $s (i32.const 32))
      (br 0))
    (call $churn (i32.const 5000))
    (local.set $r (struct.get $s 0))
    (call $churn (i32.const 5000))
    (i32.add (struct.get $s 0) (local.get $r)))

  ;; Both operands are in the same cell once the local is overwritten
  (func (export "live_after_drop") (param $x i32) (result i32)
    (local $ref (ref null $s))
    (local.set $ref (struct.new $s (i32.mul (local.get $x) (i32.const 3))))
    (local.get $ref)
    (local.get $ref)
    (local.set $ref (ref.null $s))
    (drop)
    (call $churn (i32.const 5000))
    (struct.get $s 0))
)
