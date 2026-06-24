#include "slavedebugger.h"

#include "debug_io.h"
#include "labels.h"
#include "virt_hal.h"
#include "views.h"
#include "engine_states.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace {
static uint64_t g_frame_counter = 0;
static SlaveDebugger* g_active_debugger = nullptr;
}

SlaveDebugger::SlaveDebugger() {
    std::printf("  [DEBUGGER] SlaveDebugger constructed, setting hook!\n");
    std::fflush(stdout);
    g_active_debugger = this;
    g_debug_log_hook = [](const LogEntry& e) {
        if (g_active_debugger) {
            g_active_debugger->handle_log_hook(e);
        }
    };
}

SlaveDebugger::~SlaveDebugger() {
    if (g_active_debugger == this) {
        g_active_debugger = nullptr;
        g_debug_log_hook = nullptr;
    }
}

void SlaveDebugger::set_slave_ram(const void* ram, size_t size) {
    ram_ = static_cast<const uint8_t*>(ram);
    ram_size_ = size;
    last_ram_.clear();
    first_frame_ = true;

    if (ram_ && ram_size_ > 0) {
        ensure_entries();
        UiTickFrame initial_frame;
        initial_frame.frame_index = 0;
        initial_frame.tick = 0;
        initial_frame.slave_running = slave_running_;
        initial_frame.slave_paused = slave_paused_;
        initial_frame.slave_clock_khz = target_clock_hz_ / 1000u;
        initial_frame.target_clock_hz = target_clock_hz_;
        initial_frame.host_clock_hz = host_clock_hz_;
        initial_frame.slave_actual_hz = 0.0;
        initial_frame.delay_ratio = delay_ratio_;
        initial_frame.dip_switches = 0;
        initial_frame.sim_tick_hz = sim_tick_hz_;
        initial_frame.ms_ratio = ms_ratio_;

        std::string current_segment;
        UiSegment* active_segment = nullptr;
        for (const auto& e : entries_) {
            if (e.address + e.size > ram_size_) continue;
            if (current_segment != e.segment) {
                current_segment = e.segment;
                initial_frame.segments.push_back(UiSegment{current_segment, {}});
                active_segment = &initial_frame.segments.back();
            }
            if (!active_segment) continue;
            active_segment->cells.push_back(UiCell{e.reg, e.type, e.address, e.size, format_value(e), true});
        }

        std::lock_guard<std::mutex> lock(frame_mutex_);
        frame_ = std::move(initial_frame);
    }
}

void SlaveDebugger::set_slave_running(bool running) { slave_running_ = running; }
void SlaveDebugger::set_timing_snapshot(const SimCore::TimingSnapshot& snapshot) {
    target_clock_hz_ = snapshot.slave_clock_khz * 1000u;
    host_clock_hz_ = snapshot.host_clock_hz;
    delay_ratio_ = snapshot.delay_ratio;
    slave_actual_hz_ = snapshot.slave_actual_hz;
    sim_tick_hz_ = snapshot.sim_tick_hz;
    ms_ratio_ = snapshot.ms_ratio;
}
void SlaveDebugger::begin_tick_logs() { tick_logs_.clear(); }
void SlaveDebugger::push_log_line(const char* line) {
    if (!line) return;

    UiLogEntry entry{};
    entry.tick = current_tick_;
    entry.level = 1u;
    entry.component = "slave";
    entry.file = __FILE__;
    entry.tag = "ui";
    entry.function = "push_log_line";
    entry.text = line;
    tick_logs_.push_back(entry);
}
UiTickFrame SlaveDebugger::last_frame() const {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    UiTickFrame snapshot = frame_;
    frame_.logs.clear(); // Leere die Logs im Debugger, nachdem sie "ausgeliefert" wurden
    return snapshot;
}

std::vector<UiTickFrame> SlaveDebugger::drain_frames() {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    std::vector<UiTickFrame> drained = std::move(queued_frames_);
    queued_frames_.clear();
    frame_.logs.clear(); // Clear accumulated logs since they are now delivered via drained frames
    return drained;
}

void SlaveDebugger::on_tick_begin(uint64_t tick) {
    current_tick_ = tick;
    step_count_ = 0;
    tick_logs_.clear();
    debug_log_set_tick(static_cast<uint32_t>(tick & 0xFFFFFFFFu));
}

