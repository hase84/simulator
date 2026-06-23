#pragma once

#include "debug_io.h"

// Basis-Makro für erweitertes Logging mit Metadaten
#define DBG_LOG_EXT(level, comp, tag, fmt, ...) \
    debug_log_push_ext(level, 0, comp, tag, __FILE__, __LINE__, __func__, fmt, ##__VA_ARGS__)

// Standard-Logs (Default-Komponente "slave")
#define DBG_DBG(tag, fmt, ...)  DBG_LOG_EXT(LOG_DEBUG, "slave", tag, fmt, ##__VA_ARGS__)
#define DBG_LOG(tag, fmt, ...)  DBG_LOG_EXT(LOG_INFO,  "slave", tag, fmt, ##__VA_ARGS__)
#define DBG_ERR(tag, fmt, ...)  DBG_LOG_EXT(LOG_ERROR, "slave", tag, fmt, ##__VA_ARGS__)
#define DBG_WARN(tag, fmt, ...) DBG_LOG_EXT(LOG_WARN,  "slave", tag, fmt, ##__VA_ARGS__)

// Hex-Dumps und Views
#define DBG_HEX(tag, buf, len)           debug_dump_hex_ext("slave", tag, buf, (uint8_t)(len), __FILE__, __LINE__, __func__)
#define DBG_HEX16(tag, buf, len)         debug_dump_hex16_ext("slave", tag, buf, (uint16_t)(len), __FILE__, __LINE__, __func__)
#define DBG_REQ(v)                       debug_dump_request_view_ext("slave", v, __FILE__, __LINE__, __func__)
#define DBG_RES(v)                       debug_dump_response_view_ext("slave", v, __FILE__, __LINE__, __func__)
#define DBG_ENG(v)                       debug_dump_engine_view_ext("slave", v, __FILE__, __LINE__, __func__)
#define DBG_TPV(v)                       debug_dump_transport_view_ext("slave", v, __FILE__, __LINE__, __func__)
#define DBG_CMP_U8(tag, before, after)   debug_compare_u8_ext("slave", tag, before, after, __FILE__, __LINE__, __func__)
#define DBG_CMP_U16(tag, before, after)  debug_compare_u16_ext("slave", tag, before, after, __FILE__, __LINE__, __func__)
#define DBG_CMP_BUF(tag, b, a, len)      debug_compare_buf_ext("slave", tag, b, a, len, __FILE__, __LINE__, __func__)
#define DBG_CMP_BUF16(tag, b, a, len)    debug_compare_buf16_ext("slave", tag, b, a, len, __FILE__, __LINE__, __func__)