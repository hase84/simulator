#include <string.h>

#include "engine.h"
#include "ram.h"
#include "request.h"
#include "response.h"
#include "debug_macros.h"
#include "views.h"
#include "vram.h"
#include "transport.h" // Für transport_tick()
#include "engine_states.h"
#include "W32DL1414_prtcl.h"
#include "virt_hal.h" // Für write_to_display()
#include "firmware.h"

w32dl1414_engine_view_t *engine_view;
extern w32dl1414_request_view_t *request_view;
extern w32dl1414_response_view_t *response_view;
extern w32dl1414_vram_view_t *vram_view; // Use the global VRAM view defined in vram.cpp

extern uint64_t g_simulated_time_ms;

static unsigned long millis(void)
{
    return (unsigned long)g_simulated_time_ms;
}

void engine_layer_init(void)
{
    engine_view = SEG_VIEW_PTR(w32dl1414_ram, ENGINE, w32dl1414_engine_view_t);
    request_view = SEG_VIEW_PTR(w32dl1414_ram, REQUEST, w32dl1414_request_view_t);
    response_view = SEG_VIEW_PTR(w32dl1414_ram, RESPONSE, w32dl1414_response_view_t);

    engine_view->status = ENGINE_IDLE; // Engine startet im IDLE-Zustand
    vram_view->cursor_blink_freq_10ms = 20u;
    vram_view->cursor_pos = 0u;
    vram_view->cursor_visible = 0x01;
    vram_view->cursor_char = '_';

    DBG_LOG("init", "Engine layer initialized");
}


static void handle_opcode_reset() {
    DBG_LOG("engine", "Executing full slave RESET!");
    setup(); // Ruft alle init-Funktionen erneut auf
}

static void handle_opcode_flush() {
    vram_flush_to_hardware();
    DBG_LOG("engine", "VRAM flush executed");
}

static void handle_opcode_write_buf() {
    if (!request_view || !vram_view) return;

    uint8_t pos_arg = request_view->request_id; // Pos is now in request_id
    uint8_t count_arg = request_view->len;       // Count is now in len

    uint8_t cursor_now = vram_view->cursor_pos;
    if (cursor_now > 127) {
        cursor_now = 127;
        vram_view->cursor_pos = 127;
    }
    uint8_t cursor_char_in_vram = vram_view->display_segment[cursor_now] & 0x7F;
    write_to_display(cursor_now, cursor_char_in_vram);
    vram_clear_dirty(cursor_now);

    uint8_t start = (pos_arg == 0xFF) ? cursor_now : (pos_arg & 0x7F);

    uint8_t written = 0;
    for (uint8_t i = 0; i < count_arg && i < sizeof(request_view->payload); ++i) {
        uint8_t c = request_view->payload[i]; // Daten starten nun bei Index 0
        if (c < 32 || c == 0x7F) continue; 
        
        vram_write(start + i, c);
        written++;
    }

    vram_view->cursor_pos = start + written;
    if (vram_view->cursor_pos > 127) vram_view->cursor_pos = 127;

    DBG_LOG("engine", "WRITE_BUF executed: Pos=0x%02X, Count=%u, Written=%u, NewCursor=%u", pos_arg, count_arg, written, vram_view->cursor_pos);

    if (vram_view->display_refresh_mode == 0x01) {
        vram_flush_to_hardware();
    }
}

static void handle_opcode_clear() {
    uint8_t fill_char = request_view->len > 0 ? request_view->payload[0] : ' ';
    uint32_t updated_count = 0;

    for (uint8_t i = 0; i < 128u; ++i) {
        if (vram_write(i, fill_char)) {
            updated_count++;
        }
    }
    vram_view->cursor_pos = 0u;

    DBG_DBG("engine", "CLEAR executed: char=0x%02X, count=%u", fill_char, updated_count);

    if (vram_view->display_refresh_mode == 0x01) {
        vram_flush_to_hardware();
    }
}