void SlaveDebugger::on_step(uint64_t tick) {
    ++step_count_;
    
    if (debug_log_count() > 0) {
        process_current_state(tick);
    }
    
    if (pause_on_next_change_ && ram_ && last_ram_.size() == ram_size_) {
        for (size_t i = 0; i < ram_size_; ++i) {
            if (ram_[i] != last_ram_[i]) {
                const Entry* found = nullptr;
                for (const auto& e : entries_) {
                    if (i >= e.address && i < (e.address + e.size)) {
                        found = &e;
                        break;
                    }
                }
                const char* seg_name = found ? found->segment : "RAW";
                const char* reg_label = found ? found->reg : "RAW";

                bool should_ignore = false;
                {
                    std::lock_guard<std::mutex> lock(frame_mutex_);
                    for (const auto& s : ignored_segments_) {
                        if (s == seg_name) { should_ignore = true; break; }
                    }
                    if (!should_ignore) {
                        std::string reg_key = std::string(seg_name) + "." + reg_label;
                        for (const auto& r : ignored_registers_) {
                            if (r == reg_key) { should_ignore = true; break; }
                        }
                    }
                }
                if (should_ignore) continue;

                {
                    std::lock_guard<std::mutex> lock(frame_mutex_);
                    slave_paused_ = true;
                    pause_on_next_change_ = false;
                    if (on_pause_request_) {
                        on_pause_request_();
                    }
                }
                break;
            }
        }
    }
}

void SlaveDebugger::on_tick_end(uint64_t tick) {
    process_current_state(tick);
}

