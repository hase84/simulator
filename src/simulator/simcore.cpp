#include "simcore.h"

#include "isimtracesink.h"
#include "debug_macros.h"
#include "ram.h"
#include "slave_runtime.h"
#include "transport.h"

#include <chrono>
#include <algorithm>
#include <thread>
#include <atomic>
#include <cstdio>

extern uint64_t g_simulated_time_ms;

static SimCore* g_active_simcore = nullptr;

extern "C" void sim_run_steps(uint32_t count) {
    if (g_active_simcore) {
        for (uint32_t i = 0; i < count; ++i) {
            g_active_simcore->step();
        }
    }
}

extern "C" bool sim_is_paused(void) {
    return g_active_simcore ? g_active_simcore->is_paused() : false;
}

extern "C" void sim_set_paused(bool paused) {
    if (g_active_simcore) {
        g_active_simcore->set_paused(paused);
    }
}

extern "C" uint32_t sim_get_clock_khz(void) {
    return g_active_simcore ? g_active_simcore->slave_clock_khz() : 8000;
}

SimCore::SimCore() : cfg_{} {}
SimCore::SimCore(Config cfg) : cfg_(cfg) {}
SimCore::~SimCore() {
    stop();
    if (g_active_simcore == this) {
        g_active_simcore = nullptr;
    }
}

void SimCore::set_trace_sink(ISimTraceSink* sink) { trace_ = sink; }

bool SimCore::init() {
    g_active_simcore = this;
    if (cfg_.clock_hz == 0u) {
        cfg_.clock_hz = cfg_.slave_clock_khz * 1000u;
    } else if (cfg_.slave_clock_khz == 0u) {
        cfg_.slave_clock_khz = cfg_.clock_hz / 1000u;
    }

    timing_snapshot_.slave_clock_khz = cfg_.slave_clock_khz;
    timing_snapshot_.delay_ratio = 1.0;

    DBG_LOG("simcore", "Init: %u kHz clock, %u Hz ticks, budget=%u",
            cfg_.slave_clock_khz, cfg_.tick_hz, cfg_.slave_step_budget);

    if (cfg_.tick_hz == 0u) cfg_.tick_hz = 1u;
    if (cfg_.slave_step_budget == 0u) {
        cfg_.slave_step_budget = cfg_.clock_hz / cfg_.tick_hz;
        if (cfg_.slave_step_budget == 0u) cfg_.slave_step_budget = 1u;
    }

    slave_runtime_init();

    slave_ram_ = static_cast<const void*>(w32dl1414_ram);
    slave_ram_size_ = W32DL1414_TOTAL_RAM_SIZE;

    initialized_ = (slave_ram_ != nullptr && slave_ram_size_ > 0u);
    if (!initialized_) {
        DBG_ERR("simcore", "Init failed: No slave RAM allocated");
        return false;
    }

    DBG_LOG("simcore", "Core initialized successfully");
    return true;
}

void SimCore::start() {
    if (!initialized_) return;
    bool expected = false;
    if (!running_.compare_exchange_strong(expected, true)) return;
    if (cfg_.enable_slave_thread) slave_thread_ = std::thread(&SimCore::slave_loop, this);
}

void SimCore::stop() {
    if (running_.exchange(false) && slave_thread_.joinable()) slave_thread_.join();
}

void SimCore::run(uint32_t ticks) {
    if (!initialized_) return;
    for (uint32_t i = 0; i < ticks; ++i) {
        tick_once();
        ++current_tick_;
        g_simulated_time_ms = current_tick_;
    }
}

void SimCore::tick_once() {
    if (!initialized_) return;
    if (trace_) trace_->on_tick_begin(current_tick_);
    for (uint32_t i = 0; i < cfg_.slave_step_budget; ++i) {
        step();
        if (trace_) trace_->on_step(current_tick_);
        if (paused_.load()) {
            break;
        }
    }
    if (trace_) trace_->on_tick_end(current_tick_);
}

void SimCore::step() {
    if (!initialized_) return;

    extern std::atomic<bool> g_master_sda;
    extern std::atomic<bool> g_master_scl;

    bool sda_bus = g_master_sda.load() && transport_get_sda_drive();
    bool scl_bus = g_master_scl.load();

    // Removed verbose STEP printf to prevent standard output flooding and extreme performance slowdown.

    transport_handle_pin_change(sda_bus, scl_bus);

    slave_step_once();
    ++steps_executed_;
}

