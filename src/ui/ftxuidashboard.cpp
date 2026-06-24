#include <algorithm>
#include <iterator>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>
#include <cstdint>

#include "ftxuidashboard.h"
#include "virt_i2c.h"

#include "debug_io.h"
#include "ram.h"
#include "views.h"
#include "engine_states.h"
#include "state_names.h"

#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/terminal.hpp>

using namespace ftxui;

namespace {


std::string pad_right(const std::string& s, std::size_t width) {
    if (s.size() >= width) return s.substr(0, width);
    return s + std::string(width - s.size(), ' ');
}

std::string pad_left(const std::string& s, std::size_t width) {
    if (s.size() >= width) return s.substr(0, width);
    return std::string(width - s.size(), ' ') + s;
}

std::string get_file_base(const std::string& path) {
    if (path.empty()) return "-";
    size_t last_slash = path.find_last_of("\\/");
    size_t start = (last_slash == std::string::npos) ? 0 : last_slash + 1;
    size_t last_dot = path.find_last_of('.');
    if (last_dot != std::string::npos && last_dot > start) {
        return path.substr(start, last_dot - start);
    }
    return path.substr(start);
}





const UiCell* find_cell(const UiTickFrame& frame, const std::string& seg_name, const std::string& reg_name) {
    for (const auto& seg : frame.segments) {
        if (seg.name == seg_name) {
            for (const auto& cell : seg.cells) {
                if (cell.reg == reg_name) {
                    return &cell;
                }
            }
        }
    }
    return nullptr;
}

uint8_t get_cell_u8(const UiTickFrame& frame, const std::string& seg_name, const std::string& reg_name, uint8_t default_val = 0) {
    const UiCell* cell = find_cell(frame, seg_name, reg_name);
    if (!cell) return default_val;
    try {
        std::string val_str = cell->value;
        if (val_str.empty()) return default_val;
        return static_cast<uint8_t>(std::stoul(val_str, nullptr, 16));
    } catch (...) {
        return default_val;
    }
}

std::string get_cell_str(const UiTickFrame& frame, const std::string& seg_name, const std::string& reg_name) {
    const UiCell* cell = find_cell(frame, seg_name, reg_name);
    if (!cell) return "";
    return cell->value;
}

std::vector<uint8_t> parse_hex_buf(const std::string& val_str);

std::string format_payload_snippet(const std::string& hex_str, size_t max_chars = 14) {
    if (hex_str.empty()) return "-";
    std::vector<uint8_t> bytes = parse_hex_buf(hex_str);
    if (bytes.empty()) return "-";
    
    bool all_printable = true;
    for (uint8_t b : bytes) {
        if (b < 32 || b > 126) {
            all_printable = false;
            break;
        }
    }
    
    if (all_printable) {
        std::string ascii(bytes.begin(), bytes.end());
        if (ascii.size() > max_chars) {
            return "\"" + ascii.substr(0, max_chars - 3) + "...\"";
        }
        return "\"" + ascii + "\"";
    } else {
        std::string hex_out;
        for (size_t i = 0; i < bytes.size(); ++i) {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%02X", bytes[i]);
            if (!hex_out.empty()) hex_out += " ";
            if (hex_out.size() + 2 > max_chars) {
                hex_out += "..";
                break;
            }
            hex_out += buf;
        }
        return hex_out;
    }
}




Element render_reg_entry(const std::string& addr, const std::string& name, const std::string& val, bool is_changed) {
    std::string formatted_val = (val.size() >= 2 && val[0] == '0' && (val[1] == 'x' || val[1] == 'X')) ? val : "0x" + val;
    auto val_el = text(" (" + formatted_val + ")");
    if (is_changed) {
        val_el = val_el | bgcolor(Color::Yellow) | color(Color::Black) | bold;
    } else {
        val_el = val_el | color(Color::Cyan);
    }
    return hbox({
        text(addr) | dim,
        text(" " + pad_right(name, 18)) | bold | (is_changed ? color(Color::Yellow) : ftxui::nothing),
        val_el
    });
}

std::vector<uint8_t> parse_hex_buf(const std::string& val_str) {
    std::vector<uint8_t> bytes;
    std::istringstream iss(val_str);
    std::string tok;
    while (iss >> tok) {
        try {
            bytes.push_back((uint8_t)std::stoul(tok, nullptr, 16));
        } catch (...) {
            bytes.push_back(0);
        }
    }
    return bytes;
}



Element render_buffer_reg_entry(uint32_t base_addr, const std::string& name, const std::string& val_str, bool is_changed) {
    std::vector<uint8_t> bytes = parse_hex_buf(val_str);
    char range_buf[64];
    if (bytes.empty()) {
        std::snprintf(range_buf, sizeof(range_buf), " (0x%04X)", (unsigned)base_addr);
        auto name_el = text(name) | bold;
        if (is_changed) name_el = name_el | color(Color::Yellow);
        return vbox({
            hbox({
                name_el,
                text(range_buf) | dim | color(Color::Cyan),
                text(" (empty)") | dim
            })
        });
    }

    std::snprintf(range_buf, sizeof(range_buf), " (0x%04X-0x%04X)", (unsigned)base_addr, (unsigned)(base_addr + bytes.size() - 1));
    Elements lines;
    auto name_el = text(name) | bold;
    if (is_changed) name_el = name_el | color(Color::Yellow);
    lines.push_back(hbox({
        name_el,
        text(range_buf) | dim | color(Color::Cyan)
    }));

    for (size_t i = 0; i < bytes.size(); i += 8) {
        size_t chunk_size = std::min((size_t)8, bytes.size() - i);
        std::string hex_part = "";
        std::string ascii_part = "";
        for (size_t j = 0; j < 8; ++j) {
            if (j < chunk_size) {
                char hex_buf[4];
                std::snprintf(hex_buf, sizeof(hex_buf), "%02X", bytes[i + j]);
                hex_part += std::string(hex_buf) + " ";
                
                uint8_t c = bytes[i + j] & 0x7F;
                if (c >= 32 && c <= 126) {
                    ascii_part += (char)c;
                } else {
                    ascii_part += ".";
                }
            } else {
                hex_part += "   ";
                ascii_part += " ";
            }
        }
        
        lines.push_back(hbox({
            text(hex_part) | color(Color::Cyan),
            text("| "),
            text(ascii_part) | color(Color::Yellow)
        }));
    }

    return vbox(std::move(lines));
}



Element render_vram_pane(const UiTickFrame& frame) {
    const UiSegment* vram_seg = nullptr;

    for (const auto& seg : frame.segments) {
        if (seg.name == "VRAM") {
            vram_seg = &seg;
            break;
        }
    }

    if (!vram_seg) {
        return vbox({text("VRAM segment not found") | dim}) | center;
    }

    // Extract VRAM variables
    std::string refresh_mode_val = "00";
    std::string cursor_pos_val = "FF";
    std::string cursor_visible_val = "00";
    std::string cursor_char_val = "20";
    std::string blink_freq_val = "00";
    std::string blink_flag_val = "00";
    std::string dirty_cells_val = "00";
    const UiCell* display_segment_cell = nullptr;

    for (const auto& cell : vram_seg->cells) {
        if (cell.reg == "DISPLAY_REFRESH_MODE") refresh_mode_val = cell.value;
        else if (cell.reg == "CURSOR_POS") cursor_pos_val = cell.value;
        else if (cell.reg == "CURSOR_VISIBLE") cursor_visible_val = cell.value;
        else if (cell.reg == "CURSOR_CHAR") cursor_char_val = cell.value;
        else if (cell.reg == "CURSOR_BLINK_FREQ_10MS") blink_freq_val = cell.value;
        else if (cell.reg == "CURSOR_BLINK_FLAG") blink_flag_val = cell.value;
        else if (cell.reg == "DIRTY_CELLS") dirty_cells_val = cell.value;
        else if (cell.reg == "DISPLAY_SEGMENT") display_segment_cell = &cell;
    }

    uint8_t refresh_mode = 0;
    uint8_t cursor_pos = 255;
    uint8_t cursor_visible = 0;
    uint8_t cursor_char = ' ';
    uint8_t blink_freq = 0;
    uint8_t blink_flag = 0;
    uint8_t dirty_cells = 0;

    try { refresh_mode = (uint8_t)std::stoul(refresh_mode_val, nullptr, 16); } catch(...) {}
    try { cursor_pos = (uint8_t)std::stoul(cursor_pos_val, nullptr, 16); } catch(...) {}
    try { cursor_visible = (uint8_t)std::stoul(cursor_visible_val, nullptr, 16); } catch(...) {}
    try { cursor_char = (uint8_t)std::stoul(cursor_char_val, nullptr, 16); } catch(...) {}
    try { blink_freq = (uint8_t)std::stoul(blink_freq_val, nullptr, 16); } catch(...) {}
    try { blink_flag = (uint8_t)std::stoul(blink_flag_val, nullptr, 16); } catch(...) {}
    try { dirty_cells = (uint8_t)std::stoul(dirty_cells_val, nullptr, 16); } catch(...) {}

    std::string char_repr = "'";
    if (cursor_char >= 32 && cursor_char <= 126) char_repr += (char)cursor_char;
    else char_repr += ".";
    char_repr += "'";

    char val_info_buf[128];
    std::snprintf(val_info_buf, sizeof(val_info_buf), "0x%02X (%d) %s", cursor_char, cursor_char, char_repr.c_str());
    std::string char_info = val_info_buf;

    std::string cursor_str = cursor_pos == 255 ? "255 (None)" : std::to_string(cursor_pos);
    if (cursor_pos != 255) {
        cursor_str += cursor_visible == 1 ? " (Visible)" : " (Hidden)";
    }

    Elements top_header;
    char ctx_buf[128];
    std::snprintf(ctx_buf, sizeof(ctx_buf), "Snapshot ID: %llu | Tick: %llu", (unsigned long long)frame.frame_index, (unsigned long long)frame.tick);
    top_header.push_back(hbox({
        text("CONTEXT: ") | bold | color(Color::Yellow),
        text(ctx_buf) | color(Color::Cyan) | bold
    }));
    top_header.push_back(hbox({
        text("VRAM CTRL: ") | dim | bold,
        text("REFRESH: ") | dim,
        text(refresh_mode == 1 ? "AUTO" : "MANUAL") | color(refresh_mode == 1 ? Color::Green : Color::Yellow) | bold,
        text(" | CURSOR: ") | dim,
        text(cursor_str) | color(Color::Cyan) | bold,
        text(" CHAR: ") | dim,
        text(char_info) | color(Color::Cyan) | bold,
        text(" | BLINK: ") | dim,
        text(std::to_string(blink_freq * 10) + "ms") | color(Color::Cyan) | bold,
        text(" | DIRTY: ") | dim,
        text(std::to_string(dirty_cells)) | color(dirty_cells > 0 ? Color::Yellow : Color::GrayLight) | bold
    }));

    // Grids
    Elements hex_rows;
    Elements ascii_rows;
    Elements display_rows;

    if (display_segment_cell) {
        std::vector<uint8_t> display_bytes;
        std::istringstream iss(display_segment_cell->value);
        std::string tok;
        while (iss >> tok) {
            try { display_bytes.push_back((uint8_t)std::stoul(tok, nullptr, 16)); } catch(...) {}
        }
        while (display_bytes.size() < 128) {
            display_bytes.push_back(0x20);
        }

        for (int r = 0; r < 4; ++r) {
            Elements hex_parts;
            Elements ascii_parts;
            Elements display_parts;

            char addr_buf[32];
            std::snprintf(addr_buf, sizeof(addr_buf), " 0x%04X: ", (unsigned)(display_segment_cell->addr + r * 32));
            hex_parts.push_back(text(addr_buf) | dim);
            ascii_parts.push_back(text(addr_buf) | dim);
            
            char disp_buf[32];
            std::snprintf(disp_buf, sizeof(disp_buf), " LINE %d: ", r + 1);
            display_parts.push_back(text(disp_buf) | dim);

            for (int c = 0; c < 32; ++c) {
                size_t idx = r * 32 + c;
                uint8_t val = display_bytes[idx];
                uint8_t char_code = val & 0x7F;
                bool is_dirty = (val & 0x80) != 0;

                // 1. HEX element
                char h_buf[8];
                std::snprintf(h_buf, sizeof(h_buf), "%02X", val);
                auto hex_el = text(h_buf);
                if (is_dirty) {
                    hex_el = hex_el | bgcolor(Color::Red) | color(Color::White) | bold;
                } else {
                    hex_el = hex_el | color(Color::Cyan);
                }
                hex_parts.push_back(hex_el);

                // 2. ASCII element (retro green)
                std::string ascii_str;
                if (char_code >= 32 && char_code <= 126) {
                    ascii_str = std::string(1, (char)char_code);
                } else if (char_code == 0) {
                    ascii_str = "~";
                } else {
                    ascii_str = "?";
                }
                auto ascii_el = text(ascii_str);
                if (is_dirty) {
                    ascii_el = ascii_el | bgcolor(Color::Red) | color(Color::White) | bold;
                } else {
                    ascii_el = ascii_el | color(Color::Green) | bold;
                }
                ascii_parts.push_back(ascii_el);

                // 3. DISPLAY element (bold red with hardware blinking cursor)
                char disp_char = (idx < frame.display_buffer.size()) ? frame.display_buffer[idx] : ' ';
                std::string disp_str(1, disp_char);
                if (disp_char < 32 || (unsigned char)disp_char > 126) disp_str = " ";
                
                auto disp_el = text(disp_str);
                if (idx == cursor_pos && cursor_visible) {
                    if (blink_flag == 1) {
                        char c_char = (cursor_char >= 32 && cursor_char <= 126) ? (char)cursor_char : '_';
                        disp_el = text(std::string(1, c_char)) | color(Color::Red) | bold | inverted;
                    } else {
                        disp_el = disp_el | color(Color::Red) | bold;
                    }
                } else if (is_dirty) {
                    disp_el = disp_el | bgcolor(Color::Red) | color(Color::White) | bold;
                } else {
                    disp_el = disp_el | color(Color::Red) | bold;
                }
                display_parts.push_back(disp_el);

                if (c < 31) {
                    hex_parts.push_back(text(" "));
                    ascii_parts.push_back(text(" "));
                    // No space for display_parts!
                }
            }
            hex_rows.push_back(hbox(std::move(hex_parts)));
            ascii_rows.push_back(hbox(std::move(ascii_parts)));
            display_rows.push_back(hbox(std::move(display_parts)));
        }
    }

    auto hex_box = window(text(" VRAM HEX GRID ") | bold | color(Color::Cyan), vbox(std::move(hex_rows)));
    auto ascii_box = window(text(" VRAM ASCII GRID ") | bold | color(Color::Green), vbox(std::move(ascii_rows)));
    auto display_box = window(text(" DISPLAY SCREEN ") | bold | color(Color::Red), vbox(std::move(display_rows)));

    auto legend_box = hbox({
        text(" LEGEND: ") | bold,
        text(" D ") | bgcolor(Color::Red) | color(Color::White) | bold,
        text(" Dirty (VRAM) ") | dim,
        text("   ") | dim,
        text(" C ") | color(Color::Red) | bold | inverted,
        text(" Cursor (Display) ") | dim,
    });

    auto grids_layout = hbox({
        hex_box | flex,
        separator(),
        ascii_box | flex,
        separator(),
        display_box | flex
    });

    return vbox({
        vbox(std::move(top_header)),
        separator(),
        grids_layout,
        separator(),
        legend_box
    }) | vscroll_indicator | yframe | flex;
}

}  // namespace

