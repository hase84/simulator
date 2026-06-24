#include <string.h>
#include <cstdio>

#include "request.h"
#include "transport.h"
#include "ram.h"
#include "views.h"
#include "buffer_io.h"
#include "debug_macros.h"
#include "debug_io.h"
#include "engine_states.h"
#include "W32DL1414_prtcl.h"

w32dl1414_request_view_t* request_view;

void set_request_state(uint8_t new_state) {
    if (!request_view) return;
    uint8_t old_state = request_view->state;
    if (old_state == new_state) return;
    request_view->state = new_state;

    char param_buf[256];
    std::snprintf(param_buf, sizeof(param_buf), " (Op: %s [0x%02X], ReqID: %u, Len: %u)",
                  debug_opcode_name(request_view->opcode), request_view->opcode,
                  request_view->request_id, request_view->len);
    DBG_LOG("flow", "[STEP] Layer 1 (REQUEST): REQUEST_STATE: %s -> %s%s",
            debug_request_state_name(old_state), debug_request_state_name(new_state), param_buf);
}

void request_layer_init()
{
    request_view = SEG_VIEW_PTR(w32dl1414_ram, REQUEST, w32dl1414_request_view_t);
    request_reset();
}

void request_reset()
{
    if (request_view) {
        request_view->opcode = 0u;
        request_view->request_id = 0u;
        request_view->len = 0u;
        memset(request_view->payload, 0, sizeof(request_view->payload));
        set_request_state(REQUEST_IDLE);
    }
}

bool request_consume(uint8_t input_len, const uint8_t* input_buf)
{
    // Diese Funktion wird vom Adapter (virt_i2c / USI) aufgerufen,
    // wenn die Hardware ein Paket fertig empfangen hat.
    static uint8_t request_id_counter = 0u;
    
    if (!request_view) {
        DBG_ERR("request", "Request view not initialized");
        return false;
    }

    buffer_reader_t reader;

    set_request_state(REQUEST_PENDING); // Ein Request ist PENDING, sobald er konsumiert wird

    if (!input_buf || input_len == 0u) {
        set_request_state(REQUEST_ERROR_CONSUME);
        return false;
    }

    buffer_reader_init(&reader, input_buf, input_len);

    if (!buffer_reader_can_read(&reader, 1u)) {
        DBG_ERR("request", "Buffer too short for opcode");
        set_request_state(REQUEST_ERROR_CONSUME);
        return false;
    }    
    request_view->opcode = buffer_reader_get_u8(&reader);
    
    if (!buffer_reader_can_read(&reader, 1u)) {
        DBG_ERR("request", "Buffer too short for I2C length byte");
        set_request_state(REQUEST_ERROR_CONSUME);
        return false;
    }
    uint8_t i2c_total_len = buffer_reader_get_u8(&reader);

    uint8_t effective_data_len = 0;

    if (request_view->opcode == W32DL1414_OPCODE_WRITE_BUF || request_view->opcode == W32DL1414_OPCODE_READ_BUF) {
        if (i2c_total_len < 2 || !buffer_reader_can_read(&reader, 2u)) {
            DBG_ERR("request", "Invalid I2C payload for %s", debug_opcode_name(request_view->opcode));
            set_request_state(REQUEST_ERROR_CONSUME);
            return false;
        }
        request_view->request_id = buffer_reader_get_u8(&reader); // POS (hijacked request_id field)
        request_view->len        = buffer_reader_get_u8(&reader); // COUNT (hijacked len field)
        effective_data_len = i2c_total_len - 2;
    } else {
        request_view->request_id = ++request_id_counter;
        request_view->len = i2c_total_len;
        effective_data_len = i2c_total_len;
    }

    if (!buffer_reader_can_read(&reader, effective_data_len)) {
        DBG_ERR("request", "I2C truncated: expected %u data bytes", effective_data_len);
        set_request_state(REQUEST_ERROR_CONSUME);
        return false;
    }
    if (effective_data_len > sizeof(request_view->payload)) {
        DBG_ERR("request", "Effective data payload (%u bytes) exceeds internal buffer limit (%u bytes)", effective_data_len, (unsigned)sizeof(request_view->payload));
        set_request_state(REQUEST_ERROR_CONSUME);
        return false;
    }

    buffer_reader_get_bytes(&reader, request_view->payload, effective_data_len);

    set_request_state(REQUEST_CONSUMED);
    
    DBG_LOG("request", "Consumed Op:0x%02X, ReqID (Pos):%u, Len (Count):%u, EffectiveDataLen:%u", request_view->opcode, request_view->request_id, request_view->len, effective_data_len);    
    return true;
}
