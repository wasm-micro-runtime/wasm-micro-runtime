/*
 * Copyright (C) 2026 Google LLC.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

/* Trap-time call stacks for AOT modules compiled with
   `wamrc --emit-frame-pointer`: the runtime walks the native frame-pointer
   chain when a trap is raised and reports the AOT frames through
   wasm_trap_trace(), without per-call shadow-frame instrumentation.

   `wamrc --emit-pcmap=<file>` writes a sidecar that maps those native .text
   offsets (WASMCApiFrame.module_offset) back to .wasm byte offsets, so the
   tests check the reported frames against the exact trapping instructions.

   The fixtures are compiled from wasm-apps/*.wat by CMakeLists.txt. */

#include "test_helper.h"
#include "wasm_c_api.h"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

struct FrameInfo {
    uint32_t func_index;
    size_t func_offset;
    size_t module_offset;
};

struct TrapResult {
    std::string message;
    std::vector<FrameInfo> frames;
};

std::string
read_fixture(const std::string &name)
{
    std::ifstream file(get_test_binary_dir() + "/" + name, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file),
                       std::istreambuf_iterator<char>());
}

wasm_trap_t *
fail_callback(void *env, const wasm_val_vec_t *args, wasm_val_vec_t *results)
{
    (void)args;
    (void)results;
    wasm_message_t message;
    wasm_name_new_from_string_nt(&message, "host trap");
    wasm_trap_t *trap = wasm_trap_new((wasm_store_t *)env, &message);
    wasm_name_delete(&message);
    return trap;
}

TrapResult
extract_trap(wasm_trap_t *trap)
{
    TrapResult result;
    wasm_message_t message = WASM_EMPTY_VEC;
    wasm_trap_message(trap, &message);
    if (message.data != nullptr) {
        result.message.assign(message.data, message.size);
    }
    wasm_name_delete(&message);

    wasm_frame_vec_t trace = WASM_EMPTY_VEC;
    wasm_trap_trace(trap, &trace);
    for (size_t i = 0; i < trace.size; ++i) {
        result.frames.push_back({ wasm_frame_func_index(trace.data[i]),
                                  wasm_frame_func_offset(trace.data[i]),
                                  wasm_frame_module_offset(trace.data[i]) });
    }
    wasm_frame_vec_delete(&trace);
    return result;
}

struct PcmapRecord {
    uint32_t text_off;
    uint32_t wasm_off;
};

/* Parses a .aot.pcmap file: a 12-byte header ("PCM1", version 1, count) and
   `count` little-endian (text_off, wasm_off) pairs, strictly ascending in
   text_off. */
std::vector<PcmapRecord>
parse_pcmap(const std::string &bytes)
{
    std::vector<PcmapRecord> records;
    EXPECT_GE(bytes.size(), 12u);
    if (bytes.size() < 12u) {
        return records;
    }
    auto read_u32 = [&](size_t off) {
        return (uint32_t)(uint8_t)bytes[off]
               | ((uint32_t)(uint8_t)bytes[off + 1] << 8)
               | ((uint32_t)(uint8_t)bytes[off + 2] << 16)
               | ((uint32_t)(uint8_t)bytes[off + 3] << 24);
    };
    EXPECT_EQ("PCM1", bytes.substr(0, 4));
    EXPECT_EQ(1u, read_u32(4));
    const uint32_t count = read_u32(8);
    EXPECT_EQ(12u + (size_t)count * 8u, bytes.size());
    for (size_t off = 12; off + 8 <= bytes.size(); off += 8) {
        const PcmapRecord record = { read_u32(off), read_u32(off + 4) };
        if (!records.empty()) {
            EXPECT_GT(record.text_off, records.back().text_off);
        }
        records.push_back(record);
    }
    return records;
}

/* The .wasm offset of the last record at or below `text_off`; 0 means
   unknown. */
uint32_t
lookup_pcmap(const std::vector<PcmapRecord> &records, size_t text_off)
{
    uint32_t wasm_off = 0;
    for (const PcmapRecord &record : records) {
        if (record.text_off > text_off) {
            break;
        }
        wasm_off = record.wasm_off;
    }
    return wasm_off;
}

std::vector<uint32_t>
func_indices(const TrapResult &trap)
{
    std::vector<uint32_t> indices;
    for (const FrameInfo &frame : trap.frames) {
        indices.push_back(frame.func_index);
    }
    return indices;
}

class AotFramePointerTest : public testing::Test
{
  protected:
    void SetUp() override
    {
        engine = wasm_engine_new();
        ASSERT_NE(nullptr, engine);
        store = wasm_store_new(engine);
        ASSERT_NE(nullptr, store);
    }