Element FtxuiDashboard::render_logs_pane(const std::vector<UiLogEntry>& logs, const std::string& filter) {
    Elements static_lines;

    // Header Zeile für die tabellarische Darstellung
    static_lines.push_back(hbox({
        text(" TICK")     | size(WIDTH, EQUAL, 9)  | bold,
        text(" FILE")     | size(WIDTH, EQUAL, 12) | bold,
        text(" FUNCTION") | size(WIDTH, EQUAL, 24) | bold,
        text(" LINE")     | size(WIDTH, EQUAL, 6)  | bold,
        text(" LVL")      | size(WIDTH, EQUAL, 7)  | bold,
        text(" TAG")      | size(WIDTH, EQUAL, 12) | bold,
        text(" MESSAGE")  | bold,
    }) | dim);
    static_lines.push_back(separator());

    if (!filter.empty()) {
        static_lines.push_back(text(" ACTIVE FILTER: " + filter) | color(Color::Yellow) | bold);
        static_lines.push_back(separator());
    }

    Elements log_lines;
    if (logs.empty()) {
        log_lines.push_back(text("(no logs recorded)") | dim | center);
        return vbox({vbox(std::move(static_lines)), vbox(std::move(log_lines)) | flex}) | flex;
    }

    int display_count = 0;
    for (const auto& log : logs) {
        if (!filter.empty() && log.component != filter) continue;

        // Wörterbuch-Filter anwenden
        if (!log.tag.empty()) {
            auto it = tag_filter_states_.find(log.tag);
            if (it != tag_filter_states_.end() && !it->second) continue;
        }
        if (!log.component.empty()) {
            auto it = module_filter_states_.find(log.component);
            if (it != module_filter_states_.end() && !it->second) continue;
        }
        if (!log.function.empty()) {
            auto it = function_filter_states_.find(log.function);
            if (it != function_filter_states_.end() && !it->second) continue;
        }

        std::string level_label;
        switch (static_cast<LogLevel>(log.level)) {
            case LOG_DEBUG: level_label = "DEBUG"; break;
            case LOG_INFO:  level_label = "INFO "; break;
            case LOG_WARN:  level_label = "WARN "; break;
            case LOG_ERROR: level_label = "ERROR"; break;
            default:        level_label = "LOG  "; break;
        }

        auto tick_col     = text(" " + pad_right(std::to_string(log.tick), 8));
        auto file_col     = text(" " + pad_right(get_file_base(log.file), 11));
        auto function_col = text(" " + pad_right(log.function, 23));
        auto line_col     = text(" " + pad_right(log.line > 0 ? std::to_string(log.line) : "-", 5));
        auto level_col    = text(" " + pad_right(level_label, 6));
        auto tag_col      = text(" " + pad_right(log.tag, 11));
        auto message_col  = paragraph(" " + log.text);

        Element line = hbox({
            tick_col     | size(WIDTH, EQUAL, 9),
            file_col     | size(WIDTH, EQUAL, 12),
            function_col | size(WIDTH, EQUAL, 24),
            line_col     | size(WIDTH, EQUAL, 6),
            level_col    | size(WIDTH, EQUAL, 7),
            tag_col      | size(WIDTH, EQUAL, 12),
            message_col  | flex,
        });

        switch (static_cast<LogLevel>(log.level)) {
            case LOG_DEBUG: line = line | dim; break;
            case LOG_INFO:  line = line | color(Color::Cyan); break;
            case LOG_WARN:  line = line | color(Color::Yellow); break;
            case LOG_ERROR: line = line | color(Color::Red); break;
            default:        break;
        }

        if (display_count == log_scroll_line_) {
            line = line | focus;
        }

        log_lines.push_back(line);
        display_count++;
    }

    if (!log_auto_scroll_ && log_scroll_line_ >= display_count - 1) {
        log_auto_scroll_ = true;
    }
    if (log_auto_scroll_) {
        log_scroll_line_ = display_count > 0 ? display_count - 1 : 0;
    } else {
        if (log_scroll_line_ < 0) {
            log_scroll_line_ = 0;
        }
    }

    return vbox({
        vbox(std::move(static_lines)),
        vbox(std::move(log_lines)) | vscroll_indicator | yframe | flex
    }) | flex;
}






Element FtxuiDashboard::render_engine_flow_pane(const UiTickFrame& frame, const std::vector<UiLogEntry>& logs) {
    // 1. Extrahiere die letzten 15 Schritte mit [STEP] aus den Logs
    std::vector<FlowStep> steps = get_flow_steps(logs);
    
    // Status Header Markers
    uint8_t live_req_state = get_cell_u8(frame, "REQUEST", "STATE", 0);
    uint8_t live_eng_status = get_cell_u8(frame, "ENGINE", "STATUS", 0);
    uint8_t live_res_state = get_cell_u8(frame, "RESPONSE", "STATE", 0);
    uint8_t tr_status_reg = get_cell_u8(frame, "TRANSPORT", "STATUS", 0);
    uint8_t tr_err = get_cell_u8(frame, "TRANSPORT", "ERROR_CODE", 0);
    
    auto make_marker = [](const std::string& status, Color c) {
        std::string trimmed = status;
        if (trimmed == " ── ") trimmed = "──";
        else if (trimmed == " OK ") trimmed = "OK";
        else if (trimmed == "ERR ") trimmed = "ERR";
        else if (trimmed == "BUSY") trimmed = "BSY";
        return hbox({ text("[") | dim, text(trimmed) | bold | color(c), text("]") | dim });
    };

    Element req_m = (live_req_state == 1) ? make_marker(" OK ", Color::Green) :
                    (live_req_state >= 2 && live_req_state <= 5) ? make_marker("BUSY", Color::Cyan) :
                    (live_req_state >= 6) ? make_marker("ERR ", Color::Red) :
                    make_marker(" ── ", Color::GrayDark);
    Element eng_m = (live_eng_status == 1) ? make_marker(" OK ", Color::Green) :
                    (live_eng_status >= 2 && live_eng_status <= 5) ? make_marker("BUSY", Color::Yellow) :
                    (live_eng_status == 6) ? make_marker("ERR ", Color::Red) :
                    make_marker(" ── ", Color::GrayDark);
    Element rsp_m = (live_res_state == 1) ? make_marker(" OK ", Color::Green) :
                    (live_res_state >= 2 && live_res_state <= 4) ? make_marker("BUSY", Color::Magenta) :
                    (live_res_state >= 5) ? make_marker("ERR ", Color::Red) :
                    make_marker(" ── ", Color::GrayDark);
    Element trn_m = (tr_err != 0) ? make_marker("ERR ", Color::Red) :
                    ((tr_status_reg & 0x03) == 2) ? make_marker("BUSY", Color::Yellow) :
                    ((tr_status_reg & 0x03) == 1) ? make_marker(" OK ", Color::Green) :
                    make_marker(" ── ", Color::GrayDark);

    Element header_line = hbox({
        text("STATUS: ") | bold,
        text("REQ:"), req_m, text(" "),
        text("ENG:"), eng_m, text(" "),
        text("RSP:"), rsp_m, text(" "),
        text("TRN:"), trn_m
    }) | center;

    // 2. Zeichne die Schritte nebeneinander
    Elements step_elements;
    
    if (steps.empty()) {
        step_elements.push_back(text("(no state transitions logged yet)") | dim | center);
    } else {
        auto make_arrow = [](bool completed) {
            return text(" ──➤ ") | bold | color(completed ? Color::Green : Color::GrayLight) | center | size(HEIGHT, EQUAL, 4);
        };

        uint64_t first_tick = steps[0].tick;
        double tick_hz = frame.sim_tick_hz > 0 ? frame.sim_tick_hz : 1000.0;

        for (size_t i = 0; i < steps.size(); ++i) {
            const auto& s = steps[i];
            
            // Calculate relative timeline offset starting from first step (i=0)
            std::string time_str = "+0 ms";
            if (i > 0 && s.tick >= first_tick) {
                uint64_t diff_ticks = s.tick - first_tick;
                double rel_ms = (double)diff_ticks * (1000.0 / tick_hz);
                if (rel_ms < 1.0) {
                    double rel_us = rel_ms * 1000.0;
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "+%.1f us", rel_us);
                    time_str = buf;
                } else {
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "+%.1f ms", rel_ms);
                    time_str = buf;
                }
            }

            bool is_selected = (static_cast<int>(i) == flow_selected_step_ && focused_panel_ == FocusedPanel::RequestFlow);
            Color border_col = is_selected ? Color::Yellow : s.color;
            
            std::string title_text = s.layer + " (" + time_str + ")";
            std::string detail_text = s.detail;
            if (detail_text.length() > 22) {
                detail_text = detail_text.substr(0, 19) + "...";
            }

            auto box = vbox({
                text(title_text) | bold | center | (is_selected ? inverted : ftxui::nothing) | color(s.color),
                text(detail_text) | center | dim
            }) | border | size(WIDTH, EQUAL, 24) | size(HEIGHT, EQUAL, 4) | color(border_col);
            
            if (i > 0) {
                step_elements.push_back(make_arrow(true));
            }
            step_elements.push_back(box);
        }
    }

    auto flowchart = hflow(std::move(step_elements));

    std::string details_title = "STAGE DETAILS";
    Elements details_content;

    if (flow_selected_step_ >= (int)steps.size()) {
        flow_selected_step_ = steps.empty() ? 0 : (int)steps.size() - 1;
    }

    if (!steps.empty() && flow_selected_step_ >= 0 && flow_selected_step_ < (int)steps.size()) {
        const auto& s = steps[flow_selected_step_];
        details_title = "DETAILS: " + s.layer + " (TICK " + std::to_string(s.tick) + ")";
        details_content.push_back(hbox({ text("Layer:        ") | bold, text(s.layer) | color(s.color) | bold }));
        details_content.push_back(hbox({ text("Tick:         ") | bold, text(std::to_string(s.tick)) }));
        details_content.push_back(hbox({ text("Loaded Snap:  ") | bold, text("ID=" + std::to_string(frame.frame_index) + " (Tick " + std::to_string(frame.tick) + ")") | color(Color::Yellow) | bold }));
        details_content.push_back(hbox({ text("Transition:   ") | bold, text(s.detail) | color(Color::Cyan) }));
        
        if (s.layer == "TRANSPORT") {
            uint64_t block_us = virt_i2c_get_last_block_us();
            Color time_color = (block_us > 2000) ? Color::Red : Color::Green;
            details_content.push_back(hbox({
                text("I2C Block Time:") | bold,
                text(" " + std::to_string(block_us) + " us") | color(time_color) | (block_us > 2000 ? bold : ftxui::nothing)
            }));
        }
    } else {
        details_content.push_back(text("(select a box using Arrow keys to see details here)") | dim);
    }
    
    auto details_box = window(text(" " + details_title + " ") | bold | color(Color::Yellow), vbox(std::move(details_content))) | size(HEIGHT, EQUAL, 7);

    return vbox(
        header_line,
        separator(),
        flowchart | flex,
        separator(),
        details_box
    );
}


std::string FtxuiDashboard::get_buffer_val_with_changes(const std::string& key, const std::string& val, bool& is_changed) {
    if (last_values_.find(key) == last_values_.end()) {
        last_values_[key] = val;
        change_counters_[key] = 0;
    } else if (last_values_[key] != val) {
        last_values_[key] = val;
        change_counters_[key] = 30; // Highlight for 30 frames (~500ms)
    }

    if (change_counters_[key] > 0) {
        is_changed = true;
        change_counters_[key]--;
    } else {
        is_changed = false;
    }
    return val;
}

std::vector<std::vector<FtxuiDashboard::ConfigGridItem>> FtxuiDashboard::build_config_grid(const UiTickFrame& frame) {
    std::vector<std::vector<ConfigGridItem>> cols(8);

    static const std::vector<std::string> seg_names = {"SYSTEM", "TRANSPORT", "REQUEST", "ENGINE", "VRAM", "RESPONSE"};
    for (int col_idx = 0; col_idx < 6; ++col_idx) {
        std::string sname = seg_names[col_idx];
        const UiSegment* seg_ptr = nullptr;
        for (const auto& seg : frame.segments) {
            if (seg.name == sname) {
                seg_ptr = &seg;
                break;
            }
        }
        if (!seg_ptr) continue;

        if (segment_observe_states_.find(sname) == segment_observe_states_.end()) {
            segment_observe_states_[sname] = true;
        }
        ConfigGridItem seg_item;
        seg_item.name = sname;
        seg_item.state_ptr = &segment_observe_states_[sname];
        seg_item.is_segment = true;
        seg_item.segment_name = sname;
        cols[col_idx].push_back(seg_item);

        for (const auto& cell : seg_ptr->cells) {
            std::string key = sname + "." + cell.reg;
            if (register_observe_states_.find(key) == register_observe_states_.end()) {
                register_observe_states_[key] = true;
            }
            ConfigGridItem reg_item;
            reg_item.name = cell.reg;
            reg_item.state_ptr = &register_observe_states_[key];
            reg_item.is_segment = false;
            reg_item.segment_name = sname;
            reg_item.reg_name = cell.reg;
            cols[col_idx].push_back(reg_item);
        }
    }

    for (const auto& tag : known_tags_) {
        if (tag_filter_states_.find(tag) == tag_filter_states_.end()) {
            tag_filter_states_[tag] = true;
        }
        ConfigGridItem item;
        item.name = tag;
        item.state_ptr = &tag_filter_states_[tag];
        cols[6].push_back(item);
    }

    for (const auto& mod : known_modules_) {
        if (module_filter_states_.find(mod) == module_filter_states_.end()) {
            module_filter_states_[mod] = true;
        }
        ConfigGridItem item;
        item.name = mod;
        item.state_ptr = &module_filter_states_[mod];
        cols[7].push_back(item);
    }

    return cols;
}