static void handle_opcode_read_buf() {
    if (!request_view || !vram_view || !response_view) return;

    uint8_t pos_arg = request_view->request_id; // Pos is now in request_id
    uint8_t count = request_view->len;       // Count is now in len
    if (count > 16) count = 16;

    uint8_t start = (pos_arg == 0xFF) ? vram_view->cursor_pos : (pos_arg & 0x7F);
    
    uint8_t actual_read = 0;
    if (start < 128u) {
        actual_read = (start + count > 128u) ? (128u - start) : count;
        for (uint8_t i = 0; i < actual_read; ++i) {
            response_view->payload[i] = vram_read(start + i);
        }
    }
    response_view->len = actual_read;
    DBG_LOG("engine", "READ_BUF executed: Pos=0x%02X, Count=%u, ActualRead=%u", pos_arg, count, actual_read);
}

static void handle_opcode_set_cursor() {
    if (!request_view || !vram_view) return;

    if (request_view->len < 1) return;

    // Altes Cursor-Zeichen auf dem Display löschen (mit dem echten VRAM-Inhalt überschreiben)
    uint8_t old_pos = vram_view->cursor_pos;
    if (old_pos > 127) {
        old_pos = 127;
        vram_view->cursor_pos = 127;
    }
    uint8_t old_char = vram_view->display_segment[old_pos] & 0x7F;
    write_to_display(old_pos, old_char);
    
    // For SET_CURSOR, the position is in the first byte of the payload
    vram_view->cursor_pos = request_view->payload[0] & 0x7F; 
    DBG_LOG("engine", "SET_CURSOR executed: Pos set to %u", vram_view->cursor_pos);
}

static void handle_opcode_set_cursor_char() {
    if (!request_view || !vram_view) return;

    if (request_view->len < 1) return;
    vram_view->cursor_char = request_view->payload[0];
    DBG_LOG("engine", "SET_CURSOR_CHAR executed: Char set to 0x%02X", vram_view->cursor_char);

    // Sofort-Update des Displays, falls der Cursor gerade in der Blink-Phase sichtbar ist
    if (vram_view->cursor_visible && vram_view->cursor_blink_flag) {
        write_to_display(vram_view->cursor_pos, vram_view->cursor_char);
    }
}

static void handle_opcode_set_blink_freq() {
    if (!request_view || !vram_view) return;

    if (request_view->len < 1) return;
    vram_view->cursor_blink_freq_10ms = request_view->payload[0];
    DBG_LOG("engine", "SET_BLINK_FREQ executed: Freq set to %u * 10ms", vram_view->cursor_blink_freq_10ms);
}

static void handle_opcode_set_cursor_visible() {
    if (!request_view || !vram_view) return;

    if (request_view->len < 1) return;
    vram_view->cursor_visible = request_view->payload[0];
    if (vram_view->cursor_visible == 0) {
        // Bei Deaktivierung sofort das ursprüngliche Zeichen wiederherstellen
        uint8_t pos = vram_view->cursor_pos;
        if (pos > 127) {
            pos = 127;
            vram_view->cursor_pos = 127;
        }
        write_to_display(pos, vram_view->display_segment[pos] & 0x7F);
    }
    DBG_LOG("engine", "SET_CURSOR_VISIBLE executed: Visibility set to %u", vram_view->cursor_visible);
}

static void handle_opcode_set_refresh_mode() {
    if (!request_view || !vram_view) return;

    if (request_view->len < 1) return;
    vram_view->display_refresh_mode = request_view->payload[0];
    DBG_LOG("engine", "SET_REFRESH_MODE executed: Mode set to %s", vram_view->display_refresh_mode ? "AUTO" : "MANUAL");
}

static void handle_opcode_ping() {
    if (!response_view) return;
    response_view->len = 1;
    response_view->payload[0] = PROTOCOL_STATUS_PONG; // 0x03
}

static void handle_opcode_echo() {
    if (!request_view || !response_view) return;
    uint8_t copy_len = (request_view->len > 16) ? 16 : request_view->len;
    response_view->len = copy_len;
    memcpy(response_view->payload, request_view->payload, copy_len);
}

