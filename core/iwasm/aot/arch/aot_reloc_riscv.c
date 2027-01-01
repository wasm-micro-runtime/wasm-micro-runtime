/*
 * Copyright (C) 2021 XiaoMi Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "aot_reloc.h"

#define R_RISCV_32 1
#define R_RISCV_64 2
#define R_RISCV_CALL 18
#define R_RISCV_CALL_PLT 19
#define R_RISCV_PCREL_HI20 23
#define R_RISCV_PCREL_LO12_I 24
#define R_RISCV_PCREL_LO12_S 25
#define R_RISCV_HI20 26
#define R_RISCV_LO12_I 27
#define R_RISCV_LO12_S 28

#define RV_PCREL_HI20_MAP_SIZE 256
#define RV_PCREL_LO12_BIAS 4096

#undef NEED_SOFT_FP
#undef NEED_SOFT_DP
#undef NEED_SOFT_I32_MUL
#undef NEED_SOFT_I32_DIV
#undef NEED_SOFT_I64_MUL
#undef NEED_SOFT_I64_DIV
#undef NEED_SOFT_ATOMIC

#ifdef __riscv_flen
#if __riscv_flen == 32
#define NEED_SOFT_DP
#endif
#else
#define NEED_SOFT_FP
#define NEED_SOFT_DP
#endif

#ifndef __riscv_mul
#define NEED_SOFT_I32_MUL
#define NEED_SOFT_I64_MUL
#elif __riscv_xlen == 32
#define NEED_SOFT_I64_MUL
#endif

#ifndef __riscv_div
#define NEED_SOFT_I32_DIV
#define NEED_SOFT_I64_DIV
#elif __riscv_xlen == 32
#define NEED_SOFT_I64_DIV
#endif

#ifndef __riscv_atomic
#define NEED_SOFT_ATOMIC
#endif

/* clang-format off */
void __adddf3(void);
void __addsf3(void);
void __divdf3(void);
void __divdi3(void);
void __divsf3(void);
void __divsi3(void);
void __eqdf2(void);
void __eqsf2(void);
void __extendsfdf2(void);
void __fixdfdi(void);
void __fixdfsi(void);
void __fixsfdi(void);
void __fixsfsi(void);
void __fixunsdfdi(void);
void __fixunsdfsi(void);
void __fixunssfdi(void);
void __fixunssfsi(void);
void __floatdidf(void);
void __floatdisf(void);
void __floatsidf(void);
void __floatsisf(void);
void __floatundidf(void);
void __floatundisf(void);
void __floatunsidf(void);
void __floatunsisf(void);
void __gedf2(void);
void __gesf2(void);
void __gtdf2(void);
void __gtsf2(void);
void __ledf2(void);
void __lesf2(void);
void __ltdf2(void);
void __ltsf2(void);
void __moddi3(void);
void __modsi3(void);
void __muldf3(void);
void __muldi3(void);
void __mulsf3(void);
void __mulsi3(void);
void __nedf2(void);
void __negdf2(void);
void __negsf2(void);
void __nesf2(void);
void __subdf3(void);
void __subsf3(void);
void __truncdfsf2(void);
void __udivdi3(void);
void __udivsi3(void);
void __umoddi3(void);
void __umodsi3(void);
void __unorddf2(void);
void __unordsf2(void);
bool __atomic_compare_exchange_4(volatile void *, void *, unsigned int,
                                 bool, int, int);
void __atomic_store_4(volatile void *, unsigned int, int);
/* clang-format on */

