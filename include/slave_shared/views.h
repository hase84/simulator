#pragma once
#include <stdint.h>
#include "memory_map.h"

/* generated from C:/Users/awuth/OneDrive/Dokumente/projects/simulator/src/tools/map_generator/map.csv */

#if defined(__GNUC__)
#define W32DL1414_PACKED __attribute__((packed))
#else
#define W32DL1414_PACKED
#endif

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#define W32DL1414_STATIC_ASSERT _Static_assert
#else
#define W32DL1414_STATIC_ASSERT(cond, msg) typedef char static_assertion_##msg[(cond)?1:-1]
#endif

typedef struct W32DL1414_PACKED {
    uint8_t fw_major_version;
    uint8_t fw_minor_version;
    uint8_t fw_patch_version;
    uint8_t board_id;
    uint16_t total_ram_bytes;
    uint16_t free_ram_bytes;
} w32dl1414_system_view_t;
W32DL1414_STATIC_ASSERT(sizeof(w32dl1414_system_view_t) == W32DL1414_SEG_SYSTEM_SIZE, system_view_size_mismatch);

typedef struct W32DL1414_PACKED {
    uint8_t status;
    uint8_t flags;
    uint8_t error_code;
} w32dl1414_transport_view_t;
W32DL1414_STATIC_ASSERT(sizeof(w32dl1414_transport_view_t) == W32DL1414_SEG_TRANSPORT_SIZE, transport_view_size_mismatch);

typedef struct W32DL1414_PACKED {
    uint8_t state;
    uint8_t request_id;
    uint8_t opcode;
    uint8_t len;
    uint8_t payload[16u];
} w32dl1414_request_view_t;
W32DL1414_STATIC_ASSERT(sizeof(w32dl1414_request_view_t) == W32DL1414_SEG_REQUEST_SIZE, request_view_size_mismatch);

typedef struct W32DL1414_PACKED {
    uint8_t status;
    uint8_t current_index;
    uint8_t budget;
    uint8_t completion_percent;
    uint8_t opcode;
    uint8_t req_id;
    uint8_t mutation_len;
    uint8_t mutation_pos;
    uint8_t clear_char;
} w32dl1414_engine_view_t;
W32DL1414_STATIC_ASSERT(sizeof(w32dl1414_engine_view_t) == W32DL1414_SEG_ENGINE_SIZE, engine_view_size_mismatch);

typedef struct W32DL1414_PACKED {
    uint8_t display_refresh_mode;
    uint8_t cursor_pos;
    uint8_t cursor_visible;
    uint8_t cursor_char;
    uint8_t cursor_blink_freq_10ms;
    uint8_t cursor_blink_flag;
    uint8_t dirty_cells;
    uint8_t end_of_display;
    uint8_t display_segment[128u];
} w32dl1414_vram_view_t;
W32DL1414_STATIC_ASSERT(sizeof(w32dl1414_vram_view_t) == W32DL1414_SEG_VRAM_SIZE, vram_view_size_mismatch);

typedef struct W32DL1414_PACKED {
    uint8_t state;
    uint8_t request_id;
    uint8_t opcode;
    uint8_t len;
    uint8_t payload[16u];
} w32dl1414_response_view_t;
W32DL1414_STATIC_ASSERT(sizeof(w32dl1414_response_view_t) == W32DL1414_SEG_RESPONSE_SIZE, response_view_size_mismatch);

