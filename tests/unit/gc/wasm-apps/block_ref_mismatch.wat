(module
  (type $A (struct (field i32)))
  (type $B (struct (field i64)))
  ;; invalid: (ref $A) is passed as (ref $B)
  (func (export "end")
    (block (result (ref $B) structref)
      struct.new_default $A
      struct.new_default $B)
    drop drop))