static SymbolMap target_sym_map[] = {
    /* clang-format off */
    REG_COMMON_SYMBOLS
#ifdef NEED_SOFT_FP
    REG_SYM(__addsf3),
    REG_SYM(__divsf3),
    REG_SYM(__eqsf2),
    REG_SYM(__fixsfdi),
    REG_SYM(__fixunssfdi),
    REG_SYM(__fixunssfsi),
    REG_SYM(__floatsidf),
    REG_SYM(__gesf2),
    REG_SYM(__gtsf2),
    REG_SYM(__lesf2),
    REG_SYM(__mulsf3),
    REG_SYM(__negsf2),
    REG_SYM(__nesf2),
    REG_SYM(__subsf3),
    REG_SYM(__unordsf2),
#elif __riscv_xlen == 32
    /* rv32f, support FP instruction but need soft routines
     * to convert float and long long
     */
    REG_SYM(__floatundisf),
    REG_SYM(__floatdisf),
#endif
#ifdef NEED_SOFT_DP
    REG_SYM(__adddf3),
    REG_SYM(__divdf3),
    REG_SYM(__eqdf2),
    REG_SYM(__extendsfdf2),
    REG_SYM(__fixdfdi),
    REG_SYM(__fixdfsi),
    REG_SYM(__fixunsdfdi),
    REG_SYM(__fixunsdfsi),
    REG_SYM(__floatdidf),
    REG_SYM(__floatsidf),
    REG_SYM(__floatundidf),
    REG_SYM(__floatunsidf),
    REG_SYM(__gedf2),
    REG_SYM(__gtdf2),
    REG_SYM(__ledf2),
    REG_SYM(__ltdf2),
    REG_SYM(__muldf3),
    REG_SYM(__nedf2),
    REG_SYM(__negdf2),
    REG_SYM(__subdf3),
    REG_SYM(__truncdfsf2),
    REG_SYM(__unorddf2),
#elif __riscv_xlen == 32
    /* rv32d, support DP instruction but need soft routines
     * to convert double and long long
     */
    REG_SYM(__fixdfdi),
    REG_SYM(__floatundidf),
#endif
#ifdef NEED_SOFT_I32_MUL
    REG_SYM(__mulsi3),
#endif
#ifdef NEED_SOFT_I32_DIV
    REG_SYM(__divsi3),
    REG_SYM(__modsi3),
    REG_SYM(__udivsi3),
    REG_SYM(__umodsi3),
#endif
#ifdef NEED_SOFT_I64_MUL
    REG_SYM(__muldi3),
#endif
#ifdef NEED_SOFT_I64_DIV
    REG_SYM(__divdi3),
    REG_SYM(__moddi3),
    REG_SYM(__udivdi3),
    REG_SYM(__umoddi3),
#endif
#ifdef NEED_SOFT_ATOMIC
    REG_SYM(__atomic_compare_exchange_4),
    REG_SYM(__atomic_store_4),
#endif
    /* clang-format on */
};

static void
set_error_buf(char *error_buf, uint32 error_buf_size, const char *string)
{
    if (error_buf != NULL)
        snprintf(error_buf, error_buf_size, "%s", string);
}

void
get_current_target(char *target_buf, uint32 target_buf_size)
{
    snprintf(target_buf, target_buf_size, "riscv");
}

uint32
get_plt_item_size(void)
{
#if __riscv_xlen == 64
    /* auipc + ld + jalr + nop + addr */
    return 20;
#else
    return 0;
#endif
}

SymbolMap *
get_target_symbol_map(uint32 *sym_num)
{
    *sym_num = sizeof(target_sym_map) / sizeof(SymbolMap);
    return target_sym_map;
}

/* Get a val from given address */
static uint32
rv_get_val(uint16 *addr)
{
    uint32 ret;
    ret = *addr | (*(addr + 1)) << 16;
    return ret;
}

/* Set a val to given address */
static void
rv_set_val(uint16 *addr, uint32 val)
{
    *addr = (val & 0xffff);
    *(addr + 1) = (val >> 16);

#ifdef __riscv_zifencei
    __asm__ volatile("fence.i");
#else
    __asm__ volatile("fence");
#endif
}

/* Add a val to given address */
static void
rv_add_val(uint16 *addr, uint32 val)
{
    uint32 cur = rv_get_val(addr);
    rv_set_val(addr, cur + val);
}

