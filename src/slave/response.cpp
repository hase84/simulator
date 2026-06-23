#include <string.h>
#include "response.h"
#include "debug_macros.h"
#include "transport.h"
#include "ram.h"
#include "engine_states.h"

w32dl1414_response_view_t* response_view;
extern w32dl1414_request_view_t* request_view;


void response_reset()
{
    if (response_view) {
        response_view->state = RESPONSE_IDLE;
        response_view->opcode = 0u;
        response_view->request_id = 0u;
        response_view->len = 0u;
        memset(response_view->payload, 0, sizeof(response_view->payload));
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
    response_view->state = RESPONSE_COMMITTED;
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
    response_view->state = RESPONSE_FLUSHING;
    if (!ram_read_buf(SEG_START(RESPONSE), output_buf, required)) {
        response_view->state = RESPONSE_ERROR_FLUSH;
        return false;
    }
    *output_len = required;
    response_reset(); // Now reset the response
    return true;
}