#include "simrunner.h"

#include "slavedebugger.h"
#include "ftxuidashboard.h"
#include "virt_i2c.h" // Virtueller I2C-Adapter
#include "virt_hal.h"
#include "ram.h"
#include "debug_macros.h"
#include "W32DL1414_prtcl.h"
#include "engine_states.h"
#include "memory_map.h"
#include "views.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <sstream>
#include <cstring>
#include <thread>

namespace {
using clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

}  // namespace

SimRunner::SimRunner() : SimRunner(Config()) {}

SimRunner::SimRunner(const Config& cfg)
    : cfg_(cfg), sim_(SimCore::Config{cfg_.slave_clock_khz,
                                      cfg_.clock_hz,
                                      cfg_.tick_hz,
                                      cfg_.slave_step_budget,
                                      cfg_.enable_slave_thread}) {}

int SimRunner::run() {
    DBG_LOG_EXT(LOG_INFO, "master", "status", "Environment initialized");

    SlaveDebugger debugger;
    FtxuiDashboard dashboard;
    debugger_ = &debugger;
    dashboard_ = &dashboard;

    sim_.set_trace_sink(&debugger);

    debugger.set_on_pause_request([this]() {
        sim_.set_paused(true);
    });

    dashboard.set_on_dip_switch_change([](uint8_t val) {
        virt_hal_set_dip_switches(val);
    });

    dashboard.set_on_flush_request([]() {
        uint8_t flush_packet[2] = { W32DL1414_OPCODE_FLUSH, 0x00 };
        virt_i2c_write(flush_packet, 2);
    });

    dashboard.set_on_ping_request([]() {
        uint8_t ping_packet[2] = { W32DL1414_OPCODE_PING, 0x00 };
        virt_i2c_write(ping_packet, 2);
    });

    dashboard.set_on_clear_request([]() {
        // Opcode 0x23, Len 1, Char 0x20 (Space)
        uint8_t clear_packet[3] = { W32DL1414_OPCODE_CLEAR, 0x01, 0x20 };
        virt_i2c_write(clear_packet, 3);
    });

    dashboard.set_on_read_request([&](uint8_t pos, uint8_t len) {
        uint8_t packet[4] = { W32DL1414_OPCODE_READ_BUF, 2, pos, len };
        virt_i2c_write(packet, 4);
    });

    dashboard.set_on_ignore_segment_change([&debugger](const std::string& name, bool ignore) {
        debugger.set_ignored_segment(name, ignore);
    });

    dashboard.set_on_ignore_register_change([&debugger](const std::string& segment_name, const std::string& reg_name, bool ignore) {
        debugger.set_ignored_register(segment_name, reg_name, ignore);
    });

    dashboard.set_on_step_change_request([&debugger, this]() {
        debugger.set_pause_on_next_change(true);
        debugger.set_slave_paused(false);
        sim_.set_paused(false);
    });

    dashboard.set_on_write_buf_request([&]() {
        const char* test_str = "TEST";
        uint8_t len = (uint8_t)strlen(test_str);
        uint8_t packet[32];
        packet[0] = W32DL1414_OPCODE_WRITE_BUF;
        packet[1] = len + 2; // start + count + data
        packet[2] = 0;       // start pos
        packet[3] = len;     // count
        std::memcpy(&packet[4], test_str, len);
        virt_i2c_write(packet, len + 4);
    });

    dashboard.set_on_string_submit([&](const std::string& text, int opcode_index) {
        if (text.empty() && opcode_index != 1) return;

        // Sanitize: Whitespace und Newlines am Ende entfernen
        std::string cleaned = text; 
        if (opcode_index != 6) { // Only trim trailing spaces if not WRITE_BUF
            cleaned.erase(std::find_if(cleaned.rbegin(), cleaned.rend(), [](unsigned char ch) {
                return !std::isspace(ch);
            }).base(), cleaned.end());
        }

        // Kommando-Parsing
        if (!text.empty() && text[0] == ':') {
            if (text == ":p") {
                uint8_t p[2] = { W32DL1414_OPCODE_PING, 0 };
                virt_i2c_write(p, 2);
            } else if (text == ":f") {
                uint8_t p[2] = { W32DL1414_OPCODE_FLUSH, 0 };
                virt_i2c_write(p, 2);
            } else if (text.find(":c") == 0) {
                uint8_t fill = (text.size() > 3) ? (uint8_t)text[3] : 0x20;
                uint8_t p[3] = { W32DL1414_OPCODE_CLEAR, 1, fill };
                virt_i2c_write(p, 3);
            } else if (text.find(":r ") == 0) {
                unsigned int start, len;
                if (std::sscanf(text.c_str(), ":r %u %u", &start, &len) == 2) {
                    uint8_t p[4] = { W32DL1414_OPCODE_READ_BUF, 2, (uint8_t)start, (uint8_t)len };
                    virt_i2c_write(p, 4);
                }
            }
            return;
        }

        uint8_t packet[64] = {0};
        size_t packet_len = 0;
        std::stringstream ss(cleaned);

        switch (opcode_index) {
            case 1: { // Reset Slave (Im Menü als Index 1 nach Back)
                packet[0] = W32DL1414_OPCODE_RESET;
                packet[1] = 0;
                packet_len = 2;
                break;
            }
            case 4: { // Clear Display
                unsigned int fill;
                // Versuche erst Zahl (Dez/Hex), falls das fehlschlägt, nimm das erste Zeichen des Strings
                if (!(ss >> fill || (ss.clear(), ss >> std::hex >> fill))) {
                    if (!cleaned.empty()) fill = (uint8_t)cleaned[0];
                    else fill = 0x20;
                }
                if (true) { // Validierung erfolgte bereits im Dashboard
                    packet[0] = W32DL1414_OPCODE_CLEAR;
                    packet[1] = 1;
                    packet[2] = (uint8_t)fill;
                    packet_len = 3;
                    DBG_LOG_EXT(LOG_INFO, "master", "ui", "Attempting to send CLEAR (0x%02X) with char 0x%02X", packet[0], packet[2]);
                }
                break;
            }
            case 5: { // Read VRAM
                unsigned int pos = 0, count = 0;
                // Versuche, Hex-Werte zu parsen, wenn "0x" vorhanden ist
                if (cleaned.rfind("0x", 0) == 0) ss >> std::hex;
                bool ok = static_cast<bool>(ss >> pos >> count);
                if (!ok || pos > 255 || count > 16) { 
                    DBG_WARN("master", "UI: READ_BUF params invalid (pos:0-255, count:1-16)");
                } else {
                    packet[0] = W32DL1414_OPCODE_READ_BUF;
                    packet[1] = 2; // Total I2C Payload Len (Pos + Count)
                    packet[2] = (uint8_t)pos;
                    packet[3] = (uint8_t)count;
                    packet_len = 4;
                }
                break;
            }
            case 6: { // Write Buffer
                unsigned int pos = 0, count = 0;
                // Versuche, Hex-Werte zu parsen, wenn "0x" vorhanden ist
                if (cleaned.rfind("0x", 0) == 0) ss >> std::hex;
                bool ok = static_cast<bool>(ss >> pos >> count);
                if (!ok || pos > 255 || count > 16) {
                    DBG_WARN("master", "UI: WRITE_BUF params invalid (pos:0-255, count:1-16)");
                } else {
                    std::string content_from_ss;
                    // Read remaining part of the stringstream.
                    // std::ws consumes leading whitespace, but we want to preserve internal/trailing.
                    // If 'cleaned' was not trimmed for WRITE_BUF, this will work.
                    std::getline(ss, content_from_ss); 
                    // Remove leading space if any, but preserve internal/trailing spaces
                    if (!content_from_ss.empty() && content_from_ss[0] == ' ') {
                        content_from_ss = content_from_ss.substr(1);
                    }
                    std::string content = content_from_ss;
                    if (content.size() > count) content = content.substr(0, count); // Cap content to count
                    packet[0] = W32DL1414_OPCODE_WRITE_BUF;
                    packet[1] = (uint8_t)(content.size() + 2); // Total Payload Len (Pos + Count + Data)
                    packet[2] = (uint8_t)pos;   // Metadata 1
                    packet[3] = (uint8_t)content.size(); // Metadata 2
                    std::memcpy(&packet[4], content.data(), content.size());
                    packet_len = content.size() + 4;
                }
                break;
            }
            case 7: { // Set Cursor (pos)
                unsigned int pos;
                // Versuche, Hex-Werte zu parsen, wenn "0x" vorhanden ist
                if (cleaned.rfind("0x", 0) == 0) ss >> std::hex;
                bool ok = static_cast<bool>(ss >> pos);
                if (!ok || pos > 255) { // Pos kann 0xFF sein, wird aber auf 0-127 maskiert
                    DBG_WARN("master", "UI: SET_CURSOR value '%s' out of range (0-127)", cleaned.c_str());
                } else {
                    packet[0] = W32DL1414_OPCODE_SET_CURSOR;
                    packet[1] = 1; // Total I2C payload len (1 byte for pos)
                    packet[2] = (uint8_t)pos; // Pos is mapped to request_view->len
                    packet_len = 3;
                }
                break;
            }
            case 8: { // Set Cursor Char (char)
                unsigned int c;
                // Versuche erst Zahl (Dez/Hex), falls das fehlschlägt, nimm das erste Zeichen des Strings
                if (!(ss >> c || (ss.clear(), ss >> std::hex >> c))) {
                    if (!cleaned.empty()) c = (uint8_t)cleaned[0];
                    else c = '_';
                }
                packet[0] = W32DL1414_OPCODE_SET_CURSOR_CHAR;
                packet[1] = 1; // Total I2C payload len (1 byte for char)
                packet[2] = (uint8_t)c; // Char is mapped to request_view->len
                packet_len = 3;
                DBG_LOG_EXT(LOG_INFO, "master", "ui", "Attempting to send SET_CURSOR_CHAR (0x%02X) with char 0x%02X", packet[0], packet[2]);
                break;
            }
            case 9: { // Set Blink Freq (freq)
                unsigned int freq;
                if (ss >> freq && freq <= 255) {
                    packet[0] = W32DL1414_OPCODE_SET_BLINK_FREQ;
                    packet[1] = 1; // Total I2C payload len (1 byte for freq)
                    packet[2] = (uint8_t)freq; // Freq is mapped to request_view->len
                    packet_len = 3;
                } else {
                    DBG_WARN("master", "UI: SET_BLINK_FREQ value invalid or parsing failed");
                }
                break;
            }
            case 10: { // Set Cursor Visible (vis)
                unsigned int vis;
                if (ss >> vis && (vis == 0 || vis == 1)) {
                    packet[0] = W32DL1414_OPCODE_SET_CURSOR_VISIBLE;
                    packet[1] = 1; // Total I2C payload len (1 byte for vis)
                    packet[2] = (uint8_t)vis; // Vis is mapped to request_view->len
                    packet_len = 3;
                } else {
                    DBG_WARN("master", "UI: SET_CURSOR_VISIBLE value invalid or parsing failed");
                }
                break;
            }
            case 11: { // Set Refresh Mode (mode)
                unsigned int mode;
                if (ss >> mode && (mode == 0 || mode == 1)) {
                    packet[0] = W32DL1414_OPCODE_SET_REFRESH_MODE;
                    packet[1] = 1; // Total I2C payload len (1 byte for mode)
                    packet[2] = (uint8_t)mode; // Mode is mapped to request_view->len
                    packet_len = 3;
                } else {
                    DBG_WARN("master", "UI: SET_REFRESH_MODE value invalid or parsing failed");
                }
                break;
            }
            default: { // Legacy / Direct Input
                std::string content = cleaned.substr(0, 16);
                packet[0] = W32DL1414_OPCODE_WRITE_BUF;
                packet[1] = (uint8_t)(content.size() + 2);
                packet[2] = 0;
                packet[3] = (uint8_t)content.size();
                std::memcpy(&packet[4], content.data(), content.size());
                packet_len = content.size() + 4;
                break;
            }
        }

        if (packet_len > 0) {
            DBG_LOG_EXT(LOG_INFO, "master", "i2c", "UI COMMAND SUBMIT: Opcode 0x%02X, Len %zu", packet[0], packet_len);
            virt_i2c_write(packet, packet_len);
        }
    });

    dashboard.set_on_pause_toggle([this]() {
        sim_.set_paused(!sim_.is_paused());
    });

    dashboard.set_on_pause_set([this](bool paused) {
        sim_.set_paused(paused);
    });

    dashboard.set_on_step_request([this]() {
        sim_.request_step();
    });

    dashboard.set_on_dip_switch_change([](uint8_t val) {
        virt_hal_set_dip_switches(val);
    });

    dashboard.set_on_clock_change([this](uint32_t val) {
        sim_.set_slave_clock_khz(val);
    });

    dashboard.set_on_ram_write([this](uint32_t addr, uint8_t val) {
        uint8_t* ram = static_cast<uint8_t*>(w32dl1414_ram);
        if (ram && addr < sim_.slave_ram_size()) {
            ram[addr] = val;
            DBG_LOG_EXT(LOG_INFO, "master", "ram", "RAM WRITE at 0x%04X: 0x%02X", (unsigned)addr, (unsigned)val);
        }
    });

    if (!init()) {
        DBG_LOG_EXT(LOG_ERROR, "master", "init", "Core init failed");
        std::printf("sim init failed\n");
        return 1;
    }

    sim_.start();
    sim_.set_timing_snapshot({cfg_.slave_clock_khz, 0.0, 0.0, 1.0});

    debugger.set_slave_ram(sim_.slave_ram(), sim_.slave_ram_size());
    debugger.set_slave_running(true);
    debugger.set_timing_snapshot(sim_.timing_snapshot());
    debugger.set_ignored_register("VRAM", "CURSOR_BLINK_FLAG", true);

    std::thread sim_thread([this, &debugger, &dashboard]() {
        uint64_t last_steps = sim_.steps_executed();
        auto last_time = clock::now();
        auto last_fps_time = clock::now();
        int frame_count = 0;
        double current_fps = 0.0;

        while (!stop_requested_.load()) {
            const auto now = clock::now();
            const auto now_steps = sim_.steps_executed();
            const std::chrono::duration<double> dt = now - last_time;

            if (dt.count() > 0.0) {
                sim_.update_timing_snapshot(last_steps, now_steps, dt.count());
                debugger.set_timing_snapshot(sim_.timing_snapshot());
                debugger.set_slave_paused(sim_.is_paused());
                last_steps = now_steps;
                last_time = now;
            }

            if (sim_.is_paused()) {
                debugger.on_tick_end(sim_.current_tick());
            }

            frame_count++;
            if (now - last_fps_time >= 1s) {
                current_fps = frame_count / std::chrono::duration<double>(now - last_fps_time).count();
                frame_count = 0;
                last_fps_time = now;
            }

            // Automatische Response-Abholung (Master-Read Simulation).
            // Wir prüfen das TRANSPORT_FLAG_MAY_READ (0x04) im Status-Register.
            // Das Status-Register befindet sich am Anfang des TRANSPORT Segments.
            const uint8_t* ram = static_cast<const uint8_t*>(sim_.slave_ram());
            if (ram && (ram[SEG_START(TRANSPORT)] & TRANSPORT_FLAG_MAY_READ)) {
                uint8_t r_buf[W32DL1414_SEG_RESPONSE_SIZE]; // Response segment size
                size_t r_len = sizeof(r_buf);
                if (virt_i2c_read(r_buf, &r_len)) {
                    // Mapping der Response-Struktur (View-Layout)
                    uint8_t r_state   = r_buf[0];
                    (void)r_state;
                    uint8_t r_id      = r_buf[1];
                    uint8_t r_opcode  = r_buf[2];
                    uint8_t r_plen    = r_buf[3];

                    char p_dump[128] = {0};
                    char a_dump[32] = {0};
                    for(size_t i=0; i<r_plen && i<16; ++i) {
                        std::sprintf(p_dump + std::strlen(p_dump), "%02X ", r_buf[4+i]);
                        uint8_t c = r_buf[4+i] & 0x7F;
                        a_dump[i] = (c >= 32 && c <= 126) ? (char)c : '.';
                    }
                    a_dump[r_plen > 16 ? 16 : r_plen] = '\0';

                    DBG_LOG_EXT(LOG_INFO, "master", "i2c", "FETCHED: %s (0x%02x) | ID: %u | DATA: [%s] | TXT: '%s'%s", 
                        debug_opcode_name(r_opcode), (unsigned)r_opcode, (unsigned)r_id,
                        p_dump, a_dump, r_plen > 16 ? "..." : "");
                }
            }

            std::vector<UiTickFrame> queued = debugger.drain_frames();
            if (queued.empty()) {
                UiTickFrame frame = debugger.last_frame();
                frame.ram_changes = debugger.get_ram_changes();
                debugger.clear_ram_changes();

                frame.sda_pin = sim_.get_sda_pin();
                frame.scl_pin = sim_.get_scl_pin();
                frame.ui_fps = current_fps;

                char d_buf[128];
                display_obj_.get_buffer(d_buf);
                frame.display_buffer.assign(d_buf, 128);

                dashboard.update_frame(frame);
            } else {
                for (auto& f : queued) {
                    f.sda_pin = sim_.get_sda_pin();
                    f.scl_pin = sim_.get_scl_pin();
                    f.ui_fps = current_fps;

                    char d_buf[128];
                    display_obj_.get_buffer(d_buf);
                    f.display_buffer.assign(d_buf, 128);

                    dashboard.update_frame(f);
                }
            }
            std::this_thread::sleep_for(16ms); // 60 FPS ist ausreichend und schont den Speicher
        }
    });

    DBG_LOG_EXT(LOG_INFO, "master", "ui", "Starting dashboard loop");

    dashboard.run();

    stop_requested_.store(true);
    if (sim_thread.joinable()) {
        sim_thread.join();
    }

    DBG_LOG_EXT(LOG_INFO, "master", "status", "Shutdown complete");
    stop();
    return 0;
}

bool SimRunner::init() {
    // Adapter anbinden, bevor die Simulation initialisiert wird.
    // Dies ist wichtig, da sim_.init() bereits den slave_runtime_init() aufruft,
    // welcher wiederum das setup() der Firmware auslöst und somit Zugriff auf HAL-Funktionen benötigt.
    virt_hal_set_display_instance(&display_obj_);
    DBG_LOG_EXT(LOG_INFO, "master", "init", "HAL adapters connected");

    virt_hal_set_dip_switches(cfg_.initial_dip_switches);

    virt_i2c_start(); // Starte den virtuellen I2C-Adapter und dessen internen Transport-Loop

    return sim_.init();
}

void SimRunner::stop() {
    sim_.stop();
    virt_i2c_stop(); // Stoppe den virtuellen I2C-Adapter
    if (debugger_) {
        debugger_->set_slave_running(false);
    }
}
