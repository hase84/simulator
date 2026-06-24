#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct UiLogEntry {
    uint64_t seq = 0;
    uint64_t source_frame_index = 0;  // frame_index of the UiTickFrame that captured this log
    uint32_t tick = 0;
    uint32_t thread_id = 0;
    uint8_t level = 0;
    std::string file;
    uint32_t line = 0;
    std::string function;
    std::string component;
    std::string tag;
    std::string text;
};

struct UiRamChangeEntry {
    uint64_t tick;
    uint32_t address;
    std::string segment;
    std::string address_hex;
    std::string label;
    std::string old_value_hex;
    std::string new_value_hex;
    std::string old_value_dec;
    std::string new_value_dec;
    std::string old_value_txt;
    std::string new_value_txt;
    std::string meaning;
};

struct UiCell {
    std::string reg;
    std::string type;
    std::size_t addr = 0;
    std::size_t size = 0;
    std::string value;
    bool changed = false;
};

struct UiSegment {
    std::string name;
    std::vector<UiCell> cells;
};

struct UiTickFrame {
    uint64_t frame_index = 0;
    uint64_t tick = 0;
    uint64_t steps_executed = 0;
    uint32_t steps_in_tick = 0;
    bool slave_running = false;
    bool slave_paused = false;
    uint32_t slave_clock_khz = 0;
    uint32_t target_clock_hz = 0;
    double host_clock_hz = 0.0;
    double slave_actual_hz = 0.0;
    double delay_ratio = 1.0;
    uint8_t dip_switches = 0;
    bool sda_pin = false;
    bool scl_pin = false;
    double ui_fps = 0.0;
    double sim_tick_hz = 0.0;
    double ms_ratio = 1.0;
    std::string display_buffer;
    std::vector<UiSegment> segments;
    std::vector<UiLogEntry> logs;
    std::vector<UiRamChangeEntry> ram_changes;
};