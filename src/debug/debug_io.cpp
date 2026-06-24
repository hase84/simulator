#include "debug_io.h"
#include "W32DL1414_prtcl.h"
#include "state_names.h" // Enthält die Klartextnamen für die Zustände
#include <cstdio>
#include <cstring>
#include <mutex>

namespace {
constexpr uint16_t k_log_capacity = 256;

struct DebugLogState {
  std::mutex mutex;
  LogEntry entries[k_log_capacity];
  uint16_t head = 0;
  uint16_t count = 0;
  uint32_t tick = 0;
  uint32_t seq = 0;
  char component[16] = "main";
  bool colors_enabled = true;
};

DebugLogState g_log;

const char *ansi_reset() { return "\x1b[0m"; }
const char *ansi_dim() { return "\x1b[2m"; }
const char *ansi_cyan() { return "\x1b[36m"; }
const char *ansi_yellow() { return "\x1b[33m"; }
const char *ansi_red() { return "\x1b[31m"; }

const char *maybe_color(const char *s) { return g_log.colors_enabled ? s : ""; }

const char *level_name(LogLevel level) {
  switch (level) {
  case LOG_DEBUG:
    return "DEBUG";
  case LOG_INFO:
    return "INFO";
  case LOG_WARN:
    return "WARN";
  case LOG_ERROR:
    return "ERROR";
  default:
    return "UNKNOWN";
  }
}

const char *level_color(LogLevel level) {
  switch (level) {
  case LOG_DEBUG:
    return ansi_dim();
  case LOG_INFO:
    return ansi_cyan();
  case LOG_WARN:
    return ansi_yellow();
  case LOG_ERROR:
    return ansi_red();
  default:
    return "";
  }
}

void push_locked(LogLevel level, uint32_t thread_id, const char *component,
                 const char *tag, const char *file, uint32_t line,
                 const char *func, const char *text) {
  uint16_t write_index;
  bool buffer_was_full = false;

  if (g_log.count == k_log_capacity) {
    write_index = g_log.head;
    g_log.head = static_cast<uint16_t>((g_log.head + 1u) % k_log_capacity);
    buffer_was_full = true;
  } else {
    write_index =
        static_cast<uint16_t>((g_log.head + g_log.count) % k_log_capacity);
  }

  LogEntry &e = g_log.entries[write_index];
  std::memset(&e, 0, sizeof(e));
  e.seq = g_log.seq++;
  e.tick = g_log.tick;
  e.thread_id = thread_id;
  e.level = static_cast<uint8_t>(level);
  e.line = line;

  std::snprintf(e.file, sizeof(e.file), "%s", file ? file : "");
  std::snprintf(e.func, sizeof(e.func), "%s", func ? func : "");

  std::snprintf(e.component, sizeof(e.component), "%s",
                component ? component : "");
  std::snprintf(e.tag, sizeof(e.tag), "%s", tag ? tag : "");
  std::snprintf(e.text, sizeof(e.text), "%s", text ? text : "");

  if (!buffer_was_full) {
    ++g_log.count;
  }

  if (g_debug_log_hook) {
    g_debug_log_hook(e);
  }
}

void vdebug_log_push_current_ext(LogLevel level, const char *component,
                                 const char *tag, const char *file,
                                 uint32_t line, const char *func,
                                 const char *fmt, va_list args) {
  char text[192];
  std::vsnprintf(text, sizeof(text), fmt ? fmt : "", args);
  std::lock_guard<std::mutex> lock(g_log.mutex);
  push_locked(level, 0u, component ? component : g_log.component, tag, file,
              line, func, text);
}

} // namespace

DebugLogHookFn g_debug_log_hook = nullptr;

void debug_log_init() {
  std::lock_guard<std::mutex> lock(g_log.mutex);
  std::memset(g_log.entries, 0, sizeof(g_log.entries));
  g_log.head = 0;
  g_log.count = 0;
  g_log.tick = 0;
  g_log.seq = 0;
  std::snprintf(g_log.component, sizeof(g_log.component), "%s", "main");
  g_log.colors_enabled = true;
}

void debug_log_set_tick(uint32_t tick) {
  std::lock_guard<std::mutex> lock(g_log.mutex);
  g_log.tick = tick;
}

void debug_log_set_component(const char *component) {
  std::lock_guard<std::mutex> lock(g_log.mutex);
  std::snprintf(g_log.component, sizeof(g_log.component), "%s",
                component ? component : "");
}

void debug_log_set_colors(bool enabled) {
  std::lock_guard<std::mutex> lock(g_log.mutex);
  g_log.colors_enabled = enabled;
}

bool debug_log_colors_enabled() {
  std::lock_guard<std::mutex> lock(g_log.mutex);
  return g_log.colors_enabled;
}