Element FtxuiDashboard::render_memory_map_block_diagram(const UiTickFrame& frame) {
    if (focused_panel_ == FocusedPanel::MemoryMapConfig) {
        auto grid_cols = build_config_grid(frame);
        Elements cols;

        static const std::vector<std::string> col_titles = {
            "SYSTEM", "TRANSPORT", "REQUEST", "ENGINE", "VRAM", "RESPONSE", "LOG TAGS", "LOG MODULES"
        };
        static const Color col_colors[] = {
            Color::White, Color::Green, Color::Cyan, Color::Yellow, Color::Blue, Color::Magenta, Color::Red, Color::GrayLight
        };

        for (int col_idx = 0; col_idx < 8; ++col_idx) {
            Color col_color = col_colors[col_idx];
            
            auto block_el = vbox({
                text(col_titles[col_idx]) | bold | center
            }) | border | color(col_color);

            Elements cell_elements;
            for (size_t row = 0; row < grid_cols[col_idx].size(); ++row) {
                const auto& item = grid_cols[col_idx][row];
                bool state = *(item.state_ptr);
                bool is_selected = (col_idx == config_col_ && (int)row == config_row_);
                
                std::string box_str = state ? "[X] " : "[ ] ";
                std::string label_str = item.is_segment ? "ALL (" + item.name + ")" : item.name;
                if (col_idx >= 6) {
                    label_str = item.name;
                }
                
                auto checkbox_el = text(box_str) | (state ? color(Color::Green) : dim);
                auto label_el = text(label_str) | (state ? color(Color::White) : dim);
                
                Element entry_el = hbox({ checkbox_el, label_el });
                if (is_selected) {
                    entry_el = entry_el | bold | color(Color::Yellow) | inverted;
                }
                cell_elements.push_back(entry_el);
            }

            auto details_box = window(text(" " + col_titles[col_idx] + " FILTERS ") | bold, vbox(std::move(cell_elements))) | color(col_color);

            cols.push_back(vbox({
                block_el,
                details_box | flex
            }) | flex);
        }

        float scroll_y = 0.0f;
        int col_size = (int)grid_cols[config_col_].size();
        if (col_size > 1) {
            scroll_y = (float)config_row_ / (float)(col_size - 1);
        }

        auto columns = hbox(std::move(cols)) | focusPositionRelative(0, scroll_y) | vscroll_indicator | yframe | flex;
        return columns;
    }

    auto make_block = [](const std::string& name, const std::string& range, Color col) {
        return vbox({
            text(name) | bold | center,
            text(range) | dim | center
        }) | border | color(col);
    };

    Elements cols;
    for (size_t i = 0; i < frame.segments.size(); ++i) {
        const auto& seg = frame.segments[i];
        
        uint32_t seg_start = 0;
        uint32_t seg_end = 0;
        bool first = true;
        for (const auto& cell : seg.cells) {
            if (first) {
                seg_start = cell.addr;
                seg_end = cell.addr + cell.size;
                first = false;
            } else {
                if (cell.addr < seg_start) seg_start = cell.addr;
                if (cell.addr + cell.size > seg_end) seg_end = cell.addr + cell.size;
            }
        }

        char range_buf[64];
        std::snprintf(range_buf, sizeof(range_buf), "0x%04X-0x%04X", (unsigned)seg_start, (unsigned)seg_end);

        Color seg_color = Color::White;
        if (seg.name == "SYSTEM") seg_color = Color::White;
        else if (seg.name == "TRANSPORT") seg_color = Color::Green;
        else if (seg.name == "REQUEST") seg_color = Color::Cyan;
        else if (seg.name == "ENGINE") seg_color = Color::Yellow;
        else if (seg.name == "VRAM") seg_color = Color::Blue;
        else if (seg.name == "RESPONSE") seg_color = Color::Magenta;
        else {
            static const Color fallback_colors[] = { Color::White, Color::Cyan, Color::Green, Color::Yellow, Color::Blue, Color::Magenta, Color::Red };
            seg_color = fallback_colors[i % 7];
        }

        auto block_el = make_block(seg.name, range_buf, seg_color);

        Elements cell_elements;
        for (size_t row_idx = 0; row_idx < seg.cells.size(); ++row_idx) {
            const auto& cell = seg.cells[row_idx];
            bool is_selected = ((focused_panel_ == FocusedPanel::MemoryMap || focused_panel_ == FocusedPanel::RequestFlow) && (int)i == mem_map_col_ && (int)row_idx == mem_map_row_);
            
            bool is_changed = false;
            std::string val = get_buffer_val_with_changes(seg.name + "." + cell.reg, cell.value, is_changed);

            bool is_buf = (cell.type == "buf" || cell.size > 4);
            Element entry_el;
            if (is_buf) {
                entry_el = render_buffer_reg_entry(cell.addr, cell.reg, val, is_changed);
            } else {
                char addr_prefix[32];
                std::snprintf(addr_prefix, sizeof(addr_prefix), "0x%04X:", (unsigned)cell.addr);
                entry_el = render_reg_entry(addr_prefix, cell.reg, val, is_changed);
            }
            
            if (is_selected) {
                if (focused_panel_ == FocusedPanel::RequestFlow) {
                    entry_el = entry_el | bold | color(Color::Cyan) | inverted | focus;
                } else {
                    entry_el = entry_el | bold | color(Color::Yellow) | inverted | focus;
                }
            }
            cell_elements.push_back(entry_el);
        }

        auto details_box = window(
            text(" " + seg.name + " SEGMENT ") | bold, 
            vbox(std::move(cell_elements)) | vscroll_indicator | yframe | flex
        ) | color(seg_color);

        cols.push_back(vbox({
            block_el,
            details_box | flex
        }) | flex);
    }

    char ctx_buf[128];
    std::snprintf(ctx_buf, sizeof(ctx_buf), "Snapshot ID: %llu | Tick: %llu", (unsigned long long)frame.frame_index, (unsigned long long)frame.tick);
    auto columns = hbox(std::move(cols)) | flex;
    return vbox({
        hbox({
            text("CONTEXT: ") | bold | color(Color::Yellow),
            text(ctx_buf) | color(Color::Cyan) | bold
        }),
        separator(),
        columns
    });
}

FtxuiDashboard::FtxuiDashboard() {
    register_observe_states_["VRAM.CURSOR_BLINK_FLAG"] = false;
}

FtxuiDashboard::~FtxuiDashboard() = default;

std::vector<FtxuiDashboard::FlowStep> FtxuiDashboard::get_flow_steps(const std::vector<UiLogEntry>& logs) const {
    std::vector<FlowStep> raw_steps;
    for (const auto& log : logs) {
        if (log.text.rfind("[STEP] ", 0) == 0) {
            std::string step_text = log.text.substr(7);
            std::string layer_name = "UNKNOWN";
            std::string detail = step_text;
            Color col = Color::White;
            
            if (step_text.find("Layer 1 (REQUEST)") != std::string::npos) {
                layer_name = "REQUEST";
                col = Color::Cyan;
            } else if (step_text.find("Layer 2 (ENGINE)") != std::string::npos) {
                layer_name = "ENGINE";
                col = Color::Yellow;
            } else if (step_text.find("Layer 4 (RESPONSE)") != std::string::npos) {
                layer_name = "RESPONSE";
                col = Color::Magenta;
            } else if (step_text.find("Layer 5 (TRANSPORT)") != std::string::npos) {
                layer_name = "TRANSPORT";
                col = Color::Green;
            }
            
            size_t colon_pos = step_text.find("): ");
            if (colon_pos != std::string::npos) {
                detail = step_text.substr(colon_pos + 3);
                if (detail.rfind("REQUEST_STATE: ", 0) == 0) detail = detail.substr(15);
                else if (detail.rfind("ENGINE_STATUS: ", 0) == 0) detail = detail.substr(14);
                else if (detail.rfind("RESPONSE_STATE: ", 0) == 0) detail = detail.substr(16);
                else if (detail.rfind("TRANSPORT_STATUS: ", 0) == 0) detail = detail.substr(18);
            }
            
            FlowStep s;
            s.tick = log.tick;
            s.frame_index = log.source_frame_index;
            s.layer = layer_name;
            s.detail = detail;
            s.color = col;
            raw_steps.push_back(s);
        }
    }

    std::vector<FlowStep> collapsed = raw_steps;

    int start_idx = -1;
    // 1. Search backwards for the latest transition to PENDING (true request start)
    for (int i = (int)collapsed.size() - 1; i >= 0; --i) {
        if (collapsed[i].layer == "REQUEST" && 
            collapsed[i].detail.find("-> PENDING") != std::string::npos) {
            start_idx = i;
            break;
        }
    }
    // 2. Fallback: search backwards for transition to CONSUMED
    if (start_idx == -1) {
        for (int i = (int)collapsed.size() - 1; i >= 0; --i) {
            if (collapsed[i].layer == "REQUEST" && 
                collapsed[i].detail.find("-> CONSUMED") != std::string::npos) {
                start_idx = i;
                break;
            }
        }
    }

    if (start_idx == -1) {
        // Fallback: if no active request is found, just show the last 60 steps,
        // aligned to the nearest REQUEST step.
        start_idx = 0;
        if (collapsed.size() > 60) {
            start_idx = (int)collapsed.size() - 60;
        }
        while (start_idx < (int)collapsed.size() && collapsed[start_idx].layer != "REQUEST") {
            start_idx++;
        }
        if (start_idx >= (int)collapsed.size()) {
            start_idx = 0;
        }
    } else {
        // If the transaction has too many steps (e.g. > 60), cap it
        // to keep the last 60 steps, and align to the nearest REQUEST step within those
        if ((int)collapsed.size() - start_idx > 60) {
            int new_start = (int)collapsed.size() - 60;
            while (new_start < (int)collapsed.size() && collapsed[new_start].layer != "REQUEST") {
                new_start++;
            }
            if (new_start < (int)collapsed.size()) {
                start_idx = new_start;
            }
        }
    }

    if (start_idx > 0) {
        collapsed.erase(collapsed.begin(), collapsed.begin() + start_idx);
    }
    return collapsed;

}

int FtxuiDashboard::get_engine_flow_pane_height(const std::vector<UiLogEntry>& logs) const {
    std::vector<FlowStep> steps = get_flow_steps(logs);
    if (steps.empty()) {
        return 15; // default fallback height
    }

    auto term = Terminal::Size();
    // Inner width of the flowchart area:
    // Terminal width - window borders (2) - padding/margins.
    int inner_width = term.dimx - 6;
    if (inner_width < 40) inner_width = 40; // minimum clamp

    int current_width = 0;
    int rows = 1;
    for (size_t i = 0; i < steps.size(); ++i) {
        int w = 24; // box width
        if (i > 0) {
            // we have an arrow of width 5 before the box (" ──➤ ")
            if (current_width + 5 > inner_width) {
                rows++;
                current_width = 5;
            } else {
                current_width += 5;
            }
        }
        if (current_width + w > inner_width) {
            rows++;
            current_width = w;
        } else {
            current_width += w;
        }
    }

    // Required height: 2 (window border) + 1 (header) + 1 (separator) + rows * 4 (flowchart rows) + 1 (separator) + 7 (details)
    return 12 + rows * 4;
}

void FtxuiDashboard::update_time_travel_mode(int new_offset) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (new_offset < -1) new_offset = -1;
    if (new_offset >= (int)snapshots_.size()) new_offset = (int)snapshots_.size() - 1;
    
    if (new_offset >= 0 && time_travel_offset_ == -1) {
        // Entering time travel
        was_paused_before_time_travel_ = frame_.slave_paused;
        if (on_pause_set_) on_pause_set_(true);
    } else if (new_offset == -1 && time_travel_offset_ >= 0) {
        // Leaving time travel
        if (on_pause_set_) on_pause_set_(was_paused_before_time_travel_);
    }
    
    time_travel_offset_ = new_offset;
}

// --- Menu Management ---
std::vector<std::string> FtxuiDashboard::main_menu_entries_ = {
    "Debugger",
    "Configure Views",
    "Simulator Functions",
    "Opcode Execution"
};
std::vector<std::string> FtxuiDashboard::debugger_menu_entries_ = {
    ".. Back",
    "Play / Pause (F12)",
    "Single CPU Step (F11)",
    "Single Tick Step (F10)",
    "Step to RAM Change",
    "History: Rewind (PageUp / [)",
    "History: Forward (PageDown / ])",
    "History: Jump to Live",
    "Clear History"
};
std::vector<std::string> FtxuiDashboard::sim_func_menu_entries_ = {
    ".. Back",
    "Clock Speed (kHz)",
    "Set DIP Switches (0-7)"
};
std::vector<std::string> FtxuiDashboard::debug_menu_entries_ = {
    ".. Back",
    "View Logs",
    "View Memory Map",
    "View VRAM",
    "View Request Flow",
    "RAM Observer",
    "Observer/Log Config (F5)",
    "Clear Current View"
};
std::vector<std::string> FtxuiDashboard::opcode_menu_entries_ = {
    ".. Back",
    "Reset Slave",
    "Ping",
    "Flush",
    "Clear Display (char)",
    "Read VRAM (pos count)", // Index 4
    "Write Buffer (pos count text)",
    "Set Cursor (pos)",
    "Set Cursor Char (char)",
    "Set Blink Freq (10ms)",
    "Set Cursor Visible (0|1)",
    "Set Refresh Mode (0|1)",
    "Direct Command Input"
};