    void TearDown() override
    {
        if (store) {
            wasm_store_delete(store);
        }
        if (engine) {
            wasm_engine_delete(engine);
        }
    }

    /* Instantiates `bytes` with `imports`, calls its only export with
       `args`, and returns the trap the call must raise. */
    TrapResult call_expect_trap(const std::string &bytes,
                                const wasm_extern_vec_t *imports,
                                const wasm_val_vec_t *args)
    {
        TrapResult result;
        wasm_byte_vec_t binary;
        wasm_byte_vec_new(&binary, bytes.size(), bytes.data());
        wasm_module_t *module = wasm_module_new(store, &binary);
        wasm_byte_vec_delete(&binary);
        EXPECT_NE(nullptr, module);
        if (!module) {
            return result;
        }

        wasm_trap_t *instantiate_trap = nullptr;
        wasm_instance_t *instance =
            wasm_instance_new(store, module, imports, &instantiate_trap);
        EXPECT_NE(nullptr, instance);
        EXPECT_EQ(nullptr, instantiate_trap);
        if (instantiate_trap) {
            wasm_trap_delete(instantiate_trap);
        }

        if (instance) {
            wasm_extern_vec_t exports;
            wasm_instance_exports(instance, &exports);
            EXPECT_EQ(1u, exports.size);
            if (exports.size == 1) {
                wasm_func_t *func = wasm_extern_as_func(exports.data[0]);
                wasm_val_t result_vals[] = { WASM_I32_VAL(0) };
                wasm_val_vec_t results = WASM_EMPTY_VEC;
                if (wasm_func_result_arity(func) == 1) {
                    results = WASM_ARRAY_VEC(result_vals);
                }
                wasm_trap_t *trap = wasm_func_call(func, args, &results);
                EXPECT_NE(nullptr, trap);
                if (trap) {
                    result = extract_trap(trap);
                    wasm_trap_delete(trap);
                }
            }
            wasm_extern_vec_delete(&exports);
            wasm_instance_delete(instance);
        }
        wasm_module_delete(module);
        return result;
    }

    wasm_engine_t *engine = nullptr;
    wasm_store_t *store = nullptr;
};

/* --emit-pcmap must not change the .aot output. */
TEST_F(AotFramePointerTest, EmitPcmapDoesNotChangeAotFile)
{
    const std::string with_pcmap = read_fixture("unreachable_fp.aot");
    const std::string without_pcmap =
        read_fixture("unreachable_fp_nopcmap.aot");
    ASSERT_FALSE(with_pcmap.empty());
    EXPECT_EQ(with_pcmap, without_pcmap);
}

/* A module compiled without --emit-frame-pointer does not carry
   WASM_FEATURE_FRAME_POINTER, so the native walker must not run and no native
   .text offsets may be reported. */
TEST_F(AotFramePointerTest, NoFramePointerFeatureDoesNotWalkNativeFrames)
{
    const std::string aot = read_fixture("unreachable_nofp.aot");
    ASSERT_FALSE(aot.empty());
    const wasm_extern_vec_t imports = WASM_EMPTY_VEC;
    const wasm_val_vec_t args = WASM_EMPTY_VEC;

    const TrapResult trap = call_expect_trap(aot, &imports, &args);

    EXPECT_NE(std::string::npos, trap.message.find("unreachable"));
    /* At most the single entry frame that WASM_ENABLE_AOT_STACK_FRAME adds. */
    EXPECT_LE(trap.frames.size(), 1u);
    for (const FrameInfo &frame : trap.frames) {
        EXPECT_EQ(0u, frame.module_offset);
        EXPECT_EQ(0u, frame.func_offset);
    }
}

TEST_F(AotFramePointerTest, UnreachableTrapHasNativeFrames)
{
    for (const std::string name : { "unreachable_fp", "unreachable_fp_all" }) {
        SCOPED_TRACE(name);
        const std::string aot = read_fixture(name + ".aot");
        const std::vector<PcmapRecord> pcmap =
            parse_pcmap(read_fixture(name + ".aot.pcmap"));
        ASSERT_FALSE(aot.empty());
        ASSERT_FALSE(pcmap.empty());
        const wasm_extern_vec_t imports = WASM_EMPTY_VEC;
        const wasm_val_vec_t args = WASM_EMPTY_VEC;

        const TrapResult trap = call_expect_trap(aot, &imports, &args);

        EXPECT_NE(std::string::npos, trap.message.find("unreachable"));
        /* `go` ends in a call to func 1, so LLVM may turn it into a sibling
           tail jump that leaves only func 1 on the native stack.  In
           unreachable.wasm, func 1's `unreachable` is at byte 47 and func 0's
           `call 1` at byte 37. */
        const std::vector<uint32_t> indices = func_indices(trap);
        if (indices.size() == 2) {
            EXPECT_EQ((std::vector<uint32_t>{ 1, 0 }), indices);
            EXPECT_EQ(37u, lookup_pcmap(pcmap, trap.frames[1].module_offset));
        }
        else {
            EXPECT_EQ((std::vector<uint32_t>{ 1 }), indices);
        }
        ASSERT_FALSE(trap.frames.empty());
        EXPECT_EQ(47u, lookup_pcmap(pcmap, trap.frames[0].module_offset));
    }
}

