#pragma once

#include "uistate.h"

#include "slavedebugger.h" // For UiRamChangeEntry
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <atomic>
#include <mutex>
#include <functional>
#include <map>
#include <set>

class FtxuiDashboard {
public:
    FtxuiDashboard();
    ~FtxuiDashboard();

    void run();
    void update_frame(const UiTickFrame& frame);
    void set_on_dip_switch_change(std::function<void(uint8_t)> cb) { on_dip_change_ = cb; }
    void set_on_clock_change(std::function<void(uint32_t)> cb) { on_clock_change_ = cb; }
    void set_on_string_submit(std::function<void(const std::string&, int)> cb) { on_string_submit_ = cb; }
    void set_on_ping_request(std::function<void()> cb) { on_ping_request_ = cb; }
    void set_on_read_request(std::function<void(uint8_t, uint8_t)> cb) { on_read_request_ = cb; }
    void set_on_write_buf_request(std::function<void()> cb) { on_write_buf_request_ = cb; }
    void set_on_clear_request(std::function<void()> cb) { on_clear_request_ = cb; }
    void set_on_flush_request(std::function<void()> cb) { on_flush_request_ = cb; }
    void set_on_pause_toggle(std::function<void()> cb) { on_pause_toggle_ = cb; }
    void set_on_pause_set(std::function<void(bool)> cb) { on_pause_set_ = cb; }
    void set_on_step_request(std::function<void()> cb) { on_step_request_ = cb; }
    void set_on_ignore_segment_change(std::function<void(const std::string&, bool)> cb) { on_ignore_segment_change_ = cb; }
    void set_on_ignore_register_change(std::function<void(const std::string&, const std::string&, bool)> cb) { on_ignore_register_change_ = cb; }
    void set_on_step_change_request(std::function<void()> cb) { on_step_change_request_ = cb; }
    void set_on_ram_write(std::function<void(uint32_t, uint8_t)> cb) { on_ram_write_ = cb; }
    void request_quit();
    void clear_logs();
    void clear_ram_observer();
    void clear_request_flow();

private:
    void snapshot(UiTickFrame& frame, std::vector<UiLogEntry>& logs) const;

    // --- Menu Management ---
    enum class ActiveMenu {
        Main,
        SimulatorFunctions,
        ConfigureViews,
        OpcodeExecution,
        Debugger,
        ObserverConfig
    };
    enum class FocusedPanel {
        Debugger,
        OpcodeInjector,
        RequestFlow,
        MemoryMap,
        MemoryMapConfig,
        LogsOrObserver,
        ViewsMenu,
        SimFunctions
    };

    ActiveMenu active_menu_ = ActiveMenu::Main;
    FocusedPanel focused_panel_ = FocusedPanel::Debugger;
    int main_menu_selected_ = 0;
    int sim_func_menu_selected_ = 0;
    int debug_menu_selected_ = 0;
    int opcode_menu_selected_ = 0;
    int debugger_menu_selected_ = 0;
    int views_menu_selected_ = 0;
    int debugger_grid_selected_ = 0;

