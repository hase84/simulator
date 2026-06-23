#include "slave_runtime.h"
#include "firmware.h"
#include "transport.h"

#include "debug_io.h"
#include "debug_macros.h"
#include "ram.h"

uint64_t g_simulated_time_ms = 0;

void slave_runtime_init() {
    debug_log_set_component("slave");
    DBG_LOG("init", "Slave runtime starting");
    g_simulated_time_ms = 0;
    setup();
}

void slave_step_once() {
    // absichtlich kein per-step logging:
    // sonst 8000 logeinträge pro tick bei 8 MHz / 1 kHz tickrate
    loop();           // Die Firmware-Loop kümmert sich um das Ticking des Transport-Layers und die Engine-Logik
}

void slave_idle() {
    // optional leer
}