/**
 * Get imm_hi and imm_lo from given integer
 *
 * @param imm given integer, signed 32bit
 * @param imm_hi signed 20bit
 * @param imm_lo signed 12bit
 *
 */
static void
rv_calc_imm(int32 imm, int32 *imm_hi, int32 *imm_lo)
{
    int32 lo;
    int32 hi = imm / 4096;
    int32 r = imm % 4096;

    if (2047 < r) {
        hi++;
    }
    else if (r < -2048) {
        hi--;
    }

    lo = imm - (hi * 4096);

    *imm_lo = lo;
    *imm_hi = hi;
}

static uint32
rv_addr_hash(const void *key)
{
    uint64 v = (uint64)(uintptr_t)key >> 1;
    return (uint32)(v ^ (v >> 17) ^ (v >> 34));
}

static bool
rv_addr_equal(void *key1, void *key2)
{
    return key1 == key2;
}

static bool
rv_calc_pcrel_imm(AOTModule *module, uint8 *addr, void *symbol_addr,
                  int64 reloc_addend, int32 symbol_index, int32 *imm_hi,
                  int32 *imm_lo)
{
    int64 offset = 0;
#if __riscv_xlen == 64
    uint64 sym_delta = (uint64)(uintptr_t)symbol_addr - (uint64)(uintptr_t)addr;
    bool in_range = false;

    if (!((reloc_addend > 0 && (int64)sym_delta > INT64_MAX - reloc_addend)
          || (reloc_addend < 0
              && (int64)sym_delta < INT64_MIN - reloc_addend))) {
        offset = (int64)sym_delta + reloc_addend;
        in_range = (offset >= -0x80000800LL && offset <= 0x7ffff7ffLL);
    }

    if (!in_range && module && symbol_index >= 0 && reloc_addend == 0
        && get_plt_item_size() > 0) {
        /* Redirect out-of-range runtime symbol reference through PLT */
        symbol_addr = (uint8 *)module->code + module->code_size
                      - get_plt_table_size()
                      + get_plt_item_size() * symbol_index;
        sym_delta = (uint64)(uintptr_t)symbol_addr - (uint64)(uintptr_t)addr;
        offset = (int64)sym_delta;
        in_range = (offset >= -0x80000800LL && offset <= 0x7ffff7ffLL);
    }

    if (!in_range) {
        return false;
    }
#else
    /* On RV32, PC-relative arithmetic wraps modulo 2^32. */
    offset = (int64)(int32)((uint32)(uintptr_t)symbol_addr
                            - (uint32)(uintptr_t)addr + (uint32)reloc_addend);
    (void)module;
    (void)symbol_index;
#endif

    {
        int64 hi = offset / 4096;
        int64 r = offset % 4096;

        if (r > 2047) {
            hi++;
        }
        else if (r < -2048) {
            hi--;
        }

        *imm_hi = (int32)hi;
        *imm_lo = (int32)(offset - (hi * 4096));
    }

    return true;
}

static bool
rv_record_pcrel_hi20(AOTModule *module, uint8 *addr, uint64 reloc_offset,
                     int32 imm_lo, char *error_buf, uint32 error_buf_size)
{
    void *encoded_lo12;
    char buf[128];

    if (!module) {
        set_error_buf(error_buf, error_buf_size,
                      "AOT module load failed: NULL module in relocation.");
        return false;
    }

    if (!module->riscv_pcrel_hi20_map) {
        module->riscv_pcrel_hi20_map =
            bh_hash_map_create(RV_PCREL_HI20_MAP_SIZE, false, rv_addr_hash,
                               rv_addr_equal, NULL, NULL);
        if (!module->riscv_pcrel_hi20_map) {
            set_error_buf(error_buf, error_buf_size,
                          "AOT module load failed: allocate memory failed.");
            return false;
        }
    }

    if (bh_hash_map_find(module->riscv_pcrel_hi20_map, (void *)addr)) {
        snprintf(buf, sizeof(buf),
                 "AOT module load failed: duplicate R_RISCV_PCREL_HI20 "
                 "at offset 0x%" PRIx64 ".",
                 reloc_offset);
        set_error_buf(error_buf, error_buf_size, buf);
        return false;
    }

    /* Bias imm_lo [-2048, 2047] so 0 is distinguishable from NULL. */
    encoded_lo12 = (void *)(uintptr_t)(uint32)(imm_lo + RV_PCREL_LO12_BIAS);
    if (!bh_hash_map_insert(module->riscv_pcrel_hi20_map, (void *)addr,
                            encoded_lo12)) {
        set_error_buf(error_buf, error_buf_size,
                      "AOT module load failed: allocate memory failed.");
        return false;
    }

    return true;
}

