/*
 * Copyright (C) 2019 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#ifndef _WASM_FUNC_BUILDER_H_
#define _WASM_FUNC_BUILDER_H_

/*
 * A tiny wasm binary builder for tests that need modules with a huge or a very
 * specific control flow structure, which is impractical to write as .wat.
 *
 * The builder records the offset of every block, relative to the start of the
 * function code (what WASMFunction.code points at), so that a test knows
 * the ground truth without scanning the bytecode itself.
 */

#include <cstdint>
#include <string>
#include <vector>

namespace wasm_test {

inline void
uleb(std::vector<uint8_t> &out, uint32_t v)
{
    do {
        uint8_t b = v & 0x7F;
        v >>= 7;
        if (v)
            b |= 0x80;
        out.push_back(b);
    } while (v);
}

inline void
sleb32(std::vector<uint8_t> &out, int32_t v)
{
    bool more = true;
    while (more) {
        uint8_t b = v & 0x7F;
        v >>= 7;
        if ((v == 0 && !(b & 0x40)) || (v == -1 && (b & 0x40)))
            more = false;
        else
            b |= 0x80;
        out.push_back(b);
    }
}

/* What the loader is expected to record for one block, or one segment of try */
struct BlockInfo {
    enum Kind { BLOCK, LOOP, IF, TRY_SEGMENT };

    Kind kind;
    /* the address right behind the blocktype, or right behind the handler
     * opcode (and its immediate) for a segment of try */
    uint32_t start;
    /* the matching end, or the next handler of a segment of try */
    uint32_t end;
    bool has_else;
    uint32_t else_off;
};

class FuncBody
{
  public:
    std::vector<uint8_t> code;
    /* finished blocks, in the order of closing */
    std::vector<BlockInfo> blocks;

    uint32_t pos() const { return (uint32_t)code.size(); }

    void raw(uint8_t b) { code.push_back(b); }
    void i32_const(int32_t v)
    {
        raw(0x41);
        sleb32(code, v);
    }
    void local_get(uint32_t idx)
    {
        raw(0x20);
        uleb(code, idx);
    }
    void local_set(uint32_t idx)
    {
        raw(0x21);
        uleb(code, idx);
    }
    void i32_eqz() { raw(0x45); }
    void drop() { raw(0x1A); }
    void i32_add() { raw(0x6A); }
    void br(uint32_t depth)
    {
        raw(0x0C);
        uleb(code, depth);
    }
    void br_if(uint32_t depth)
    {
        raw(0x0D);
        uleb(code, depth);
    }

    void return_() { raw(0x0F); }
    void br_table(const std::vector<uint32_t> &labels, uint32_t default_label)
    {
        raw(0x0E);
        uleb(code, (uint32_t)labels.size());
        for (uint32_t l : labels)
            uleb(code, l);
        uleb(code, default_label);
    }

    void block(uint8_t blocktype = 0x40)
    {
        open(BlockInfo::BLOCK, 0x02, blocktype);
    }

    /*
     * A block whose blocktype takes more than one byte, e.g. a reference type
     * (0x63, type index). The loader turns the bytes behind the first one into
     * nops, so the block starts right behind the first byte.
     */
    void block(const std::vector<uint8_t> &blocktype)
    {
        raw(0x02);
        code.insert(code.end(), blocktype.begin(), blocktype.end());
        Open o;
        o.info.kind = BlockInfo::BLOCK;
        o.info.start = pos() - (uint32_t)blocktype.size() + 1;
        o.info.end = 0;
        o.info.has_else = false;
        o.info.else_off = 0;
        opens.push_back(o);
    }
    void loop(uint8_t blocktype = 0x40)
    {
        open(BlockInfo::LOOP, 0x03, blocktype);
    }
    /* the condition must be pushed by the caller */
    void if_(uint8_t blocktype = 0x40) { open(BlockInfo::IF, 0x04, blocktype); }

    void else_()
    {
        Open &o = opens.back();
        o.info.has_else = true;
        o.info.else_off = pos();
        raw(0x05);
    }

    void end()
    {
        Open o = opens.back();
        opens.pop_back();
        o.info.end = pos();
        raw(0x0B);
        blocks.push_back(o.info);
    }

