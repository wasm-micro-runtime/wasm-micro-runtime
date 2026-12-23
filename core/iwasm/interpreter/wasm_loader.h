/*
 * Copyright (C) 2019 Intel Corporation.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef _WASM_LOADER_H
#define _WASM_LOADER_H

#include "wasm.h"
#include "bh_hashmap.h"
#include "../common/wasm_runtime_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Load a WASM module from a specified byte buffer.
 *
 * @param buf the byte buffer which contains the WASM binary data
 * @param size the size of the buffer
 * @param error_buf output of the exception info
 * @param error_buf_size the size of the exception string
 *
 * @return return module loaded, NULL if failed
 */
WASMModule *
wasm_loader_load(uint8 *buf, uint32 size,
#if WASM_ENABLE_MULTI_MODULE != 0
                 bool main_module,
#endif
                 const LoadArgs *args, char *error_buf, uint32 error_buf_size);

/**
 * Load a WASM module from a specified WASM section list.
 *
 * @param section_list the section list which contains each section data
 * @param error_buf output of the exception info
 * @param error_buf_size the size of the exception string
 *
 * @return return WASM module loaded, NULL if failed
 */
WASMModule *
wasm_loader_load_from_sections(WASMSection *section_list, char *error_buf,
                               uint32 error_buf_size);

/**
 * Unload a WASM module.
 *
 * @param module the module to be unloaded
 */
void
wasm_loader_unload(WASMModule *module);

#if BLOCK_ADDR_TABLE_ENABLED != 0
/**
 * Find address of related else opcode and end opcode of opcode block/loop/if,
 * or of the next handler (catch/catch_all/delegate/end) of a segment of
 * opcode try, according to the start address of opcode.
 *
 * It looks up the block address table which is built by the loader, no
 * bytecode is scanned.
 *
 * @param func the function that the block belongs to
 * @param start_addr the next address of opcode block/loop/if/try, or the next
 *        address of opcode catch/catch_all
 * @param p_else_addr returns the else addr if the block is an `if` with an
 *        else branch, otherwise NULL. It can be NULL if the else addr isn't
 *        needed
 * @param p_end_addr returns the end addr
 *
 * @return true if success, false if start_addr isn't the start of any block
 */
bool
wasm_loader_find_block_addr(const WASMFunction *func, const uint8 *start_addr,
                            uint8 **p_else_addr, uint8 **p_end_addr);
#endif

#ifdef __cplusplus
}
#endif

#endif /* end of _WASM_LOADER_H */
