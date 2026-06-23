#include <cstddef>
#include <cstring>
#include <stdint.h>
#include <stdbool.h>

#include "buffer_io.h"
#include "memory_map.h"
#include "ram.h"

static uint8_t w32dl1414_ram_storage[W32DL1414_TOTAL_RAM_SIZE];

void* w32dl1414_ram = NULL;

void ram_init(void)
{
    if (w32dl1414_ram == NULL) {
        w32dl1414_ram = (void *)w32dl1414_ram_storage;
        memset(w32dl1414_ram, 0, W32DL1414_TOTAL_RAM_SIZE);
    }
}

bool ram_read_u8(uint16_t address, uint8_t* out)
{
    if (!out || address >= W32DL1414_TOTAL_RAM_SIZE) return false;
    *out = w32dl1414_ram_storage[address];
    return true;
}

bool ram_write_u8(uint16_t address, uint8_t value)
{
    if (address >= W32DL1414_TOTAL_RAM_SIZE) return false;
    w32dl1414_ram_storage[address] = value;
    return true;
}

bool ram_read_buf(uint16_t address, uint8_t* out, uint16_t len)
{
    buffer_writer_t writer;
    if (!out) return false;
    if (address >= W32DL1414_TOTAL_RAM_SIZE) return false;
    if ((uint32_t)address + (uint32_t)len > (uint32_t)W32DL1414_TOTAL_RAM_SIZE) return false;
    buffer_writer_init(&writer, out, len);
    buffer_writer_put_bytes(&writer, &w32dl1414_ram_storage[address], len);
    return true;
}

bool ram_write_buf(uint16_t address, const uint8_t* in, uint16_t len)
{
    buffer_reader_t reader;
    if (!in) return false;
    if (address >= W32DL1414_TOTAL_RAM_SIZE) return false;
    if ((uint32_t)address + (uint32_t)len > (uint32_t)W32DL1414_TOTAL_RAM_SIZE) return false;
    buffer_reader_init(&reader, in, len);
    for (uint16_t i = 0u; i < len; ++i) {
        ram_write_u8(address + i, buffer_reader_get_u8(&reader));
    }
    return true;
}