void SlaveDebugger::process_current_state(uint64_t tick) {
    current_tick_ = tick;
    ensure_entries();

    LogEntry drained[256];
    while (true) {
        const uint16_t n = debug_log_drain(drained, 256u);
        if (n == 0u) break;
        for (uint16_t i = 0; i < n; ++i) {
            const LogEntry& e = drained[i];
            if (std::strcmp(e.tag, "step_once") == 0) continue;
            if (has_processed_any_ && e.seq <= last_processed_seq_) continue;

            UiLogEntry entry{};
            entry.seq = e.seq;
            entry.tick = e.tick;
            entry.thread_id = e.thread_id;
            entry.level = e.level;
            entry.component = e.component;
            entry.tag = e.tag;
            entry.text = e.text;
            entry.file = e.file;
            entry.line = e.line;
            entry.function = e.func;
            tick_logs_.push_back(entry);

            // Sicherheitscap: Verhindert bad_alloc bei Log-Spamming
            if (tick_logs_.size() > 1000) {
                break;
            }
        }
    }

    UiTickFrame next_frame;
    next_frame.frame_index = g_frame_counter++;
    next_frame.tick = tick;
    next_frame.steps_executed = 0;
    next_frame.steps_in_tick = step_count_;
    next_frame.slave_running = slave_running_;
    next_frame.slave_paused = slave_paused_;
    next_frame.slave_clock_khz = target_clock_hz_ / 1000u;
    next_frame.target_clock_hz = target_clock_hz_;
    next_frame.host_clock_hz = host_clock_hz_;
    next_frame.slave_actual_hz = slave_actual_hz_ > 0.0 ? slave_actual_hz_ : static_cast<double>(step_count_) * 1000.0;
    next_frame.delay_ratio = delay_ratio_;
    next_frame.dip_switches = read_dip_switches();
    next_frame.sim_tick_hz = sim_tick_hz_;
    next_frame.ms_ratio = ms_ratio_;
    std::vector<UiLogEntry> new_logs = std::move(tick_logs_);
    std::vector<UiRamChangeEntry> current_tick_changes;

    // --- RAM Observer / Flow Detection ---
    if (ram_ && !first_frame_ && last_ram_.size() == ram_size_) {
        for (size_t i = 0; i < ram_size_; ++i) {
            if (ram_[i] != last_ram_[i]) {
                // 1. Suche den passenden Eintrag (Register oder Buffer) für diese Adresse
                const Entry* found = nullptr;
                for (const auto& e : entries_) {
                    if (i >= e.address && i < (e.address + e.size)) {
                        found = &e;
                        break;
                    }
                }
                
                const char* seg_name = found ? found->segment : "RAW";
                const char* reg_label = found ? found->reg : "RAW";

                // 2. Filter-Logik: Prüfe Segment und Register
                bool should_ignore = false;
                {
                    std::lock_guard<std::mutex> lock(frame_mutex_);
                    for (const auto& s : ignored_segments_) {
                        if (s == seg_name) { should_ignore = true; break; }
                    }
                    if (!should_ignore) {
                        std::string reg_key = std::string(seg_name) + "." + reg_label;
                        for (const auto& r : ignored_registers_) {
                            if (r == reg_key) { should_ignore = true; break; }
                        }
                    }
                }
                if (should_ignore) continue;

                // Step-to-change Auswertung
                {
                    std::lock_guard<std::mutex> lock(frame_mutex_);
                    if (pause_on_next_change_) {
                        slave_paused_ = true;
                        pause_on_next_change_ = false;
                        if (on_pause_request_) {
                            on_pause_request_();
                        }
                    }
                }

                // Do not log individual byte changes of DISPLAY_SEGMENT or CURSOR_BLINK_FLAG in RAM Observer to avoid flooding
                if (found && (std::strcmp(found->reg, "DISPLAY_SEGMENT") == 0 || std::strcmp(found->reg, "CURSOR_BLINK_FLAG") == 0)) {
                    continue;
                }

                UiRamChangeEntry change;
                change.tick = tick;
                change.address = (uint32_t)i;
                change.segment = seg_name;
                char addr_buf[16];
                std::snprintf(addr_buf, sizeof(addr_buf), "0x%04X", (unsigned)i);
                change.address_hex = addr_buf;
                change.label = reg_label;
                char old_buf[8], new_buf[8];
                std::snprintf(old_buf, sizeof(old_buf), "0x%02X", last_ram_[i]);
                std::snprintf(new_buf, sizeof(new_buf), "0x%02X", ram_[i]);
                change.old_value_hex = old_buf;
                change.new_value_hex = new_buf;

                // Dezimal und Zeichen
                change.old_value_dec = std::to_string(last_ram_[i]);
                change.new_value_dec = std::to_string(ram_[i]);
                
                auto to_txt = [](uint8_t v) {
                    uint8_t c = v & 0x7F;
                    return (c >= 32 && c <= 126) ? std::string(1, (char)c) : ".";
                };
                change.old_value_txt = to_txt(last_ram_[i]);
                change.new_value_txt = to_txt(ram_[i]);

                // Bedeutung auflösen (Enums/Flags)
                auto resolve = [&](uint8_t v) -> std::string {
                    if (std::strcmp(reg_label, "OPCODE") == 0) return debug_opcode_name(v);
                    if (std::strcmp(seg_name, "REQUEST") == 0 && std::strcmp(reg_label, "STATE") == 0) return debug_request_state_name(v);
                    if (std::strcmp(seg_name, "RESPONSE") == 0 && std::strcmp(reg_label, "STATE") == 0) return debug_response_state_name(v);
                    if (std::strcmp(seg_name, "ENGINE") == 0 && std::strcmp(reg_label, "STATUS") == 0) return debug_engine_state_name(v);
                    if (std::strcmp(seg_name, "TRANSPORT") == 0 && std::strcmp(reg_label, "STATUS") == 0) {
                        std::string s = debug_transport_state_name(v);
                        if (v & 0x04) s += "|MAY_RD";
                        if (v & 0x08) s += "|MAY_WR";
                        return s;
                    }
                    return "";
                };

                std::string m_old = resolve(last_ram_[i]);
                std::string m_new = resolve(ram_[i]);
                if (!m_new.empty()) {
                    if (!m_old.empty() && m_old != m_new) change.meaning = m_old + " -> " + m_new;
                    else change.meaning = m_new;
                }

                current_tick_changes.push_back(change);
            }
        }
    }

    if (!ram_ || ram_size_ == 0) {
        {
            std::lock_guard<std::mutex> lock(frame_mutex_);
            std::vector<UiLogEntry> pending = std::move(frame_.logs);
            frame_ = std::move(next_frame);
            frame_.logs = std::move(pending);
            frame_.logs.insert(frame_.logs.end(), new_logs.begin(), new_logs.end());
            
            // Sicherheits-Cap für RAM-Änderungen, um bad_alloc zu verhindern
            if (ram_changes_.size() < 2000) {
                ram_changes_.insert(ram_changes_.end(), current_tick_changes.begin(), current_tick_changes.end());
            }

            // Enqueue frame for dashboard
            if (first_frame_ || !current_tick_changes.empty() || !new_logs.empty()) {
                UiTickFrame queued_f = frame_;
                queued_f.logs = new_logs;
                queued_f.ram_changes = current_tick_changes;
                queued_frames_.push_back(std::move(queued_f));
                if (queued_frames_.size() > 500) {
                    queued_frames_.erase(queued_frames_.begin());
                }
            }
        }
        snapshot_ram();
        return;
    }

    std::string current_segment;
    UiSegment* active_segment = nullptr;
    for (const auto& e : entries_) {
        if (e.address + e.size > ram_size_) continue;
        if (current_segment != e.segment) {
            current_segment = e.segment;
            next_frame.segments.push_back(UiSegment{current_segment, {}});
            active_segment = &next_frame.segments.back();
        }
        if (!active_segment) continue;
        active_segment->cells.push_back(UiCell{e.reg, e.type, e.address, e.size, format_value(e), entry_changed(e)});
    }

    next_frame.logs = new_logs;
    next_frame.ram_changes = current_tick_changes;

    {
        std::lock_guard<std::mutex> lock(frame_mutex_);

        // Enqueue frame for dashboard
        if (first_frame_ || !current_tick_changes.empty() || !new_logs.empty()) {
            queued_frames_.push_back(next_frame);
            if (queued_frames_.size() > 500) {
                queued_frames_.erase(queued_frames_.begin());
            }
        }

        std::vector<UiLogEntry> pending = std::move(frame_.logs);
        frame_ = std::move(next_frame);
        frame_.logs = std::move(pending);
        frame_.logs.insert(frame_.logs.end(), new_logs.begin(), new_logs.end());

        // Sicherheits-Cap für RAM-Änderungen, um bad_alloc zu verhindern
        if (ram_changes_.size() < 2000) {
            ram_changes_.insert(ram_changes_.end(), current_tick_changes.begin(), current_tick_changes.end());
        }
    }
    snapshot_ram();
}