    static std::vector<std::string> main_menu_entries_;
    static std::vector<std::string> sim_func_menu_entries_;
    static std::vector<std::string> debug_menu_entries_;
    static std::vector<std::string> opcode_menu_entries_;
    static std::vector<std::string> debugger_menu_entries_;
    ftxui::Element render_header_pane(const UiTickFrame& frame, ftxui::Element input_field_element);
    ftxui::Element render_debugger_pane(const UiTickFrame& frame);
    ftxui::Element render_injector_pane(const UiTickFrame& frame, ftxui::Element input_field_element);
    ftxui::Element render_ram_observer_pane(const std::vector<UiRamChangeEntry>& changes);
    ftxui::Element render_logs_pane(const std::vector<UiLogEntry>& logs, const std::string& filter);
    ftxui::Element render_observer_config_pane(const UiTickFrame& frame);
    struct ConfigItem {
        enum class Type { Segment, Register, LogTag, LogModule };
        Type type;
        std::string name;
        std::string display_label;
        bool* state_ptr = nullptr;
        std::string parent_segment;
        std::string reg_name;
    };
    std::vector<ConfigItem> get_config_items(const UiTickFrame& frame);
    struct ConfigGridItem {
        std::string name;
        bool* state_ptr = nullptr;
        bool is_segment = false;
        std::string segment_name;
        std::string reg_name;
    };
    std::vector<std::vector<ConfigGridItem>> build_config_grid(const UiTickFrame& frame);
    ftxui::Element render_memory_map_block_diagram(const UiTickFrame& frame);
    ftxui::Element render_engine_flow_pane(const UiTickFrame& frame, const std::vector<UiLogEntry>& logs);
    int get_engine_flow_pane_height(const std::vector<UiLogEntry>& logs) const;
    // --- End Menu Management ---

public:
    struct LastResponse {
        uint64_t tick = 0;
        uint8_t id = 0;
        uint8_t opcode = 0;
        std::string payload_hex;
        bool success = false;
        bool has_data = false;
    };
    struct FlowStep {
        uint64_t tick = 0;
        uint64_t frame_index = 0;   // links to snapshots_[].frame_index for exact matching
        std::string layer;
        std::string detail;
        ftxui::Color color;
    };

private:
    mutable std::mutex mutex_;
    UiTickFrame frame_;
    std::function<void(uint8_t)> on_dip_change_;
    std::function<void(uint32_t)> on_clock_change_;
    std::function<void(const std::string&, int)> on_string_submit_;
    std::function<void()> on_ping_request_;
    std::function<void(uint8_t, uint8_t)> on_read_request_;
    std::function<void()> on_write_buf_request_;
    std::function<void()> on_clear_request_;
    std::function<void()> on_flush_request_;
    std::function<void()> on_pause_toggle_;
    std::function<void(bool)> on_pause_set_;
    bool was_paused_before_time_travel_ = false;
    std::function<void()> on_step_request_;
    std::function<void(const std::string&, bool)> on_ignore_segment_change_;
    std::function<void(const std::string&, const std::string&, bool)> on_ignore_register_change_;
    std::function<void()> on_step_change_request_;
    std::function<void(uint32_t, uint8_t)> on_ram_write_;
    int log_scroll_line_ = 999999;
    bool log_auto_scroll_ = true;
    int observer_scroll_line_ = 999999;
    bool observer_auto_scroll_ = true;
    float mem_map_scroll_y_ = 0.0f;
    std::string component_filter_;
    std::string input_str_;
    std::string input_param1_;
    std::string input_param2_;
    std::string input_param3_;
    std::string input_error_msg_;
    bool opcode_editing_ = false;
    bool mem_map_editing_ = false;
    int mem_map_col_ = 0;
    int mem_map_row_ = 0;
    LastResponse last_response_;
    bool show_memory_map_ = false;
    bool show_vram_ = true;
    bool show_engine_flow_ = true;
    bool show_logs_ = true;
    bool show_observer_ = true;
    bool show_debugger_ = true;
    bool show_injector_ = true;
    bool show_vram_ascii_ = true;
    bool show_vram_hex_ = false;
    std::map<std::string, bool> segment_observe_states_;
    std::map<std::string, bool> register_observe_states_;
    std::vector<UiTickFrame> snapshots_;
    int time_travel_offset_ = -1;
    int config_col_ = 0;
    int config_row_ = 0;
    int flow_selected_step_ = 0;
    std::set<std::string> known_tags_;
    std::set<std::string> known_modules_;
    std::set<std::string> known_functions_;
    std::map<std::string, bool> tag_filter_states_;
    std::map<std::string, bool> module_filter_states_;
    std::map<std::string, bool> function_filter_states_;
    std::vector<UiLogEntry> log_history_;
    std::vector<UiRamChangeEntry> ram_changes_history_;

    std::map<std::string, std::string> last_values_;
    std::map<std::string, int> change_counters_;
    std::string get_buffer_val_with_changes(const std::string& key, const std::string& val, bool& is_changed);
    std::vector<FlowStep> get_flow_steps(const std::vector<UiLogEntry>& logs) const;
    void update_time_travel_mode(int new_offset);
    std::atomic<bool> quit_requested_{false};
    ftxui::ScreenInteractive* screen_ = nullptr;
};