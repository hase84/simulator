#pragma once
#include <cstddef>
#include <string>
#include <unordered_map>

struct w32dl1414_map_entry_t {
    const char *segment;
    const char *reg;
    const char *label;
    const char *type;
    std::size_t size;
    std::size_t offset;
    std::size_t address;
};

inline const std::unordered_map<std::size_t, w32dl1414_map_entry_t> w32dl1414_map_by_offset = {
    { 0u, { "SYSTEM", "FW_MAJOR_VERSION", "SYSTEM_FW_MAJOR_VERSION", "u8", 1u, 0u, 0u } },
    { 1u, { "SYSTEM", "FW_MINOR_VERSION", "SYSTEM_FW_MINOR_VERSION", "u8", 1u, 1u, 1u } },
    { 2u, { "SYSTEM", "FW_PATCH_VERSION", "SYSTEM_FW_PATCH_VERSION", "u8", 1u, 2u, 2u } },
    { 3u, { "SYSTEM", "BOARD_ID", "SYSTEM_BOARD_ID", "u8", 1u, 3u, 3u } },
    { 4u, { "SYSTEM", "TOTAL_RAM_BYTES", "SYSTEM_TOTAL_RAM_BYTES", "u16", 2u, 4u, 4u } },
    { 6u, { "SYSTEM", "FREE_RAM_BYTES", "SYSTEM_FREE_RAM_BYTES", "u16", 2u, 6u, 6u } },
    { 0u, { "TRANSPORT", "STATUS", "TRANSPORT_STATUS", "u8", 1u, 0u, 8u } },
    { 1u, { "TRANSPORT", "FLAGS", "TRANSPORT_FLAGS", "u8", 1u, 1u, 9u } },
    { 2u, { "TRANSPORT", "ERROR_CODE", "TRANSPORT_ERROR_CODE", "u8", 1u, 2u, 10u } },
    { 0u, { "REQUEST", "STATE", "REQUEST_STATE", "u8", 1u, 0u, 11u } },
    { 1u, { "REQUEST", "REQUEST_ID", "REQUEST_REQUEST_ID", "u8", 1u, 1u, 12u } },
    { 2u, { "REQUEST", "OPCODE", "REQUEST_OPCODE", "u8", 1u, 2u, 13u } },
    { 3u, { "REQUEST", "LEN", "REQUEST_LEN", "u8", 1u, 3u, 14u } },
    { 4u, { "REQUEST", "PAYLOAD", "REQUEST_PAYLOAD", "buf", 16u, 4u, 15u } },
    { 0u, { "ENGINE", "STATUS", "ENGINE_STATUS", "u8", 1u, 0u, 31u } },
    { 1u, { "ENGINE", "CURRENT_INDEX", "ENGINE_CURRENT_INDEX", "u8", 1u, 1u, 32u } },
    { 2u, { "ENGINE", "BUDGET", "ENGINE_BUDGET", "u8", 1u, 2u, 33u } },
    { 3u, { "ENGINE", "COMPLETION_PERCENT", "ENGINE_COMPLETION_PERCENT", "u8", 1u, 3u, 34u } },
    { 4u, { "ENGINE", "OPCODE", "ENGINE_OPCODE", "u8", 1u, 4u, 35u } },
    { 5u, { "ENGINE", "REQ_ID", "ENGINE_REQ_ID", "u8", 1u, 5u, 36u } },
    { 6u, { "ENGINE", "MUTATION_LEN", "ENGINE_MUTATION_LEN", "u8", 1u, 6u, 37u } },
    { 7u, { "ENGINE", "MUTATION_POS", "ENGINE_MUTATION_POS", "u8", 1u, 7u, 38u } },
    { 8u, { "ENGINE", "CLEAR_CHAR", "ENGINE_CLEAR_CHAR", "u8", 1u, 8u, 39u } },
    { 0u, { "VRAM", "DISPLAY_REFRESH_MODE", "VRAM_DISPLAY_REFRESH_MODE", "u8", 1u, 0u, 40u } },
    { 1u, { "VRAM", "CURSOR_POS", "VRAM_CURSOR_POS", "u8", 1u, 1u, 41u } },
    { 2u, { "VRAM", "CURSOR_VISIBLE", "VRAM_CURSOR_VISIBLE", "u8", 1u, 2u, 42u } },
    { 3u, { "VRAM", "CURSOR_CHAR", "VRAM_CURSOR_CHAR", "u8", 1u, 3u, 43u } },
    { 4u, { "VRAM", "CURSOR_BLINK_FREQ_10MS", "VRAM_CURSOR_BLINK_FREQ_10MS", "u8", 1u, 4u, 44u } },
    { 5u, { "VRAM", "CURSOR_BLINK_FLAG", "VRAM_CURSOR_BLINK_FLAG", "u8", 1u, 5u, 45u } },
    { 6u, { "VRAM", "DIRTY_CELLS", "VRAM_DIRTY_CELLS", "u8", 1u, 6u, 46u } },
    { 7u, { "VRAM", "END_OF_DISPLAY", "VRAM_END_OF_DISPLAY", "u8", 1u, 7u, 47u } },
    { 8u, { "VRAM", "DISPLAY_SEGMENT", "VRAM_DISPLAY_SEGMENT", "buf", 128u, 8u, 48u } },
    { 0u, { "RESPONSE", "STATE", "RESPONSE_STATE", "u8", 1u, 0u, 176u } },
    { 1u, { "RESPONSE", "REQUEST_ID", "RESPONSE_REQUEST_ID", "u8", 1u, 1u, 177u } },
    { 2u, { "RESPONSE", "OPCODE", "RESPONSE_OPCODE", "u8", 1u, 2u, 178u } },
    { 3u, { "RESPONSE", "LEN", "RESPONSE_LEN", "u8", 1u, 3u, 179u } },
    { 4u, { "RESPONSE", "PAYLOAD", "RESPONSE_PAYLOAD", "buf", 16u, 4u, 180u } },
};

