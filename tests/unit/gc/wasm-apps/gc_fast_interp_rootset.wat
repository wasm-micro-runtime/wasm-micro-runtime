;; Regression tests for fast-interpreter GC frame_ref / rootset tracking.
(module
  (type $box (struct (field (mut i32)) (field (mut i64)) (field (mut i64))))
  (type $other (struct (field i32)))
  (type $arr_box (array (mut (ref null $box))))

  ;; Helper: allocate enough $box objects to force multiple GC cycles
  ;; in a small instance heap (e.g. 4096 bytes).
  (func $trigger_gc (param $iters i32) (result i32)
    (local $i i32)
    (local $sum i32)
    (loop $l
      (if (i32.lt_u (local.get $i) (local.get $iters))
        (then
          (local.set $sum
            (i32.add (local.get $sum)
              (struct.get $box 0
                (struct.new $box (local.get $i) (i64.const 1) (i64.const 2)))))
          (local.set $i (i32.add (local.get $i) (i32.const 1)))
          (br $l))))
    (local.get $sum))

  (func $make_box (param $v i32) (result (ref $box))
    (struct.new $box (local.get $v) (i64.const 10) (i64.const 20)))

  (func $ret_neg58 (result i32)
    (i32.const -58))

  ;; 1. Branch returning a computed i32 (-58 = 0xffffffc6) kept live on the
  ;;    operand stack across GC. Catches RECOVER_BR_INFO unconditionally
  ;;    calling SET_FRAME_REF on non-ref branch results.
  (func (export "br_i32_result_then_gc") (param $x i32) (result i32)
    (block $b (result i32)
      (i32.sub (local.get $x) (i32.const 58))
      (br $b))
    ;; The i32 result (-58) sits on the operand stack while GC runs.
    (call $trigger_gc (i32.const 200))
    (i32.add))

  ;; 2. Branch returning a computed i64 (-58 = 0xffffffffffffffc6) kept live
  ;;    on the operand stack across GC.
  (func (export "br_i64_result_then_gc") (param $x i64) (result i64)
    (block $b (result i64)
      (i64.sub (local.get $x) (i64.const 58))
      (br $b))
    (drop (call $trigger_gc (i32.const 200)))
    (i64.add (i64.const 100)))

  ;; 3. Drop a heap ref from a dynamic stack slot, then reuse that dynamic
  ;;    stack slot for an i32 (-58) and trigger GC.
  (func (export "drop_ref_then_i32_gc") (param $x i32) (result i32)
    (drop (struct.new $box (i32.const 1) (i64.const 2) (i64.const 3)))
    (i32.sub (local.get $x) (i32.const 58))
    (call $trigger_gc (i32.const 200))
    (i32.add))

  ;; 4. Branch unwinding a live heap ref left on the operand stack, then
  ;;    reusing the dynamic stack slot for an i32 (-58) and triggering GC.
  (func (export "br_unwind_ref_then_i32_gc") (param $x i32) (result i32)
    (block $b
      (struct.new $box (i32.const 1) (i64.const 2) (i64.const 3))
      (br $b))
    (i32.sub (local.get $x) (i32.const 58))
    (call $trigger_gc (i32.const 200))
    (i32.add))

  ;; 5. Multi-value branch with a local ref and a constant i32 (-58).
  ;;    Catches copy_stack_values accessing frame_ref[src] when src < 0
  ;;    and clearing a local's frame_ref when src < local_cell_num.
  (func (export "br_multi_value_const_and_local_gc") (result i32)
    (local $kept (ref null $box))
    (local $n i32)
    (local.set $kept (struct.new $box (i32.const 777) (i64.const 1) (i64.const 2)))
    (block $b (result (ref null $box) i32)
      (local.get $kept)
      (i32.const -58)
      (br $b))
    (local.set $n)
    (drop)
    ;; Trigger GC: $kept MUST remain rooted in its local slot!
    (drop (call $trigger_gc (i32.const 200)))
    (i32.add (struct.get $box 0 (local.get $kept)) (local.get $n)))

  ;; 6. br_if (taken and not-taken) and br_table with different stack depths
  ;;    and non-ref / ref results followed by GC.
  (func (export "br_if_and_br_table_gc") (param $sel i32) (result i32)
    (local $r i32)
    (local.set $r
      (block $outer (result i32)
        (block $mid (result i32)
          (block $inner (result i32)
            ;; Put a ref on the stack that gets unwound by br_if / br_table
            (struct.new $box (i32.const 11) (i64.const 0) (i64.const 0))
            (i32.sub (local.get $sel) (i32.const 58))
            (br_if $inner (i32.eq (local.get $sel) (i32.const 0)))
            (br_table $inner $mid $outer (local.get $sel)))
          (drop (call $trigger_gc (i32.const 100)))
          (i32.add (i32.const 10))
          (br $outer))
        (drop (call $trigger_gc (i32.const 100)))
        (i32.add (i32.const 20))))
    (drop (call $trigger_gc (i32.const 100)))
    (local.get $r))

  ;; 7. select (result anyref) picking a heap ref when the other operand is
  ;;    an i31ref (whose frame_ref is 0). Verify the selected struct survives GC.
  (func (export "select_t_i31_and_struct_gc") (param $cond i32) (result i32)
    (select (result anyref)
      (struct.new $box (i32.const 4242) (i64.const 3) (i64.const 4))
      (ref.i31 (i32.const 7))
      (local.get $cond))
    ;; Trigger GC while selected anyref is only on the operand stack.
    (drop (call $trigger_gc (i32.const 200)))
    (if (param anyref) (result i32) (local.get $cond)
      (then
        (struct.get $box 0 (ref.cast (ref $box))))
      (else
        (i31.get_s (ref.cast (ref i31))))))

  ;; 8. br_on_cast fallthrough path: ref comes from a local, local is then
  ;;    cleared, GC runs, fallthrough ref must remain rooted and valid.
  (func (export "br_on_cast_fallthrough_gc") (result i32)
    (local $r anyref)
    (local.set $r (struct.new $box (i32.const 31337) (i64.const 5) (i64.const 6)))
    (block $cast_ok (result (ref $other))
      (local.get $r)
      ;; Cast to $other fails -> falls through with $box on dynamic stack slot
      (br_on_cast $cast_ok anyref (ref $other))
      ;; Clear local so the ONLY root is the dynamic stack slot from br_on_cast
      (local.set $r (ref.null any))
      (drop (call $trigger_gc (i32.const 200)))
      (return (struct.get $box 0 (ref.cast (ref $box)))))
    (drop)
    (i32.const -1))

  ;; 9. array.new with a freshly allocated heap ref element only on the
  ;;    operand stack; loop forces GC inside wasm_array_obj_new.
  (func (export "array_new_ref_elem_gc") (result i32)
    (local $i i32)
    (local $sum i32)
    (local $arr (ref null $arr_box))
    (loop $l
      (if (i32.lt_u (local.get $i) (i32.const 150))
        (then
          (local.set $arr
            (array.new $arr_box
              (struct.new $box (i32.add (local.get $i) (i32.const 1000))
                (i64.const 1) (i64.const 2))
              (i32.const 8)))
          (local.set $sum
            (i32.add (local.get $sum)
              (struct.get $box 0 (array.get $arr_box (local.get $arr) (i32.const 7)))))
          (local.set $i (i32.add (local.get $i) (i32.const 1)))
          (br $l))))
    (local.get $sum))

  ;; 10. Call returning a ref (dropped), followed by call returning i32 (-58)
  ;;     into the same dynamic slot, then GC.
  (func (export "return_i32_reuses_ref_slot_gc") (result i32)
    (drop (call $make_box (i32.const 5)))
    (call $ret_neg58)
    (call $trigger_gc (i32.const 200))
    (i32.add))

  ;; 11. Block with ref param unwound by br (leaving param unconsumed),
  ;;     then reusing stack slots for i32 (-58) and triggering GC.
  (func (export "block_param_ref_unwound_gc") (param $x i32) (result i32)
    (block $outer (result i32)
      (struct.new $box (i32.const 9) (i64.const 0) (i64.const 0))
      (block $inner (param (ref $box)) (result i32)
        (i32.sub (local.get $x) (i32.const 58))
        (br $outer))
      (drop)
      (i32.const 0))
    (call $trigger_gc (i32.const 200))
    (i32.add))
)
