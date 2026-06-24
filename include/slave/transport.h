// transport.h
#pragma once
#include <stdint.h>
#include <stdbool.h>

#include "views.h" // Für w32dl1414_transport_view_t

void transport_layer_init(void);
void transport_tick(void);

bool transport_write(uint8_t input_len, const uint8_t* input_buf);
bool transport_read(uint8_t* output_buf, uint8_t* output_len);

// transport_request_handler has been removed and inlined into transport_write/read.
extern w32dl1414_transport_view_t* transport_view; // Extern deklarieren, da es in transport.cpp definiert ist

// --- Neue VHIL-Schnittstellen ---
void transport_handle_pin_change(bool sda, bool scl);
bool transport_get_sda_drive(void);

typedef struct {
    uint8_t usisr;      // USI Status Register
    uint8_t usicr;      // USI Control Register
    uint8_t usidr;      // USI Data Register
    bool sda_input;     // sda state from previous step
    bool scl_input;     // scl state from previous step
} usi_hw_regs_t;