void debug_log_push(LogLevel level, uint32_t thread_id, const char *component,
                    const char *tag, const char *fmt, ...) {
  char text[192];

  va_list args;
  va_start(args, fmt);
  std::vsnprintf(text, sizeof(text), fmt ? fmt : "", args);
  va_end(args);

  std::lock_guard<std::mutex> lock(g_log.mutex);
  push_locked(level, thread_id, component, tag, nullptr, 0, nullptr, text);
}

void debug_log_push_ext(LogLevel level, uint32_t thread_id,
                        const char *component, const char *tag,
                        const char *file, uint32_t line, const char *func,
                        const char *fmt, ...) {
  char text[192];

  va_list args;
  va_start(args, fmt);
  std::vsnprintf(text, sizeof(text), fmt ? fmt : "", args);
  va_end(args);

  std::lock_guard<std::mutex> lock(g_log.mutex);
  push_locked(level, thread_id, component, tag, file, line, func, text);
}

void debug_log_push_current(LogLevel level, const char *tag, const char *fmt,
                            ...) {
  va_list args;
  va_start(args, fmt);
  vdebug_log_push_current_ext(level, nullptr, tag, nullptr, 0, nullptr, fmt,
                              args);
  va_end(args);
}

void debug_log_push_current_ext(LogLevel level, const char *component,
                                const char *tag, const char *file,
                                uint32_t line, const char *func,
                                const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  vdebug_log_push_current_ext(level, component, tag, file, line, func, fmt,
                              args);
  va_end(args);
}

uint16_t debug_log_drain(LogEntry *out, uint16_t max_count) {
  if (!out || max_count == 0u)
    return 0u;

  std::lock_guard<std::mutex> lock(g_log.mutex);

  uint16_t n = 0u;
  while (n < max_count && g_log.count > 0u) {
    out[n] = g_log.entries[g_log.head];
    g_log.head = static_cast<uint16_t>((g_log.head + 1u) % k_log_capacity);
    --g_log.count;
    ++n;
  }

  return n;
}

uint16_t debug_log_count() {
  std::lock_guard<std::mutex> lock(g_log.mutex);
  return g_log.count;
}

uint16_t debug_log_capacity() { return k_log_capacity; }

void debug_log_flush_to_stdout() {
  LogEntry batch[32];

  while (true) {
    const uint16_t n = debug_log_drain(batch, 32u);
    if (n == 0u)
      break;

    for (uint16_t i = 0; i < n; ++i) {
      const LogEntry &e = batch[i];
      const LogLevel level = static_cast<LogLevel>(e.level);

      const char *file_ptr = e.file;
      const char *last_sep = std::strrchr(file_ptr, '/');
      const char *last_back = std::strrchr(file_ptr, '\\');
      if (last_sep || last_back) {
        file_ptr = (last_sep > last_back) ? last_sep + 1 : last_back + 1;
      }
      char file_base[64];
      std::strncpy(file_base, file_ptr, sizeof(file_base) - 1);
      file_base[sizeof(file_base) - 1] = '\0';
      char *dot = std::strrchr(file_base, '.');
      if (dot)
        *dot = '\0';

      std::printf("%s[%s][tick=%u][%s][%s] %s%s\n",
                  maybe_color(level_color(level)), level_name(level),
                  static_cast<unsigned>(e.tick), file_base, e.tag, e.text,
                  maybe_color(ansi_reset()));
    }
  }
}

void debug_log(const char *tag, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  vdebug_log_push_current_ext(LOG_INFO, nullptr, tag, nullptr, 0, nullptr, fmt,
                              args);
  va_end(args);
}

void debug_dump_hex(const char *tag, const uint8_t *buf, uint8_t len) {
  debug_dump_hex16_ext(nullptr, tag, buf, static_cast<uint16_t>(len), nullptr,
                       0, nullptr);
}

void debug_dump_hex_ext(const char *component, const char *tag,
                        const uint8_t *buf, uint8_t len, const char *file,
                        uint32_t line, const char *func) {
  debug_dump_hex16_ext(component, tag, buf, static_cast<uint16_t>(len), file,
                       line, func);
}

void debug_dump_hex16(const char *tag, const uint8_t *buf, uint16_t len) {
  debug_dump_hex16_ext(nullptr, tag, buf, len, nullptr, 0, nullptr);
}