Element FtxuiDashboard::render_header_pane(const UiTickFrame& frame, Element input_field_element) {
    char buf[256];
    
    std::string dip_info = "DIP: ";
    for (int i = 2; i >= 0; --i) {
        dip_info += (frame.dip_switches & (1 << i)) ? "█" : "░";
    }

    std::string sda_str = frame.sda_pin ? "H" : "L";
    std::string scl_str = frame.scl_pin ? "H" : "L";

    std::snprintf(buf, sizeof(buf),
        "SIM: %7.1f Hz | UI: %5.1f FPS | SLAVE: %8.2f kHz | RATIO: %5.3f ms/ms | SDA: %s | SCL: %s | %s",
        frame.sim_tick_hz,
        frame.ui_fps,
        frame.slave_actual_hz / 1000.0,
        frame.ms_ratio,
        sda_str.c_str(),
        scl_str.c_str(),
        dip_info.c_str()
    );
    std::string timing_info = buf;
    
    std::snprintf(buf, sizeof(buf),
        "FRAME: %-8llu | TICK: %-10llu | STATUS: %s%s",
        (unsigned long long)frame.frame_index,
        (unsigned long long)frame.tick,
        frame.slave_running ? "RUNNING" : "STOPPED",
        frame.slave_paused ? " (PAUSED)" : ""
    );
    std::string state_info = buf;

    auto make_menu_item = [&](const std::string& label, bool selected, bool active_focus) {
        auto e = text(label);
        if (active_focus) {
            e = e | bold | color(Color::Yellow) | inverted;
        } else if (selected) {
            e = e | bold | color(Color::Yellow);
        } else {
            e = e | dim;
        }
        return e;
    };

    Element menu_bar = hbox({
        text(" MENU: ") | bold,
        make_menu_item("[F1] Debugger", focused_panel_ == FocusedPanel::Debugger, focused_panel_ == FocusedPanel::Debugger),
        text("  "),
        make_menu_item("[F2] Flow", focused_panel_ == FocusedPanel::RequestFlow, focused_panel_ == FocusedPanel::RequestFlow),
        text("  "),
        make_menu_item("[F3] Sim Funcs", focused_panel_ == FocusedPanel::SimFunctions || active_menu_ == ActiveMenu::SimulatorFunctions, focused_panel_ == FocusedPanel::SimFunctions),
        text("  "),
        make_menu_item("[F4] Injector", focused_panel_ == FocusedPanel::OpcodeInjector, focused_panel_ == FocusedPanel::OpcodeInjector),
        text("  "),
        make_menu_item("[F5] Mem Map", focused_panel_ == FocusedPanel::MemoryMap, focused_panel_ == FocusedPanel::MemoryMap),
        text("  "),
        make_menu_item("[F6] Views", focused_panel_ == FocusedPanel::ViewsMenu, focused_panel_ == FocusedPanel::ViewsMenu),
        text("  "),
        make_menu_item("[F7] Logs", focused_panel_ == FocusedPanel::LogsOrObserver, focused_panel_ == FocusedPanel::LogsOrObserver),
        text("  "),
        make_menu_item("[F8] Filters", focused_panel_ == FocusedPanel::MemoryMapConfig, focused_panel_ == FocusedPanel::MemoryMapConfig)
    }) | center;

    Element sub_menu = ftxui::emptyElement();
    if (focused_panel_ == FocusedPanel::ViewsMenu) {
        auto make_view_toggle = [&](const std::string& name, bool enabled, int index) {
            std::string label = (enabled ? "[X] " : "[ ] ") + name;
            auto e = text(label);
            if (index == views_menu_selected_) {
                e = e | bold | color(Color::Yellow) | inverted;
            } else if (enabled) {
                e = e | color(Color::Green);
            } else {
                e = e | dim;
            }
            return e;
        };

        sub_menu = hbox({
            text("   VIEWS CHECKLIST: ") | bold,
            make_view_toggle("Logs", show_logs_, 0),
            text("  "),
            make_view_toggle("MemMap", show_memory_map_, 1),
            text("  "),
            make_view_toggle("VRAM", show_vram_, 2),
            text("  "),
            make_view_toggle("Flow", show_engine_flow_, 3),
            text("  "),
            make_view_toggle("Observer", show_observer_, 4),
            text("  "),
            make_view_toggle("Debugger", show_debugger_, 5),
            text("  "),
            make_view_toggle("Injector", show_injector_, 6)
        }) | center;
    }
    else if (focused_panel_ == FocusedPanel::SimFunctions || active_menu_ == ActiveMenu::SimulatorFunctions) {
        if (opcode_editing_) {
            std::string prompt_str = (sim_func_menu_selected_ == 1) ? " SET CLOCK SPEED (kHz): " : " SET DIP SWITCHES (0-7): ";
            sub_menu = hbox({
                text(prompt_str) | bold | color(Color::Yellow),
                input_field_element
            }) | center;
        } else {
            auto make_sim_item = [&](const std::string& name, int index) {
                auto e = text(name);
                if (index == sim_func_menu_selected_) {
                    e = e | bold | color(Color::Yellow) | inverted;
                }
                return e;
            };
            sub_menu = hbox({
                text("   SIM FUNCTIONS: ") | bold,
                make_sim_item("[1] Clock Speed", 1),
                text("  "),
                make_sim_item("[2] DIP Switches", 2),
                text("  "),
                make_sim_item("[Esc] Back", 0)
            }) | center;
        }
    }

    Elements header_rows;
    header_rows.push_back(text(timing_info));
    header_rows.push_back(text(state_info) | dim);
    header_rows.push_back(separator());
    header_rows.push_back(menu_bar);
    if (sub_menu != ftxui::emptyElement()) {
        header_rows.push_back(separator());
        header_rows.push_back(sub_menu);
    }

    return window(
        text("SIMULATOR DASHBOARD") | bold,
        vbox(std::move(header_rows))
    );
}

Element FtxuiDashboard::render_debugger_pane(const UiTickFrame& frame) {
    auto make_button = [&](const std::string& icon, const std::string& label, int index) {
        bool is_selected = (index == debugger_grid_selected_ && focused_panel_ == FocusedPanel::Debugger);
        std::string button_text = " [" + icon + "] " + label + " ";
        auto e = text(button_text) | center | size(WIDTH, EQUAL, 18) | border;
        if (is_selected) {
            e = e | bold | color(Color::Yellow);
        } else if (frame.slave_paused && (index == 4 || index == 5)) {
            e = e | color(Color::Cyan);
        } else {
            e = e | dim;
        }
        return e;
    };

    auto b0 = make_button(frame.slave_paused ? "▶" : "⏸", frame.slave_paused ? "Resume" : "Pause", 0);
    auto b1 = make_button("➔", "Step CPU", 1);
    auto b2 = make_button("➔", "Step Tick", 2);

    auto b3 = make_button("➔", "RAM Change", 3);
    auto b4 = make_button("⏪", "Rewind", 4);
    auto b5 = make_button("⏩", "Forward", 5);

    auto b6 = make_button("⟳", "Go Live", 6);
    auto b7 = make_button("🗑", "Clear Hist", 7);
    auto b_empty = text("") | size(WIDTH, EQUAL, 18) | size(HEIGHT, EQUAL, 3);

    auto grid = vbox({
        hbox({ b0, b1, b2 }) | center,
        hbox({ b3, b4, b5 }) | center,
        hbox({ b6, b7, b_empty }) | center
    });

    bool is_time_travel = false;
    int tt_idx = 0;
    int tt_total = 0;
    std::string diff_str = "";
    {
        std::lock_guard<std::mutex> lock(mutex_);
        tt_total = (int)snapshots_.size();
        if (time_travel_offset_ >= 0 && time_travel_offset_ < (int)snapshots_.size()) {
            is_time_travel = true;
            tt_idx = tt_total - time_travel_offset_;
            
            int idx_in_vec = tt_total - 1 - time_travel_offset_;
            if (idx_in_vec > 0 && idx_in_vec < tt_total) {
                uint64_t diff_ticks = snapshots_[idx_in_vec].tick - snapshots_[idx_in_vec - 1].tick;
                double tick_hz = frame.sim_tick_hz > 0 ? frame.sim_tick_hz : 1000.0;
                double diff_ms = (double)diff_ticks * (1000.0 / tick_hz);
                if (diff_ms < 1.0) {
                    double diff_us = diff_ms * 1000.0;
                    char diff_buf[64];
                    std::snprintf(diff_buf, sizeof(diff_buf), " (+%.1f us)", diff_us);
                    diff_str = diff_buf;
                } else {
                    char diff_buf[64];
                    std::snprintf(diff_buf, sizeof(diff_buf), " (+%.1f ms)", diff_ms);
                    diff_str = diff_buf;
                }
            } else {
                diff_str = " (First)";
            }
        }
    }

    Element status_line;
    if (is_time_travel) {
        status_line = hbox({
            text(" STATUS: ") | bold,
            text("TIME TRAVEL") | bold | color(Color::Yellow),
            text("  |  SNAPSHOT: ") | bold,
            text(std::to_string(tt_idx) + " / " + std::to_string(tt_total)) | color(Color::Cyan) | bold,
            text(diff_str) | color(Color::Yellow) | bold
        }) | center;
    } else {
        status_line = hbox({
            text(" STATUS: ") | bold,
            text(frame.slave_paused ? "PAUSED" : "RUNNING") | bold | color(frame.slave_paused ? Color::Red : Color::Green)
        }) | center;
    }

    return vbox({
        grid,
        separator(),
        status_line
    });
}

Element FtxuiDashboard::render_injector_pane(const UiTickFrame& frame, Element input_field_element) {
    (void)frame;
    Elements col1;
    Elements col2;

    auto make_opcode_item = [&](int index, const std::string& label) {
        bool is_selected = (index == opcode_menu_selected_ && focused_panel_ == FocusedPanel::OpcodeInjector);
        std::string text_str = (is_selected ? "> " : "  ") + label;
        auto e = text(text_str);
        if (is_selected) {
            e = e | bold | color(Color::Yellow) | inverted;
        }
        return e;
    };

    col1.push_back(make_opcode_item(0, "Reset Slave"));
    col1.push_back(make_opcode_item(1, "Ping"));
    col1.push_back(make_opcode_item(2, "Flush"));
    col1.push_back(make_opcode_item(3, "Clear Display"));
    col1.push_back(make_opcode_item(4, "Read VRAM"));
    col1.push_back(make_opcode_item(5, "Write Buffer"));

    col2.push_back(make_opcode_item(6, "Set Cursor"));
    col2.push_back(make_opcode_item(7, "Cursor Char"));
    col2.push_back(make_opcode_item(8, "Blink Freq"));
    col2.push_back(make_opcode_item(9, "Cursor Visible"));
    col2.push_back(make_opcode_item(10, "Refresh Mode"));
    col2.push_back(make_opcode_item(11, "Direct Packets"));

    auto grid = hbox({
        vbox(std::move(col1)) | flex,
        vbox(std::move(col2)) | flex
    });

    Element bottom_area = ftxui::emptyElement();
    if (opcode_editing_) {
        bottom_area = input_field_element;
    } else {
        std::string help_str = "";
        switch (opcode_menu_selected_) {
            case 0:  help_str = "RESET: Full slave reset. Re-initializes firmware."; break;
            case 1:  help_str = "PING: Slave should reply with PONG (0x03)."; break;
            case 2:  help_str = "FLUSH: Forces immediate VRAM transfer to display."; break;
            case 3:  help_str = "CLEAR: Fills display with a char. Params: [char]"; break;
            case 4:  help_str = "READ VRAM: Reads [count] bytes. Params: [pos] [count]"; break;
            case 5:  help_str = "WRITE BUF: Writes [text] at [pos]. Params: [pos] [count] [text]"; break;
            case 6:  help_str = "SET CURSOR: Sets VRAM position. Params: [pos]"; break;
            case 7:  help_str = "CURSOR CHAR: Changes blinking cursor char. Params: [char]"; break;
            case 8:  help_str = "BLINK FREQ: Rate in 10ms steps. Params: [freq]"; break;
            case 9:  help_str = "VISIBILITY: Cursor ON (1) or OFF (0). Params: [0|1]"; break;
            case 10: help_str = "REFRESH MODE: 1=Auto-write, 0=Manual (Flush). Params: [0|1]"; break;
            case 11: help_str = "DIRECT: Sends a raw hex packet to I2C."; break;
        }
        bottom_area = text(" HELP: " + help_str) | dim | italic;
    }

    std::string resp_str = "no data";
    Color resp_color = Color::GrayDark;
    
    if (last_response_.has_data) {
        std::string op_name = debug_opcode_name(last_response_.opcode);
        if (op_name.rfind("PROTOCOL_OPCODE_", 0) == 0) {
            op_name = op_name.substr(16);
        } else if (op_name.rfind("W32DL1414_OPCODE_", 0) == 0) {
            op_name = op_name.substr(17);
        }
        
        resp_str = "Opcode: " + op_name + " (ID " + std::to_string(last_response_.id) + ") | Payload: [" + format_payload_snippet(last_response_.payload_hex, 28) + "]";
        if (last_response_.success) {
            resp_str += " | SUCCESS (OK)";
            resp_color = Color::Green;
        } else {
            resp_str += " | FAILED (I2C ERR)";
            resp_color = Color::Red;
        }
    }

    bool is_locked = (time_travel_offset_ >= 0);
    if (is_locked) {
        return vbox({
            text(" 🔒 INJECTOR LOCKED (TIME TRAVEL ACTIVE) ") | hcenter | bold | bgcolor(Color::Red) | color(Color::Yellow),
            separator(),
            text("You cannot execute opcodes on historical states.") | hcenter | dim,
            text("Press ']' or select 'Go Live' to exit time travel.") | hcenter | dim,
            filler(),
            separator(),
            hbox({
                text(" LAST I2C RESPONSE> ") | color(Color::Cyan) | dim,
                text(resp_str) | color(Color::Cyan) | bold | dim,
            }),
        });
    }

    return vbox({
        grid | flex,
        separator(),
        hbox({
            text(" LAST I2C RESPONSE> ") | color(Color::Cyan),
            text(resp_str) | color(Color::Cyan) | bold,
        }),
        separator(),
        bottom_area
    });
}

