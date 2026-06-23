// transport.h
#pragma once
#include <stdint.h>
#include <stdbool.h>

#include "views.h" // Für w32dl1414_transport_view_t

void transport_layer_init(void);
void transport_tick(void);

bool transport_write(uint8_t input_len, const uint8_t* input_buf);
bool transport_read(uint8_t* output_buf, uint8_t* output_len);

void transport_request_handler(uint8_t input_len, const uint8_t* input_buf, uint8_t* output_len, uint8_t* output_buf);
extern w32dl1414_transport_view_t* transport_view; // Extern deklarieren, da es in transport.cpp definiert ist