void SlaveDebugger::set_ignored_segment(const std::string& segment_name, bool ignore) {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    auto it = std::find(ignored_segments_.begin(), ignored_segments_.end(), segment_name);
    if (ignore) {
        if (it == ignored_segments_.end()) {
            ignored_segments_.push_back(segment_name);
        }
    } else {
        if (it != ignored_segments_.end()) {
            ignored_segments_.erase(it);
        }
    }
}

void SlaveDebugger::set_ignored_register(const std::string& segment_name, const std::string& reg_name, bool ignore) {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    std::string key = segment_name + "." + reg_name;
    auto it = std::find(ignored_registers_.begin(), ignored_registers_.end(), key);
    if (ignore) {
        if (it == ignored_registers_.end()) {
            ignored_registers_.push_back(key);
        }
    } else {
        if (it != ignored_registers_.end()) {
            ignored_registers_.erase(it);
        }
    }
}

void SlaveDebugger::set_pause_on_next_change(bool pause) {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    pause_on_next_change_ = pause;
}

bool SlaveDebugger::get_pause_on_next_change() const {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    return pause_on_next_change_;
}

std::vector<UiRamChangeEntry> SlaveDebugger::get_ram_changes() const {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    return ram_changes_;
}

void SlaveDebugger::clear_ram_changes() {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    ram_changes_.clear();
}

void SlaveDebugger::ensure_entries() {
    if (!entries_.empty()) return;
    entries_.reserve(w32dl1414_map_by_name.size());
    for (const auto& kv : w32dl1414_map_by_name) {
        const auto& meta = kv.second;
        entries_.push_back(Entry{meta.segment, meta.reg, meta.type, meta.address, meta.size});
    }
    std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) {
        if (a.address != b.address) return a.address < b.address;
        return std::strcmp(a.reg, b.reg) < 0;
    });
}

void SlaveDebugger::snapshot_ram() {
    if (!ram_ || ram_size_ == 0) return;
    last_ram_.assign(ram_, ram_ + ram_size_);
    first_frame_ = false;
}

bool SlaveDebugger::entry_changed(const Entry& e) const {
    if (first_frame_) return true;
    if (last_ram_.size() != ram_size_) return true;
    if (e.address + e.size > ram_size_) return false;
    return std::memcmp(ram_ + e.address, last_ram_.data() + e.address, e.size) != 0;
}

