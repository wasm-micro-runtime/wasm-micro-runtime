(module
  (type $A (struct (field i32)))
  (type $B (struct (field i64)))
  ;; ref.null none has no entry in the loader's reftype map, while the
  ;; (ref null $B) result it matches has one in the block type
  (func (export "br")
    (block (result (ref $A) (ref $B) (ref null $B))
      struct.new_default $A
      struct.new_default $B
      ref.null none
      br 0)
    drop drop drop)
  (func (export "end")
    (block (result (ref $A) (ref $B) (ref null $B))
      struct.new_default $A
      struct.new_default $B
      ref.null none)
    drop drop drop))
