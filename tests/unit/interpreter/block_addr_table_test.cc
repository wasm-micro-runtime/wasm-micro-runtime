/*
 * Copyright (C) 2019 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

/*
 * Tests of the block address table, which the loader builds for every function
 * and wasm_loader_find_block_addr() looks up.
 */

#include "block_addr_table_test_helper.h"

using namespace wasm_test;

#if BLOCK_ADDR_TABLE_ENABLED != 0

/* A very large function: 20,000 sequential blocks, the code is bigger than
 * 16 KB */
TEST_F(BlockAddrTableTest, many_sequential_blocks)
{
    FuncBody body;
    for (int i = 0; i < 20000; i++) {
        body.block();
        body.end();
    }
    FuncDef def = make_func(body);
    ASSERT_GT(def.body.size(), 16u * 1024);

    WASMModule *m = load(build_module({ def }));
    ASSERT_NE(m, nullptr) << error_buf;
    ASSERT_EQ(m->function_count, 1u);
    /* the code of the function doesn't include the local declarations */
    ASSERT_EQ(m->functions[0]->code_size, def.body.size());

    verify(m->functions[0], body.blocks);
}

/* A huge number of if, if/else and nested if/else, so that the else slots are
 * everywhere */
TEST_F(BlockAddrTableTest, many_if_else_mixed)
{
    FuncBody body;
    for (int i = 0; i < 5000; i++) {
        switch (i % 4) {
            case 0: /* if without else */
                body.i32_const(1);
                body.if_();
                body.end();
                break;
            case 1: /* if with else */
                body.i32_const(1);
                body.if_();
                body.else_();
                body.end();
                break;
            case 2: /* nested if/else in both branches */
                body.i32_const(0);
                body.if_();
                body.i32_const(1);
                body.if_();
                body.else_();
                body.end();
                body.else_();
                body.i32_const(1);
                body.if_();
                body.end();
                body.end();
                break;
            default: /* block, loop and if inside each other */
                body.block();
                body.loop();
                body.i32_const(1);
                body.if_();
                body.else_();
                body.end();
                body.end();
                body.end();
                break;
        }
    }
    FuncDef def = make_func(body);

    WASMModule *m = load(build_module({ def }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

/* The outer else comes after the inner ifs, but the outer start is smaller, so
 * the else slot must be placed right behind the primary slot of the outer if */
TEST_F(BlockAddrTableTest, nested_else_slot_order)
{
    FuncBody body;
    const int depth = 1000;
    for (int i = 0; i < depth; i++) {
        body.i32_const(1);
        body.if_();
    }
    for (int i = 0; i < depth; i++) {
        body.else_();
        body.end();
    }
    FuncDef def = make_func(body);

    WASMModule *m = load(build_module({ def }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);

    /* every else slot is right behind its primary slot with the same start */
    const WASMFunction *func = m->functions[0];
    uint32_t else_count = 0;
    for (uint32_t i = 0; i < func->block_table_count; i++) {
        if (func->block_table[i].off & BLOCK_ADDR_HAS_ELSE) {
            ASSERT_LT(i + 1, func->block_table_count);
            ASSERT_EQ(func->block_table[i + 1].start_off,
                      func->block_table[i].start_off);
            else_count++;
        }
    }
    ASSERT_EQ(else_count, (uint32_t)depth);
}

/* Much deeper than the 16 levels that the old block_stack could cache */
TEST_F(BlockAddrTableTest, deep_nesting)
{
    FuncBody body;
    const int depth = 1500;
    for (int i = 0; i < depth; i++) {
        switch (i % 3) {
            case 0:
                body.block();
                break;
            case 1:
                body.loop();
                break;
            default:
                body.i32_const(1);
                body.if_();
                break;
        }
    }
    for (int i = depth - 1; i >= 0; i--) {
        if (i % 3 == 2 && i % 2 == 0)
            body.else_();
        body.end();
    }
    FuncDef def = make_func(body);

    WASMModule *m = load(build_module({ def }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

/* Empty branches */
TEST_F(BlockAddrTableTest, empty_blocks)
{
    FuncBody body;
    body.block();
    body.end();
    body.loop();
    body.end();
    body.i32_const(1);
    body.if_();
    body.end();
    body.i32_const(1);
    body.if_();
    body.else_();
    body.end();
    FuncDef def = make_func(body);

    WASMModule *m = load(build_module({ def }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], body.blocks);
}

/* Only blocks, no else slot at all; only if without else, every reserved else
 * slot has to be dropped; only if with else */
TEST_F(BlockAddrTableTest, else_ratio_extremes)
{
    FuncBody only_blocks, if_no_else, if_with_else;
    for (int i = 0; i < 2000; i++) {
        only_blocks.block();
        only_blocks.end();

        if_no_else.i32_const(1);
        if_no_else.if_();
        if_no_else.end();

        if_with_else.i32_const(1);
        if_with_else.if_();
        if_with_else.else_();
        if_with_else.end();
    }

    WASMModule *m = load(
        build_module({ make_func(only_blocks, "a"), make_func(if_no_else, "b"),
                       make_func(if_with_else, "c") }));
    ASSERT_NE(m, nullptr) << error_buf;
    ASSERT_EQ(m->function_count, 3u);

    verify(m->functions[0], only_blocks.blocks);
    verify(m->functions[1], if_no_else.blocks);
    /* no slot is reserved for the if without else any more */
    ASSERT_EQ(m->functions[1]->block_table_count, 2000u);
    verify(m->functions[2], if_with_else.blocks);
    ASSERT_EQ(m->functions[2]->block_table_count, 4000u);
}

/* A function without any block */
TEST_F(BlockAddrTableTest, no_block)
{
    FuncBody body;
    WASMModule *m = load(build_module({ make_func(body) }));
    ASSERT_NE(m, nullptr) << error_buf;
    ASSERT_EQ(m->functions[0]->block_table, nullptr);
    ASSERT_EQ(m->functions[0]->block_table_count, 0u);

    uint8 *end_addr;
    ASSERT_FALSE(wasm_loader_find_block_addr(
        m->functions[0], m->functions[0]->code + 1, nullptr, &end_addr));
}

TEST_F(BlockAddrTableTest, lookup_of_non_block_start)
{
    FuncBody body;
    body.block();
    body.i32_const(1);
    body.drop();
    body.end();
    FuncDef def = make_func(body);

    WASMModule *m = load(build_module({ def }));
    ASSERT_NE(m, nullptr) << error_buf;
    const WASMFunction *func = m->functions[0];
    uint8 *end_addr;

    /* the opcode block itself isn't the start, nor any address inside */
    for (uint32_t off = 0; off < func->code_size; off++) {
        bool is_start = off == body.blocks[0].start;
        ASSERT_EQ(wasm_loader_find_block_addr(func, func->code + off, nullptr,
                                              &end_addr),
                  is_start)
            << "offset " << off;
    }
    /* out of the function */
    ASSERT_FALSE(
        wasm_loader_find_block_addr(func, func->code - 1, nullptr, &end_addr));
    ASSERT_FALSE(wasm_loader_find_block_addr(func, func->code + func->code_size,
                                             nullptr, &end_addr));
}

/* Functions have their own tables */
TEST_F(BlockAddrTableTest, many_functions)
{
    std::vector<FuncDef> defs;
    std::vector<FuncBody> bodies(1000);
    for (int i = 0; i < 1000; i++) {
        FuncBody &body = bodies[i];
        for (int j = 0; j < i % 7 + 1; j++) {
            body.block();
            body.i32_const(1);
            body.if_();
            if (j % 2)
                body.else_();
            body.end();
            body.end();
        }
        defs.push_back(make_func(body, ("f" + std::to_string(i)).c_str()));
    }

    WASMModule *m = load(build_module(defs));
    ASSERT_NE(m, nullptr) << error_buf;
    ASSERT_EQ(m->function_count, 1000u);
    for (int i = 0; i < 1000; i++)
        verify(m->functions[i], bodies[i].blocks);

    /* a start address of another function isn't found */
    uint8 *end_addr;
    ASSERT_FALSE(wasm_loader_find_block_addr(
        m->functions[0], m->functions[1]->code + bodies[1].blocks[0].start,
        nullptr, &end_addr));

    /* the tables are freed with the module */
    wasm_runtime_unload(module);
    module = nullptr;
    ASSERT_EQ(free_size(), free_size_at_start);
}

/* Run the code, in which every block, if and br needs the table */
TEST_F(BlockAddrTableTest, execution)
{
    /* f(x): x == 0 ? 20 : 10 */
    FuncBody br_to_block;
    br_to_block.block(0x7F);
    br_to_block.block();
    br_to_block.local_get(0);
    br_to_block.i32_eqz();
    br_to_block.br_if(0);
    br_to_block.i32_const(10);
    br_to_block.br(1);
    br_to_block.end();
    br_to_block.i32_const(20);
    br_to_block.end();

    /* g(x): x ? 1 : 2 */
    FuncBody if_else;
    if_else.local_get(0);
    if_else.if_(0x7F);
    if_else.i32_const(1);
    if_else.else_();
    if_else.i32_const(2);
    if_else.end();

    /* h(x): x ? 5 : 0, an if without else which is skipped */
    FuncBody if_no_else;
    if_no_else.local_get(0);
    if_no_else.if_();
    if_no_else.i32_const(5);
    if_no_else.local_set(0);
    if_no_else.end();
    if_no_else.local_get(0);

    /* k(x): 3000 nested blocks, br to the outermost one when x != 0 */
    FuncBody deep;
    deep.block(0x7F);
    for (int i = 0; i < 3000; i++)
        deep.block();
    deep.local_get(0);
    deep.if_();
    deep.i32_const(7);
    deep.br(3001);
    deep.end();
    for (int i = 0; i < 3000; i++)
        deep.end();
    deep.i32_const(9);
    deep.end();

    /* m(x): loop that counts 3000 sequential blocks and leaves via br */
    FuncBody many;
    many.block(0x7F);
    for (int i = 0; i < 3000; i++) {
        many.block();
        many.local_get(0);
        many.br_if(0);
        many.end();
    }
    many.i32_const(11);
    many.br(0);
    many.i32_const(0);
    many.end();

    auto def1 = [](FuncBody &b, const char *name) {
        FuncDef d;
        d.type_idx = 1;
        d.body = b.finish();
        d.name = name;
        return d;
    };

    WASMModule *m = load(build_module(
        { def1(br_to_block, "f"), def1(if_else, "g"), def1(if_no_else, "h"),
          def1(deep, "k"), def1(many, "m") }));
    ASSERT_NE(m, nullptr) << error_buf;

    int32_t result = -1;
    ASSERT_TRUE(
        call(module, "f", true, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 20);
    ASSERT_TRUE(
        call(module, "f", true, 1, result, error_buf, sizeof(error_buf)));
    ASSERT_EQ(result, 10);

    ASSERT_TRUE(
        call(module, "g", true, 1, result, error_buf, sizeof(error_buf)));
    ASSERT_EQ(result, 1);
    ASSERT_TRUE(
        call(module, "g", true, 0, result, error_buf, sizeof(error_buf)));
    ASSERT_EQ(result, 2);

    ASSERT_TRUE(
        call(module, "h", true, 1, result, error_buf, sizeof(error_buf)));
    ASSERT_EQ(result, 5);
    ASSERT_TRUE(
        call(module, "h", true, 0, result, error_buf, sizeof(error_buf)));
    ASSERT_EQ(result, 0);

    ASSERT_TRUE(
        call(module, "k", true, 1, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 7);
    ASSERT_TRUE(
        call(module, "k", true, 0, result, error_buf, sizeof(error_buf)));
    ASSERT_EQ(result, 9);

    ASSERT_TRUE(
        call(module, "m", true, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 11);
}

static FuncDef
def1(FuncBody &b, const char *name)
{
    FuncDef d;
    d.type_idx = 1;
    d.body = b.finish();
    d.name = name;
    return d;
}

/* Every executed br looks up the end of its target block */
TEST_F(BlockAddrTableTest, many_br)
{
    /* f(x): 20000 sequential blocks, each one counts and leaves by br */
    FuncBody seq;
    for (int i = 0; i < 20000; i++) {
        seq.block();
        seq.local_get(0);
        seq.i32_const(1);
        seq.i32_add();
        seq.local_set(0);
        seq.br(0);
        seq.end();
    }
    seq.local_get(0);

    /* g(x): 64 nested blocks and 5000 br_if to every depth. Only the br_if
     * whose depth equals x is taken. If none, br to the outermost block. */
    FuncBody fan;
    fan.block(0x7F);
    for (int d = 0; d < 64; d++)
        fan.block();
    for (int j = 0; j < 5000; j++) {
        fan.local_get(0);
        fan.i32_const(j % 64);
        fan.raw(0x46); /* i32.eq */
        fan.br_if(j % 64);
    }
    fan.i32_const(7);
    fan.br(64);
    for (int d = 0; d < 64; d++)
        fan.end();
    fan.i32_const(9);
    fan.end();

    WASMModule *m = load(build_module({ def1(seq, "f"), def1(fan, "g") }));
    ASSERT_NE(m, nullptr) << error_buf;

    verify(m->functions[0], seq.blocks);
    verify(m->functions[1], fan.blocks);

    int32_t result = -1;
    ASSERT_TRUE(
        call(module, "f", true, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 20000);
    ASSERT_TRUE(
        call(module, "f", true, 5, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 20005);

    for (int x : { 0, 1, 31, 63 }) {
        ASSERT_TRUE(
            call(module, "g", true, x, result, error_buf, sizeof(error_buf)))
            << error_buf;
        ASSERT_EQ(result, 9) << "x " << x;
    }
    for (int x : { 64, 100, -1 }) {
        ASSERT_TRUE(
            call(module, "g", true, x, result, error_buf, sizeof(error_buf)))
            << error_buf;
        ASSERT_EQ(result, 7) << "x " << x;
    }
}

/* return from the innermost of a very deep nesting of block, loop and if */
TEST_F(BlockAddrTableTest, return_from_deep_nesting)
{
    const int depth = 2000;
    FuncBody deep;

    for (int d = 0; d < depth; d++) {
        switch (d % 3) {
            case 0:
                deep.block();
                break;
            case 1:
                deep.loop();
                break;
            default:
                deep.i32_const(1);
                deep.if_();
                break;
        }
    }
    deep.local_get(0);
    deep.if_();
    deep.i32_const(42);
    deep.return_();
    deep.end();
    for (int d = 0; d < depth; d++)
        deep.end();
    deep.i32_const(0);

    WASMModule *m = load(build_module({ def1(deep, "f") }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], deep.blocks);

    int32_t result = -1;
    ASSERT_TRUE(
        call(module, "f", true, 1, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 42);
    ASSERT_TRUE(
        call(module, "f", true, 0, result, error_buf, sizeof(error_buf)))
        << error_buf;
    ASSERT_EQ(result, 0);
}

/* A switch: n nested blocks, label i leaves the first i + 1 blocks and returns
 * 100 + i. Anything else takes the default label. */
static void
build_switch(FuncBody &b, int n)
{
    std::vector<uint32_t> labels;

    for (int i = 0; i < n; i++)
        b.block();
    for (int i = 0; i < n; i++)
        labels.push_back(i);
    b.local_get(0);
    b.br_table(labels, n - 1);
    for (int i = 0; i < n; i++) {
        b.end();
        b.i32_const(100 + i);
        b.return_();
    }
}

TEST_F(BlockAddrTableTest, br_table_switch)
{
    const int sizes[] = { 3, 300, 2000 };
    FuncBody bodies[3];
    std::vector<FuncDef> defs;

    for (int i = 0; i < 3; i++) {
        build_switch(bodies[i], sizes[i]);
        defs.push_back(def1(bodies[i], i == 0 ? "s0" : i == 1 ? "s1" : "s2"));
    }

    WASMModule *m = load(build_module(defs));
    ASSERT_NE(m, nullptr) << error_buf;

    for (int i = 0; i < 3; i++) {
        const char *name = i == 0 ? "s0" : i == 1 ? "s1" : "s2";
        int n = sizes[i];
        int32_t result = -1;

        verify(m->functions[i], bodies[i].blocks);
        for (int x : { 0, 1, n / 2, n - 1 }) {
            ASSERT_TRUE(call(module, name, true, x, result, error_buf,
                             sizeof(error_buf)))
                << error_buf;
            ASSERT_EQ(result, 100 + x) << name << " x " << x;
        }
        /* out of range, and negative which is a huge unsigned value */
        for (int x : { n, n + 1000, -1 }) {
            ASSERT_TRUE(call(module, name, true, x, result, error_buf,
                             sizeof(error_buf)))
                << error_buf;
            ASSERT_EQ(result, 100 + n - 1) << name << " x " << x;
        }
    }
}

/* br_table inside if/else, leaving if and plain blocks */
TEST_F(BlockAddrTableTest, br_table_in_if_else)
{
    FuncBody b;
    b.block(0x7F);
    b.block();
    b.block();
    b.i32_const(1);
    b.if_();
    b.local_get(0);
    b.br_table({ 0, 1 }, 2);
    b.else_();
    b.local_get(0);
    b.br_table({ 1, 0 }, 0);
    b.end();
    b.i32_const(10);
    b.br(2);
    b.end();
    b.i32_const(20);
    b.br(1);
    b.end();
    b.i32_const(30);
    b.end();

    WASMModule *m = load(build_module({ def1(b, "f") }));
    ASSERT_NE(m, nullptr) << error_buf;
    verify(m->functions[0], b.blocks);

    int32_t result = -1;
    const int expected[][2] = { { 0, 10 }, { 1, 20 }, { 2, 30 }, { 100, 30 } };
    for (const auto &e : expected) {
        ASSERT_TRUE(
            call(module, "f", true, e[0], result, error_buf, sizeof(error_buf)))
            << error_buf;
        ASSERT_EQ(result, e[1]) << "x " << e[0];
    }
}

/* Look up a hand-made table: the encoding of bit 31, the optional else address
 * and the duplicated key of the else slot */
TEST_F(BlockAddrTableTest, hand_made_table)
{
    uint8 code[64] = { 0 };
    BlockAddr table[] = {
        /* an if with else, an else slot follows */
        { 10, 30 | BLOCK_ADDR_HAS_ELSE },
        { 10, 20 },
        /* a block inside the if branch */
        { 12, 18 },
        /* an if without else */
        { 40, 50 },
    };
    WASMFunction func;
    uint8 *else_addr = (uint8 *)0x1, *end_addr = nullptr;

    memset(&func, 0, sizeof(func));
    func.code = code;
    func.code_size = sizeof(code);
    func.block_table = table;
    func.block_table_count = 4;

    ASSERT_TRUE(
        wasm_loader_find_block_addr(&func, code + 10, &else_addr, &end_addr));
    ASSERT_EQ(end_addr, code + 30);
    ASSERT_EQ(else_addr, code + 20);

    /* the lookup must hit the primary slot, not the else slot */
    ASSERT_TRUE(
        wasm_loader_find_block_addr(&func, code + 10, nullptr, &end_addr));
    ASSERT_EQ(end_addr, code + 30);

    ASSERT_TRUE(
        wasm_loader_find_block_addr(&func, code + 12, &else_addr, &end_addr));
    ASSERT_EQ(end_addr, code + 18);
    ASSERT_EQ(else_addr, nullptr);

    ASSERT_TRUE(
        wasm_loader_find_block_addr(&func, code + 40, &else_addr, &end_addr));
    ASSERT_EQ(end_addr, code + 50);
    ASSERT_EQ(else_addr, nullptr);

    ASSERT_FALSE(
        wasm_loader_find_block_addr(&func, code + 11, nullptr, &end_addr));
    ASSERT_FALSE(
        wasm_loader_find_block_addr(&func, code + 41, nullptr, &end_addr));
}

/* Not enough memory for the table: the load fails and nothing leaks */
TEST_F(BlockAddrTableTest, out_of_memory)
{
    FuncBody body;
    for (int i = 0; i < 20000; i++) {
        body.i32_const(1);
        body.if_();
        body.else_();
        body.end();
    }
    FuncDef def = make_func(body);
    std::vector<uint8_t> binary = build_module({ def });

    /* a heap that is large enough to load smaller modules but not this one */
    wasm_runtime_destroy();
    small_heap.resize(256 * 1024);
    memset(&init_args, 0, sizeof(RuntimeInitArgs));
    init_args.mem_alloc_type = Alloc_With_Pool;
    init_args.mem_alloc_option.pool.heap_buf = small_heap.data();
    init_args.mem_alloc_option.pool.heap_size = (uint32_t)small_heap.size();
    ASSERT_TRUE(wasm_runtime_full_init(&init_args));
    uint32_t free_before = free_size();

    WASMModule *m = load(binary);
    ASSERT_EQ(m, nullptr);
    ASSERT_NE(strstr(error_buf, "allocate memory failed"), nullptr)
        << error_buf;
    ASSERT_EQ(free_size(), free_before);

    /* restore for TearDown */
    wasm_runtime_destroy();
    init_args.mem_alloc_option.pool.heap_buf = heap.data();
    init_args.mem_alloc_option.pool.heap_size = kHeapSize;
    ASSERT_TRUE(wasm_runtime_full_init(&init_args));
}

#else /* else of BLOCK_ADDR_TABLE_ENABLED != 0 */

TEST(BlockAddrTable, not_built)
{
    GTEST_SKIP() << "the block address table isn't built in this mode";
}

#endif /* end of BLOCK_ADDR_TABLE_ENABLED != 0 */