void SimCore::set_clock_hz(uint32_t hz) {
    cfg_.clock_hz = hz;
    if (hz >= 1000u) cfg_.slave_clock_khz = hz / 1000u;
    timing_snapshot_.slave_clock_khz = cfg_.slave_clock_khz;
}
void SimCore::set_tick_hz(uint32_t hz) { cfg_.tick_hz = hz; }
void SimCore::set_slave_clock_khz(uint32_t khz) {
    cfg_.slave_clock_khz = khz;
    cfg_.clock_hz = khz * 1000u;
    timing_snapshot_.slave_clock_khz = cfg_.slave_clock_khz;
}
void SimCore::set_slave_step_budget(uint32_t n) { cfg_.slave_step_budget = n ? n : 1u; }
void SimCore::set_timing_snapshot(const TimingSnapshot& snapshot) {
    timing_snapshot_ = snapshot;
    if (snapshot.slave_clock_khz != 0u) {
        cfg_.slave_clock_khz = snapshot.slave_clock_khz;
        cfg_.clock_hz = snapshot.slave_clock_khz * 1000u;
    }
}

void SimCore::update_timing_snapshot(uint64_t previous_steps, uint64_t current_steps, double elapsed_seconds) {
    if (elapsed_seconds <= 0.0) return;

    const uint64_t delta_steps = current_steps - previous_steps;
    const double host_steps_per_sec = static_cast<double>(delta_steps) / elapsed_seconds;
    const double target_steps_per_sec = static_cast<double>(cfg_.slave_clock_khz) * 1000.0;
    const double delay_ratio = target_steps_per_sec > 0.0
        ? target_steps_per_sec / std::max(host_steps_per_sec, 1.0)
        : 1.0;

    timing_snapshot_.slave_clock_khz = cfg_.slave_clock_khz;
    timing_snapshot_.host_clock_hz = host_steps_per_sec;
    timing_snapshot_.slave_actual_hz = host_steps_per_sec;
    timing_snapshot_.delay_ratio = delay_ratio;
}

uint32_t SimCore::slave_clock_khz() const { return cfg_.slave_clock_khz; }
const void* SimCore::slave_ram() const { return slave_ram_; }
size_t SimCore::slave_ram_size() const { return slave_ram_size_; }
bool SimCore::is_initialized() const { return initialized_; }
uint64_t SimCore::current_tick() const { return current_tick_; }
uint64_t SimCore::steps_executed() const { return steps_executed_; }
SimCore::TimingSnapshot SimCore::timing_snapshot() const { return timing_snapshot_; }

bool SimCore::get_sda_pin() const {
    extern std::atomic<bool> g_master_sda;
    return g_master_sda.load() && transport_get_sda_drive();
}

bool SimCore::get_scl_pin() const {
    extern std::atomic<bool> g_master_scl;
    return g_master_scl.load();
}

static std::atomic<bool> g_slave_loop_stepping{false};

extern "C" bool sim_is_stepping(void) {
    return g_slave_loop_stepping.load();
}

void SimCore::slave_loop() {
    using namespace std::chrono;
    auto next_tick_time = steady_clock::now();
    const auto tick_duration = microseconds(1000000u / cfg_.tick_hz);

    auto perf_start_time = next_tick_time;
    uint64_t perf_start_tick = current_tick_;

    while (running_.load()) {
        g_slave_loop_stepping.store(true);
        if (paused_.load()) {
            g_slave_loop_stepping.store(false);
            if (step_requested_.exchange(false)) {
                g_slave_loop_stepping.store(true);
                // Im Pausenmodus führen wir bei F10 nur einen einzelnen 
                // Zyklus (Step) aus, keinen ganzen Millisekunden-Tick.
                if (trace_) trace_->on_tick_begin(current_tick_);
                step();
                if (trace_) {
                    trace_->on_step(current_tick_);
                    trace_->on_tick_end(current_tick_);
                }
                g_slave_loop_stepping.store(false);
                next_tick_time = std::chrono::steady_clock::now();
            }
            std::this_thread::sleep_for(10ms);
            continue;
        }

        tick_once();
        g_slave_loop_stepping.store(false);
        ++current_tick_;
        g_simulated_time_ms = current_tick_;

        // Performance-Messung: Logge die reale Dauer von 1000 simulierten ms
        if (current_tick_ > perf_start_tick && (current_tick_ - perf_start_tick) % 1000 == 0) {
            auto now = steady_clock::now();
            auto elapsed_us = duration_cast<microseconds>(now - perf_start_time).count();
            if (elapsed_us > 0) {
                timing_snapshot_.sim_tick_hz = 1000000.0 / (elapsed_us / 1000.0);
                timing_snapshot_.ms_ratio = 1000000.0 / elapsed_us;
            }
            perf_start_time = now;
            perf_start_tick = current_tick_;
        }

        auto now = steady_clock::now();
        next_tick_time += tick_duration;

        // Lag-Kompensation: Wenn wir mehr als 100 Ticks hinterherhinken,
        // setzen wir den Zeitplan auf 'jetzt' zurück. Das verhindert, dass der
        // Simulator nach einem UI-Ruckler versucht, die Zeit im Zeitraffer aufzuholen.
        if (now > next_tick_time + (tick_duration * 100)) {
            next_tick_time = now;
        }

        std::this_thread::sleep_until(next_tick_time);
    }
}