inline const std::unordered_map<std::string, w32dl1414_map_entry_t> w32dl1414_map_by_name = {
    { "SYSTEM_FW_MAJOR_VERSION", { "SYSTEM", "FW_MAJOR_VERSION", "SYSTEM_FW_MAJOR_VERSION", "u8", 1u, 0u, 0u } },
    { "SYSTEM_FW_MINOR_VERSION", { "SYSTEM", "FW_MINOR_VERSION", "SYSTEM_FW_MINOR_VERSION", "u8", 1u, 1u, 1u } },
    { "SYSTEM_FW_PATCH_VERSION", { "SYSTEM", "FW_PATCH_VERSION", "SYSTEM_FW_PATCH_VERSION", "u8", 1u, 2u, 2u } },
    { "SYSTEM_BOARD_ID", { "SYSTEM", "BOARD_ID", "SYSTEM_BOARD_ID", "u8", 1u, 3u, 3u } },
    { "SYSTEM_TOTAL_RAM_BYTES", { "SYSTEM", "TOTAL_RAM_BYTES", "SYSTEM_TOTAL_RAM_BYTES", "u16", 2u, 4u, 4u } },
    { "SYSTEM_FREE_RAM_BYTES", { "SYSTEM", "FREE_RAM_BYTES", "SYSTEM_FREE_RAM_BYTES", "u16", 2u, 6u, 6u } },
    { "TRANSPORT_STATUS", { "TRANSPORT", "STATUS", "TRANSPORT_STATUS", "u8", 1u, 0u, 8u } },
    { "TRANSPORT_FLAGS", { "TRANSPORT", "FLAGS", "TRANSPORT_FLAGS", "u8", 1u, 1u, 9u } },
    { "TRANSPORT_ERROR_CODE", { "TRANSPORT", "ERROR_CODE", "TRANSPORT_ERROR_CODE", "u8", 1u, 2u, 10u } },
    { "REQUEST_STATE", { "REQUEST", "STATE", "REQUEST_STATE", "u8", 1u, 0u, 11u } },
    { "REQUEST_REQUEST_ID", { "REQUEST", "REQUEST_ID", "REQUEST_REQUEST_ID", "u8", 1u, 1u, 12u } },
    { "REQUEST_OPCODE", { "REQUEST", "OPCODE", "REQUEST_OPCODE", "u8", 1u, 2u, 13u } },
    { "REQUEST_LEN", { "REQUEST", "LEN", "REQUEST_LEN", "u8", 1u, 3u, 14u } },
    { "REQUEST_PAYLOAD", { "REQUEST", "PAYLOAD", "REQUEST_PAYLOAD", "buf", 16u, 4u, 15u } },
    { "ENGINE_STATUS", { "ENGINE", "STATUS", "ENGINE_STATUS", "u8", 1u, 0u, 31u } },
    { "ENGINE_CURRENT_INDEX", { "ENGINE", "CURRENT_INDEX", "ENGINE_CURRENT_INDEX", "u8", 1u, 1u, 32u } },
    { "ENGINE_BUDGET", { "ENGINE", "BUDGET", "ENGINE_BUDGET", "u8", 1u, 2u, 33u } },
    { "ENGINE_COMPLETION_PERCENT", { "ENGINE", "COMPLETION_PERCENT", "ENGINE_COMPLETION_PERCENT", "u8", 1u, 3u, 34u } },
    { "ENGINE_OPCODE", { "ENGINE", "OPCODE", "ENGINE_OPCODE", "u8", 1u, 4u, 35u } },
    { "ENGINE_REQ_ID", { "ENGINE", "REQ_ID", "ENGINE_REQ_ID", "u8", 1u, 5u, 36u } },
    { "ENGINE_MUTATION_LEN", { "ENGINE", "MUTATION_LEN", "ENGINE_MUTATION_LEN", "u8", 1u, 6u, 37u } },
    { "ENGINE_MUTATION_POS", { "ENGINE", "MUTATION_POS", "ENGINE_MUTATION_POS", "u8", 1u, 7u, 38u } },
    { "ENGINE_CLEAR_CHAR", { "ENGINE", "CLEAR_CHAR", "ENGINE_CLEAR_CHAR", "u8", 1u, 8u, 39u } },
    { "VRAM_DISPLAY_REFRESH_MODE", { "VRAM", "DISPLAY_REFRESH_MODE", "VRAM_DISPLAY_REFRESH_MODE", "u8", 1u, 0u, 40u } },
    { "VRAM_CURSOR_POS", { "VRAM", "CURSOR_POS", "VRAM_CURSOR_POS", "u8", 1u, 1u, 41u } },
    { "VRAM_CURSOR_VISIBLE", { "VRAM", "CURSOR_VISIBLE", "VRAM_CURSOR_VISIBLE", "u8", 1u, 2u, 42u } },
    { "VRAM_CURSOR_CHAR", { "VRAM", "CURSOR_CHAR", "VRAM_CURSOR_CHAR", "u8", 1u, 3u, 43u } },
    { "VRAM_CURSOR_BLINK_FREQ_10MS", { "VRAM", "CURSOR_BLINK_FREQ_10MS", "VRAM_CURSOR_BLINK_FREQ_10MS", "u8", 1u, 4u, 44u } },
    { "VRAM_CURSOR_BLINK_FLAG", { "VRAM", "CURSOR_BLINK_FLAG", "VRAM_CURSOR_BLINK_FLAG", "u8", 1u, 5u, 45u } },
    { "VRAM_DIRTY_CELLS", { "VRAM", "DIRTY_CELLS", "VRAM_DIRTY_CELLS", "u8", 1u, 6u, 46u } },
    { "VRAM_END_OF_DISPLAY", { "VRAM", "END_OF_DISPLAY", "VRAM_END_OF_DISPLAY", "u8", 1u, 7u, 47u } },
    { "VRAM_DISPLAY_SEGMENT", { "VRAM", "DISPLAY_SEGMENT", "VRAM_DISPLAY_SEGMENT", "buf", 128u, 8u, 48u } },
    { "RESPONSE_STATE", { "RESPONSE", "STATE", "RESPONSE_STATE", "u8", 1u, 0u, 176u } },
    { "RESPONSE_REQUEST_ID", { "RESPONSE", "REQUEST_ID", "RESPONSE_REQUEST_ID", "u8", 1u, 1u, 177u } },
    { "RESPONSE_OPCODE", { "RESPONSE", "OPCODE", "RESPONSE_OPCODE", "u8", 1u, 2u, 178u } },
    { "RESPONSE_LEN", { "RESPONSE", "LEN", "RESPONSE_LEN", "u8", 1u, 3u, 179u } },
    { "RESPONSE_PAYLOAD", { "RESPONSE", "PAYLOAD", "RESPONSE_PAYLOAD", "buf", 16u, 4u, 180u } },
};
