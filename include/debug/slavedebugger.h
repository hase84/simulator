#pragma once

#include "isimtracesink.h"
#include "simcore.h"
#include "uistate.h"

struct LogEntry;

#include <cstddef>
#include <cstdint>
#include <string>
#include <mutex>
#include <vector>
#include <functional>

class SlaveDebugger final : public ISimTraceSink {
public:
    SlaveDebugger();
    ~SlaveDebugger();

    void set_slave_ram(const void* ram, size_t size);
    void set_slave_running(bool running);
    void set_slave_paused(bool paused) { slave_paused_ = paused; }

    void set_timing_snapshot(const SimCore::TimingSnapshot& snapshot);

    void begin_tick_logs();
    void push_log_line(const char* line);

    UiTickFrame last_frame() const;
    std::vector<UiTickFrame> drain_frames();

    void on_tick_begin(uint64_t tick) override;
    void on_step(uint64_t tick) override;
    void on_tick_end(uint64_t tick) override;

    void set_ignored_segment(const std::string& segment_name, bool ignore);
    void set_ignored_register(const std::string& segment_name, const std::string& reg_name, bool ignore);
    void set_pause_on_next_change(bool pause);
    bool get_pause_on_next_change() const;

    std::vector<UiRamChangeEntry> get_ram_changes() const;
    void clear_ram_changes();

    void set_on_pause_request(std::function<void()> cb) { on_pause_request_ = cb; }

private:
    struct Entry {
        const char* segment = "";
        const char* reg = "";
        const char* type = "";
        std::size_t address = 0;
        std::size_t size = 0;
    };

    const uint8_t* ram_ = nullptr;
    size_t ram_size_ = 0;
    bool slave_running_ = false;
    bool slave_paused_ = false;

    uint32_t target_clock_hz_ = 0;
    double host_clock_hz_ = 0.0;
    double slave_actual_hz_ = 0.0;
    double delay_ratio_ = 1.0;
    double sim_tick_hz_ = 0.0;
    double ms_ratio_ = 1.0;

    bool first_frame_ = true;
    uint64_t current_tick_ = 0;
    uint32_t step_count_ = 0;

    std::vector<uint8_t> last_ram_;
    std::vector<Entry> entries_;

    mutable UiTickFrame frame_;
    mutable std::mutex frame_mutex_;
    std::vector<UiLogEntry> tick_logs_;
    std::vector<UiRamChangeEntry> ram_changes_;
    std::vector<UiTickFrame> queued_frames_;
    std::vector<std::string> ignored_segments_;
    std::vector<std::string> ignored_registers_;
    bool pause_on_next_change_ = false;
    std::function<void()> on_pause_request_;

    uint32_t last_processed_seq_ = 0;
    bool has_processed_any_ = false;
    void handle_log_hook(const LogEntry& e);
    void process_single_log_and_snapshot(const UiLogEntry& entry);

    void ensure_entries();
    void snapshot_ram();
    bool entry_changed(const Entry& e) const;
    std::string format_value(const Entry& e) const;
    void process_current_state(uint64_t tick);
};