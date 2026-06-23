#pragma once
#include <stdint.h>
#include <stdbool.h>

#include "memory_map.h"
#include "views.h"
#include "ram_util.h"

extern void* w32dl1414_ram;

void ram_init(void);
bool ram_read_u8(uint16_t address, uint8_t* out);
bool ram_write_u8(uint16_t address, uint8_t value);
bool ram_read_buf(uint16_t address, uint8_t* out, uint16_t len);
bool ram_write_buf(uint16_t address, const uint8_t* in, uint16_t len);