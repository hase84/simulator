#include <cstdio>
#include <cstdint>
#include <cstring>
#include <thread>
#include <chrono>
#include "simcore.h"
#include "simdisplay.h"
#include "virt_hal.h"
#include "virt_i2c.h"
#include "ram.h"
#include "debug_io.h"
#include "W32DL1414_prtcl.h"
#include "engine_states.h"
#include "vram.h"
#include "slavedebugger.h"

void print_vram_prefix(const char* label, uint8_t count) {
    std::printf("%s: [", label);
    for (uint8_t i = 0; i < count; ++i) {
        char c = (char)vram_read_ascii(i);
        if (c < 32 || c > 126) {
            std::printf("\\x%02X", (unsigned char)c);
        } else {
            std::printf("%c", c);
        }
    }
    std::printf("]\n");
    std::fflush(stdout);
}

int main() {
    std::printf("Starting scratch test with SimCore...\n");
    std::fflush(stdout);

    SimCore sim(SimCore::Config{8000, 0, 1000, 0, true});
    
    SimDisplay display_obj;
    virt_hal_set_display_instance(&display_obj);
    virt_i2c_start();

    SlaveDebugger debugger;

    if (!sim.init()) {
        std::printf("Failed to init sim core\n");
        std::fflush(stdout);
        return 1;
    }

    // Attach debugger BEFORE starting the simulation
    debugger.set_slave_ram(sim.slave_ram(), sim.slave_ram_size());
    debugger.set_slave_running(true);
    debugger.set_timing_snapshot(sim.timing_snapshot());
    debugger.set_ignored_register("VRAM", "CURSOR_BLINK_FLAG", true);
    sim.set_trace_sink(&debugger);

    sim.start();
    std::printf("Simulation started successfully.\n");
    std::fflush(stdout);

    // Give it a moment to run
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Test 1: WRITE_BUF pos=0, count=4, text="TEST"
    std::printf("\n--- Test 1: WRITE_BUF (pos=0, count=4, text=\"TEST\") ---\n");
    std::fflush(stdout);
    uint8_t packet1[8];
    packet1[0] = W32DL1414_OPCODE_WRITE_BUF;
    packet1[1] = 6;
    packet1[2] = 0;
    packet1[3] = 4;
    std::memcpy(&packet1[4], "TEST", 4);
    
    bool ok1 = virt_i2c_write(packet1, 8);
    std::printf("Test 1 returned: %s\n", ok1 ? "SUCCESS" : "NACK");
    debug_flush();
    std::fflush(stdout);

    // Test 1b: READ response (Crucial to clear the COMMITTED state and allow further writes!)
    std::printf("\n--- Test 1b: Fetching Response ---\n");
    std::fflush(stdout);
    uint8_t resp_buf[64] = {0};
    size_t resp_len = sizeof(resp_buf);
    bool ok_read = virt_i2c_read(resp_buf, &resp_len);
    std::printf("Test 1b (READ) returned: %s (len=%zu)\n", ok_read ? "SUCCESS" : "NACK", resp_len);
    debug_flush();
    std::fflush(stdout);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    print_vram_prefix("VRAM after Test 1 (before CLEAR)", 15);

    // Test 2: CLEAR with 'X'
    std::printf("\n--- Test 2: CLEAR (fill='X') ---\n");
    std::fflush(stdout);
    uint8_t packet2[3];
    packet2[0] = W32DL1414_OPCODE_CLEAR;
    packet2[1] = 1;
    packet2[2] = 'X';
    
    bool ok2 = virt_i2c_write(packet2, 3);
    std::printf("Test 2 (CLEAR) returned: %s\n", ok2 ? "SUCCESS" : "NACK");
    debug_flush();
    std::fflush(stdout);

    // Test 2b: Fetching CLEAR response to clear the COMMITTED state
    std::printf("\n--- Test 2b: Fetching Response ---\n");
    std::fflush(stdout);
    resp_len = sizeof(resp_buf);
    ok_read = virt_i2c_read(resp_buf, &resp_len);
    std::printf("Test 2b (READ) returned: %s (len=%zu)\n", ok_read ? "SUCCESS" : "NACK", resp_len);
    debug_flush();
    std::fflush(stdout);

    // Test 3: WRITE_BUF (pos=4, count=4, text="NEXT") immediately after read.
    // However, the CLEAR opcode did a VRAM flush to display which takes ~2.5 ms.
    // The engine processing happens in the background. We trigger this write immediately.
    // If the engine is still busy processing CLEAR/flushing, this write will NACK and retry.
    std::printf("\n--- Test 3: Immediate WRITE_BUF (pos=4, count=4, text=\"NEXT\") ---\n");
    std::fflush(stdout);
    uint8_t packet3[8];
    packet3[0] = W32DL1414_OPCODE_WRITE_BUF;
    packet3[1] = 6;
    packet3[2] = 4;
    packet3[3] = 4;
    std::memcpy(&packet3[4], "NEXT", 4);
    
    auto start_t = std::chrono::high_resolution_clock::now();
    bool ok3 = virt_i2c_write(packet3, 8);
    auto end_t = std::chrono::high_resolution_clock::now();
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end_t - start_t).count();
    
    std::printf("Test 3 returned: %s (took %lld ms)\n", ok3 ? "SUCCESS" : "NACK", (long long)elapsed_ms);
    debug_flush();
    std::fflush(stdout);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Test 4: Dedicated SCROLL by 8 characters
    std::printf("\n--- Test 4: Dedicated SCROLL (amount=8) ---\n");
    std::fflush(stdout);
    uint8_t packet4[3];
    packet4[0] = W32DL1414_OPCODE_SCROLL;
    packet4[1] = 1;    // Payload length
    packet4[2] = 8;    // Scroll amount
    bool ok4 = virt_i2c_write(packet4, 3);
    std::printf("Test 4 (SCROLL) returned: %s\n", ok4 ? "SUCCESS" : "NACK");
    debug_flush();
    std::fflush(stdout);

    // Test 4b: Fetch response
    resp_len = sizeof(resp_buf);
    ok_read = virt_i2c_read(resp_buf, &resp_len);
    std::printf("Test 4b (READ) returned: %s (len=%zu)\n", ok_read ? "SUCCESS" : "NACK", resp_len);
    debug_flush();
    std::fflush(stdout);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Test 5: SET_CURSOR to 125, then WRITE_BUF of 8 characters (triggers auto-scrolling)
    std::printf("\n--- Test 5: SET_CURSOR to 125 and WRITE_BUF of 8 characters (\"OVERFLOW\") ---\n");
    std::fflush(stdout);

    // 5a: Set cursor to 125 (0x7D)
    uint8_t packet5a[3];
    packet5a[0] = W32DL1414_OPCODE_SET_CURSOR;
    packet5a[1] = 1;
    packet5a[2] = 125;
    bool ok5a = virt_i2c_write(packet5a, 3);
    std::printf("Test 5a (SET_CURSOR) returned: %s\n", ok5a ? "SUCCESS" : "NACK");
    
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 5b: Write 8 characters
    uint8_t packet5b[12];
    packet5b[0] = W32DL1414_OPCODE_WRITE_BUF;
    packet5b[1] = 10;
    packet5b[2] = 0xFF; // Use current cursor position
    packet5b[3] = 8;
    std::memcpy(&packet5b[4], "OVERFLOW", 8);
    bool ok5b = virt_i2c_write(packet5b, 12);
    std::printf("Test 5b (WRITE_BUF Overflow) returned: %s\n", ok5b ? "SUCCESS" : "NACK");

    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    debug_flush();
    std::fflush(stdout);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Test 6: Write 1 character at current cursor position (127) when display is full.
    // Should trigger scroll-by-1 and write at 127.
    std::printf("\n--- Test 6: WRITE_BUF (1 char \"X\") at cursor 127 when full ---\n");
    std::fflush(stdout);

    uint8_t packet6[5];
    packet6[0] = W32DL1414_OPCODE_WRITE_BUF;
    packet6[1] = 3;
    packet6[2] = 0xFF; // current cursor
    packet6[3] = 1;    // 1 character
    packet6[4] = 'x';  // Lowercase 'x' should be normalized to 'X'!
    bool ok6 = virt_i2c_write(packet6, 5);
    std::printf("Test 6 returned: %s\n", ok6 ? "SUCCESS" : "NACK");

    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    debug_flush();
    std::fflush(stdout);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Test 7: WRITE_BUF (pos=10, count=11, text="HALLO WELT!")
    std::printf("\n--- Test 7: WRITE_BUF (pos=10, count=11, text=\"HALLO WELT!\") ---\n");
    std::fflush(stdout);
    uint8_t packet7[15];
    packet7[0] = W32DL1414_OPCODE_WRITE_BUF;
    packet7[1] = 13;
    packet7[2] = 10;
    packet7[3] = 11;
    std::memcpy(&packet7[4], "HALLO WELT!", 11);
    
    bool ok7 = virt_i2c_write(packet7, 15);
    std::printf("Test 7 returned: %s\n", ok7 ? "SUCCESS" : "NACK");
    
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    debug_flush();
    std::fflush(stdout);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    print_vram_prefix("VRAM after Test 7 (\"HALLO WELT!\")", 30);

    // Test 8: Manual Refresh Mode, Write, Flush, Ping, and Reset
    std::printf("\n--- Test 8: Manual Refresh, Write, Flush, Ping, Reset ---\n");
    std::fflush(stdout);

    // 8a: SET_REFRESH_MODE to 0 (Manual)
    uint8_t packet8a[3];
    packet8a[0] = W32DL1414_OPCODE_SET_REFRESH_MODE;
    packet8a[1] = 1;
    packet8a[2] = 0; // Manual
    bool ok8a = virt_i2c_write(packet8a, 3);
    std::printf("Test 8a (SET_REFRESH_MODE = 0) returned: %s\n", ok8a ? "SUCCESS" : "NACK");

    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 8b: WRITE_BUF (pos=0, count=4, text="MANU")
    uint8_t packet8b[8];
    packet8b[0] = W32DL1414_OPCODE_WRITE_BUF;
    packet8b[1] = 6;
    packet8b[2] = 0;
    packet8b[3] = 4;
    std::memcpy(&packet8b[4], "MANU", 4);
    bool ok8b = virt_i2c_write(packet8b, 8);
    std::printf("Test 8b (WRITE_BUF) returned: %s\n", ok8b ? "SUCCESS" : "NACK");

    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 8c: FLUSH (opcode 0x24, len 0)
    uint8_t packet8c[2];
    packet8c[0] = W32DL1414_OPCODE_FLUSH;
    packet8c[1] = 0; // 0 payload bytes
    bool ok8c = virt_i2c_write(packet8c, 2);
    std::printf("Test 8c (FLUSH) returned: %s\n", ok8c ? "SUCCESS" : "NACK");

    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 8d: PING (opcode 0x03, len 0)
    uint8_t packet8d[2];
    packet8d[0] = W32DL1414_OPCODE_PING;
    packet8d[1] = 0;
    bool ok8d = virt_i2c_write(packet8d, 2);
    std::printf("Test 8d (PING) returned: %s\n", ok8d ? "SUCCESS" : "NACK");

    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    if (resp_len > 0) {
        std::printf("PING response payload: 0x%02X\n", resp_buf[4]);
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 8e: RESET (opcode 0xFF, len 0)
    uint8_t packet8e[2];
    packet8e[0] = W32DL1414_OPCODE_RESET;
    packet8e[1] = 0;
    bool ok8e = virt_i2c_write(packet8e, 2);
    std::printf("Test 8e (RESET) returned: %s\n", ok8e ? "SUCCESS" : "NACK");

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    print_vram_prefix("VRAM after Test 8 (should be test characters A-Z after RESET)", 30);

    // Test 9: Comprehensive validation of all 12 opcodes
    std::printf("\n--- Test 9: Comprehensive validation of all 12 opcodes ---\n");
    std::fflush(stdout);

    // 9.1: RESET
    std::printf("9.1 Sending RESET...\n");
    uint8_t pkt_reset[2] = { W32DL1414_OPCODE_RESET, 0 };
    bool ok_reset = virt_i2c_write(pkt_reset, 2);
    std::printf("  RESET write: %s\n", ok_reset ? "SUCCESS" : "NACK");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.2: PING
    std::printf("9.2 Sending PING...\n");
    uint8_t pkt_ping[2] = { W32DL1414_OPCODE_PING, 0 };
    bool ok_ping = virt_i2c_write(pkt_ping, 2);
    std::printf("  PING write: %s\n", ok_ping ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    if (resp_len >= 5) {
        std::printf("  PING response payload (expect 0x03): 0x%02X\n", resp_buf[4]);
    } else {
        std::printf("  PING response too short!\n");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.3: WRITE_BUF (pos=0, count=5, text="HELLO")
    std::printf("9.3 Sending WRITE_BUF (pos=0, text=\"HELLO\")...\n");
    uint8_t pkt_write[9];
    pkt_write[0] = W32DL1414_OPCODE_WRITE_BUF;
    pkt_write[1] = 7; // pos + count + 5 chars
    pkt_write[2] = 0; // pos
    pkt_write[3] = 5; // count
    std::memcpy(&pkt_write[4], "HELLO", 5);
    bool ok_write = virt_i2c_write(pkt_write, 9);
    std::printf("  WRITE_BUF write: %s\n", ok_write ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.4: READ_BUF (pos=0, count=5)
    std::printf("9.4 Sending READ_BUF (pos=0, count=5)...\n");
    uint8_t pkt_read[4] = { W32DL1414_OPCODE_READ_BUF, 2, 0, 5 };
    bool ok_read_cmd = virt_i2c_write(pkt_read, 4);
    std::printf("  READ_BUF write: %s\n", ok_read_cmd ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    if (resp_len >= 9) {
        char read_str[6] = {0};
        std::memcpy(read_str, &resp_buf[4], 5);
        std::printf("  READ_BUF payload: \"%s\" (expect \"HELLO\")\n", read_str);
    } else {
        std::printf("  READ_BUF response too short (len=%zu)!\n", resp_len);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.5: SET_CURSOR (pos=10)
    std::printf("9.5 Sending SET_CURSOR (pos=10)...\n");
    uint8_t pkt_cursor[3] = { W32DL1414_OPCODE_SET_CURSOR, 1, 10 };
    bool ok_cursor = virt_i2c_write(pkt_cursor, 3);
    std::printf("  SET_CURSOR write: %s\n", ok_cursor ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.6: SET_CURSOR_CHAR (char='_')
    std::printf("9.6 Sending SET_CURSOR_CHAR (char='_')...\n");
    uint8_t pkt_cchar[3] = { W32DL1414_OPCODE_SET_CURSOR_CHAR, 1, '_' };
    bool ok_cchar = virt_i2c_write(pkt_cchar, 3);
    std::printf("  SET_CURSOR_CHAR write: %s\n", ok_cchar ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.7: SET_BLINK_FREQ (freq=50)
    std::printf("9.7 Sending SET_BLINK_FREQ (freq=50)...\n");
    uint8_t pkt_freq[3] = { W32DL1414_OPCODE_SET_BLINK_FREQ, 1, 50 };
    bool ok_freq = virt_i2c_write(pkt_freq, 3);
    std::printf("  SET_BLINK_FREQ write: %s\n", ok_freq ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.8: SET_CURSOR_VISIBLE (visible=1)
    std::printf("9.8 Sending SET_CURSOR_VISIBLE (visible=1)...\n");
    uint8_t pkt_cvis[3] = { W32DL1414_OPCODE_SET_CURSOR_VISIBLE, 1, 1 };
    bool ok_cvis = virt_i2c_write(pkt_cvis, 3);
    std::printf("  SET_CURSOR_VISIBLE write: %s\n", ok_cvis ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.9: SET_REFRESH_MODE (mode=0)
    std::printf("9.9 Sending SET_REFRESH_MODE (mode=0, Manual)...\n");
    uint8_t pkt_ref[3] = { W32DL1414_OPCODE_SET_REFRESH_MODE, 1, 0 };
    bool ok_ref = virt_i2c_write(pkt_ref, 3);
    std::printf("  SET_REFRESH_MODE write: %s\n", ok_ref ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.10: SCROLL (amount=2)
    std::printf("9.10 Sending SCROLL (amount=2)...\n");
    uint8_t pkt_scroll[3] = { W32DL1414_OPCODE_SCROLL, 1, 2 };
    bool ok_scroll = virt_i2c_write(pkt_scroll, 3);
    std::printf("  SCROLL write: %s\n", ok_scroll ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.11: FLUSH
    std::printf("9.11 Sending FLUSH...\n");
    uint8_t pkt_flush[2] = { W32DL1414_OPCODE_FLUSH, 0 };
    bool ok_flush = virt_i2c_write(pkt_flush, 2);
    std::printf("  FLUSH write: %s\n", ok_flush ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // 9.12: CLEAR (char=' ')
    std::printf("9.12 Sending CLEAR (fill=' ')...\n");
    uint8_t pkt_clear[3] = { W32DL1414_OPCODE_CLEAR, 1, ' ' };
    bool ok_clear = virt_i2c_write(pkt_clear, 3);
    std::printf("  CLEAR write: %s\n", ok_clear ? "SUCCESS" : "NACK");
    resp_len = sizeof(resp_buf);
    virt_i2c_read(resp_buf, &resp_len);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    sim.stop();
    virt_i2c_stop();
    std::printf("\nScratch test finished successfully.\n");
    std::fflush(stdout);

    // -----------------------------------------------------------------------
    // Test 10: SlaveDebugger frame capture & context verification
    // -----------------------------------------------------------------------
    std::printf("\n--- Test 10: SlaveDebugger Frame Capture & Context Verification ---\n");
    std::fflush(stdout);

    std::vector<UiTickFrame> frames = debugger.drain_frames();
    std::printf("  Total queued frames captured: %zu\n", frames.size());

    if (frames.empty()) {
        std::printf("  !! ERROR: No frames captured by SlaveDebugger!\n");
        std::fflush(stdout);
        return 1;
    }

    // Print a summary of captured frames - frame_index, tick, and key register values
    std::printf("  %-8s  %-10s  %-16s  %-10s  %-16s  %-16s\n",
        "FrameID", "Tick", "REQ.STATE", "ENG.STATUS", "TRANSPORT.STATUS", "RESPONSE.STATE");
    std::printf("  %s\n", std::string(82, '-').c_str());

    auto find_val = [](const UiTickFrame& f, const std::string& seg, const std::string& reg) -> std::string {
        for (const auto& s : f.segments) {
            if (s.name == seg) {
                for (const auto& c : s.cells) {
                    if (c.reg == reg) return c.value;
                }
            }
        }
        return "?";
    };

    bool found_change = false;
    std::string prev_req = "";
    int printed = 0;
    for (const auto& f : frames) {
        std::string req_st = find_val(f, "REQUEST", "STATE");
        std::string eng_st = find_val(f, "ENGINE", "STATUS");
        std::string trn_st = find_val(f, "TRANSPORT", "STATUS");
        std::string rsp_st = find_val(f, "RESPONSE", "STATE");

        // Only print rows that actually show state transitions (avoid flooding output)
        bool show = (prev_req != req_st);
        if (show || printed < 5) {
            std::printf("  %-8llu  %-10llu  %-16s  %-10s  %-16s  %-16s\n",
                (unsigned long long)f.frame_index,
                (unsigned long long)f.tick,
                req_st.c_str(), eng_st.c_str(), trn_st.c_str(), rsp_st.c_str());
            printed++;
            if (printed >= 50) {
                std::printf("  ... (truncated, %zu total frames) ...\n", frames.size());
                break;
            }
        }
        if (prev_req != req_st && !prev_req.empty()) {
            found_change = true;
        }
        prev_req = req_st;
    }

    if (found_change) {
        std::printf("\n  [OK] State transitions captured successfully in snapshots.\n");
    } else {
        std::printf("\n  [WARN] No REQUEST.STATE transitions found in frames. Possible snapshot miss!\n");
    }

    // Verify first and last frame differ in tick (basic sanity)
    if (frames.size() >= 2) {
        uint64_t first_tick = frames.front().tick;
        uint64_t last_tick  = frames.back().tick;
        if (last_tick > first_tick) {
            std::printf("  [OK] Tick advances from %llu to %llu across %zu frames.\n",
                (unsigned long long)first_tick, (unsigned long long)last_tick, frames.size());
        } else {
            std::printf("  [WARN] Tick did not advance! first=%llu last=%llu\n",
                (unsigned long long)first_tick, (unsigned long long)last_tick);
        }
    }

    std::printf("\nAll tests complete.\n");
    std::fflush(stdout);
    return 0;
}