TEST_F(AotFramePointerTest, HostImportTrapHasAotCallerFrames)
{
    const std::string aot = read_fixture("host_trap_fp.aot");
    const std::vector<PcmapRecord> pcmap =
        parse_pcmap(read_fixture("host_trap_fp.aot.pcmap"));
    ASSERT_FALSE(aot.empty());
    ASSERT_FALSE(pcmap.empty());

    wasm_functype_t *type = wasm_functype_new_0_0();
    wasm_func_t *fail =
        wasm_func_new_with_env(store, type, fail_callback, store, nullptr);
    wasm_functype_delete(type);
    wasm_extern_t *externs[] = { wasm_func_as_extern(fail) };
    const wasm_extern_vec_t imports = WASM_ARRAY_VEC(externs);
    const wasm_val_vec_t args = WASM_EMPTY_VEC;

    const TrapResult trap = call_expect_trap(aot, &imports, &args);
    wasm_func_delete(fail);

    EXPECT_NE(std::string::npos, trap.message.find("host trap"));
    /* `go` (func 1) ends in a call to func 2, which may become a sibling
       tail jump.  In host_trap.wasm, func 2's `call 0` is at byte 51 and
       func 1's `call 2` at byte 46. */
    const std::vector<uint32_t> indices = func_indices(trap);
    if (indices.size() == 2) {
        EXPECT_EQ((std::vector<uint32_t>{ 2, 1 }), indices);
        EXPECT_EQ(46u, lookup_pcmap(pcmap, trap.frames[1].module_offset));
    }
    else {
        EXPECT_EQ((std::vector<uint32_t>{ 2 }), indices);
    }
    ASSERT_FALSE(trap.frames.empty());
    EXPECT_EQ(51u, lookup_pcmap(pcmap, trap.frames[0].module_offset));
}

TEST_F(AotFramePointerTest, CallIndirectTrapWalksAcrossRuntimeHelper)
{
    const std::string aot = read_fixture("indirect_trap_fp.aot");
    const std::vector<PcmapRecord> pcmap =
        parse_pcmap(read_fixture("indirect_trap_fp.aot.pcmap"));
    ASSERT_FALSE(aot.empty());
    ASSERT_FALSE(pcmap.empty());

    wasm_functype_t *type = wasm_functype_new_0_1(wasm_valtype_new_i32());
    wasm_func_t *fail =
        wasm_func_new_with_env(store, type, fail_callback, store, nullptr);
    wasm_functype_delete(type);
    wasm_extern_t *externs[] = { wasm_func_as_extern(fail) };
    const wasm_extern_vec_t imports = WASM_ARRAY_VEC(externs);

    /* table[0] is func 2, which traps; func 3 follows it in .text, so a PLT
       address must not be attributed to the last function. */
    wasm_val_t arg0[] = { WASM_I32_VAL(0) };
    const wasm_val_vec_t args0 = WASM_ARRAY_VEC(arg0);
    const TrapResult trap_defined = call_expect_trap(aot, &imports, &args0);

    /* table[1] is null: the trap is raised inside aot_call_indirect. */
    wasm_val_t arg1[] = { WASM_I32_VAL(1) };
    const wasm_val_vec_t args1 = WASM_ARRAY_VEC(arg1);
    const TrapResult trap_null = call_expect_trap(aot, &imports, &args1);

    /* Index 2 is out of bounds, also raised inside aot_call_indirect. */
    wasm_val_t arg2[] = { WASM_I32_VAL(2) };
    const wasm_val_vec_t args2 = WASM_ARRAY_VEC(arg2);
    const TrapResult trap_oob = call_expect_trap(aot, &imports, &args2);

    wasm_func_delete(fail);

    EXPECT_NE(std::string::npos, trap_defined.message.find("unreachable"));
    ASSERT_EQ((std::vector<uint32_t>{ 2, 1 }), func_indices(trap_defined));
    EXPECT_GT(trap_defined.frames[0].module_offset, 0u);
    EXPECT_GT(trap_defined.frames[1].module_offset, 0u);
    /* In indirect_trap.wasm, func 1's `call_indirect` is at byte 70 and
       func 2's `unreachable` at byte 79. */
    EXPECT_EQ(79u, lookup_pcmap(pcmap, trap_defined.frames[0].module_offset));
    EXPECT_EQ(70u, lookup_pcmap(pcmap, trap_defined.frames[1].module_offset));

    EXPECT_NE(std::string::npos,
              trap_null.message.find("uninitialized element"));
    ASSERT_EQ((std::vector<uint32_t>{ 1 }), func_indices(trap_null));
    EXPECT_EQ(70u, lookup_pcmap(pcmap, trap_null.frames[0].module_offset));

    EXPECT_NE(std::string::npos, trap_oob.message.find("undefined element"));
    ASSERT_EQ((std::vector<uint32_t>{ 1 }), func_indices(trap_oob));
    EXPECT_EQ(70u, lookup_pcmap(pcmap, trap_oob.frames[0].module_offset));
}