static void process_request() {
    uint8_t opcode = request_view->opcode;
    uint8_t req_id = request_view->request_id;
    DBG_DBG("engine", "EXECUTE: ID %u, Opcode 0x%02X (%s)", (unsigned)req_id, opcode, debug_opcode_name(opcode));

    // Spezialfall Reset: Beendet die Verarbeitung sofort, da setup() alles neu initialisiert
    if (opcode == W32DL1414_OPCODE_RESET) {
        handle_opcode_reset(); // setup() resets the state machine
        return;
    }

    // 1. Response initialisieren (bevor Handler Daten schreiben)
    response_reset();
    response_view->opcode = opcode;
    response_view->request_id = req_id;

    // 2. Logik ausführen und Antwort-Payload befüllen
    switch(opcode) {
        case W32DL1414_OPCODE_PING:
            handle_opcode_ping();
            break;
        case W32DL1414_OPCODE_READ_BUF:
            handle_opcode_read_buf();
            break;
        case W32DL1414_OPCODE_FLUSH:
            handle_opcode_flush();
            handle_opcode_echo();
            break;

        case W32DL1414_OPCODE_WRITE_BUF:
            handle_opcode_write_buf();
            handle_opcode_echo();
            break;

        case W32DL1414_OPCODE_CLEAR:
            handle_opcode_clear();
            handle_opcode_echo();
            break;

        case W32DL1414_OPCODE_SET_CURSOR:
            handle_opcode_set_cursor();
            handle_opcode_echo();
            break;

        case W32DL1414_OPCODE_SET_CURSOR_CHAR:
            handle_opcode_set_cursor_char();
            handle_opcode_echo();
            break;

        case W32DL1414_OPCODE_SET_BLINK_FREQ:
            handle_opcode_set_blink_freq();
            handle_opcode_echo();
            break;

        case W32DL1414_OPCODE_SET_CURSOR_VISIBLE:
            handle_opcode_set_cursor_visible();
            handle_opcode_echo();
            break;

        case W32DL1414_OPCODE_SET_REFRESH_MODE:
            handle_opcode_set_refresh_mode();
            handle_opcode_echo();
            break;

        default:
            handle_opcode_echo();
            break;
    }

    response_view->state = RESPONSE_COMMITTED;
    request_reset();

    DBG_LOG("engine", "Request handling complete");
    engine_view->status = ENGINE_IDLE;
}

static void update_cursor_blinking() {
    if (vram_view->cursor_visible == 0x00) return;

    static unsigned long last_blink_toggle = millis();
    const unsigned long now = millis();

    if ((now - last_blink_toggle) >= vram_view->cursor_blink_freq_10ms * 10u) {
        last_blink_toggle = now;
        vram_view->cursor_blink_flag ^= 0x01;
        
        if (vram_view->cursor_pos > 127) {
            vram_view->cursor_pos = 127;
        }
        uint8_t vram_char = vram_view->display_segment[vram_view->cursor_pos] & 0x7F;
        uint8_t target_char = vram_view->cursor_blink_flag ? vram_view->cursor_char : vram_char;
        write_to_display(vram_view->cursor_pos, target_char);
    }
}



void engine_tick()
{
    if (!request_view || !vram_view || !response_view || !engine_view) return;

    // Wir verarbeiten den Request jetzt ATOMAR. 
    // Sobald CONSUMED erkannt wird, führen wir process_request im selben Durchlauf aus.
    if (request_view->state == REQUEST_CONSUMED) {
        engine_view->status = ENGINE_BUSY;
        response_view->state = RESPONSE_BUILDING;
        request_view->state = REQUEST_PROCESSED;
        process_request();
    }
    if (vram_view->display_refresh_mode == W32DL1414_REFRESH_MODE_AUTO) {
        vram_flush_to_hardware();
    }
    update_cursor_blinking();
}