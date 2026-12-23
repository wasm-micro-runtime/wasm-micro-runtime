/*
 * Copyright (C) 2019 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

/*
 * Tests of the block address table for the blocks whose blocktype takes more
 * than one byte. The loader turns the bytes behind the first one into nops, the
 * interpreter and the compilers start the block right behind the first byte.
 */

#include "block_addr_table_test_helper.h"

using namespace wasm_test;

#if BLOCK_ADDR_TABLE_ENABLED != 0

namespace {

/* type 3: an empty struct type */
const std::vector<std::vector<uint8_t>> kStructType = { { 0x5F, 0x00 } };

/* (ref null 3) */
const std::vector<uint8_t> kRefNullStruct = { 0x63, 0x03 };

void
ref_null_struct(FuncBody &body)
{
    /* ref.null 3 */
    body.raw(0xD0);
    body.raw(0x03);
}

} // namespace

TEST_F(BlockAddrTableTest, block_with_reference_type)
{
    FuncBody body;
    for (int i = 0; i < 100; i++) {
        body.block(kRefNullStruct);
        body.block(kRefNullStruct);
        ref_null_struct(body);
        body.end();
        body.drop();
        ref_null_struct(body);
        body.end();
        body.drop();
    }
    FuncDef def = make_func(body);

    WASMModule *m = load(build_module({ def }, false, kStructType));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

/* br targets a block whose end is looked up from the table */
TEST_F(BlockAddrTableTest, br_to_block_with_reference_type)
{
    /* f(): block (result (ref null 3)) ref.null 3 br 0 end drop i32.const 7 */
    FuncBody body;
    body.block(kRefNullStruct);
    ref_null_struct(body);
    body.br(0);
    body.end();
    body.drop();
    body.i32_const(7);

    FuncDef def;
    def.type_idx = 0;
    def.body = body.finish();
    def.name = "f";

    WASMModule *m = load(build_module({ def }, false, kStructType));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);

    int32_t result = -1;
    ASSERT_TRUE(
        call(module, "f", false, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 7);
}

#else /* else of BLOCK_ADDR_TABLE_ENABLED != 0 */

TEST(BlockAddrTableGC, not_built)
{
    GTEST_SKIP() << "the block address table isn't built in this mode";
}

#endif /* end of BLOCK_ADDR_TABLE_ENABLED != 0 */
