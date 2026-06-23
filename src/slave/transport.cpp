#include "ram.h"
#include "views.h"
#include "request.h"
#include "response.h"
#include "engine.h"
#include "debug_macros.h"
#include "engine_states.h"

extern w32dl1414_request_view_t* request_view;
extern w32dl1414_engine_view_t* engine_view;
extern w32dl1414_response_view_t* response_view;
w32dl1414_transport_view_t* transport_view; // Nicht mehr static, damit firmware.cpp darauf zugreifen kann

// Deklaration der Hilfsfunktion aus response.cpp
extern void response_set_error(uint8_t opcode, uint8_t error_code);

void transport_layer_init() {
    request_view = SEG_VIEW_PTR(w32dl1414_ram, REQUEST, w32dl1414_request_view_t);
    engine_view = SEG_VIEW_PTR(w32dl1414_ram, ENGINE, w32dl1414_engine_view_t);
    response_view = SEG_VIEW_PTR(w32dl1414_ram, RESPONSE, w32dl1414_response_view_t);
    transport_view = SEG_VIEW_PTR(w32dl1414_ram, TRANSPORT, w32dl1414_transport_view_t);

    transport_view->status = TRANSPORT_STATUS_IDLE | TRANSPORT_FLAG_MAY_WRITE; // Initialer Status nach Init, bereit für Writes
    DBG_LOG("init", "Transport layer (Policy Observer) initialized");
}

void transport_tick() {
    if (!request_view || !response_view || !transport_view) return;

    // Automatisches Error-Handling für Fehler in der Transportschicht (Request-Ebene)
    // Wenn request_consume einen Fehler gesetzt hat, bereinigen wir das hier sofort.
    if (request_view->state >= REQUEST_ERROR_CONSUME) {
        DBG_WARN("transport", "Auto-recovering from request error (state %u)", (unsigned)request_view->state);
        response_set_error(request_view->opcode, PROTOCOL_STATUS_ERROR);
        request_reset(); 
        // request_reset ruft transport_tick erneut auf, wir können hier also abbrechen.
        return;
    }

    uint8_t state = TRANSPORT_STATUS_IDLE;
    uint8_t flags = 0;

    const uint8_t req_state = request_view->state;
    const uint8_t res_state = response_view->state;

    // 1. ERROR Ableitung
    if (req_state >= REQUEST_ERROR_CONSUME || res_state >= RESPONSE_ERROR_FLUSH) {
        state = TRANSPORT_STATUS_ERROR;
    } 
    // 2. BUSY Ableitung (Wenn Request in Arbeit oder Response noch nicht bereit/ausgeliefert)
    else if (req_state != REQUEST_IDLE) {
        state = TRANSPORT_STATUS_BUSY;
    }
    else if (res_state != RESPONSE_IDLE && res_state != RESPONSE_COMMITTED) {
        state = TRANSPORT_STATUS_BUSY;
    }

    // 3. Admission Flags
    if (res_state == RESPONSE_COMMITTED) {
        flags |= TRANSPORT_FLAG_MAY_READ;
    }
    
    if (req_state == REQUEST_IDLE && res_state == RESPONSE_IDLE) {
        flags |= TRANSPORT_FLAG_MAY_WRITE;
    }

    transport_view->status = (state | flags);
}

void transport_request_handler(uint8_t input_len, const uint8_t* input_buf, uint8_t *output_len, uint8_t* output_buf) 
{
    if (!output_len || !output_buf || !request_view || !engine_view || !response_view || !transport_view) {
        DBG_LOG("transport", "handler: invalid args or uninitialized views");
        return;
    }

    DBG_DBG("transport", "transport_request_handler called. input_len=%u, current_status=0x%02X", input_len, transport_view->status);
    // CASE 1: Master Read (Abruf der Response)
    if (input_len == 0 || !input_buf) {
        if (transport_view->status & TRANSPORT_FLAG_MAY_READ) {
            response_flush(output_len, output_buf);
        } else {
            if (output_len) *output_len = 0;
        }
        return;
    }

    // CASE 2: Master Write (Übermittlung eines Requests)
    // Wir prüfen gegen die Policy
    if (!(transport_view->status & TRANSPORT_FLAG_MAY_WRITE)) {
        DBG_WARN("transport", "Write rejected: Transport status 0x%02X (MAY_WRITE not set)", transport_view->status);
        if (output_len) *output_len = 0; // Keine Daten zurückgeben
        return;
    }

    // Fachliche Requests werden konsumiert.
    // Die eigentliche Response wird asynchron von der Engine im RESPONSE-Segment gebaut (siehe engine.cpp).
    // Ein Master-Read wird erst möglich, wenn die Engine den Status auf COMMITTED setzt.
    if (request_consume(input_len, input_buf)) {
        if (output_len) *output_len = 0;
    }
}


bool transport_write(uint8_t input_len, const uint8_t* input_buf) {
    uint8_t d_len;
    uint8_t d_buf[32];
    transport_request_handler(input_len, input_buf, &d_len, d_buf);
    return true;
}

bool transport_read(uint8_t* output_buf, uint8_t* output_len) {
    transport_request_handler(0, nullptr, output_len, output_buf);
    return true;
}