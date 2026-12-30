/*
 * Copyright (C) 2026 WAMR Community.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

/*
 * Scalar f32/f64 ceil, floor, trunc and nearest return an arithmetic (quiet)
 * NaN for any NaN input (WebAssembly floating-point operators). The
 * interpreters used to hand signalling NaN inputs straight to the host
 * ceil/floor/trunc/rint functions, which GCC expands inline on x86-64 without
 * SSE4.1 into a sequence that returns the signalling NaN unchanged.
 */

#include "gtest/gtest.h"
#include "test_helper.h"
#include "wasm_export.h"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

/* Exponent all ones with the most significant payload (quiet) bit set. */
constexpr uint32_t F32_ARITHMETIC_NAN_MASK = 0x7fc00000u;
constexpr uint64_t F64_ARITHMETIC_NAN_MASK = 0x7ff8000000000000ull;

/* Signalling NaN inputs: quiet bit clear. */
constexpr uint32_t F32_SNAN = 0x7f800001u;
constexpr uint32_t F32_SNAN_PAYLOAD = 0x7f812345u;
constexpr uint32_t F32_NEG_SNAN = 0xff800001u;
constexpr uint64_t F64_SNAN = 0x7ff0000000000001ull;
constexpr uint64_t F64_SNAN_PAYLOAD = 0x7ff0123456789abcull;
constexpr uint64_t F64_NEG_SNAN = 0xfff0000000000001ull;

/* Quiet NaN inputs. */
constexpr uint32_t F32_QNAN = 0x7fc12345u;
constexpr uint32_t F32_CANONICAL_QNAN = 0x7fc00000u;
constexpr uint64_t F64_QNAN = 0x7ff8123456789abcull;
constexpr uint64_t F64_CANONICAL_QNAN = 0x7ff8000000000000ull;

bool
is_arithmetic_nan_f32(uint32_t bits)
{
    return (bits & F32_ARITHMETIC_NAN_MASK) == F32_ARITHMETIC_NAN_MASK;
}

bool
is_arithmetic_nan_f64(uint64_t bits)
{
    return (bits & F64_ARITHMETIC_NAN_MASK) == F64_ARITHMETIC_NAN_MASK;
}

class FloatRoundingNanTest : public testing::Test
{
  protected:
    void SetUp() override
    {
        std::ifstream file(get_test_binary_dir() + "/rounding_snan.wasm",
                           std::ios::binary);
        binary.assign(std::istreambuf_iterator<char>(file),
                      std::istreambuf_iterator<char>());
        ASSERT_FALSE(binary.empty());
        module = wasm_runtime_load(binary.data(),
                                   static_cast<uint32_t>(binary.size()), error,
                                   sizeof(error));
        ASSERT_NE(module, nullptr) << error;
        instance =
            wasm_runtime_instantiate(module, 8192, 0, error, sizeof(error));
        ASSERT_NE(instance, nullptr) << error;
        env = wasm_runtime_create_exec_env(instance, 8192);
        ASSERT_NE(env, nullptr);
    }

    void TearDown() override
    {
        if (env)
            wasm_runtime_destroy_exec_env(env);
        if (instance)
            wasm_runtime_deinstantiate(instance);
        if (module)
            wasm_runtime_unload(module);
    }

    uint32_t call_f32(const char *name, uint32_t bits)
    {
        wasm_function_inst_t func =
            wasm_runtime_lookup_function(instance, name);
        EXPECT_NE(func, nullptr) << name;
        wasm_val_t arg = {}, result = {};
        arg.kind = WASM_I32;
        arg.of.i32 = static_cast<int32_t>(bits);
        EXPECT_TRUE(wasm_runtime_call_wasm_a(env, func, 1, &result, 1, &arg))
            << name;
        return static_cast<uint32_t>(result.of.i32);
    }

    uint64_t call_f64(const char *name, uint64_t bits)
    {
        wasm_function_inst_t func =
            wasm_runtime_lookup_function(instance, name);
        EXPECT_NE(func, nullptr) << name;
        wasm_val_t arg = {}, result = {};
        arg.kind = WASM_I64;
        arg.of.i64 = static_cast<int64_t>(bits);
        EXPECT_TRUE(wasm_runtime_call_wasm_a(env, func, 1, &result, 1, &arg))
            << name;
        return static_cast<uint64_t>(result.of.i64);
    }

    /* Signalling and quiet NaN inputs must all give an arithmetic NaN. */
    void expect_f32_rounding_quiets_nan(const char *name)
    {
        const uint32_t nan_inputs[] = { F32_SNAN, F32_SNAN_PAYLOAD,
                                        F32_NEG_SNAN, F32_QNAN,
                                        F32_CANONICAL_QNAN };
        for (uint32_t bits : nan_inputs) {
            SCOPED_TRACE(bits);
            uint32_t got = call_f32(name, bits);
            EXPECT_TRUE(is_arithmetic_nan_f32(got))
                << name << "(0x" << std::hex << bits << ") returned 0x" << got;
        }
    }

    void expect_f64_rounding_quiets_nan(const char *name)
    {
        const uint64_t nan_inputs[] = { F64_SNAN, F64_SNAN_PAYLOAD,
                                        F64_NEG_SNAN, F64_QNAN,
                                        F64_CANONICAL_QNAN };
        for (uint64_t bits : nan_inputs) {
            SCOPED_TRACE(bits);
            uint64_t got = call_f64(name, bits);
            EXPECT_TRUE(is_arithmetic_nan_f64(got))
                << name << "(0x" << std::hex << bits << ") returned 0x" << got;
        }
    }

