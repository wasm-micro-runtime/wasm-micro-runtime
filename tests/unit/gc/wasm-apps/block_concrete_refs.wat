(module
  (type $A (struct (field i32)))
  (type $B (struct (field i64)))
  (func (export "br")
    (block (result (ref $A) (ref $B) (ref null $B))
      struct.new_default $A
      struct.new_default $B
      struct.new_default $B
      br 0)
    drop drop drop)
  (func (export "end")
    (block (result (ref $A) (ref $B) (ref null $B))
      struct.new_default $A
      struct.new_default $B
      struct.new_default $B)
    drop drop drop)
  ;; (ref $B) on the stack has a reftype map entry, structref has none
  (func (export "br_super")
    (block (result (ref $A) structref)
      struct.new_default $A
      struct.new_default $B
      br 0)
    drop drop)
  (func (export "end_super")
    (block (result (ref $A) structref)
      struct.new_default $A
      struct.new_default $B)
    drop drop))
