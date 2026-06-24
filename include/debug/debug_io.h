#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdarg>
#include "views.h"

struct LogEntry {
    uint32_t seq;
    uint32_t tick;
    uint32_t thread_id;
    char component[16];
    char tag[16];
    char text[192];
    char file[64];
    char func[64];
    uint32_t line;
    uint8_t level;
};

enum LogLevel : uint8_t {
    LOG_DEBUG = 0,
    LOG_INFO,
    LOG_WARN,
    LOG_ERROR
};

void debug_log_init();
void debug_log_set_tick(uint32_t tick);
void debug_log_set_component(const char* component);
void debug_log_set_colors(bool enabled);
bool debug_log_colors_enabled();
void debug_log_push(LogLevel level, uint32_t thread_id, const char* component, const char* tag, const char* fmt, ...);
void debug_log_push_ext(LogLevel level, uint32_t thread_id, const char* component, const char* tag, const char* file, uint32_t line, const char* func, const char* fmt, ...);
void debug_log_push_current(LogLevel level, const char* tag, const char* fmt, ...);
void debug_log_push_current_ext(LogLevel level, const char* component, const char* tag, const char* file, uint32_t line, const char* func, const char* fmt, ...);
uint16_t debug_log_drain(LogEntry* out, uint16_t max_count);
uint16_t debug_log_count();
uint16_t debug_log_capacity();
void debug_log_flush_to_stdout();

void debug_log(const char* tag, const char* fmt, ...);
void debug_dump_hex(const char* tag, const uint8_t* buf, uint8_t len);
void debug_dump_hex_ext(const char* component, const char* tag, const uint8_t* buf, uint8_t len, const char* file, uint32_t line, const char* func);
void debug_dump_hex16(const char* tag, const uint8_t* buf, uint16_t len);
void debug_dump_hex16_ext(const char* component, const char* tag, const uint8_t* buf, uint16_t len, const char* file, uint32_t line, const char* func);
void debug_dump_request_view(const w32dl1414_request_view_t* v);
void debug_dump_request_view_ext(const char* component, const w32dl1414_request_view_t* v, const char* file, uint32_t line, const char* func);
void debug_dump_response_view(const w32dl1414_response_view_t* v);
void debug_dump_response_view_ext(const char* component, const w32dl1414_response_view_t* v, const char* file, uint32_t line, const char* func);
void debug_dump_engine_view(const w32dl1414_engine_view_t* v);
void debug_dump_engine_view_ext(const char* component, const w32dl1414_engine_view_t* v, const char* file, uint32_t line, const char* func);
void debug_dump_transport_view(const w32dl1414_transport_view_t* v);
void debug_dump_transport_view_ext(const char* component, const w32dl1414_transport_view_t* v, const char* file, uint32_t line, const char* func);
const char* debug_request_state_name(uint8_t state);
const char* debug_engine_state_name(uint8_t state);
const char* debug_transport_state_name(uint8_t state);
const char* debug_response_state_name(uint8_t state);
void debug_compare_u8(const char* tag, uint8_t before, uint8_t after);
void debug_compare_u8_ext(const char* component, const char* tag, uint8_t before, uint8_t after, const char* file, uint32_t line, const char* func);
void debug_compare_u16(const char* tag, uint16_t before, uint16_t after);
void debug_compare_u16_ext(const char* component, const char* tag, uint16_t before, uint16_t after, const char* file, uint32_t line, const char* func);
void debug_compare_buf(const char* tag, const uint8_t* before, const uint8_t* after, uint8_t len);
void debug_compare_buf_ext(const char* component, const char* tag, const uint8_t* before, const uint8_t* after, uint8_t len, const char* file, uint32_t line, const char* func);
void debug_compare_buf16(const char* tag, const uint8_t* before, const uint8_t* after, uint16_t len);
void debug_compare_buf16_ext(const char* component, const char* tag, const uint8_t* before, const uint8_t* after, uint16_t len, const char* file, uint32_t line, const char* func);
void debug_enable_colors(bool enabled);
bool debug_colors_enabled(void);
void debug_flush(void);

const char* debug_opcode_name(uint8_t opcode);

typedef void (*DebugLogHookFn)(const LogEntry& entry);
extern DebugLogHookFn g_debug_log_hook;
