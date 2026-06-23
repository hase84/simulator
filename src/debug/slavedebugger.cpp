#include "slavedebugger.h"

#include "debug_io.h"
#include "labels.h"
#include "virt_hal.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace {
static uint64_t g_frame_counter = 0;
}

SlaveDebugger::SlaveDebugger() = default;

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

void SlaveDebugger::on_tick_begin(uint64_t tick) {
    current_tick_ = tick;
    step_count_ = 0;
    tick_logs_.clear();
    debug_log_set_tick(static_cast<uint32_t>(tick & 0xFFFFFFFFu));
}

void SlaveDebugger::on_step(uint64_t tick) {
    (void)tick;
    ++step_count_;
    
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
    current_tick_ = tick;
    ensure_entries();

    LogEntry drained[256];
    while (true) {
        const uint16_t n = debug_log_drain(drained, 256u);
        if (n == 0u) break;
        for (uint16_t i = 0; i < n; ++i) {
            const LogEntry& e = drained[i];
            if (std::strcmp(e.tag, "step_once") == 0) continue;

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

                // Do not log individual byte changes of DISPLAY_SEGMENT in RAM Observer to avoid flooding
                if (found && std::strcmp(found->reg, "DISPLAY_SEGMENT") == 0) {
                    continue;
                }

                char flow_msg[128];
                std::snprintf(flow_msg, sizeof(flow_msg), "RAM CHANGE at 0x%04X (%s): 0x%02X -> 0x%02X", 
                             (unsigned)i, reg_label, last_ram_[i], ram_[i]);
                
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

                std::string step_label = "";
                if (std::strcmp(seg_name, "REQUEST") == 0 && std::strcmp(reg_label, "STATE") == 0) {
                    step_label = "Layer 1 (RECEIVE): REQUEST_STATE: " + std::string(debug_request_state_name(last_ram_[i])) + " -> " + std::string(debug_request_state_name(ram_[i]));
                }
                else if (std::strcmp(seg_name, "ENGINE") == 0 && std::strcmp(reg_label, "STATUS") == 0) {
                    step_label = "Layer 2 (PROCESS): ENGINE_STATUS: " + std::string(debug_engine_state_name(last_ram_[i])) + " -> " + std::string(debug_engine_state_name(ram_[i]));
                }
                else if (std::strcmp(seg_name, "RESPONSE") == 0 && std::strcmp(reg_label, "STATE") == 0) {
                    step_label = "Layer 4 (RESPONSE): RESPONSE_STATE: " + std::string(debug_response_state_name(last_ram_[i])) + " -> " + std::string(debug_response_state_name(ram_[i]));
                }
                else if (std::strcmp(seg_name, "TRANSPORT") == 0 && std::strcmp(reg_label, "STATUS") == 0) {
                    step_label = "Layer 5 (DELIVER): TRANSPORT_STATUS: " + std::string(debug_transport_state_name(last_ram_[i] & 0x03)) + " -> " + std::string(debug_transport_state_name(ram_[i] & 0x03));
                }

                if (!step_label.empty()) {
                    char flow_step_msg[256];
                    std::snprintf(flow_step_msg, sizeof(flow_step_msg), "[STEP] %s", step_label.c_str());

                    UiLogEntry step_entry{};
                    step_entry.tick = tick;
                    step_entry.level = 1u; // LOG_INFO
                    step_entry.component = "observer";
                    step_entry.file = __FILE__;
                    step_entry.function = "on_tick_end";
                    step_entry.line = __LINE__;
                    step_entry.tag = "flow";
                    step_entry.text = flow_step_msg;
                    new_logs.push_back(step_entry);
                }

                current_tick_changes.push_back(change);

                UiLogEntry flow_entry{};
                flow_entry.tick = tick;
                flow_entry.level = LOG_DEBUG;
                flow_entry.component = "observer";
                flow_entry.file = __FILE__;
                flow_entry.function = "on_tick_end";
                flow_entry.line = __LINE__;
                flow_entry.tag = "flow";
                flow_entry.text = flow_msg;
                new_logs.push_back(flow_entry);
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