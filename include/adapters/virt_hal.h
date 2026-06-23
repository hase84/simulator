#pragma once

#include <cstddef>
#include <cstdint>

#include "simdisplay.h"

#ifdef __cplusplus
extern "C" {
#endif

// virt_hal.h
void virt_hal_set_display_instance(SimDisplay* display);
uint8_t read_dip_switches(void);
void write_to_display(uint8_t position, uint8_t ascii);
void virt_hal_set_dip_switches(uint8_t value);

#ifdef __cplusplus
}
#endif