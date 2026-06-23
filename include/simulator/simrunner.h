#pragma once

#include "simcore.h"
#include "simdisplay.h"

#include <atomic>

class FtxuiDashboard;
class SlaveDebugger;

class SimRunner {
public:
    struct Config {
        uint32_t slave_clock_khz = 8'000u;
        uint32_t clock_hz = 0u;
        uint32_t tick_hz = 1'000u;
        uint32_t slave_step_budget = 0u;
        bool enable_slave_thread = true;
        uint8_t initial_dip_switches = 0x00;
    };

    SimRunner();
    explicit SimRunner(const Config& cfg);

    int run();

private:
    bool init();
    void stop();

    Config cfg_{};
    SimCore sim_;
    SimDisplay display_obj_;
    SlaveDebugger* debugger_ = nullptr;
    FtxuiDashboard* dashboard_ = nullptr;
    std::atomic<bool> stop_requested_{false};
};
