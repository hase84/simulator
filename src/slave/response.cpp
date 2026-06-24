#include <string.h>
#include <cstdio>
#include "response.h"
#include "debug_macros.h"
#include "debug_io.h"
#include "transport.h"
#include "ram.h"
#include "engine_states.h"

w32dl1414_response_view_t* response_view;
extern w32dl1414_request_view_t* request_view;

void set_response_state(uint8_t new_state) {
    if (!response_view) return;
    uint8_t old_state = response_view->state;
    if (old_state == new_state) return;
    response_view->state = new_state;

    char param_buf[256];
    std::snprintf(param_buf, sizeof(param_buf), " (Op: %s [0x%02X], ReqID: %u, Len: %u)",
                  debug_opcode_name(response_view->opcode), response_view->opcode,
                  response_view->request_id, response_view->len);
    DBG_LOG("flow", "[STEP] Layer 4 (RESPONSE): RESPONSE_STATE: %s -> %s%s",
            debug_response_state_name(old_state), debug_response_state_name(new_state), param_buf);
}

void response_reset()
{
    if (response_view) {
        response_view->opcode = 0u;
        response_view->request_id = 0u;
        response_view->len = 0u;
        memset(response_view->payload, 0, sizeof(response_view->payload));
        set_response_state(RESPONSE_IDLE);
    }
}

void response_set_error(uint8_t opcode, uint8_t error_code)
{
    if (!response_view) return;
    response_reset();
    response_view->opcode = opcode;
    if (request_view) response_view->request_id = request_view->request_id;
    response_view->len = 1;
    response_view->payload[0] = error_code;
    set_response_state(RESPONSE_COMMITTED);
}

void response_layer_init()
{
    response_view = SEG_VIEW_PTR(w32dl1414_ram, RESPONSE, w32dl1414_response_view_t);
    response_reset();
}

bool response_flush(uint8_t* output_len, uint8_t* output_buf)
{
    if (!response_view || !output_len || !output_buf) return false;

    uint8_t required = (uint8_t)SEG_SIZE(RESPONSE);
    if (*output_len < required) {
        DBG_ERR("response", "Insufficient buffer: have %u, need %u", *output_len, required);   
        return false;
    }
    set_response_state(RESPONSE_FLUSHING);
    if (!ram_read_buf(SEG_START(RESPONSE), output_buf, required)) {
        set_response_state(RESPONSE_ERROR_FLUSH);
        return false;
    }
    *output_len = required;
    response_reset(); // Now reset the response
    return true;
}