#pragma once

#include <stdint.h>

void request_layer_init(void);
void request_reset();
bool request_consume(uint8_t input_len, const uint8_t* input_buf);
void set_request_state(uint8_t new_state);