    /* exception handling (legacy proposal) */
    void try_(uint8_t blocktype = 0x40)
    {
        open(BlockInfo::TRY_SEGMENT, 0x06, blocktype);
    }

    void throw_(uint32_t tag)
    {
        raw(0x08);
        uleb(code, tag);
    }

    void catch_(uint32_t tag)
    {
        close_segment();
        raw(0x07);
        uleb(code, tag);
        opens.back().info.start = pos();
    }

    void catch_all()
    {
        close_segment();
        raw(0x19);
        opens.back().info.start = pos();
    }

    void delegate(uint32_t depth)
    {
        Open o = opens.back();
        opens.pop_back();
        o.info.end = pos();
        raw(0x18);
        uleb(code, depth);
        blocks.push_back(o.info);
    }

    /* append the end of the function and return the code */
    const std::vector<uint8_t> &finish()
    {
        raw(0x0B);
        return code;
    }

  private:
    struct Open {
        BlockInfo info;
    };
    std::vector<Open> opens;

    void open(BlockInfo::Kind kind, uint8_t opcode, uint8_t blocktype)
    {
        raw(opcode);
        raw(blocktype);
        Open o;
        o.info.kind = kind;
        o.info.start = pos();
        o.info.end = 0;
        o.info.has_else = false;
        o.info.else_off = 0;
        opens.push_back(o);
    }

    /* the current segment of a try ends at the handler that is about to be
     * emitted */
    void close_segment()
    {
        BlockInfo seg = opens.back().info;
        seg.end = pos();
        blocks.push_back(seg);
    }
};

struct FuncDef {
    /* 0: () -> i32, 1: (i32) -> i32, 2: () -> () */
    uint32_t type_idx;
    std::vector<uint8_t> body;
    std::string name;
};

inline void
section(std::vector<uint8_t> &out, uint8_t id, const std::vector<uint8_t> &data)
{
    out.push_back(id);
    uleb(out, (uint32_t)data.size());
    out.insert(out.end(), data.begin(), data.end());
}

/* Build a module whose functions are exported as their names. If with_tag, a
 * tag of type () -> () is defined as tag 0. extra_types are encoded types that
 * are defined behind the 3 types above, the first one is type 3. */
inline std::vector<uint8_t>
build_module(const std::vector<FuncDef> &funcs, bool with_tag = false,
             const std::vector<std::vector<uint8_t>> &extra_types = {})
{
    std::vector<uint8_t> out = {
        0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00
    };
    std::vector<uint8_t> sec;

    /* type */
    sec = { 0x60, 0x00, 0x01, 0x7F, 0x60, 0x01,
            0x7F, 0x01, 0x7F, 0x60, 0x00, 0x00 };
    for (const std::vector<uint8_t> &t : extra_types)
        sec.insert(sec.end(), t.begin(), t.end());
    {
        std::vector<uint8_t> count;
        uleb(count, 3 + (uint32_t)extra_types.size());
        sec.insert(sec.begin(), count.begin(), count.end());
    }
    section(out, 1, sec);

    /* function */
    sec.clear();
    uleb(sec, (uint32_t)funcs.size());
    for (const FuncDef &f : funcs)
        uleb(sec, f.type_idx);
    section(out, 3, sec);

    /* tag */
    if (with_tag) {
        sec = { 0x01, 0x00, 0x02 };
        section(out, 13, sec);
    }

    /* export */
    sec.clear();
    uleb(sec, (uint32_t)funcs.size());
    for (size_t i = 0; i < funcs.size(); i++) {
        uleb(sec, (uint32_t)funcs[i].name.size());
        sec.insert(sec.end(), funcs[i].name.begin(), funcs[i].name.end());
        sec.push_back(0x00);
        uleb(sec, (uint32_t)i);
    }
    section(out, 7, sec);

    /* code */
    sec.clear();
    uleb(sec, (uint32_t)funcs.size());
    for (const FuncDef &f : funcs) {
        /* a single byte for the 0 local groups */
        uleb(sec, (uint32_t)f.body.size() + 1);
        sec.push_back(0x00);
        sec.insert(sec.end(), f.body.begin(), f.body.end());
    }
    section(out, 10, sec);

    return out;
}

} /* namespace wasm_test */

#endif /* end of _WASM_FUNC_BUILDER_H_ */
