#include <string.h>
#include <cstdio>

#include "engine.h"
#include "ram.h"
#include "request.h"
#include "response.h"
#include "debug_macros.h"
#include "debug_io.h"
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

static const uint8_t BUDGET = 4;

void set_engine_status(uint8_t new_status) {
    if (!engine_view) return;
    uint8_t old_status = engine_view->status;
    if (old_status == new_status) return;
    engine_view->status = new_status;

    char param_buf[256];
    std::snprintf(param_buf, sizeof(param_buf), " (Op: %s [0x%02X], ReqID: %u, Pos: %u, Len: %u, Progress: %u%%)",
                  debug_opcode_name(engine_view->opcode), engine_view->opcode, engine_view->req_id,
                  engine_view->mutation_pos, engine_view->mutation_len, engine_view->completion_percent);
    DBG_LOG("flow", "[STEP] Layer 2 (ENGINE): ENGINE_STATUS: %s -> %s%s",
            debug_engine_state_name(old_status), debug_engine_state_name(new_status), param_buf);
}

void engine_layer_init(void)
{
    engine_view = SEG_VIEW_PTR(w32dl1414_ram, ENGINE, w32dl1414_engine_view_t);
    request_view = SEG_VIEW_PTR(w32dl1414_ram, REQUEST, w32dl1414_request_view_t);
    response_view = SEG_VIEW_PTR(w32dl1414_ram, RESPONSE, w32dl1414_response_view_t);

    engine_view->current_index = 0;
    engine_view->budget = BUDGET;
    engine_view->completion_percent = 100;
    engine_view->opcode = 0;
    engine_view->req_id = 0;
    engine_view->mutation_len = 0;
    engine_view->mutation_pos = 0;
    engine_view->clear_char = ' ';
    set_engine_status(ENGINE_STATE_IDLE);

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
    vram_view->end_of_display = 0;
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

void engine_tick(void)
{
    if (!request_view || !vram_view || !response_view || !engine_view) return;

    if (engine_view->status == ENGINE_STATE_IDLE) {
        if (request_view->state == REQUEST_CONSUMED) {
            uint8_t opcode = request_view->opcode;
            uint8_t req_id = request_view->request_id;
            
            if (opcode == W32DL1414_OPCODE_RESET) {
                handle_opcode_reset();
                return;
            }

            // 1. Response initialisieren
            response_reset();
            response_view->opcode = opcode;
            response_view->request_id = req_id;

            // Check if mutating opcode:
            bool is_mutating = (opcode == W32DL1414_OPCODE_WRITE_BUF ||
                                opcode == W32DL1414_OPCODE_CLEAR ||
                                opcode == W32DL1414_OPCODE_FLUSH ||
                                opcode == W32DL1414_OPCODE_SCROLL);

            if (is_mutating) {
                engine_view->opcode = opcode;
                engine_view->req_id = req_id;
                engine_view->completion_percent = 0;
                engine_view->current_index = 0;
                set_request_state(REQUEST_PROCESSED);
                set_response_state(RESPONSE_BUILDING);

                // Pre-fill response with echo payload
                uint8_t copy_len = (request_view->len > 16) ? 16 : request_view->len;
                response_view->len = copy_len;
                memcpy(response_view->payload, request_view->payload, copy_len);

                if (opcode == W32DL1414_OPCODE_WRITE_BUF) {
                    uint8_t pos_arg = request_view->request_id; // Pos in request_id
                    uint8_t count_arg = request_view->len;       // Count in len

                    uint8_t cursor_now = vram_view->cursor_pos;
                    if (cursor_now > 127) {
                        cursor_now = 127;
                        vram_view->cursor_pos = 127;
                    }

                    // Temporary clean cursor: erase cursor char from display before mutating VRAM
                    uint8_t cursor_char_in_vram = vram_view->display_segment[cursor_now] & 0x7F;
                    write_to_display(cursor_now, cursor_char_in_vram);

                    uint8_t start = (pos_arg == 0xFF) ? cursor_now : (pos_arg & 0x7F);

                    uint8_t mutation_len = vram_calculate_mutation_length(start, request_view->payload, count_arg);

                    if (pos_arg == 0xFF && start == 127 && vram_view->end_of_display == 1) {
                        uint8_t scroll_amt = mutation_len > 0 ? mutation_len : 1;
                        if (scroll_amt > 127) {
                            scroll_amt = 127;
                        }
                        engine_view->mutation_len = scroll_amt;
                        engine_view->current_index = 0;
                        engine_view->mutation_pos = 127 - scroll_amt + 1;
                        set_engine_status(ENGINE_STATE_SCROLLING);
                        DBG_LOG("engine", "WRITE_BUF: cursor at 127 and display full. scroll needed. amount=%u", scroll_amt);
                    }
                    else if (start + mutation_len > 128) {
                        uint8_t scroll_amt = (start + mutation_len) - 128;
                        if (scroll_amt > start) {
                            scroll_amt = start;
                        }
                        engine_view->mutation_len = scroll_amt;
                        engine_view->current_index = 0;
                        engine_view->mutation_pos = start - scroll_amt;
                        set_engine_status(ENGINE_STATE_SCROLLING);
                        DBG_LOG("engine", "WRITE_BUF: scroll needed. amount=%u", scroll_amt);
                    } else {
                        engine_view->mutation_len = count_arg;
                        engine_view->mutation_pos = start;
                        engine_view->current_index = 0;
                        set_engine_status(ENGINE_STATE_WRITING);
                        DBG_LOG("engine", "WRITE_BUF: no scroll. start=%u, count=%u, mutation_len=%u", start, count_arg, mutation_len);
                    }
                }
                else if (opcode == W32DL1414_OPCODE_SCROLL) {
                    uint8_t scroll_amt = request_view->len > 0 ? request_view->payload[0] : 1;
                    if (scroll_amt > 128) scroll_amt = 128;
                    engine_view->mutation_len = scroll_amt;
                    engine_view->current_index = 0;
                    set_engine_status(ENGINE_STATE_SCROLLING);
                    DBG_LOG("engine", "SCROLL started. amount=%u", scroll_amt);
                }
                else if (opcode == W32DL1414_OPCODE_CLEAR) {
                    engine_view->current_index = 0;
                    engine_view->clear_char = request_view->len > 0 ? request_view->payload[0] : ' ';
                    set_engine_status(ENGINE_STATE_CLEARING);
                    DBG_LOG("engine", "CLEAR started. char=0x%02X", engine_view->clear_char);
                }
                else if (opcode == W32DL1414_OPCODE_FLUSH) {
                    for (uint8_t i = 0; i < 128; ++i) {
                        vram_set_dirty(i);
                    }
                    engine_view->current_index = 0;
                    set_engine_status(ENGINE_STATE_FLUSHING);
                    DBG_LOG("engine", "FLUSH started");
                }
            } else {
                // Immediate (non-mutating) opcodes
                set_request_state(REQUEST_PROCESSED);
                set_response_state(RESPONSE_BUILDING);

                switch (opcode) {
                    case W32DL1414_OPCODE_PING:
                        handle_opcode_ping();
                        break;
                    case W32DL1414_OPCODE_READ_BUF:
                        handle_opcode_read_buf();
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

                set_response_state(RESPONSE_COMMITTED);
                request_reset();
                set_engine_status(ENGINE_STATE_IDLE);
                engine_view->completion_percent = 100;
                engine_view->current_index = 0;
                DBG_LOG("engine", "Immediate request complete");
            }
        } else if (vram_view->display_refresh_mode == W32DL1414_REFRESH_MODE_AUTO) {
            // Background idle auto-flush:
            vram_idle_flush_step(BUDGET);
        }
    }

    if (engine_view->status != ENGINE_STATE_IDLE) {
        engine_view->budget = BUDGET;

        switch (engine_view->status) {
            case ENGINE_STATE_SCROLLING: {
                uint8_t scroll_idx = engine_view->current_index;
                uint8_t copied = vram_scroll_step(engine_view->mutation_len, scroll_idx, BUDGET);
                engine_view->current_index = scroll_idx;
                
                uint8_t total_to_scroll = 128 - engine_view->mutation_len;
                engine_view->completion_percent = total_to_scroll > 0 ? (scroll_idx * 100) / total_to_scroll : 100;

                if (copied > 0) {
                    const char* op_name = (engine_view->opcode == W32DL1414_OPCODE_WRITE_BUF) ? "WRITE_BUF (Scroll)" : "SCROLL";
                    DBG_LOG("engine", "[STEP] Layer 2 (ENGINE): %s: %u/%u (%u%%)", 
                            op_name, scroll_idx, total_to_scroll, engine_view->completion_percent);
                }

                if (scroll_idx >= 128 - engine_view->mutation_len) {
                    vram_scroll_finalize(engine_view->mutation_len);

                    if (engine_view->opcode == W32DL1414_OPCODE_WRITE_BUF) {
                        set_engine_status(ENGINE_STATE_WRITING);
                        engine_view->current_index = 0;
                        engine_view->completion_percent = 0;
                    } else {
                        if (vram_view->display_refresh_mode == W32DL1414_REFRESH_MODE_AUTO) {
                            set_engine_status(ENGINE_STATE_FLUSHING);
                            engine_view->current_index = 0;
                            engine_view->completion_percent = 0;
                        } else {
                            set_response_state(RESPONSE_COMMITTED);
                            request_reset();
                            set_engine_status(ENGINE_STATE_IDLE);
                            engine_view->completion_percent = 100;
                            engine_view->current_index = 0;
                            DBG_LOG("engine", "dedicated scroll complete");
                        }
                    }
                }
                break;
            }

            case ENGINE_STATE_WRITING: {
                uint8_t write_pos = engine_view->mutation_pos;
                uint8_t write_offset = engine_view->current_index;
                uint8_t written = vram_write_step(write_pos, write_offset, engine_view->mutation_len, request_view->payload, BUDGET);
                engine_view->mutation_pos = write_pos;
                engine_view->current_index = write_offset;

                engine_view->completion_percent = engine_view->mutation_len > 0 ? (write_offset * 100) / engine_view->mutation_len : 100;

                if (written > 0) {
                    DBG_LOG("engine", "[STEP] Layer 2 (ENGINE): WRITE_BUF: %u/%u (%u%%)", 
                            write_offset, engine_view->mutation_len, engine_view->completion_percent);
                }

                if (write_offset >= engine_view->mutation_len) {
                    vram_view->cursor_pos = write_pos;
                    if (vram_view->cursor_pos > 127) vram_view->cursor_pos = 127;

                    if (vram_view->display_refresh_mode == W32DL1414_REFRESH_MODE_AUTO) {
                        set_engine_status(ENGINE_STATE_FLUSHING);
                        engine_view->current_index = 0;
                        engine_view->completion_percent = 0;
                    } else {
                        set_response_state(RESPONSE_COMMITTED);
                        request_reset();
                        set_engine_status(ENGINE_STATE_IDLE);
                        engine_view->completion_percent = 100;
                        engine_view->current_index = 0;
                        DBG_LOG("engine", "WRITE_BUF complete");
                    }
                }
                break;
            }

            case ENGINE_STATE_CLEARING: {
                uint8_t clear_idx = engine_view->current_index;
                uint8_t cleared = vram_clear_step(clear_idx, engine_view->clear_char, BUDGET);
                engine_view->current_index = clear_idx;

                engine_view->completion_percent = (clear_idx * 100) / 128;

                if (cleared > 0) {
                    DBG_LOG("engine", "[STEP] Layer 2 (ENGINE): CLEAR: %u/128 (%u%%)", 
                            clear_idx, engine_view->completion_percent);
                }

                if (clear_idx >= 128) {
                    vram_view->cursor_pos = 0;

                    if (vram_view->display_refresh_mode == W32DL1414_REFRESH_MODE_AUTO) {
                        set_engine_status(ENGINE_STATE_FLUSHING);
                        engine_view->current_index = 0;
                        engine_view->completion_percent = 0;
                    } else {
                        set_response_state(RESPONSE_COMMITTED);
                        request_reset();
                        set_engine_status(ENGINE_STATE_IDLE);
                        engine_view->completion_percent = 100;
                        engine_view->current_index = 0;
                        DBG_LOG("engine", "CLEAR complete");
                    }
                }
                break;
            }

            case ENGINE_STATE_FLUSHING: {
                uint8_t flush_idx = engine_view->current_index;
                vram_flush_step(flush_idx, BUDGET);
                engine_view->current_index = flush_idx;

                engine_view->completion_percent = (flush_idx * 100) / 128;

                DBG_LOG("engine", "[STEP] Layer 2 (ENGINE): FLUSH: %u/128 (%u%%)", 
                        flush_idx, engine_view->completion_percent);

                if (flush_idx >= 128) {
                    set_response_state(RESPONSE_COMMITTED);
                    request_reset();
                    set_engine_status(ENGINE_STATE_IDLE);
                    engine_view->completion_percent = 100;
                    engine_view->current_index = 0;
                    DBG_LOG("engine", "FLUSH complete");
                }
                break;
            }

            default:
                break;
        }
    }

    update_cursor_blinking();
}