std::string SlaveDebugger::format_value(const Entry& e) const {
    if (!ram_ || e.address + e.size > ram_size_) return "<n/a>";
    if (e.size == 1) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "0x%02X", static_cast<unsigned>(ram_[e.address]));
        return std::string(buf);
    }
    if (e.size == 2) {
        const uint16_t v = static_cast<uint16_t>(ram_[e.address]) |
                           (static_cast<uint16_t>(ram_[e.address + 1]) << 8);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "0x%04X", static_cast<unsigned>(v));
        return std::string(buf);
    }
    if (e.size == 4) {
        const uint32_t v = static_cast<uint32_t>(ram_[e.address]) |
                           (static_cast<uint32_t>(ram_[e.address + 1]) << 8) |
                           (static_cast<uint32_t>(ram_[e.address + 2]) << 16) |
                           (static_cast<uint32_t>(ram_[e.address + 3]) << 24);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(v));
        return std::string(buf);
    }
    std::ostringstream oss;
    for (std::size_t i = 0; i < e.size; ++i) {
        if (i) oss << ' ';
        char buf[8];
        std::snprintf(buf, sizeof(buf), "%02X", static_cast<unsigned>(ram_[e.address + i]));
        oss << buf;
    }
    return oss.str();
}

void SlaveDebugger::handle_log_hook(const LogEntry& e) {
    if (std::strcmp(e.tag, "step_once") == 0) return;

    UiLogEntry entry{};
    entry.seq = e.seq;
    entry.tick = e.tick;
    entry.thread_id = e.thread_id;
    entry.level = e.level;
    entry.component = e.component;
    entry.tag = e.tag;
    entry.text = e.text;
    entry.file = e.file;
    entry.line = e.line;
    entry.function = e.func;

    process_single_log_and_snapshot(entry);

    last_processed_seq_ = e.seq;
    has_processed_any_ = true;
}

