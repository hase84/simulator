#pragma once

#include "simdisplay.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <thread>

struct ISimTraceSink;

class SimCore {
public:
    struct TimingSnapshot {
        uint32_t slave_clock_khz = 0;
        double host_clock_hz = 0.0;
        double slave_actual_hz = 0.0;
        double delay_ratio = 1.0;
        double sim_tick_hz = 0.0;
        double ms_ratio = 1.0;
    };

    struct Config {
        uint32_t slave_clock_khz = 8'000u;
        uint32_t clock_hz = 0u;
        uint32_t tick_hz = 1'000u;
        uint32_t slave_step_budget = 0u;
        bool enable_slave_thread = false;
    };

    SimCore();
    explicit SimCore(Config cfg);
    ~SimCore();

    void set_trace_sink(ISimTraceSink* sink);

    bool init();
    void start();
    void stop();
    void run(uint32_t ticks);
    
    void set_paused(bool paused) { paused_.store(paused); }
    bool is_paused() const { return paused_.load(); }
    void request_step() { step_requested_.store(true); }

    void tick_once();
    void step();

    void set_clock_hz(uint32_t hz);
    void set_tick_hz(uint32_t hz);
    void set_slave_clock_khz(uint32_t khz);
    void set_slave_step_budget(uint32_t n);
    void set_timing_snapshot(const TimingSnapshot& snapshot);
    void update_timing_snapshot(uint64_t previous_steps, uint64_t current_steps, double elapsed_seconds);

    uint32_t slave_clock_khz() const;
    const void* slave_ram() const;
    size_t slave_ram_size() const;
    bool is_initialized() const;

    uint64_t current_tick() const;
    uint64_t steps_executed() const;
    TimingSnapshot timing_snapshot() const;
    bool get_sda_pin() const;
    bool get_scl_pin() const;

private:
    void slave_loop();

    Config cfg_{};
    ISimTraceSink* trace_ = nullptr;

    const void* slave_ram_ = nullptr;
    size_t slave_ram_size_ = 0;
    bool initialized_ = false;

    std::atomic<bool> paused_{false};
    std::atomic<bool> step_requested_{false};
    std::atomic<bool> running_{false};
    std::thread slave_thread_{};

    uint64_t current_tick_ = 0;
    uint64_t steps_executed_ = 0;
    TimingSnapshot timing_snapshot_{};
};