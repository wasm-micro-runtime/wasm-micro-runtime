/*
 * Copyright (C) 2019 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

/*
 * Tests of the block address table for the try block of the exception handling
 * proposal. A try block has a segment for the try body and for every catch and
 * catch_all, each of them ends at the next handler or at the end.
 */

#include "block_addr_table_test_helper.h"

using namespace wasm_test;

#if BLOCK_ADDR_TABLE_ENABLED != 0

namespace {

/* Define the functions with a tag 0 of type () -> () */
std::vector<uint8_t>
module_of(const std::vector<FuncDef> &defs)
{
    return build_module(defs, true);
}

} // namespace

/* try body, catch, catch, catch_all and end, with blocks and ifs in every
 * segment */
TEST_F(BlockAddrTableTest, try_all_handlers)
{
    FuncBody body;
    body.try_();
    body.block();
    body.i32_const(1);
    body.if_();
    body.else_();
    body.end();
    body.end();
    body.catch_(0);
    body.loop();
    body.end();
    body.catch_(0);
    body.i32_const(1);
    body.if_();
    body.end();
    body.catch_all();
    body.block();
    body.end();
    body.end();

    WASMModule *m = load(module_of({ make_func(body) }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

TEST_F(BlockAddrTableTest, try_with_only_end)
{
    FuncBody body;
    body.try_();
    body.raw(0x01); /* nop */
    body.catch_all();
    body.end();
    body.try_();
    body.end();

    WASMModule *m = load(module_of({ make_func(body) }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

/* An empty try body, the first segment starts at the handler itself */
TEST_F(BlockAddrTableTest, try_with_empty_body)
{
    FuncBody body;
    body.try_();
    body.catch_all();
    body.end();
    body.try_();
    body.catch_(0);
    body.catch_(0);
    body.catch_all();
    body.end();

    WASMModule *m = load(module_of({ make_func(body) }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

TEST_F(BlockAddrTableTest, try_delegate)
{
    FuncBody body;
    body.block();
    body.try_();
    body.block();
    body.end();
    body.delegate(0);
    body.try_();
    body.try_();
    body.delegate(0);
    body.catch_all();
    body.end();
    body.end();

    WASMModule *m = load(module_of({ make_func(body) }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

/* Nested try blocks, in both the body and the handlers */
TEST_F(BlockAddrTableTest, try_nested)
{
    FuncBody body;
    const int depth = 300;
    for (int i = 0; i < depth; i++)
        body.try_();
    for (int i = 0; i < depth; i++) {
        body.catch_(0);
        body.try_();
        body.catch_all();
        body.end();
        body.catch_all();
        body.end();
    }

    WASMModule *m = load(module_of({ make_func(body) }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

/* A function with a large number of try blocks */
TEST_F(BlockAddrTableTest, many_try)
{
    FuncBody body;
    for (int i = 0; i < 3000; i++) {
        body.try_();
        body.block();
        body.end();
        body.catch_(0);
        body.i32_const(1);
        body.if_();
        body.else_();
        body.end();
        body.catch_all();
        body.end();
    }

    WASMModule *m = load(module_of({ make_func(body) }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

/* Throw and catch: the handlers are found through the table */
TEST_F(BlockAddrTableTest, try_execution)
{
    /* f(): try (result i32) throw 0 catch 0 i32.const 7 end */
    FuncBody catch_tag;
    catch_tag.try_(0x7F);
    catch_tag.throw_(0);
    catch_tag.catch_(0);
    catch_tag.i32_const(7);
    catch_tag.end();

    /* g(): try (result i32) throw 0 catch_all i32.const 8 end */
    FuncBody catch_all;
    catch_all.try_(0x7F);
    catch_all.throw_(0);
    catch_all.catch_all();
    catch_all.i32_const(8);
    catch_all.end();

    /* h(): the exception is thrown inside nested blocks, and a catch skips
     * the first handler which isn't for the tag */
    FuncBody nested;
    nested.try_(0x7F);
    nested.block();
    nested.i32_const(1);
    nested.if_();
    nested.throw_(0);
    nested.end();
    nested.end();
    nested.i32_const(1);
    nested.catch_(0);
    nested.block();
    nested.i32_const(5);
    nested.drop();
    nested.end();
    nested.i32_const(9);
    nested.end();

    /* k(): no exception, the try body is the result */
    FuncBody no_throw;
    no_throw.try_(0x7F);
    no_throw.block();
    no_throw.end();
    no_throw.i32_const(3);
    no_throw.catch_all();
    no_throw.i32_const(4);
    no_throw.end();

    auto def = [](FuncBody &b, const char *name) {
        FuncDef d;
        d.type_idx = 0;
        d.body = b.finish();
        d.name = name;
        return d;
    };

    WASMModule *m = load(module_of({ def(catch_tag, "f"), def(catch_all, "g"),
                                     def(nested, "h"), def(no_throw, "k") }));
    ASSERT_NE(m, nullptr) << error_buf;

    int32_t result = -1;
    ASSERT_TRUE(
        call(module, "f", false, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 7);
    ASSERT_TRUE(
        call(module, "g", false, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 8);
    ASSERT_TRUE(
        call(module, "h", false, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 9);
    ASSERT_TRUE(
        call(module, "k", false, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 3);
}

#else /* else of BLOCK_ADDR_TABLE_ENABLED != 0 */

TEST(BlockAddrTableEH, not_built)
{
    GTEST_SKIP() << "the block address table isn't built in this mode";
}

#endif /* end of BLOCK_ADDR_TABLE_ENABLED != 0 */
