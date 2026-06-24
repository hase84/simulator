#include "vram.h"
#include "ram.h"
#include "views.h"
#include "virt_hal.h"
#include "W32DL1414_prtcl.h" // Für W32DL1414_REFRESH_MODE_AUTO

w32dl1414_vram_view_t* vram_view = nullptr; // Single source of truth for the VRAM view

void vram_init(void) {
    vram_view = SEG_VIEW_PTR(w32dl1414_ram, VRAM, w32dl1414_vram_view_t);
    if (!vram_view) return;
    vram_view->display_refresh_mode = W32DL1414_REFRESH_MODE_AUTO; // Jetzt hier initialisieren

    for (uint8_t i = 0; i < 128u; ++i) {
        // Fülle mit Testzeichen A-Z und setze das Dirty-Bit (0x80)
        vram_view->display_segment[i] = (uint8_t)('A' + (i % 26)) | 0x80;
    }
}

bool vram_write(uint8_t position, uint8_t ascii) {
    if (!vram_view || position >= 128u) return false;
    
    uint8_t val = ascii & 0x7F;
    if (position == 127) {
        vram_view->end_of_display = 1;
    }
    if ((vram_view->display_segment[position] & 0x7F) != val) {
        vram_view->display_segment[position] = val | 0x80;
        return true;
    }
    return false;
}

uint8_t vram_read(uint8_t position) {
    if (!vram_view || position >= 128u) return 0;
    return vram_view->display_segment[position];
}

uint8_t vram_read_ascii(uint8_t position) {
    return vram_read(position) & 0x7F; // Nutzt vram_read, ist also sicher
}

void vram_clear_dirty(uint8_t position) {
    if (!vram_view || position >= 128u) return;
    vram_view->display_segment[position] &= 0x7F;
}

void vram_set_dirty(uint8_t position) {
    if (!vram_view || position >= 128u) return;
    vram_view->display_segment[position] |= 0x80;
}

void vram_flush_to_hardware(void) {
    if (!vram_view) return;
    for (uint8_t i = 0; i < 128u; ++i) {
        uint8_t raw = vram_view->display_segment[i];
        if (raw & 0x80) {
            write_to_display(i, raw & 0x7F); // WICHTIG: Maskieren!
            vram_view->display_segment[i] &= 0x7F;
        }
    }
}

uint8_t vram_normalize_ascii(uint8_t c) {
    if (c >= 'a' && c <= 'z') {
        return c - 32;
    }
    if (c < 0x20) {
        if (c == '\t' || c == '\n' || c == '\b' || c == '\r') {
            return c;
        }
        return ' ';
    }
    switch (c) {
        case '`':  return '\'';
        case '{':  return '[';
        case '|':  return '/';
        case '}':  return ']';
        case '~':  return '-';
        case 0x7F: return ' ';
        default:   break;
    }
    return c;
}

uint8_t vram_calculate_mutation_length(uint8_t start_pos, const uint8_t* payload, uint8_t len) {
    int current_pos = start_pos;
    for (uint8_t i = 0; i < len; ++i) {
        uint8_t c = payload[i];
        if (c == '\b') {
            if (current_pos > 0) {
                current_pos--;
            }
        } else if (c == '\t') {
            current_pos = ((current_pos + 4) / 4) * 4;
        } else if (c == '\n' || c == '\r') {
            current_pos = ((current_pos + 16) / 16) * 16;
        } else {
            current_pos++;
        }
    }
    if (current_pos >= start_pos) {
        int diff = current_pos - start_pos;
        if (diff > 128) diff = 128;
        return (uint8_t)diff;
    }
    return 0;
}

uint8_t vram_scroll_step(uint8_t scroll_amount, uint8_t& current_idx, uint8_t budget) {
    uint8_t copied = 0;
    if (!vram_view) return 0;
    while (current_idx < 128 - scroll_amount && copied < budget) {
        uint8_t src_pos = current_idx + scroll_amount;
        vram_view->display_segment[current_idx] = vram_view->display_segment[src_pos] | 0x80;
        current_idx++;
        copied++;
    }
    return copied;
}

void vram_scroll_finalize(uint8_t scroll_amount) {
    if (!vram_view) return;
    for (uint8_t i = 128 - scroll_amount; i < 128; ++i) {
        vram_view->display_segment[i] = ' ' | 0x80;
    }
    vram_view->end_of_display = 0;
}

uint8_t vram_write_step(uint8_t& current_pos, uint8_t& current_offset, uint8_t total_count, const uint8_t* payload, uint8_t budget) {
    uint8_t written = 0;
    while (current_offset < total_count && written < budget) {
        uint8_t c = payload[current_offset];
        if (c == '\b') {
            if (current_pos > 0) {
                current_pos--;
                if (current_pos < 127 && vram_view) {
                    vram_view->end_of_display = 0;
                }
            }
            current_offset++;
        } else if (c == '\t') {
            uint8_t next_tab = ((current_pos + 4) / 4) * 4;
            if (next_tab > 128) next_tab = 128;
            
            if (current_pos < next_tab) {
                vram_write(current_pos, ' ');
                current_pos++;
                written++;
            } else {
                current_offset++;
            }
        } else if (c == '\n' || c == '\r') {
            uint8_t next_line = ((current_pos + 16) / 16) * 16;
            if (next_line > 128) next_line = 128;
            
            if (current_pos < next_line) {
                vram_write(current_pos, ' ');
                current_pos++;
                written++;
            } else {
                current_offset++;
            }
        } else {
            uint8_t norm_c = vram_normalize_ascii(c);
            if (current_pos < 128) {
                vram_write(current_pos, norm_c);
                current_pos++;
                written++;
            }
            current_offset++;
        }
    }
    return written;
}

uint8_t vram_clear_step(uint8_t& current_idx, uint8_t fill_char, uint8_t budget) {
    uint8_t cleared = 0;
    while (current_idx < 128 && cleared < budget) {
        vram_write(current_idx, fill_char);
        current_idx++;
        cleared++;
    }
    if (current_idx >= 128 && vram_view) {
        vram_view->end_of_display = 0;
    }
    return cleared;
}

uint8_t vram_flush_step(uint8_t& current_idx, uint8_t budget) {
    uint8_t flushed = 0;
    if (!vram_view) return 0;
    while (current_idx < 128 && flushed < budget) {
        uint8_t raw = vram_view->display_segment[current_idx];
        if (raw & 0x80) {
            write_to_display(current_idx, raw & 0x7F);
            vram_view->display_segment[current_idx] &= 0x7F;
            flushed++;
        }
        current_idx++;
    }
    return flushed;
}

void vram_idle_flush_step(uint8_t budget) {
    if (!vram_view) return;
    static uint8_t idle_flush_idx = 0;
    uint8_t checked = 0;
    while (checked < budget) {
        uint8_t raw = vram_view->display_segment[idle_flush_idx];
        if (raw & 0x80) {
            write_to_display(idle_flush_idx, raw & 0x7F);
            vram_view->display_segment[idle_flush_idx] &= 0x7F;
        }
        idle_flush_idx = (idle_flush_idx + 1) & 0x7F;
        checked++;
    }
}