void SlaveDebugger::process_single_log_and_snapshot(const UiLogEntry& entry) {
    ensure_entries();

    UiTickFrame next_frame;
    next_frame.frame_index = g_frame_counter++;
    next_frame.tick = entry.tick;
    next_frame.steps_executed = 0;
    next_frame.steps_in_tick = step_count_;
    next_frame.slave_running = slave_running_;
    next_frame.slave_paused = slave_paused_;
    next_frame.slave_clock_khz = target_clock_hz_ / 1000u;
    next_frame.target_clock_hz = target_clock_hz_;
    next_frame.host_clock_hz = host_clock_hz_;
    next_frame.slave_actual_hz = slave_actual_hz_ > 0.0 ? slave_actual_hz_ : static_cast<double>(step_count_) * 1000.0;
    next_frame.delay_ratio = delay_ratio_;
    next_frame.dip_switches = read_dip_switches();
    next_frame.sim_tick_hz = sim_tick_hz_;
    next_frame.ms_ratio = ms_ratio_;
    
    std::vector<UiLogEntry> new_logs;
    UiLogEntry log_copy = entry;
    log_copy.source_frame_index = next_frame.frame_index;
    new_logs.push_back(log_copy);

    std::vector<UiRamChangeEntry> current_tick_changes;

    if (ram_ && !first_frame_ && last_ram_.size() == ram_size_) {
        for (size_t i = 0; i < ram_size_; ++i) {
            if (ram_[i] != last_ram_[i]) {
                const Entry* found = nullptr;
                for (const auto& e : entries_) {
                    if (i >= e.address && i < (e.address + e.size)) {
                        found = &e;
                        break;
                    }
                }
                
                const char* seg_name = found ? found->segment : "RAW";
                const char* reg_label = found ? found->reg : "RAW";

                bool should_ignore = false;
                {
                    std::lock_guard<std::mutex> lock(frame_mutex_);
                    for (const auto& s : ignored_segments_) {
                        if (s == seg_name) { should_ignore = true; break; }
                    }
                    if (!should_ignore) {
                        std::string reg_key = std::string(seg_name) + "." + reg_label;
                        for (const auto& r : ignored_registers_) {
                            if (r == reg_key) { should_ignore = true; break; }
                        }
                    }
                }
                if (should_ignore) continue;

                {
                    std::lock_guard<std::mutex> lock(frame_mutex_);
                    if (pause_on_next_change_) {
                        slave_paused_ = true;
                        pause_on_next_change_ = false;
                        if (on_pause_request_) {
                            on_pause_request_();
                        }
                    }
                }

                if (found && (std::strcmp(found->reg, "DISPLAY_SEGMENT") == 0 || std::strcmp(found->reg, "CURSOR_BLINK_FLAG") == 0)) {
                    continue;
                }

                UiRamChangeEntry change;
                change.tick = entry.tick;
                change.address = (uint32_t)i;
                change.segment = seg_name;
                char addr_buf[16];
                std::snprintf(addr_buf, sizeof(addr_buf), "0x%04X", (unsigned)i);
                change.address_hex = addr_buf;
                change.label = reg_label;
                char old_buf[8], new_buf[8];
                std::snprintf(old_buf, sizeof(old_buf), "0x%02X", last_ram_[i]);
                std::snprintf(new_buf, sizeof(new_buf), "0x%02X", ram_[i]);
                change.old_value_hex = old_buf;
                change.new_value_hex = new_buf;

                change.old_value_dec = std::to_string(last_ram_[i]);
                change.new_value_dec = std::to_string(ram_[i]);
                
                auto to_txt = [](uint8_t v) {
                    uint8_t c = v & 0x7F;
                    return (c >= 32 && c <= 126) ? std::string(1, (char)c) : ".";
                };
                change.old_value_txt = to_txt(last_ram_[i]);
                change.new_value_txt = to_txt(ram_[i]);

                auto resolve = [&](uint8_t v) -> std::string {
                    if (std::strcmp(reg_label, "OPCODE") == 0) return debug_opcode_name(v);
                    if (std::strcmp(seg_name, "REQUEST") == 0 && std::strcmp(reg_label, "STATE") == 0) return debug_request_state_name(v);
                    if (std::strcmp(seg_name, "RESPONSE") == 0 && std::strcmp(reg_label, "STATE") == 0) return debug_response_state_name(v);
                    if (std::strcmp(seg_name, "ENGINE") == 0 && std::strcmp(reg_label, "STATUS") == 0) return debug_engine_state_name(v);
                    if (std::strcmp(seg_name, "TRANSPORT") == 0 && std::strcmp(reg_label, "STATUS") == 0) {
                        std::string s = debug_transport_state_name(v);
                        if (v & 0x04) s += "|MAY_RD";
                        if (v & 0x08) s += "|MAY_WR";
                        return s;
                    }
                    return "";
                };

                std::string m_old = resolve(last_ram_[i]);
                std::string m_new = resolve(ram_[i]);
                if (!m_new.empty()) {
                    if (!m_old.empty() && m_old != m_new) change.meaning = m_old + " -> " + m_new;
                    else change.meaning = m_new;
                }

                current_tick_changes.push_back(change);
            }
        }
    }

    if (ram_ && ram_size_ > 0) {
        std::string current_segment;
        UiSegment* active_segment = nullptr;
        for (const auto& e : entries_) {
            if (e.address + e.size > ram_size_) continue;
            if (current_segment != e.segment) {
                current_segment = e.segment;
                next_frame.segments.push_back(UiSegment{current_segment, {}});
                active_segment = &next_frame.segments.back();
            }
            if (!active_segment) continue;
            active_segment->cells.push_back(UiCell{e.reg, e.type, e.address, e.size, format_value(e), entry_changed(e)});
        }
    }

    next_frame.logs = new_logs;
    next_frame.ram_changes = current_tick_changes;

    {
        std::lock_guard<std::mutex> lock(frame_mutex_);

        queued_frames_.push_back(next_frame);
        if (queued_frames_.size() > 500) {
            queued_frames_.erase(queued_frames_.begin());
        }

        std::vector<UiLogEntry> pending = std::move(frame_.logs);
        frame_.frame_index = next_frame.frame_index;
        frame_.tick = next_frame.tick;
        frame_.steps_executed = next_frame.steps_executed;
        frame_.steps_in_tick = next_frame.steps_in_tick;
        frame_.slave_running = next_frame.slave_running;
        frame_.slave_paused = next_frame.slave_paused;
        frame_.slave_clock_khz = next_frame.slave_clock_khz;
        frame_.target_clock_hz = next_frame.target_clock_hz;
        frame_.host_clock_hz = next_frame.host_clock_hz;
        frame_.slave_actual_hz = next_frame.slave_actual_hz;
        frame_.delay_ratio = next_frame.delay_ratio;
        frame_.dip_switches = next_frame.dip_switches;
        frame_.sim_tick_hz = next_frame.sim_tick_hz;
        frame_.ms_ratio = next_frame.ms_ratio;
        frame_.segments = next_frame.segments;
        
        frame_.logs = std::move(pending);
        frame_.logs.push_back(log_copy);

        if (ram_changes_.size() < 2000) {
            ram_changes_.insert(ram_changes_.end(), current_tick_changes.begin(), current_tick_changes.end());
        }
    }
    snapshot_ram();
}