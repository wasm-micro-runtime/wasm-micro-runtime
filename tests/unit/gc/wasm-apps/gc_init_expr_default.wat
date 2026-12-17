(module
  (rec
    (type $int_array (array (mut i32)))
    (type $int_list
      (struct
        (field $data (mut (ref null $int_array)))
        (field $len (mut i32))
      )
    )
  )
  (type $node
    (struct
      (field $neighbors (ref $int_list))
      (field $id i32)
    )
  )

  (global $g_arr_default (ref $int_array)
    (array.new_default $int_array (i32.const 4))
  )
  (global $g_arr_new (ref $int_array)
    (array.new $int_array (i32.const 7) (i32.const 3))
  )
  (global $g_arr_fixed (ref $int_array)
    (array.new_fixed $int_array 2 (i32.const 10) (i32.const 20))
  )
  (global $g_list_default (mut (ref $int_list))
    (struct.new_default $int_list)
  )
  (global $g_node (ref $node)
    (struct.new $node
      (struct.new_default $int_list)
      (i32.const 42)
    )
  )

  (func (export "arr_default_len") (result i32)
    (array.len (global.get $g_arr_default))
  )

  (func (export "arr_new_elem") (result i32)
    (array.get $int_array (global.get $g_arr_new) (i32.const 2))
  )

  (func (export "arr_fixed_elem") (result i32)
    (array.get $int_array (global.get $g_arr_fixed) (i32.const 1))
  )

  (func (export "list_default_data_is_null") (result i32)
    (ref.is_null (struct.get $int_list $data (global.get $g_list_default)))
  )

  (func (export "list_default_len") (result i32)
    (struct.get $int_list $len (global.get $g_list_default))
  )

  (func (export "node_neighbors_len") (result i32)
    (struct.get $int_list $len
      (struct.get $node $neighbors (global.get $g_node))
    )
  )

  (func (export "node_id") (result i32)
    (struct.get $node $id (global.get $g_node))
  )
)