uint32
get_plt_table_size()
{
    return get_plt_item_size() * (sizeof(target_sym_map) / sizeof(SymbolMap));
}

void
init_plt_table(uint8 *plt)
{
#if __riscv_xlen == 64
    uint32 i, num = sizeof(target_sym_map) / sizeof(SymbolMap);
    uint8 *p;

    for (i = 0; i < num; i++) {
        p = plt;
        /* auipc t1, 0 */
        *(uint16 *)p = 0x0317;
        p += 2;
        *(uint16 *)p = 0x0000;
        p += 2;
        /* ld t1, 8(t1) */
        *(uint16 *)p = 0x3303;
        p += 2;
        *(uint16 *)p = 0x00C3;
        p += 2;
        /* jr t1 */
        *(uint16 *)p = 0x8302;
        p += 2;
        /* nop */
        *(uint16 *)p = 0x0001;
        p += 2;
        bh_memcpy_s(p, 8, &target_sym_map[i].symbol_addr, 8);
        p += 8;
        plt += get_plt_item_size();
    }
#endif
}

typedef struct RelocTypeStrMap {
    uint32 reloc_type;
    char *reloc_str;
} RelocTypeStrMap;

#define RELOC_TYPE_MAP(reloc_type) { reloc_type, #reloc_type }

static RelocTypeStrMap reloc_type_str_maps[] = {
    RELOC_TYPE_MAP(R_RISCV_32),           RELOC_TYPE_MAP(R_RISCV_64),
    RELOC_TYPE_MAP(R_RISCV_CALL),         RELOC_TYPE_MAP(R_RISCV_CALL_PLT),
    RELOC_TYPE_MAP(R_RISCV_PCREL_HI20),   RELOC_TYPE_MAP(R_RISCV_PCREL_LO12_I),
    RELOC_TYPE_MAP(R_RISCV_PCREL_LO12_S), RELOC_TYPE_MAP(R_RISCV_HI20),
    RELOC_TYPE_MAP(R_RISCV_LO12_I),       RELOC_TYPE_MAP(R_RISCV_LO12_S),
};

static const char *
reloc_type_to_str(uint32 reloc_type)
{
    uint32 i;

    for (i = 0; i < sizeof(reloc_type_str_maps) / sizeof(RelocTypeStrMap);
         i++) {
        if (reloc_type_str_maps[i].reloc_type == reloc_type)
            return reloc_type_str_maps[i].reloc_str;
    }

    return "Unknown_Reloc_Type";
}

static bool
check_reloc_offset(uint32 target_section_size, uint64 reloc_offset,
                   uint32 reloc_data_size, char *error_buf,
                   uint32 error_buf_size)
{
    if (!(reloc_offset < (uint64)target_section_size
          && reloc_offset + reloc_data_size <= (uint64)target_section_size)) {
        set_error_buf(error_buf, error_buf_size,
                      "AOT module load failed: invalid relocation offset.");
        return false;
    }
    return true;
}