void debug_dump_hex16_ext(const char *component, const char *tag,
                          const uint8_t *buf, uint16_t len, const char *file,
                          uint32_t line, const char *func) {
  if (!buf || len == 0u) {
    debug_log_push_current_ext(LOG_DEBUG, component, tag ? tag : "hex", file,
                               line, func, "HEX len=%u NULL",
                               static_cast<unsigned>(len));
    return;
  }

  char text[192];
  int pos = std::snprintf(text, sizeof(text), "HEX len=%u ",
                          static_cast<unsigned>(len));

  for (uint16_t i = 0; i < len && pos < static_cast<int>(sizeof(text)) - 4;
       ++i) {
    pos += std::snprintf(text + pos, sizeof(text) - static_cast<size_t>(pos),
                         "%02X", buf[i]);
    if (i + 1u < len && pos < static_cast<int>(sizeof(text)) - 2) {
      text[pos++] = ' ';
      text[pos] = '\0';
    }
  }

  debug_log_push_current_ext(LOG_DEBUG, component, tag ? tag : "hex", file,
                             line, func, "%s", text);
}

const char *debug_request_state_name(uint8_t state) {
  return GET_STATE_NAME(REQUEST_STATE_NAMES, state);
}

const char *debug_engine_state_name(uint8_t state) {
  return GET_STATE_NAME(ENGINE_STATE_NAMES, state);
}

const char *debug_transport_state_name(uint8_t state) {
  // Der 'state'-Parameter hier ist das kombinierte Statusbyte aus
  // transport_view->status. Wir müssen die Flags maskieren, um den Basisstatus
  // zu erhalten.
  uint8_t base_state = (state & TRANSPORT_MASK_STATE);
  if (base_state == TRANSPORT_STATUS_BUSY)
    return "BUSY";
  if (base_state == TRANSPORT_STATUS_IDLE)
    return "IDLE";
  return GET_STATE_NAME(TRANSPORT_STATE_NAMES, base_state);
}

const char *debug_opcode_name(uint8_t opcode) {
  switch (opcode) {
  case W32DL1414_OPCODE_PING:
    return "PING";
  case W32DL1414_OPCODE_WRITE_BUF:
    return "WRITE_BUF";
  case W32DL1414_OPCODE_FLUSH:
    return "FLUSH";
  case W32DL1414_OPCODE_CLEAR:
    return "CLEAR";
  case W32DL1414_OPCODE_READ_BUF:
    return "READ_BUF";
  case 0xFF:
    return "RESET";
  case 0x00:
    return "NONE";
  default:
    return "UNKNOWN";
  }
}

const char *debug_response_state_name(uint8_t state) {
  return GET_STATE_NAME(RESPONSE_STATE_NAMES, state);
}

void debug_dump_request_view(const w32dl1414_request_view_t *v) {
  debug_dump_request_view_ext(nullptr, v, nullptr, 0, nullptr);
}

void debug_dump_request_view_ext(const char *component,
                                 const w32dl1414_request_view_t *v,
                                 const char *file, uint32_t line,
                                 const char *func) {
  if (!v) {
    debug_log_push_current_ext(LOG_ERROR, component, "request", file, line,
                               func, "NULL");
    return;
  }

  char payload[64];
  int pos = 0;
  payload[0] = '\0';

  for (uint8_t i = 0;
       i < v->len && i < 16u && pos < static_cast<int>(sizeof(payload)) - 4;
       ++i) {
    pos +=
        std::snprintf(payload + pos, sizeof(payload) - static_cast<size_t>(pos),
                      "%02X", v->payload[i]);
    if (i + 1u < v->len && i + 1u < 16u &&
        pos < static_cast<int>(sizeof(payload)) - 2) {
      payload[pos++] = ' ';
      payload[pos] = '\0';
    }
  }

  debug_log_push_current_ext(
      LOG_DEBUG, component, "request", file, line, func,
      "state=%s(%u) id=%u opcode=0x%02X len=%u payload=%s",
      debug_request_state_name(v->state), static_cast<unsigned>(v->state),
      static_cast<unsigned>(v->request_id), static_cast<unsigned>(v->opcode),
      static_cast<unsigned>(v->len), payload);
}

void debug_dump_response_view(const w32dl1414_response_view_t *v) {
  debug_dump_response_view_ext(nullptr, v, nullptr, 0, nullptr);
}

void debug_dump_response_view_ext(const char *component,
                                  const w32dl1414_response_view_t *v,
                                  const char *file, uint32_t line,
                                  const char *func) {
  if (!v) {
    debug_log_push_current_ext(LOG_ERROR, component, "response", file, line,
                               func, "NULL");
    return;
  }

  char payload[64];
  int pos = 0;
  payload[0] = '\0';

  for (uint8_t i = 0;
       i < v->len && i < 16u && pos < static_cast<int>(sizeof(payload)) - 4;
       ++i) {
    pos +=
        std::snprintf(payload + pos, sizeof(payload) - static_cast<size_t>(pos),
                      "%02X", v->payload[i]);
    if (i + 1u < v->len && i + 1u < 16u &&
        pos < static_cast<int>(sizeof(payload)) - 2) {
      payload[pos++] = ' ';
      payload[pos] = '\0';
    }
  }

  debug_log_push_current_ext(
      LOG_DEBUG, component, "response", file, line, func,
      "state=%s(%u) id=%u opcode=0x%02X len=%u payload=%s",
      debug_response_state_name(v->state), static_cast<unsigned>(v->state),
      static_cast<unsigned>(v->request_id), static_cast<unsigned>(v->opcode),
      static_cast<unsigned>(v->len), payload);
}