/* The native stack overflow trap is raised while the stack is inside the
   guard margin; the walker must still produce frames. */
TEST_F(AotFramePointerTest, NativeStackOverflowHasFrames)
{
    const std::string aot = read_fixture("deep_recurse_fp.aot");
    const std::vector<PcmapRecord> pcmap =
        parse_pcmap(read_fixture("deep_recurse_fp.aot.pcmap"));
    ASSERT_FALSE(aot.empty());
    ASSERT_FALSE(pcmap.empty());
    const wasm_extern_vec_t imports = WASM_EMPTY_VEC;
    /* Deep enough to overflow any native stack on the first descent. */
    wasm_val_t arg[] = { WASM_I32_VAL(10000000) };
    const wasm_val_vec_t args = WASM_ARRAY_VEC(arg);

    const TrapResult trap = call_expect_trap(aot, &imports, &args);

    EXPECT_NE(std::string::npos, trap.message.find("native stack overflow"));
    ASSERT_GE(trap.frames.size(), 10u);
    for (size_t i = 0; i < trap.frames.size(); ++i) {
        EXPECT_EQ(0u, trap.frames[i].func_index);
        EXPECT_GT(trap.frames[i].module_offset, 0u);
        if (i >= 1) {
            /* Caller frames map to a recursive `call 0`; frame 0 may be in
               the prologue, which maps to 0. */
            EXPECT_GT(lookup_pcmap(pcmap, trap.frames[i].module_offset), 0u);
        }
    }
}

/* Both `unreachable` sites in multi_trap.wasm branch to one shared
   got_exception: block, so the pcmap must report 0 (unknown) for it rather
   than blame the first site when the second one trapped. */
TEST_F(AotFramePointerTest, SharedExceptionBlockMapsToUnknown)
{
    const std::string aot = read_fixture("multi_trap_fp.aot");
    const std::vector<PcmapRecord> pcmap =
        parse_pcmap(read_fixture("multi_trap_fp.aot.pcmap"));
    ASSERT_FALSE(aot.empty());
    ASSERT_FALSE(pcmap.empty());
    const wasm_extern_vec_t imports = WASM_EMPTY_VEC;

    for (int32_t selector : { 0, 1 }) {
        SCOPED_TRACE(selector);
        wasm_val_t arg[] = { WASM_I32_VAL(selector) };
        const wasm_val_vec_t args = WASM_ARRAY_VEC(arg);

        const TrapResult trap = call_expect_trap(aot, &imports, &args);

        EXPECT_NE(std::string::npos, trap.message.find("unreachable"));
        ASSERT_EQ((std::vector<uint32_t>{ 0 }), func_indices(trap));
        EXPECT_EQ(0u, lookup_pcmap(pcmap, trap.frames[0].module_offset));
    }
}

/* With --enable-dump-call-stack as well, the module keeps WAMR's existing
   standard frames; the frame-pointer feature flag is not set. */
TEST_F(AotFramePointerTest, DumpCallStackWithFramePointerUsesStandardFrames)
{
    const std::string aot = read_fixture("unreachable_standard_fp.aot");
    ASSERT_FALSE(aot.empty());
    const wasm_extern_vec_t imports = WASM_EMPTY_VEC;
    const wasm_val_vec_t args = WASM_EMPTY_VEC;

    const TrapResult trap = call_expect_trap(aot, &imports, &args);

    EXPECT_NE(std::string::npos, trap.message.find("unreachable"));
    ASSERT_EQ((std::vector<uint32_t>{ 1, 0 }), func_indices(trap));
    EXPECT_GT(trap.frames[0].func_offset, 0u);
    EXPECT_EQ(0u, trap.frames[0].module_offset);
}

} // namespace
