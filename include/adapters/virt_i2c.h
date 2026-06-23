#pragma once

#include <cstddef>
#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

void virt_i2c_start(void); // Startet den I2C-Slave-Thread
void virt_i2c_stop(void);  // Stoppt den I2C-Slave-Thread

bool virt_i2c_write(const uint8_t* data, size_t len);
bool virt_i2c_read(uint8_t* data, size_t* len);
uint64_t virt_i2c_get_last_block_us(void);

#ifdef __cplusplus
}
#endif