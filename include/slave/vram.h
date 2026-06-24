#pragma once

#include <stdint.h>
#include <stdbool.h>

void vram_init(void);
bool vram_write(uint8_t position, uint8_t ascii);
uint8_t vram_read(uint8_t position);
uint8_t vram_read_ascii(uint8_t position);
void vram_clear_dirty(uint8_t position);
void vram_set_dirty(uint8_t position);
void vram_flush_to_hardware(void);

uint8_t vram_normalize_ascii(uint8_t c);
uint8_t vram_calculate_mutation_length(uint8_t start_pos, const uint8_t* payload, uint8_t len);

uint8_t vram_scroll_step(uint8_t scroll_amount, uint8_t& current_idx, uint8_t budget);
void vram_scroll_finalize(uint8_t scroll_amount);

uint8_t vram_write_step(uint8_t& current_pos, uint8_t& current_offset, uint8_t total_count, const uint8_t* payload, uint8_t budget);
uint8_t vram_clear_step(uint8_t& current_idx, uint8_t fill_char, uint8_t budget);
uint8_t vram_flush_step(uint8_t& current_idx, uint8_t budget);
void vram_idle_flush_step(uint8_t budget);