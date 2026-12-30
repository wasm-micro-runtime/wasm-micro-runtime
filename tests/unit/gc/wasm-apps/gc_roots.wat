;; Converted to gc_roots.wasm with wasm-tools parse
(module
  (type $box (struct (field i32)))
  (type $boxes (array (ref $box)))

  (global $x (mut (ref null $box)) (ref.null $box))
  (global $y (mut (ref null $box)) (ref.null $box))

  ;; Allocate garbage. The number of objects moves the next collection, and
  ;; enough of them overwrite the memory of a reclaimed object.
  (func $churn (param $count i32)
    (loop $next
      (drop (struct.new $box (i32.const -1)))
      (br_if $next
        (local.tee $count (i32.sub (local.get $count) (i32.const 1))))))

  (func $unwrap (param $extern externref) (result i32)
    (struct.get $box 0
      (ref.cast (ref $box) (any.convert_extern (local.get $extern)))))

  (func $check (param $box (ref null $box)) (param $extern externref)
    (result i32)
    (call $churn (i32.const 1000))
    (i32.add
      (struct.get $box 0 (local.get $box))
      (call $unwrap (local.get $extern))))

  ;; The operand of extern.convert_any is the only reference to the object
  (func (export "convert_operand") (param $churn i32) (result i32)
    (local $extern externref)
    (call $churn (local.get $churn))
    (local.set $extern (extern.convert_any (struct.new $box (i32.const 11))))
    (call $churn (i32.const 1000))
    (call $unwrap (local.get $extern)))

  ;; An object below the operand is only referenced by the operand stack
  (func (export "convert_stack") (param $churn i32) (result i32)
    (global.set $x (struct.new $box (i32.const 20)))
    (global.set $y (struct.new $box (i32.const 2)))
    (call $churn (local.get $churn))
    (global.get $x)
    (global.set $x (ref.null $box))
    (extern.convert_any (global.get $y))
    (call $check))

  ;; The initial value of array.new is the only reference to the object
  (func (export "array_new") (param $churn i32) (result i32)
    (local $array (ref null $boxes))
    (call $churn (local.get $churn))
    (local.set $array
      (array.new $boxes (struct.new $box (i32.const 33)) (i32.const 2)))
    (call $churn (i32.const 1000))
    (struct.get $box 0 (array.get $boxes (local.get $array) (i32.const 1))))
)
