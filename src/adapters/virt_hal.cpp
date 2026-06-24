#include "virt_hal.h"
#include "simdisplay.h"
#include <cstdint>
#include <thread>
#include <chrono>

namespace {
    static uint8_t g_dip_switches = 0x00;
    // Ein statischer Zeiger auf das Display-Objekt des Simulators
    static SimDisplay* g_display = nullptr;
}

extern "C" {

void virt_hal_set_display_instance(SimDisplay* display) {
    g_display = display;
}

void virt_hal_set_dip_switches(uint8_t value) {
    g_dip_switches = value;
}

void write_to_display(uint8_t position, uint8_t ascii) {
    if (g_display) {
        g_display->write_digit_to_display(position, ascii);
    }
}

uint8_t read_dip_switches(void) {
    return g_dip_switches;
}

uint16_t sys_calc_free_ram_bytes(void) {
    return 512; // Simuliere einen ATtiny84 RAM-Stand
}

} // extern "C"