std::vector<FtxuiDashboard::ConfigItem> FtxuiDashboard::get_config_items(const UiTickFrame& frame) {
    std::vector<ConfigItem> items;
    for (const auto& seg : frame.segments) {
        if (segment_observe_states_.find(seg.name) == segment_observe_states_.end()) {
            segment_observe_states_[seg.name] = true;
        }
        ConfigItem seg_item;
        seg_item.type = ConfigItem::Type::Segment;
        seg_item.name = seg.name;
        seg_item.display_label = seg.name + " (Segment)";
        seg_item.state_ptr = &segment_observe_states_[seg.name];
        items.push_back(seg_item);

        for (const auto& cell : seg.cells) {
            std::string key = seg.name + "." + cell.reg;
            if (register_observe_states_.find(key) == register_observe_states_.end()) {
                register_observe_states_[key] = true;
            }
            ConfigItem reg_item;
            reg_item.type = ConfigItem::Type::Register;
            reg_item.name = key;
            reg_item.display_label = "  - " + cell.reg;
            reg_item.state_ptr = &register_observe_states_[key];
            reg_item.parent_segment = seg.name;
            reg_item.reg_name = cell.reg;
            items.push_back(reg_item);
        }
    }

    for (const auto& tag : known_tags_) {
        ConfigItem tag_item;
        tag_item.type = ConfigItem::Type::LogTag;
        tag_item.name = tag;
        tag_item.display_label = "Tag: " + tag;
        tag_item.state_ptr = &tag_filter_states_[tag];
        items.push_back(tag_item);
    }

    for (const auto& comp : known_modules_) {
        ConfigItem comp_item;
        comp_item.type = ConfigItem::Type::LogModule;
        comp_item.name = comp;
        comp_item.display_label = "Modul: " + comp;
        comp_item.state_ptr = &module_filter_states_[comp];
        items.push_back(comp_item);
    }

    return items;
}

Element FtxuiDashboard::render_observer_config_pane(const UiTickFrame& frame) {
    std::vector<ConfigItem> items = get_config_items(frame);
    Elements checkboxes;
    checkboxes.push_back(text("OBSERVER & LOG FILTER CONFIG") | bold | color(Color::Cyan));
    checkboxes.push_back(separator());

    for (int i = 0; i < (int)items.size(); ++i) {
        const auto& item = items[i];
        bool state = *(item.state_ptr);
        bool is_selected = (i == debug_menu_selected_);

        auto prefix = text(is_selected ? "> " : "  ");
        auto box = text(state ? "[X] " : "[ ] ") | (state ? color(Color::Green) : dim);
        auto label = text(item.display_label) | (state ? color(Color::White) : dim);

        auto line = hbox({ prefix, box, label });
        if (is_selected) line = line | bold | color(Color::Yellow) | inverted;

        checkboxes.push_back(line);
    }
    return vbox(std::move(checkboxes)) | vscroll_indicator | yframe;
}

Element FtxuiDashboard::render_ram_observer_pane(const std::vector<UiRamChangeEntry>& changes) {
    Elements static_lines;

    // Header Zeile für die tabellarische Darstellung
    static_lines.push_back(hbox({
        text(" TICK")        | size(WIDTH, EQUAL, 9)  | bold,
        text(" ADDR")        | size(WIDTH, EQUAL, 7)  | bold,
        text(" SEGMENT")     | size(WIDTH, EQUAL, 12) | bold,
        text(" REGISTER")    | size(WIDTH, EQUAL, 24) | bold,
        text(" OLD (HEX/DEC/CHR)") | size(WIDTH, EQUAL, 18) | bold,
        text(" NEW (HEX/DEC/CHR)") | size(WIDTH, EQUAL, 18) | bold,
        text(" MEANING")           | bold,
    }) | dim);
    static_lines.push_back(separator());

    Elements change_lines;
    if (changes.empty()) {
        change_lines.push_back(text("(no RAM changes observed)") | dim | center);
        return vbox({vbox(std::move(static_lines)), vbox(std::move(change_lines)) | flex}) | flex;
    }

    int idx = 0;
    for (const auto& change : changes) {
        auto tick_col       = text(" " + pad_right(std::to_string(change.tick), 8));
        auto addr_col       = text(" " + pad_right(change.address_hex, 6));
        auto seg_col        = text(" " + pad_right(change.segment, 11));
        auto label_col      = text(" " + pad_right(change.label, 23));
        
        std::string old_fmt = change.old_value_hex + " (" + pad_left(change.old_value_dec, 3) + ") '" + change.old_value_txt + "'";
        std::string new_fmt = change.new_value_hex + " (" + pad_left(change.new_value_dec, 3) + ") '" + change.new_value_txt + "'";
        
        auto old_val_col    = text(" " + pad_right(old_fmt, 17));
        auto new_val_col    = text(" " + pad_right(new_fmt, 17));
        auto meaning_col    = text(" " + change.meaning);

        Element line = hbox({
            tick_col    | size(WIDTH, EQUAL, 9),
            addr_col    | size(WIDTH, EQUAL, 7),
            seg_col     | size(WIDTH, EQUAL, 12),
            label_col   | size(WIDTH, EQUAL, 24),
            old_val_col | size(WIDTH, EQUAL, 18) | dim,
            new_val_col | size(WIDTH, EQUAL, 18) | color(Color::Yellow) | bold,
            meaning_col | flex | color(Color::Cyan),
        });
        if (idx == observer_scroll_line_) {
            line = line | focus;
        }
        change_lines.push_back(line);
        idx++;
    }

    int display_count = (int)changes.size();
    if (!observer_auto_scroll_ && observer_scroll_line_ >= display_count - 1) {
        observer_auto_scroll_ = true;
    }
    if (observer_auto_scroll_) {
        observer_scroll_line_ = display_count > 0 ? display_count - 1 : 0;
    } else {
        if (observer_scroll_line_ < 0) {
            observer_scroll_line_ = 0;
        }
    }

    return vbox({
        vbox(std::move(static_lines)),
        vbox(std::move(change_lines)) | vscroll_indicator | yframe | flex
    }) | flex;
}



void FtxuiDashboard::snapshot(UiTickFrame& frame, std::vector<UiLogEntry>& logs) const {
    std::lock_guard<std::mutex> lock(mutex_);
    frame = frame_;
    frame.ram_changes = ram_changes_history_; // Historie für die Anzeige bereitstellen
    logs = log_history_;
}

void FtxuiDashboard::clear_logs() {
    std::lock_guard<std::mutex> lock(mutex_);
    log_history_.clear();
}

void FtxuiDashboard::clear_ram_observer() {
    std::lock_guard<std::mutex> lock(mutex_);
    ram_changes_history_.clear();
}



void FtxuiDashboard::update_frame(const UiTickFrame& frame) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        frame_ = frame;
        if (!frame.logs.empty()) {
            // Stamp logs with the frame_index of their originating frame before storing
            for (auto log_copy : frame.logs) {
                log_copy.source_frame_index = frame.frame_index;
                log_history_.push_back(std::move(log_copy));
            }
            // Befülle Log-Wörterbücher
            for (const auto& log : frame.logs) {
                if (!log.tag.empty()) {
                    known_tags_.insert(log.tag);
                    if (tag_filter_states_.find(log.tag) == tag_filter_states_.end()) {
                        tag_filter_states_[log.tag] = true;
                    }
                }
                if (!log.component.empty()) {
                    known_modules_.insert(log.component);
                    if (module_filter_states_.find(log.component) == module_filter_states_.end()) {
                        module_filter_states_[log.component] = true;
                    }
                }
                if (!log.function.empty()) {
                    known_functions_.insert(log.function);
                    if (function_filter_states_.find(log.function) == function_filter_states_.end()) {
                        function_filter_states_[log.function] = true;
                    }
                }
            }
            // Begrenze Historie auf die letzten 500 Einträge
            if (log_history_.size() > 500) {
                log_history_.erase(log_history_.begin(), 
                                 log_history_.begin() + (log_history_.size() - 500));
            }
        }
        // RAM-Änderungen in die Historie übernehmen
        if (!frame.ram_changes.empty()) {
            ram_changes_history_.insert(ram_changes_history_.end(), frame.ram_changes.begin(), frame.ram_changes.end());
            if (ram_changes_history_.size() > 500) {
                ram_changes_history_.erase(ram_changes_history_.begin(),
                                         ram_changes_history_.begin() + (ram_changes_history_.size() - 500));
            }
        }
        // 1. I2C Response auswerten und cachen
        uint8_t resp_state = get_cell_u8(frame, "RESPONSE", "STATE", 0);
        if (resp_state == 2 || resp_state == 3) { // COMMITTED or FETCHED
            uint8_t resp_id = get_cell_u8(frame, "RESPONSE", "REQUEST_ID", 0);
            uint8_t resp_op = get_cell_u8(frame, "RESPONSE", "OPCODE", 0);
            std::string resp_pld = get_cell_str(frame, "RESPONSE", "PAYLOAD");
            
            last_response_.tick = frame.tick;
            last_response_.id = resp_id;
            last_response_.opcode = resp_op;
            last_response_.payload_hex = resp_pld;
            
            uint8_t tr_err = get_cell_u8(frame, "TRANSPORT", "ERROR_CODE", 0);
            last_response_.success = (tr_err == 0);
            last_response_.has_data = true;
        }



        // Snapshot in Historie ablegen (nur bei Tick- oder RAM-Änderungen)
        bool ram_changed = false;
        if (!snapshots_.empty()) {
            if (snapshots_.back().segments.size() != frame.segments.size()) {
                ram_changed = true;
            } else {
                for (size_t i = 0; i < frame.segments.size(); ++i) {
                    const auto& s1 = snapshots_.back().segments[i];
                    const auto& s2 = frame.segments[i];
                    if (s1.cells.size() != s2.cells.size()) {
                        ram_changed = true;
                        break;
                    }
                    for (size_t j = 0; j < s1.cells.size(); ++j) {
                        if (s1.cells[j].reg == "CURSOR_BLINK_FLAG") {
                            continue;
                        }
                        if (s1.cells[j].value != s2.cells[j].value) {
                            ram_changed = true;
                            break;
                        }
                    }
                    if (ram_changed) break;
                }
            }
        }

        if (snapshots_.empty() || ram_changed || !frame.logs.empty()) {
            UiTickFrame snapshot_copy = frame;
            snapshot_copy.ram_changes.clear(); // Clear to prevent heap-thrashing / std::bad_alloc
            snapshot_copy.logs.clear();        // Clear to prevent heap-thrashing / std::bad_alloc
            snapshots_.push_back(snapshot_copy);

            if (snapshots_.size() > 500) {
                snapshots_.erase(snapshots_.begin());
            }
        }
    }

    if (screen_) {
        screen_->PostEvent(Event::Custom);
    }
}

void FtxuiDashboard::request_quit() {
    quit_requested_.store(true);
    if (screen_) {
        screen_->PostEvent(Event::Custom);
    }
}

