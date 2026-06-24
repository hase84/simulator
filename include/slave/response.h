#pragma once

#include <stdint.h>

void response_reset();
void response_layer_init();
bool response_flush(uint8_t* output_len, uint8_t* output_buf);
void set_response_state(uint8_t new_state);