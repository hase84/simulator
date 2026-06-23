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