void debug_dump_transport_view(const w32dl1414_transport_view_t *v) {
  debug_dump_transport_view_ext(nullptr, v, nullptr, 0, nullptr);
}

void debug_dump_transport_view_ext(const char *component,
                                   const w32dl1414_transport_view_t *v,
                                   const char *file, uint32_t line,
                                   const char *func) {
  if (!v) {
    debug_log_push_current_ext(LOG_ERROR, component, "transport", file, line,
                               func, "NULL");
    return;
  }

  debug_log_push_current_ext(
      LOG_DEBUG, component, "transport", file, line, func,
      "status=%s(%u) flags=0x%02X error=%u",
      debug_transport_state_name(v->status), static_cast<unsigned>(v->status),
      static_cast<unsigned>(v->flags), static_cast<unsigned>(v->error_code));
}

void debug_compare_u8(const char *tag, uint8_t before, uint8_t after) {
  debug_compare_u8_ext(nullptr, tag, before, after, nullptr, 0, nullptr);
}

void debug_compare_u8_ext(const char *component, const char *tag,
                          uint8_t before, uint8_t after, const char *file,
                          uint32_t line, const char *func) {
  debug_log_push_current_ext(
      before == after ? LOG_DEBUG : LOG_WARN, component, tag ? tag : "cmp",
      file, line, func, "%u %s %u", static_cast<unsigned>(before),
      before == after ? "==" : "->", static_cast<unsigned>(after));
}

void debug_compare_u16(const char *tag, uint16_t before, uint16_t after) {
  debug_compare_u16_ext(nullptr, tag, before, after, nullptr, 0, nullptr);
}

void debug_compare_u16_ext(const char *component, const char *tag,
                           uint16_t before, uint16_t after, const char *file,
                           uint32_t line, const char *func) {
  debug_log_push_current_ext(
      before == after ? LOG_DEBUG : LOG_WARN, component, tag ? tag : "cmp",
      file, line, func, "%u %s %u", static_cast<unsigned>(before),
      before == after ? "==" : "->", static_cast<unsigned>(after));
}

static void compare_buf_impl(const char *component, const char *tag,
                             const uint8_t *before, const uint8_t *after,
                             uint16_t len, const char *file, uint32_t line,
                             const char *func) {
  if (!before || !after) {
    debug_log_push_current_ext(LOG_ERROR, component, tag ? tag : "bufcmp", file,
                               line, func, "NULL buffers");
    return;
  }

  for (uint16_t i = 0; i < len; ++i) {
    if (before[i] != after[i]) {
      debug_log_push_current_ext(
          LOG_WARN, component, tag ? tag : "bufcmp", file, line, func,
          "idx=%u %02X -> %02X", static_cast<unsigned>(i),
          static_cast<unsigned>(before[i]), static_cast<unsigned>(after[i]));
    }
  }
}

void debug_compare_buf(const char *tag, const uint8_t *before,
                       const uint8_t *after, uint8_t len) {
  compare_buf_impl(nullptr, tag, before, after, static_cast<uint16_t>(len),
                   nullptr, 0, nullptr);
}

void debug_compare_buf_ext(const char *component, const char *tag,
                           const uint8_t *before, const uint8_t *after,
                           uint8_t len, const char *file, uint32_t line,
                           const char *func) {
  compare_buf_impl(component, tag, before, after, static_cast<uint16_t>(len),
                   file, line, func);
}

void debug_compare_buf16(const char *tag, const uint8_t *before,
                         const uint8_t *after, uint16_t len) {
  compare_buf_impl(nullptr, tag, before, after, len, nullptr, 0, nullptr);
}

void debug_compare_buf16_ext(const char *component, const char *tag,
                             const uint8_t *before, const uint8_t *after,
                             uint16_t len, const char *file, uint32_t line,
                             const char *func) {
  compare_buf_impl(component, tag, before, after, len, file, line, func);
}

void debug_enable_colors(bool enabled) { debug_log_set_colors(enabled); }

bool debug_colors_enabled(void) { return debug_log_colors_enabled(); }

void debug_flush(void) { debug_log_flush_to_stdout(); }