void FtxuiDashboard::run() {
    auto screen = ScreenInteractive::Fullscreen();
    screen_ = &screen;

    // Hilfs-Lambda zur Prüfung der Gültigkeit (für die farbliche Anzeige)
    auto check_valid = [&](int opcode, int param_idx, const std::string& val) -> bool {
        if (val.empty()) return false;
        int v = -1;
        try { 
            if (val.size() > 2 && val.substr(0,2) == "0x") v = std::stoi(val, nullptr, 16);
            else v = std::stoi(val); 
        } catch(...) {
            if (opcode == 4 || opcode == 8) return true; // Clear/Char erlauben auch Zeichen
            if (opcode == 6 && param_idx == 3) return true; // Text ist immer valide
            return false; 
        }

        switch(opcode) {
            case 5: // READ VRAM (pos, count)
            case 6: // WRITE BUF (pos, count)
                if (param_idx == 1) return (v >= 0 && v <= 255); // Pos can be 0xFF
                if (param_idx == 2) return (v >= 1 && v <= 16);  // Netto data length is 16
                break;
            case 7: // SET CURSOR
                return (v >= 0 && v <= 255); // Pos can be 0xFF, masked to 0-127 in engine
            case 9: // BLINK FREQ
                return (v >= 0 && v <= 255);
            case 10: // VISIBILITY
            case 11: // REFRESH MODE
                return (v == 0 || v == 1);
            case 100: // Clock Speed
                return (v >= 1 && v <= 100000);
            case 101: // DIP Switches
                return (v >= 0 && v <= 7);
        }
        return true;
    };

    auto validate_input = [&]() -> bool {
        input_error_msg_.clear();
        std::vector<std::string> issues;

        if (mem_map_editing_) {
            try {
                if (input_param1_.size() > 2 && input_param1_.substr(0,2) == "0x") {
                    std::stoul(input_param1_, nullptr, 16);
                } else {
                    std::stoul(input_param1_, nullptr, 16);
                }
            } catch(...) {
                issues.push_back("HEX VALUE");
            }
        } else if (active_menu_ == ActiveMenu::OpcodeExecution && opcode_menu_selected_ >= 3) {
            int backend_idx = opcode_menu_selected_ + 1;
            if (backend_idx != 10 && backend_idx != 11) {
                if (!check_valid(backend_idx, 1, input_param1_)) issues.push_back("P1");
                if (backend_idx == 5 || backend_idx == 6) {
                    if (!check_valid(backend_idx, 2, input_param2_)) issues.push_back("P2");
                }
                if (backend_idx == 6 && input_param3_.empty()) issues.push_back("TEXT");
            }
        } else if (active_menu_ == ActiveMenu::SimulatorFunctions) {
            if (sim_func_menu_selected_ == 1) { // Clock Speed
                if (!check_valid(100, 1, input_param1_)) issues.push_back("CLOCK");
            } else if (sim_func_menu_selected_ == 2) { // DIP Switches
                if (!check_valid(101, 1, input_param1_)) issues.push_back("DIP");
            }
        }

        if (!issues.empty()) {
            input_error_msg_ = "Invalid values in [";
            for(size_t i=0; i<issues.size(); ++i) {
                input_error_msg_ += issues[i] + (i == issues.size()-1 ? "" : ", ");
            }
            input_error_msg_ += "]. Please correct.";
            return false;
        }
        return true;
    };

    auto input_option = InputOption();
    auto input_p3_option = InputOption();

    Component input_field;
    Component input_p1;
    Component input_p2;
    Component input_p3;

    input_option.on_enter = [this, validate_input, &input_field, &input_p1, &input_p2, &input_p3] {
        if (!validate_input()) return;

        if (mem_map_editing_) {
            uint32_t cell_addr = 0;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (mem_map_col_ >= 0 && mem_map_col_ < (int)frame_.segments.size()) {
                    const auto& seg = frame_.segments[mem_map_col_];
                    if (mem_map_row_ >= 0 && mem_map_row_ < (int)seg.cells.size()) {
                        const auto& cell = seg.cells[mem_map_row_];
                        cell_addr = cell.addr;
                    }
                }
            }

            std::vector<uint8_t> bytes;
            std::stringstream ss(input_param1_);
            std::string tok;
            while (ss >> tok) {
                try {
                    if (tok.size() > 2 && tok.substr(0,2) == "0x") {
                        bytes.push_back(static_cast<uint8_t>(std::stoul(tok, nullptr, 16)));
                    } else {
                        bytes.push_back(static_cast<uint8_t>(std::stoul(tok, nullptr, 16)));
                    }
                } catch(...) {}
            }
            if (bytes.empty()) {
                try {
                    bytes.push_back(static_cast<uint8_t>(std::stoul(input_param1_, nullptr, 16)));
                } catch(...) {}
            }

            if (on_ram_write_ && !bytes.empty()) {
                for (size_t i = 0; i < bytes.size(); ++i) {
                    on_ram_write_(cell_addr + i, bytes[i]);
                }
            }

            input_param1_.clear();
            mem_map_editing_ = false;
            return;
        }

        std::string combined = input_str_;
        int backend_idx = opcode_menu_selected_ + 1;
        if (active_menu_ == ActiveMenu::OpcodeExecution && opcode_menu_selected_ >= 3 && opcode_menu_selected_ <= 10) {
            combined = input_param1_;
            if (!input_param2_.empty()) combined += " " + input_param2_;
            if (!input_param3_.empty()) combined += " " + input_param3_;
        }

        // Submit callbacks
        if (active_menu_ == ActiveMenu::SimulatorFunctions) {
            int val = 0;
            try { val = std::stoi(input_param1_); } catch(...) {}
            if (sim_func_menu_selected_ == 1) {
                if (on_clock_change_) on_clock_change_(val);
            } else if (sim_func_menu_selected_ == 2) {
                if (on_dip_change_) on_dip_change_(val);
            }
            input_param1_.clear();
            opcode_editing_ = false;
        } else {
            if (on_string_submit_) {
                on_string_submit_(combined, (active_menu_ == ActiveMenu::OpcodeExecution) ? backend_idx : -1);
            }

            if (active_menu_ == ActiveMenu::OpcodeExecution) {
                input_str_.clear();
                input_param3_.clear();
                if (backend_idx == 6) { // Write Buffer
                    input_param2_ = "0";
                    input_p3->TakeFocus();
                } else if (backend_idx == 5) { // Read VRAM
                    input_param2_ = "16";
                    input_p2->TakeFocus();
                } else if (backend_idx == 12) { // Direct packet
                    input_field->TakeFocus();
                } else {
                    input_param1_.clear();
                    input_p1->TakeFocus();
                }
            } else {
                input_str_.clear();
                input_param1_.clear();
                input_param2_.clear();
                input_param3_.clear();
                opcode_editing_ = false;
            }
        }
    };

    input_p3_option.on_change = [this] {
        if (active_menu_ == ActiveMenu::OpcodeExecution && opcode_menu_selected_ == 5) { // Write Buffer is index 5
            input_param2_ = std::to_string(std::min((size_t)16, input_param3_.size()));
        }
    };
    input_p3_option.on_enter = input_option.on_enter;

    input_field = Input(&input_str_, "...", input_option);
    input_p1 = Input(&input_param1_, "", input_option);
    input_p2 = Input(&input_param2_, "", input_option);
    input_p3 = Input(&input_param3_, "", input_p3_option);

    // Container für die Navigation mit TAB
    auto inputs = Container::Horizontal({
        input_field,
        input_p1,
        input_p2,
        input_p3,
    });

    Component renderer = Renderer(inputs, [this, input_field, input_p1, input_p2, input_p3, validate_input, check_valid] {
        UiTickFrame frame;
        std::vector<UiLogEntry> logs;
        snapshot(frame, logs);

        UiTickFrame display_frame = frame;
        std::vector<UiLogEntry> display_logs = logs;
        std::vector<UiRamChangeEntry> display_ram_changes = frame.ram_changes;
        bool is_time_travel = false;
        int tt_idx = 0;
        int tt_total = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            tt_total = (int)snapshots_.size();
            if (time_travel_offset_ >= 0 && time_travel_offset_ < (int)snapshots_.size()) {
                display_frame = snapshots_[snapshots_.size() - 1 - time_travel_offset_];
                is_time_travel = true;
                tt_idx = tt_total - time_travel_offset_;

                // Filter logs and ram changes on the fly based on display_frame.tick
                display_logs.clear();
                for (const auto& l : log_history_) {
                    if (l.tick <= display_frame.tick) {
                        display_logs.push_back(l);
                    }
                }
                display_ram_changes.clear();
                for (const auto& c : ram_changes_history_) {
                    if (c.tick <= display_frame.tick) {
                        display_ram_changes.push_back(c);
                    }
                }
            }
        }

        uint32_t total_ram_size = 0;
        for (const auto& seg : display_frame.segments) {
            for (const auto& cell : seg.cells) {
                if (cell.addr + cell.size > total_ram_size) {
                    total_ram_size = cell.addr + cell.size;
                }
            }
        }

        Element input_element = ftxui::emptyElement();
        if (mem_map_editing_) {
            std::string cell_name = "UNKNOWN";
            std::string cell_val = "";
            uint32_t cell_addr = 0;
            if (mem_map_col_ >= 0 && mem_map_col_ < (int)display_frame.segments.size()) {
                const auto& seg = display_frame.segments[mem_map_col_];
                if (mem_map_row_ >= 0 && mem_map_row_ < (int)seg.cells.size()) {
                    const auto& cell = seg.cells[mem_map_row_];
                    cell_name = seg.name + "." + cell.reg;
                    cell_val = cell.value;
                    cell_addr = cell.addr;
                }
            }

            input_element = hbox({
                text(" WRITE RAM [0x" + std::to_string(cell_addr) + " / " + cell_name + "] Hex: "),
                input_p1->Render() | size(WIDTH, EQUAL, 12) | inverted
            });
            if (!input_error_msg_.empty()) {
                input_element = vbox({ input_element, text(" !! ERROR: " + input_error_msg_) | color(Color::Red) | bold });
            }
        }
        else if (opcode_editing_) {
            auto decorate = [&](Component c, int p_idx, int op_code) -> Element {
                std::string val = (p_idx == 1) ? input_param1_ : (p_idx == 2) ? input_param2_ : input_param3_;
                bool valid = check_valid(op_code, p_idx, val);
                
                auto e = hbox({ c->Render() | size(WIDTH, EQUAL, 12) | size(HEIGHT, EQUAL, 1) });
                if (!valid) return e | bgcolor(Color::Red) | color(Color::White) | bold;
                return e | inverted;
            };

            if (active_menu_ == ActiveMenu::OpcodeExecution) {
                int backend_idx = opcode_menu_selected_ + 1;
                switch (backend_idx) {
                    case 4:  input_element = hbox({ text(" CLEAR (char): "), decorate(input_p1, 1, backend_idx) }); break;
                    case 5:  input_element = hbox({ text(" READ VRAM pos: "), decorate(input_p1, 1, backend_idx), text(" count: "), decorate(input_p2, 2, backend_idx) }); break;
                    case 6:  input_element = hbox({ text(" WRITE BUF pos: "), decorate(input_p1, 1, backend_idx), text(" count: "), decorate(input_p2, 2, backend_idx), text(" text: "), input_p3->Render() | flex | inverted | size(HEIGHT, EQUAL, 1) }); break;
                    case 7:  input_element = hbox({ text(" SET CURSOR pos: "), decorate(input_p1, 1, backend_idx) }); break;
                    case 8:  input_element = hbox({ text(" SET CURSOR CHAR: "), decorate(input_p1, 1, backend_idx) }); break;
                    case 9:  input_element = hbox({ text(" SET BLINK FREQ: "), decorate(input_p1, 1, backend_idx) }); break;
                    case 10: input_element = hbox({ text(" SET CURSOR VISIBLE (0|1): "), decorate(input_p1, 1, backend_idx) }); break;
                    case 11: input_element = hbox({ text(" SET REFRESH MODE (0|1): "), decorate(input_p1, 1, backend_idx) }); break;
                    case 12: input_element = hbox({ text(" DIRECT COMMAND> "), input_field->Render() | flex | inverted }); break;
                }
            } else if (active_menu_ == ActiveMenu::SimulatorFunctions) {
                if (sim_func_menu_selected_ == 1) {
                    input_element = hbox({ text(" SET CLOCK SPEED (kHz): "), decorate(input_p1, 1, 100) });
                } else if (sim_func_menu_selected_ == 2) {
                    input_element = hbox({ text(" SET DIP SWITCHES (0-7): "), decorate(input_p1, 1, 101) });
                }
            }

            if (!input_error_msg_.empty()) {
                input_element = vbox({ input_element, text(" !! ERROR: " + input_error_msg_) | color(Color::Red) | bold });
            }
        }

        // Header Element (mit Time Travel Info, falls aktiv)
        Element header_el = render_header_pane(display_frame, input_element);
        if (is_time_travel) {
            std::string tt_text = " [ TIME TRAVEL MODE - SNAPSHOT " + std::to_string(tt_idx) + " / " + std::to_string(tt_total) + " - (Press ']' to return to Live) ] ";
            header_el = vbox({
                header_el,
                text(tt_text) | hcenter | bold | bgcolor(Color::Red) | color(Color::Yellow)
            });
        }

        auto wrap_panel = [&](Element content, const std::string& title, FocusedPanel panel_id) {
            bool is_focused = (focused_panel_ == panel_id);
            Color border_col = is_focused ? Color::Yellow : Color::GrayDark;
            auto el = window(text(" " + title + " ") | (is_focused ? color(Color::Yellow) | bold : ftxui::nothing), content);
            return el | color(border_col);
        };

        // Logs & Observer Bereich nebeneinander
        Element logs_window = ftxui::emptyElement();
        if (show_logs_) {
            logs_window = render_logs_pane(display_logs, component_filter_);
        }

        Element observer_window = ftxui::emptyElement();
        if (show_observer_) {
            observer_window = render_ram_observer_pane(display_ram_changes);
        }

        Element middle_content = ftxui::emptyElement();
        if (show_logs_ && show_observer_) {
            middle_content = hbox({ logs_window | flex, separator(), observer_window | flex }) | flex;
        } else if (show_logs_) {
            middle_content = logs_window | flex;
        } else if (show_observer_) {
            middle_content = observer_window | flex;
        }

        Element middle_window = ftxui::emptyElement();
        if (show_logs_ || show_observer_ || focused_panel_ == FocusedPanel::LogsOrObserver) {
            Element middle_content = ftxui::emptyElement();
            bool display_logs = show_logs_ || (focused_panel_ == FocusedPanel::LogsOrObserver && !show_observer_);
            bool display_obs = show_observer_ || (focused_panel_ == FocusedPanel::LogsOrObserver && !show_logs_);
            
            if (display_logs && display_obs) {
                middle_content = hbox({ logs_window | flex, separator(), observer_window | flex }) | flex;
            } else if (display_logs) {
                middle_content = logs_window | flex;
            } else if (display_obs) {
                middle_content = observer_window | flex;
            }
            middle_window = wrap_panel(middle_content, "LOG HISTORY & RAM OBSERVER [F7] (Press [C] to clear)", FocusedPanel::LogsOrObserver) | flex;
        }

        // Memory Map Bereich (separat, falls aktiv)
        Element mem_map_window = ftxui::emptyElement();
        if (show_memory_map_ || focused_panel_ == FocusedPanel::MemoryMap || focused_panel_ == FocusedPanel::MemoryMapConfig) {
            FocusedPanel active_panel = (focused_panel_ == FocusedPanel::MemoryMapConfig)
                ? FocusedPanel::MemoryMapConfig
                : FocusedPanel::MemoryMap;
                
            std::string title = (active_panel == FocusedPanel::MemoryMapConfig)
                ? "OBSERVER & LOG CONFIG (F8 Grid) [F8]"
                : "MEMORY MAP (BLOCK DIAGRAM) [F5]";
                
            mem_map_window = wrap_panel(render_memory_map_block_diagram(display_frame), title, active_panel) | flex;
        }

        if (focused_panel_ == FocusedPanel::MemoryMapConfig) {
            return vbox({
                header_el,
                mem_map_window | flex
            }) | flex;
        }

        return vbox({
            header_el,

            vbox({
                // 1. SLAVE VRAM & DISPLAY
                show_vram_ ? window(text(" SLAVE VRAM & DISPLAY "), render_vram_pane(display_frame)) | flex | size(HEIGHT, LESS_THAN, 15) : ftxui::emptyElement(),

                // 2. REQUEST PROCESS VIEW
                show_engine_flow_
                    ? wrap_panel(render_engine_flow_pane(display_frame, display_logs), "REQUEST PROCESS VIEW [F2] (Arrows Left/Right to select)", FocusedPanel::RequestFlow) | flex | size(HEIGHT, EQUAL, get_engine_flow_pane_height(display_logs))
                    : ftxui::emptyElement(),

                // 3. Middle Row: Logs & Observer
                middle_window,

                // 4. Memory Map
                mem_map_window,

                // 5. Lower Row: Interactive Debugger & Opcode Injector
                (show_debugger_ || show_injector_)
                    ? hbox({
                        show_debugger_
                            ? wrap_panel(render_debugger_pane(display_frame), "FIRMWARE DEBUGGER [F1] (Arrows to navigate, Enter/Space to run)", FocusedPanel::Debugger) | flex
                            : ftxui::emptyElement(),
                        (show_debugger_ && show_injector_) ? separator() : ftxui::emptyElement(),
                        show_injector_
                            ? wrap_panel(render_injector_pane(display_frame, input_element), "OPCODE INJECTOR [F4] (Arrows to navigate, Enter to run/edit)", FocusedPanel::OpcodeInjector) | flex
                            : ftxui::emptyElement()
                      }) | size(HEIGHT, EQUAL, 15)
                    : ftxui::emptyElement(),
            }) | flex,
        }) | flex;
    });

    Component app = CatchEvent(renderer, [this, &screen, inputs, input_field, input_p1, input_p2, input_p3, validate_input](Event event) {
        // --- 1. Panel Focus Hotkeys ---
        if (event == Event::F1) {
            focused_panel_ = FocusedPanel::Debugger;
            return true;
        }
        if (event == Event::F2) {
            focused_panel_ = FocusedPanel::RequestFlow;
            return true;
        }
        if (event == Event::F3) {
            focused_panel_ = FocusedPanel::SimFunctions;
            sim_func_menu_selected_ = 0;
            return true;
        }
        if (event == Event::F4) {
            focused_panel_ = FocusedPanel::OpcodeInjector;
            return true;
        }
        if (event == Event::F5) {
            focused_panel_ = FocusedPanel::MemoryMap;
            mem_map_col_ = 0;
            mem_map_row_ = 0;
            return true;
        }
        if (event == Event::F6) {
            focused_panel_ = FocusedPanel::ViewsMenu;
            views_menu_selected_ = 0;
            return true;
        }
        if (event == Event::F7) {
            focused_panel_ = FocusedPanel::LogsOrObserver;
            return true;
        }
        if (event == Event::F8) {
            focused_panel_ = FocusedPanel::MemoryMapConfig;
            config_col_ = 0;
            config_row_ = 0;
            return true;
        }

        if (!opcode_editing_) {
            if (event == Event::Character('q')) {
                quit_requested_.store(true);
                screen.Exit();
                return true;
            }

            if (event == Event::Character('c')) {
                clear_logs();
                clear_ram_observer();
                update_time_travel_mode(-1);
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    snapshots_.clear();
                }
                return true;
            }

            if (event == Event::Character('[')) {
                int tt_len = 0;
                int tt_off = 0;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    tt_len = (int)snapshots_.size();
                    tt_off = time_travel_offset_;
                }
                if (tt_len > 0) {
                    if (tt_off == -1) {
                        update_time_travel_mode(0);
                    } else if (tt_off < tt_len - 1) {
                        update_time_travel_mode(tt_off + 1);
                    }
                }
                return true;
            }

            if (event == Event::Character(']')) {
                int tt_off = 0;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    tt_off = time_travel_offset_;
                }
                if (tt_off >= 0) {
                    update_time_travel_mode(tt_off - 1);
                }
                return true;
            }
        }

        if (event == Event::Escape) {
            if (opcode_editing_) {
                opcode_editing_ = false;
                input_error_msg_.clear();
                return true;
            }
            if (mem_map_editing_) {
                mem_map_editing_ = false;
                input_error_msg_.clear();
                return true;
            }
            if (focused_panel_ != FocusedPanel::Debugger) {
                focused_panel_ = FocusedPanel::Debugger;
                return true;
            } else {
                quit_requested_.store(true);
                screen.Exit();
                return true;
            }
        }

        // --- 2. Focused Panel Routing ---
        if (focused_panel_ == FocusedPanel::RequestFlow) {
            UiTickFrame frame_snapshot;
            std::vector<UiLogEntry> l_snapshot;
            snapshot(frame_snapshot, l_snapshot);
            auto steps = get_flow_steps(l_snapshot);
            int num_steps = (int)steps.size();

            auto sync_mem_map = [&](int step_idx) {
                if (step_idx >= 0 && step_idx < (int)steps.size()) {
                    const auto& s = steps[step_idx];
                    std::string seg_target = s.layer;
                    std::string reg_target = "STATUS";
                    if (s.layer == "REQUEST") {
                        if (s.detail.find("Op:") != std::string::npos || s.detail.find("OPCODE") != std::string::npos) {
                            reg_target = "OPCODE";
                        } else if (s.detail.find("ReqID") != std::string::npos || s.detail.find("REQUEST_ID") != std::string::npos) {
                            reg_target = "REQUEST_ID";
                        } else if (s.detail.find("Len:") != std::string::npos) {
                            reg_target = "LEN";
                        } else {
                            reg_target = "STATE";
                        }
                    } else if (s.layer == "ENGINE") {
                        if (s.detail.find("WRITE_BUF") != std::string::npos) {
                            reg_target = "MUTATION_POS";
                        } else if (s.detail.find("FLUSH") != std::string::npos) {
                            reg_target = "COMPLETION_PERCENT";
                        } else if (s.detail.find("CLEAR") != std::string::npos) {
                            reg_target = "COMPLETION_PERCENT";
                        } else if (s.detail.find("SCROLL") != std::string::npos) {
                            reg_target = "MUTATION_POS";
                        } else {
                            reg_target = "STATUS";
                        }
                    } else if (s.layer == "RESPONSE") {
                        if (s.detail.find("Op:") != std::string::npos || s.detail.find("OPCODE") != std::string::npos) {
                            reg_target = "OPCODE";
                        } else if (s.detail.find("ReqID") != std::string::npos || s.detail.find("REQUEST_ID") != std::string::npos) {
                            reg_target = "REQUEST_ID";
                        } else if (s.detail.find("Len:") != std::string::npos) {
                            reg_target = "LEN";
                        } else {
                            reg_target = "STATE";
                        }
                    } else if (s.layer == "TRANSPORT") {
                        if (s.detail.find("Err:") != std::string::npos || s.detail.find("ERROR_CODE") != std::string::npos) {
                            reg_target = "ERROR_CODE";
                        } else {
                            reg_target = "STATUS";
                        }
                    }
                    
                    for (size_t col = 0; col < frame_snapshot.segments.size(); ++col) {
                        if (frame_snapshot.segments[col].name == seg_target) {
                            mem_map_col_ = (int)col;
                            bool found_reg = false;
                            for (size_t row = 0; row < frame_snapshot.segments[col].cells.size(); ++row) {
                                if (frame_snapshot.segments[col].cells[row].reg == reg_target) {
                                    mem_map_row_ = (int)row;
                                    found_reg = true;
                                    break;
                                }
                            }
                            if (!found_reg) {
                                mem_map_row_ = 0;
                            }
                            break;
                        }
                    }
                }
            };

            if (event == Event::ArrowLeft) {
                flow_selected_step_ = std::max(0, flow_selected_step_ - 1);
                if (!steps.empty() && flow_selected_step_ >= 0 && flow_selected_step_ < num_steps) {
                    uint64_t target_frame_idx = steps[flow_selected_step_].frame_index;
                    int best_offset = -1;
                    uint64_t min_diff = 0xFFFFFFFFFFFFFFFFULL;
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        for (size_t idx = 0; idx < snapshots_.size(); ++idx) {
                            // Exact match by frame_index (primary key)
                            if (snapshots_[idx].frame_index == target_frame_idx) {
                                best_offset = (int)(snapshots_.size() - 1 - idx);
                                break;
                            }
                            // Fallback: closest frame_index
                            uint64_t fi = snapshots_[idx].frame_index;
                            uint64_t diff = (fi > target_frame_idx) ? (fi - target_frame_idx) : (target_frame_idx - fi);
                            if (diff < min_diff) {
                                min_diff = diff;
                                best_offset = (int)(snapshots_.size() - 1 - idx);
                            }
                        }
                    }
                    if (best_offset >= 0) {
                        update_time_travel_mode(best_offset);
                    }

                    if (auto* f = std::fopen("scratch/time_travel_debug.txt", "a")) {
                        std::fprintf(f, "ArrowLeft: step=%d, target_frame_idx=%llu, snapshots_count=%zu, best_offset=%d",
                                     flow_selected_step_, (unsigned long long)target_frame_idx, snapshots_.size(), best_offset);
                        std::fprintf(f, ", snap_fi=[");
                        for (size_t i = 0; i < snapshots_.size(); ++i) {
                            std::fprintf(f, "%llu%s", (unsigned long long)snapshots_[i].frame_index, (i + 1 < snapshots_.size()) ? "," : "");
                        }
                        std::fprintf(f, "], steps_fi=[");
                        for (size_t i = 0; i < steps.size(); ++i) {
                            std::fprintf(f, "%llu%s", (unsigned long long)steps[i].frame_index, (i + 1 < steps.size()) ? "," : "");
                        }
                        std::fprintf(f, "]\n");
                        std::fclose(f);
                    }

                    sync_mem_map(flow_selected_step_);
                }
                return true;
            }
            if (event == Event::ArrowRight) {
                if (num_steps > 0) {
                    flow_selected_step_ = std::min(num_steps - 1, flow_selected_step_ + 1);
                } else {
                    flow_selected_step_ = 0;
                }
                if (!steps.empty() && flow_selected_step_ >= 0 && flow_selected_step_ < num_steps) {
                    uint64_t target_frame_idx = steps[flow_selected_step_].frame_index;
                    int best_offset = -1;
                    uint64_t min_diff = 0xFFFFFFFFFFFFFFFFULL;
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        for (size_t idx = 0; idx < snapshots_.size(); ++idx) {
                            // Exact match by frame_index (primary key)
                            if (snapshots_[idx].frame_index == target_frame_idx) {
                                best_offset = (int)(snapshots_.size() - 1 - idx);
                                break;
                            }
                            // Fallback: closest frame_index
                            uint64_t fi = snapshots_[idx].frame_index;
                            uint64_t diff = (fi > target_frame_idx) ? (fi - target_frame_idx) : (target_frame_idx - fi);
                            if (diff < min_diff) {
                                min_diff = diff;
                                best_offset = (int)(snapshots_.size() - 1 - idx);
                            }
                        }
                    }
                    if (best_offset >= 0) {
                        update_time_travel_mode(best_offset);
                    }

                    if (auto* f = std::fopen("scratch/time_travel_debug.txt", "a")) {
                        std::fprintf(f, "ArrowRight: step=%d, target_frame_idx=%llu, snapshots_count=%zu, best_offset=%d",
                                     flow_selected_step_, (unsigned long long)target_frame_idx, snapshots_.size(), best_offset);
                        std::fprintf(f, ", snap_fi=[");
                        for (size_t i = 0; i < snapshots_.size(); ++i) {
                            std::fprintf(f, "%llu%s", (unsigned long long)snapshots_[i].frame_index, (i + 1 < snapshots_.size()) ? "," : "");
                        }
                        std::fprintf(f, "], steps_fi=[");
                        for (size_t i = 0; i < steps.size(); ++i) {
                            std::fprintf(f, "%llu%s", (unsigned long long)steps[i].frame_index, (i + 1 < steps.size()) ? "," : "");
                        }
                        std::fprintf(f, "]\n");
                        std::fclose(f);
                    }

                    sync_mem_map(flow_selected_step_);
                }
                return true;
            }
        }

        if (focused_panel_ == FocusedPanel::LogsOrObserver) {
            if (event == Event::ArrowUp) {
                if (show_logs_) {
                    log_auto_scroll_ = false;
                    log_scroll_line_ = std::max(0, log_scroll_line_ - 1);
                }
                if (show_observer_) {
                    observer_auto_scroll_ = false;
                    observer_scroll_line_ = std::max(0, observer_scroll_line_ - 1);
                }
                return true;
            }
            if (event == Event::ArrowDown) {
                if (show_logs_) {
                    log_scroll_line_ = log_scroll_line_ + 1;
                }
                if (show_observer_) {
                    observer_scroll_line_ = observer_scroll_line_ + 1;
                }
                return true;
            }
        }

        if (focused_panel_ == FocusedPanel::MemoryMapConfig) {
            UiTickFrame frame_snapshot;
            std::vector<UiLogEntry> l_snapshot;
            snapshot(frame_snapshot, l_snapshot);
            auto grid_cols = build_config_grid(frame_snapshot);
            int col_size = (int)grid_cols[config_col_].size();

            if (event == Event::ArrowLeft) {
                config_col_ = (config_col_ - 1 + 8) % 8;
                int next_col_size = (int)grid_cols[config_col_].size();
                config_row_ = (next_col_size > 0) ? std::min(config_row_, next_col_size - 1) : 0;
                return true;
            }
            if (event == Event::ArrowRight) {
                config_col_ = (config_col_ + 1) % 8;
                int next_col_size = (int)grid_cols[config_col_].size();
                config_row_ = (next_col_size > 0) ? std::min(config_row_, next_col_size - 1) : 0;
                return true;
            }
            if (event == Event::ArrowUp) {
                if (col_size > 0) {
                    config_row_ = (config_row_ - 1 + col_size) % col_size;
                }
                return true;
            }
            if (event == Event::ArrowDown) {
                if (col_size > 0) {
                    config_row_ = (config_row_ + 1) % col_size;
                }
                return true;
            }
            if (event == Event::Return || event == Event::Character(' ')) {
                if (config_col_ >= 0 && config_col_ < 8 && config_row_ >= 0 && config_row_ < col_size) {
                    auto& item = grid_cols[config_col_][config_row_];
                    *(item.state_ptr) = !(*(item.state_ptr));

                    if (config_col_ < 6) {
                        if (item.is_segment) {
                            if (on_ignore_segment_change_) {
                                on_ignore_segment_change_(item.name, !(*(item.state_ptr)));
                            }
                            // Toggle registers in this segment
                            for (auto& col : grid_cols) {
                                for (auto& reg_item : col) {
                                    if (!reg_item.is_segment && reg_item.segment_name == item.name) {
                                        *(reg_item.state_ptr) = *(item.state_ptr);
                                        if (on_ignore_register_change_) {
                                            on_ignore_register_change_(reg_item.segment_name, reg_item.reg_name, !(*(reg_item.state_ptr)));
                                        }
                                    }
                                }
                            }
                        } else {
                            if (on_ignore_register_change_) {
                                on_ignore_register_change_(item.segment_name, item.reg_name, !(*(item.state_ptr)));
                            }
                        }
                    }
                }
                return true;
            }
        }

        // Lock navigation keys when entering values
        if (input_field->Focused() || input_p1->Focused() || input_p2->Focused() || input_p3->Focused()) {
            if (opcode_editing_ || mem_map_editing_) {
                if (event == Event::Return) {
                    if (validate_input()) {
                        inputs->OnEvent(event);
                        return true;
                    }
                    return true;
                }
                if (inputs->OnEvent(event)) return true;
                return true;
            }
        }

        // Memory Map Navigation
        if (focused_panel_ == FocusedPanel::MemoryMap && !mem_map_editing_) {
            UiTickFrame frame_snapshot;
            std::vector<UiLogEntry> l_snapshot;
            snapshot(frame_snapshot, l_snapshot);
            int num_segments = (int)frame_snapshot.segments.size();

            if (event == Event::ArrowLeft) {
                if (num_segments > 0) {
                    mem_map_col_ = (mem_map_col_ - 1 + num_segments) % num_segments;
                    int num_cells = (int)frame_snapshot.segments[mem_map_col_].cells.size();
                    mem_map_row_ = (num_cells > 0) ? std::min(mem_map_row_, num_cells - 1) : 0;
                }
                return true;
            }
            if (event == Event::ArrowRight) {
                if (num_segments > 0) {
                    mem_map_col_ = (mem_map_col_ + 1) % num_segments;
                    int num_cells = (int)frame_snapshot.segments[mem_map_col_].cells.size();
                    mem_map_row_ = (num_cells > 0) ? std::min(mem_map_row_, num_cells - 1) : 0;
                }
                return true;
            }
            if (event == Event::ArrowUp) {
                if (num_segments > 0 && mem_map_col_ < num_segments) {
                    int num_cells = (int)frame_snapshot.segments[mem_map_col_].cells.size();
                    if (num_cells > 0) {
                        mem_map_row_ = (mem_map_row_ - 1 + num_cells) % num_cells;
                    }
                }
                return true;
            }
            if (event == Event::ArrowDown) {
                if (num_segments > 0 && mem_map_col_ < num_segments) {
                    int num_cells = (int)frame_snapshot.segments[mem_map_col_].cells.size();
                    if (num_cells > 0) {
                        mem_map_row_ = (mem_map_row_ + 1) % num_cells;
                    }
                }
                return true;
            }
            if (event == Event::Return || event == Event::Character(' ')) {
                int tt_off = 0;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    tt_off = time_travel_offset_;
                }
                if (tt_off >= 0) {
                    return true; // Lock editing in time travel mode
                }
                mem_map_editing_ = true;
                input_param1_.clear();
                input_error_msg_.clear();
                input_p1->TakeFocus();
                return true;
            }
        }

        // --- 3. Debugger Navigation/Execution ---
        if (focused_panel_ == FocusedPanel::Debugger && !opcode_editing_) {
            if (event == Event::ArrowUp) {
                debugger_grid_selected_ = (debugger_grid_selected_ - 3 + 9) % 9;
                return true;
            }
            if (event == Event::ArrowDown) {
                debugger_grid_selected_ = (debugger_grid_selected_ + 3) % 9;
                return true;
            }
            if (event == Event::ArrowLeft) {
                debugger_grid_selected_ = (debugger_grid_selected_ - 1 + 9) % 9;
                return true;
            }
            if (event == Event::ArrowRight) {
                debugger_grid_selected_ = (debugger_grid_selected_ + 1) % 9;
                return true;
            }
            if (event == Event::Return || event == Event::Character(' ')) {
                switch (debugger_grid_selected_) {
                    case 0: { // Resume / Pause
                        if (on_pause_toggle_) on_pause_toggle_(); 
                        break;
                    }
                    case 1: { // Step CPU
                        if (on_step_request_) on_step_request_(); 
                        break;
                    }
                    case 2: { // Step Tick (2ms budget)
                        if (on_pause_toggle_) {
                            on_pause_toggle_(); // resume
                            std::this_thread::sleep_for(std::chrono::milliseconds(2));
                            on_pause_toggle_(); // pause again
                        }
                        break;
                    }
                    case 3: { // RAM Change
                        if (on_step_change_request_) on_step_change_request_(); 
                        break;
                    }
                    case 4: { // Rewind
                        int tt_len = 0;
                        int tt_off = 0;
                        {
                            std::lock_guard<std::mutex> lock(mutex_);
                            tt_len = (int)snapshots_.size();
                            tt_off = time_travel_offset_;
                        }
                        if (tt_len > 0) {
                            if (tt_off == -1) update_time_travel_mode(0);
                            else if (tt_off < tt_len - 1) update_time_travel_mode(tt_off + 1);
                        }
                        break;
                    }
                    case 5: { // Forward
                        int tt_off = 0;
                        {
                            std::lock_guard<std::mutex> lock(mutex_);
                            tt_off = time_travel_offset_;
                        }
                        if (tt_off >= 0) update_time_travel_mode(tt_off - 1);
                        break;
                    }
                    case 6: { // Go Live
                        update_time_travel_mode(-1);
                        break;
                    }
                    case 7: { // Clear Hist
                        clear_logs();
                        clear_ram_observer();
                        update_time_travel_mode(-1);
                        {
                            std::lock_guard<std::mutex> lock(mutex_);
                            snapshots_.clear();
                        }
                        break;
                    }
                    default: break;
                }
                return true;
            }
        }

        // --- 4. SimFunctions Navigation/Execution ---
        if (focused_panel_ == FocusedPanel::SimFunctions && !opcode_editing_) {
            if (event == Event::ArrowLeft) {
                sim_func_menu_selected_ = (sim_func_menu_selected_ - 1 + 3) % 3;
                return true;
            }
            if (event == Event::ArrowRight) {
                sim_func_menu_selected_ = (sim_func_menu_selected_ + 1) % 3;
                return true;
            }
            if (event == Event::Return || event == Event::Character(' ')) {
                if (sim_func_menu_selected_ == 0) { // Back
                    focused_panel_ = FocusedPanel::Debugger;
                } else if (sim_func_menu_selected_ == 1 || sim_func_menu_selected_ == 2) {
                    opcode_editing_ = true;
                    input_param1_.clear(); input_param2_.clear(); input_param3_.clear();
                    input_error_msg_.clear();
                    active_menu_ = ActiveMenu::SimulatorFunctions;
                    input_p1->TakeFocus();
                }
                return true;
            }
        }

        // --- 5. ViewsMenu Navigation/Execution ---
        if (focused_panel_ == FocusedPanel::ViewsMenu && !opcode_editing_) {
            if (event == Event::ArrowLeft) {
                views_menu_selected_ = (views_menu_selected_ - 1 + 7) % 7;
                return true;
            }
            if (event == Event::ArrowRight) {
                views_menu_selected_ = (views_menu_selected_ + 1) % 7;
                return true;
            }
            if (event == Event::Return || event == Event::Character(' ')) {
                switch (views_menu_selected_) {
                    case 0: show_logs_ = !show_logs_; break;
                    case 1: show_memory_map_ = !show_memory_map_; break;
                    case 2: show_vram_ = !show_vram_; break;
                    case 3: show_engine_flow_ = !show_engine_flow_; break;
                    case 4: show_observer_ = !show_observer_; break;
                    case 5: {
                        show_debugger_ = !show_debugger_;
                        if (!show_debugger_ && focused_panel_ == FocusedPanel::Debugger) {
                            focused_panel_ = FocusedPanel::ViewsMenu;
                        }
                        break;
                    }
                    case 6: {
                        show_injector_ = !show_injector_;
                        if (!show_injector_ && focused_panel_ == FocusedPanel::OpcodeInjector) {
                            focused_panel_ = FocusedPanel::ViewsMenu;
                        }
                        break;
                    }
                }
                return true;
            }
        }

        // --- 6. OpcodeInjector Navigation/Execution ---
        if (focused_panel_ == FocusedPanel::OpcodeInjector && !opcode_editing_) {
            if (event == Event::ArrowUp) {
                if (opcode_menu_selected_ < 6) {
                    opcode_menu_selected_ = (opcode_menu_selected_ - 1 + 6) % 6;
                } else {
                    opcode_menu_selected_ = 6 + (opcode_menu_selected_ - 6 - 1 + 6) % 6;
                }
                return true;
            }
            if (event == Event::ArrowDown) {
                if (opcode_menu_selected_ < 6) {
                    opcode_menu_selected_ = (opcode_menu_selected_ + 1) % 6;
                } else {
                    opcode_menu_selected_ = 6 + (opcode_menu_selected_ - 6 + 1) % 6;
                }
                return true;
            }
            if (event == Event::ArrowLeft || event == Event::ArrowRight) {
                opcode_menu_selected_ = (opcode_menu_selected_ + 6) % 12;
                return true;
            }
            if (event == Event::Return || event == Event::Character(' ')) {
                int tt_off = 0;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    tt_off = time_travel_offset_;
                }
                if (tt_off >= 0) {
                    return true; // Ignore action in time travel mode
                }
                int backend_idx = opcode_menu_selected_ + 1;
                if (backend_idx == 1) { // Reset Slave
                    if (on_string_submit_) on_string_submit_("", 1);
                }
                else if (backend_idx == 2) { // Ping
                    if (on_ping_request_) on_ping_request_();
                }
                else if (backend_idx == 3) { // Flush
                    if (on_flush_request_) on_flush_request_();
                }
                else if (backend_idx == 10) { // Set Cursor Visible
                    uint8_t cur_vis = 0;
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        cur_vis = get_cell_u8(frame_, "VRAM", "CURSOR_VISIBLE", 0);
                    }
                    uint8_t new_val = cur_vis ? 0 : 1;
                    if (on_string_submit_) on_string_submit_(std::to_string(new_val), 10);
                }
                else if (backend_idx == 11) { // Set Refresh Mode
                    uint8_t ref_mode = 0;
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        ref_mode = get_cell_u8(frame_, "VRAM", "DISPLAY_REFRESH_MODE", 0);
                    }
                    uint8_t new_val = ref_mode ? 0 : 1;
                    if (on_string_submit_) on_string_submit_(std::to_string(new_val), 11);
                }
                else if (backend_idx >= 4) { // Editierbare Opcodes
                    opcode_editing_ = true;
                    input_param1_.clear(); input_param2_.clear(); input_param3_.clear();
                    input_error_msg_.clear();
                    active_menu_ = ActiveMenu::OpcodeExecution;

                    if (backend_idx == 4) {
                        input_param1_ = " ";
                    }

                    if (backend_idx == 5 || backend_idx == 6) {
                        input_param1_ = "255";
                        if (backend_idx == 5) {
                            input_param2_ = "16";
                            input_p2->TakeFocus();
                        } else {
                            input_param2_ = "0";
                            input_p3->TakeFocus();
                        }
                    } else if (backend_idx == 12) {
                        input_field->TakeFocus();
                    } else {
                        input_p1->TakeFocus();
                    }
                }
                return true;
            }
        }

        if (event == Event::Backspace) { // Zurückgehen im Fokus
            if (opcode_editing_) {
                return false;
            }
            if (focused_panel_ != FocusedPanel::Debugger) {
                focused_panel_ = FocusedPanel::Debugger;
                return true;
            }
        }

        // Handle scrolling based on focused panel
        if (event.is_mouse()) {
            if (event.mouse().button == Mouse::WheelUp) {
                if (focused_panel_ == FocusedPanel::LogsOrObserver) {
                    if (show_logs_) {
                        log_auto_scroll_ = false;
                        log_scroll_line_ = std::max(0, log_scroll_line_ - 3);
                    }
                    if (show_observer_) {
                        observer_auto_scroll_ = false;
                        observer_scroll_line_ = std::max(0, observer_scroll_line_ - 3);
                    }
                } else if (focused_panel_ == FocusedPanel::MemoryMap || focused_panel_ == FocusedPanel::MemoryMapConfig) {
                    mem_map_scroll_y_ = std::max(0.0f, mem_map_scroll_y_ - 0.05f);
                }
                return true;
            }
            if (event.mouse().button == Mouse::WheelDown) {
                if (focused_panel_ == FocusedPanel::LogsOrObserver) {
                    if (show_logs_) {
                        log_scroll_line_ = log_scroll_line_ + 3;
                    }
                    if (show_observer_) {
                        observer_scroll_line_ = observer_scroll_line_ + 3;
                    }
                } else if (focused_panel_ == FocusedPanel::MemoryMap || focused_panel_ == FocusedPanel::MemoryMapConfig) {
                    mem_map_scroll_y_ = std::min(1.0f, mem_map_scroll_y_ + 0.05f);
                }
                return true;
            }
        }

        if (event == Event::PageUp) {
            if (focused_panel_ == FocusedPanel::LogsOrObserver) {
                if (show_logs_) {
                    log_auto_scroll_ = false;
                    log_scroll_line_ = std::max(0, log_scroll_line_ - 10);
                }
                if (show_observer_) {
                    observer_auto_scroll_ = false;
                    observer_scroll_line_ = std::max(0, observer_scroll_line_ - 10);
                }
                return true;
            } else if (focused_panel_ == FocusedPanel::MemoryMap || focused_panel_ == FocusedPanel::MemoryMapConfig) {
                mem_map_scroll_y_ = std::max(0.0f, mem_map_scroll_y_ - 0.1f);
                return true;
            }
        }
        if (event == Event::PageDown) {
            if (focused_panel_ == FocusedPanel::LogsOrObserver) {
                if (show_logs_) {
                    log_scroll_line_ = log_scroll_line_ + 10;
                }
                if (show_observer_) {
                    observer_auto_scroll_ = false;
                    observer_scroll_line_ = observer_scroll_line_ + 10;
                }
                return true;
            } else if (focused_panel_ == FocusedPanel::MemoryMap || focused_panel_ == FocusedPanel::MemoryMapConfig) {
                mem_map_scroll_y_ = std::min(1.0f, mem_map_scroll_y_ + 0.1f);
                return true;
            }
        }

        if (quit_requested_.load()) {
            screen.Exit();
            return true;
        }

        return false;
    });

    screen.Loop(app);
    screen_ = nullptr;
}