bool
apply_relocation(AOTModule *module, uint8 *target_section_addr,
                 uint32 target_section_size, uint64 reloc_offset,
                 int64 reloc_addend, uint32 reloc_type, void *symbol_addr,
                 int32 symbol_index, char *error_buf, uint32 error_buf_size)
{
    int32 val, imm_hi, imm_lo, insn;
    uint8 *addr = target_section_addr + reloc_offset;
    char buf[128];

    switch (reloc_type) {
        case R_RISCV_32:
        {
            uint32 val_32 =
                (uint32)((uintptr_t)symbol_addr + (intptr_t)reloc_addend);

            CHECK_RELOC_OFFSET(sizeof(uint32));
            if (val_32 != ((uintptr_t)symbol_addr + (intptr_t)reloc_addend)) {
                goto fail_addr_out_of_range;
            }

            rv_set_val((uint16 *)addr, val_32);
            break;
        }

#if __riscv_xlen == 64
        case R_RISCV_64:
        {
            uint64 val_64 =
                (uint64)((intptr_t)symbol_addr + (intptr_t)reloc_addend);

            CHECK_RELOC_OFFSET(sizeof(uint64));
            if (val_64
                != (uint64)((intptr_t)symbol_addr + (intptr_t)reloc_addend)) {
                goto fail_addr_out_of_range;
            }

            bh_memcpy_s(addr, 8, &val_64, 8);
#ifdef __riscv_zifencei
            __asm__ volatile("fence.i");
#else
            __asm__ volatile("fence");
#endif
            break;
        }
#endif

        case R_RISCV_CALL:
        case R_RISCV_CALL_PLT:
        {
            CHECK_RELOC_OFFSET(sizeof(uint32) * 2);
            if (!rv_calc_pcrel_imm(module, addr, symbol_addr, reloc_addend,
                                   symbol_index, &imm_hi, &imm_lo)) {
                goto fail_addr_out_of_range;
            }

            /* Patch AUIPC (U-type) at addr and JALR (I-type) at addr + 4. */
            insn = (int32)rv_get_val((uint16 *)addr);
            insn = (insn & 0x00000fff) | (int32)((uint32)imm_hi << 12);
            rv_set_val((uint16 *)addr, (uint32)insn);

            insn = (int32)rv_get_val((uint16 *)(addr + 4));
            insn =
                (insn & 0x000fffff) | (int32)(((uint32)imm_lo & 0xfff) << 20);
            rv_set_val((uint16 *)(addr + 4), (uint32)insn);
            break;
        }

        case R_RISCV_PCREL_HI20: /* S + A - P */
        {
            CHECK_RELOC_OFFSET(sizeof(uint32));
            if (!rv_calc_pcrel_imm(module, addr, symbol_addr, reloc_addend,
                                   symbol_index, &imm_hi, &imm_lo)) {
                goto fail_addr_out_of_range;
            }

            if (!rv_record_pcrel_hi20(module, addr, reloc_offset, imm_lo,
                                      error_buf, error_buf_size)) {
                return false;
            }

            /* Only patch the AUIPC instruction; paired LO12 relocations are
               patched at their own offsets using the recorded imm_lo. */
            insn = (int32)rv_get_val((uint16 *)addr);
            insn = (insn & 0x00000fff) | (int32)((uint32)imm_hi << 12);
            rv_set_val((uint16 *)addr, (uint32)insn);
            break;
        }

        case R_RISCV_HI20: /* S + A */
        {
            val = (int32)((intptr_t)symbol_addr + (intptr_t)reloc_addend);

            CHECK_RELOC_OFFSET(sizeof(uint32));
            if (val != ((intptr_t)symbol_addr + (intptr_t)reloc_addend)) {
                goto fail_addr_out_of_range;
            }

            insn = rv_get_val((uint16 *)addr);
            rv_calc_imm(val, &imm_hi, &imm_lo);
            insn = (insn & 0x00000fff) | (imm_hi << 12);
            rv_set_val((uint16 *)addr, insn);
            break;
        }

        case R_RISCV_PCREL_LO12_I: /* low 12 bits of paired HI20 */
        case R_RISCV_PCREL_LO12_S: /* low 12 bits of paired HI20 */
        {
            uintptr_t sec_off;
            uintptr_t hi20_off_u;
            uintptr_t hi20_addr;
            void *val_ptr;

            CHECK_RELOC_OFFSET(sizeof(uint32));

            if ((int64)(intptr_t)reloc_addend != reloc_addend) {
                goto fail_addr_out_of_range;
            }
            sec_off = (uintptr_t)symbol_addr - (uintptr_t)target_section_addr;
            hi20_off_u = sec_off + (uintptr_t)(intptr_t)reloc_addend;
            if (hi20_off_u > (uintptr_t)target_section_size
                || (uintptr_t)target_section_size - hi20_off_u
                       < sizeof(uint32)) {
                goto fail_addr_out_of_range;
            }

            hi20_addr = (uintptr_t)target_section_addr + hi20_off_u;
            val_ptr = (module && module->riscv_pcrel_hi20_map)
                          ? bh_hash_map_find(module->riscv_pcrel_hi20_map,
                                             (void *)hi20_addr)
                          : NULL;
            if (!val_ptr) {
                snprintf(buf, sizeof(buf),
                         "AOT module load failed: missing paired "
                         "R_RISCV_PCREL_HI20 for %s at offset 0x%" PRIx64 ".",
                         reloc_type_to_str(reloc_type), reloc_offset);
                set_error_buf(error_buf, error_buf_size, buf);
                return false;
            }

            imm_lo = (int32)(uintptr_t)val_ptr - RV_PCREL_LO12_BIAS;
            insn = (int32)rv_get_val((uint16 *)addr);
            if (reloc_type == R_RISCV_PCREL_LO12_I) {
                /* I-type: imm[11:0] at bits [31:20] */
                insn = (insn & 0x000fffff)
                       | (int32)(((uint32)imm_lo & 0xfff) << 20);
            }
            else {
                /* S-type: imm[11:5] at bits [31:25], imm[4:0] at bits [11:7] */
                insn = (insn & 0x01fff07f)
                       | (int32)((((uint32)imm_lo >> 5) & 0x7f) << 25)
                       | (int32)(((uint32)imm_lo & 0x1f) << 7);
            }
            rv_set_val((uint16 *)addr, (uint32)insn);
            break;
        }

        case R_RISCV_LO12_I: /* S + A */
        {

            val = (int32)((intptr_t)symbol_addr + (intptr_t)reloc_addend);

            CHECK_RELOC_OFFSET(sizeof(uint32));

            if (val != (intptr_t)symbol_addr + (intptr_t)reloc_addend) {
                goto fail_addr_out_of_range;
            }

            addr = target_section_addr + reloc_offset;
            insn = rv_get_val((uint16 *)addr);
            rv_calc_imm(val, &imm_hi, &imm_lo);
            insn = (insn & 0x000fffff) | (imm_lo << 20);
            rv_set_val((uint16 *)addr, insn);
            break;
        }

        case R_RISCV_LO12_S:
        {
            val = (int32)((intptr_t)symbol_addr + (intptr_t)reloc_addend);

            CHECK_RELOC_OFFSET(sizeof(uint32));
            if (val != ((intptr_t)symbol_addr + (intptr_t)reloc_addend)) {
                goto fail_addr_out_of_range;
            }

            addr = target_section_addr + reloc_offset;
            rv_calc_imm(val, &imm_hi, &imm_lo);
            val = (((int32)imm_lo >> 5) << 25) + (((int32)imm_lo & 0x1f) << 7);
            rv_add_val((uint16 *)addr, val);
            break;
        }

        default:
            if (error_buf != NULL)
                snprintf(error_buf, error_buf_size,
                         "Load relocation section failed: "
                         "invalid relocation type %" PRIu32 ".",
                         reloc_type);
            return false;
    }

    return true;

fail_addr_out_of_range:
    snprintf(buf, sizeof(buf),
             "AOT module load failed: "
             "relocation truncated to fit %s failed.",
             reloc_type_to_str(reloc_type));
    set_error_buf(error_buf, error_buf_size, buf);
    return false;
}