    WAMRRuntimeRAII<512 * 1024> runtime;
    std::vector<uint8_t> binary;
    char error[128] = {};
    wasm_module_t module = nullptr;
    wasm_module_inst_t instance = nullptr;
    wasm_exec_env_t env = nullptr;
};

TEST_F(FloatRoundingNanTest, f32_ceil_quiets_nan)
{
    expect_f32_rounding_quiets_nan("f32_ceil");
}

TEST_F(FloatRoundingNanTest, f32_floor_quiets_nan)
{
    expect_f32_rounding_quiets_nan("f32_floor");
}

TEST_F(FloatRoundingNanTest, f32_trunc_quiets_nan)
{
    expect_f32_rounding_quiets_nan("f32_trunc");
}

TEST_F(FloatRoundingNanTest, f32_nearest_quiets_nan)
{
    expect_f32_rounding_quiets_nan("f32_nearest");
}

TEST_F(FloatRoundingNanTest, f64_ceil_quiets_nan)
{
    expect_f64_rounding_quiets_nan("f64_ceil");
}

TEST_F(FloatRoundingNanTest, f64_floor_quiets_nan)
{
    expect_f64_rounding_quiets_nan("f64_floor");
}

TEST_F(FloatRoundingNanTest, f64_trunc_quiets_nan)
{
    expect_f64_rounding_quiets_nan("f64_trunc");
}

TEST_F(FloatRoundingNanTest, f64_nearest_quiets_nan)
{
    expect_f64_rounding_quiets_nan("f64_nearest");
}

TEST_F(FloatRoundingNanTest, abs_preserves_signalling_nan_payload)
{
    /* abs only clears the sign bit; it must not quiet a signalling NaN. */
    EXPECT_EQ(call_f32("f32_abs", F32_NEG_SNAN), F32_SNAN);
    EXPECT_EQ(call_f32("f32_abs", F32_SNAN_PAYLOAD), F32_SNAN_PAYLOAD);
    EXPECT_EQ(call_f64("f64_abs", F64_NEG_SNAN), F64_SNAN);
    EXPECT_EQ(call_f64("f64_abs", F64_SNAN_PAYLOAD), F64_SNAN_PAYLOAD);
}

TEST_F(FloatRoundingNanTest, rounding_keeps_non_nan_values)
{
    const uint32_t inf = 0x7f800000u, neg_inf = 0xff800000u;

    /* f32: ceil(1.25)=2.0, floor(1.75)=1.0, trunc(-1.75)=-1.0 */
    EXPECT_EQ(call_f32("f32_ceil", 0x3fa00000u), 0x40000000u);
    EXPECT_EQ(call_f32("f32_floor", 0x3fe00000u), 0x3f800000u);
    EXPECT_EQ(call_f32("f32_trunc", 0xbfe00000u), 0xbf800000u);
    /* nearest rounds ties to even: 2.5 -> 2.0, 3.5 -> 4.0 */
    EXPECT_EQ(call_f32("f32_nearest", 0x40200000u), 0x40000000u);
    EXPECT_EQ(call_f32("f32_nearest", 0x40600000u), 0x40800000u);
    /* ceil(-0.5) is -0.0; infinities pass through */
    EXPECT_EQ(call_f32("f32_ceil", 0xbf000000u), 0x80000000u);
    EXPECT_EQ(call_f32("f32_ceil", inf), inf);
    EXPECT_EQ(call_f32("f32_floor", neg_inf), neg_inf);
    EXPECT_EQ(call_f32("f32_trunc", 0x3fc00000u), 0x3f800000u);

    /* f64: ceil(1.25)=2.0, floor(1.75)=1.0, trunc(-1.75)=-1.0 */
    EXPECT_EQ(call_f64("f64_ceil", 0x3ff4000000000000ull),
              0x4000000000000000ull);
    EXPECT_EQ(call_f64("f64_floor", 0x3ffc000000000000ull),
              0x3ff0000000000000ull);
    EXPECT_EQ(call_f64("f64_trunc", 0xbffc000000000000ull),
              0xbff0000000000000ull);
    /* nearest rounds ties to even: 2.5 -> 2.0, 3.5 -> 4.0 */
    EXPECT_EQ(call_f64("f64_nearest", 0x4004000000000000ull),
              0x4000000000000000ull);
    EXPECT_EQ(call_f64("f64_nearest", 0x400c000000000000ull),
              0x4010000000000000ull);
    /* ceil(-0.5) is -0.0; infinities pass through */
    EXPECT_EQ(call_f64("f64_ceil", 0xbfe0000000000000ull),
              0x8000000000000000ull);
    EXPECT_EQ(call_f64("f64_ceil", 0x7ff0000000000000ull),
              0x7ff0000000000000ull);
    EXPECT_EQ(call_f64("f64_floor", 0xfff0000000000000ull),
              0xfff0000000000000ull);
    EXPECT_EQ(call_f64("f64_trunc", 0x3ff8000000000000ull),
              0x3ff0000000000000ull);
}

} // namespace
