// virt_i2c.cpp
#include "virt_i2c.h"
#include "transport.h"
#include "debug_macros.h"
#include "engine_states.h" // Für TRANSPORT_FLAG_MAY_WRITE / MAY_READ

#include <cstdint>
#include <cstddef>
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>
#include <cstring>

std::atomic<bool> g_master_sda{true};
std::atomic<bool> g_master_scl{true};

extern "C" {
    void sim_run_steps(uint32_t count);
    bool sim_is_paused(void);
    void sim_set_paused(bool paused);
    uint32_t sim_get_clock_khz(void);
    bool sim_is_stepping(void);
}

static void wait_us(uint32_t us) {
    uint32_t khz = sim_get_clock_khz();
    uint32_t steps = (us * khz) / 1000;
    if (steps == 0) steps = 1;
    sim_run_steps(steps);
}

namespace {
    std::thread g_slave_thread;
    std::atomic<bool> g_running{false};
    std::mutex g_bus_mutex;
    std::atomic<uint64_t> g_last_block_us{0};
}

extern "C" void virt_i2c_start()
{
    if (g_running.exchange(true)) {
        return;
    }
}

extern "C" void virt_i2c_stop()
{
    if (!g_running.exchange(false)) {
        return;
    }
    if (g_slave_thread.joinable()) {
        g_slave_thread.join();
    }
}

// Hilfsfunktionen für I2C Bit-Banging
static bool write_byte(uint8_t byte) {
    for (int i = 7; i >= 0; i--) {
        bool bit = (byte >> i) & 0x01;
        g_master_sda.store(bit);
        wait_us(5);
        g_master_scl.store(true);
        wait_us(5);
        g_master_scl.store(false);
    }
    
    // ACK empfangen
    g_master_sda.store(true); // Release SDA for reading ACK
    wait_us(5);
    g_master_scl.store(true);
    wait_us(5);
    
    bool sda_bus = g_master_sda.load() && transport_get_sda_drive();
    bool ack = !sda_bus; // Low = ACK, High = NACK
    
    DBG_LOG_EXT(LOG_INFO, "i2c", "bus", "write_byte ACK check: byte=0x%02X, g_master_sda=%d, get_sda_drive=%d, sda_bus=%d, ack=%d", byte, (int)g_master_sda.load(), (int)transport_get_sda_drive(), (int)sda_bus, (int)ack);

    g_master_scl.store(false);
    wait_us(5);
    return ack;
}

static uint8_t read_byte(bool send_ack) {
    uint8_t byte = 0;
    g_master_sda.store(true); // Release SDA for reading data
    
    for (int i = 7; i >= 0; i--) {
        wait_us(5);
        g_master_scl.store(true);
        wait_us(5);
        
        bool bit = g_master_sda.load() && transport_get_sda_drive();
        byte = (byte << 1) | (bit ? 0x01 : 0x00);
        
        g_master_scl.store(false);
    }
    
    // ACK/NACK senden
    g_master_sda.store(!send_ack); // Low = ACK, High = NACK
    wait_us(5);
    g_master_scl.store(true);
    wait_us(5);
    g_master_scl.store(false);
    g_master_sda.store(true); // Release SDA
    wait_us(5);
    
    return byte;
}

extern "C" bool virt_i2c_write(const uint8_t* data, size_t len)
{
    if (!data || len == 0) return false;

    // Pause the background simulation loop during the I2C transaction
    bool was_paused = sim_is_paused();
    sim_set_paused(true);
    while (sim_is_stepping()) {
        std::this_thread::yield();
    }

    auto start_time = std::chrono::high_resolution_clock::now();
    int retries = 50; // Max 50 ms
    bool success = false;

    while (retries > 0) {
        std::unique_lock<std::mutex> lock(g_bus_mutex);

        // Start Condition
        g_master_sda.store(true);
        g_master_scl.store(true);
        wait_us(5);
        g_master_sda.store(false); // SDA falling while SCL High
        wait_us(5);
        g_master_scl.store(false);
        wait_us(5);

        // Adresse 0x20 senden (Slave 0x10 << 1 | Write=0)
        if (!write_byte(0x20)) {
            // NACK!
            g_master_sda.store(false);
            wait_us(5);
            g_master_scl.store(true);
            wait_us(5);
            g_master_sda.store(true); // Stop Condition
            wait_us(5);

            lock.unlock();
            wait_us(1000); // 1 ms wait in simulation time
            retries--;
            continue;
        }

        // Daten senden
        bool write_ok = true;
        for (size_t i = 0; i < len; ++i) {
            if (!write_byte(data[i])) {
                write_ok = false;
                break;
            }
        }

        // Stop Condition
        g_master_sda.store(false);
        wait_us(5);
        g_master_scl.store(true);
        wait_us(5);
        g_master_sda.store(true);
        wait_us(5);

        if (write_ok) {
            success = true;
            break;
        } else {
            lock.unlock();
            wait_us(1000); // 1 ms wait in simulation time
            retries--;
        }
    }

    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration_us = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time).count();
    g_last_block_us.store(duration_us);

    // Restore simulator paused state
    sim_set_paused(was_paused);

    if (success) {
        if (duration_us > 2000) {
            DBG_LOG_EXT(LOG_WARN, "i2c", "bus", "I2C WRITE successful after retries, bus BLOCKED for %lld us (limit 2ms!)", (long long)duration_us);
        } else {
            DBG_LOG_EXT(LOG_INFO, "i2c", "bus", "I2C WRITE successful, bus blocked for %lld us", (long long)duration_us);
        }
    } else {
        DBG_LOG_EXT(LOG_ERROR, "i2c", "bus", "I2C WRITE FAILED (NACK) after 50 ms retries. Bus blocked for %lld us", (long long)duration_us);
    }

    return success;
}

extern "C" bool virt_i2c_read(uint8_t* data, size_t* len)
{
    if (!data || !len) return false;

    // Pause the background simulation loop during the I2C transaction
    bool was_paused = sim_is_paused();
    sim_set_paused(true);
    while (sim_is_stepping()) {
        std::this_thread::yield();
    }

    auto start_time = std::chrono::high_resolution_clock::now();
    int retries = 50; // Max 50 ms
    bool success = false;
    size_t expected_read = *len;

    while (retries > 0) {
        std::unique_lock<std::mutex> lock(g_bus_mutex);

        // Start Condition
        g_master_sda.store(true);
        g_master_scl.store(true);
        wait_us(5);
        g_master_sda.store(false);
        wait_us(5);
        g_master_scl.store(false);
        wait_us(5);

        // Adresse 0x21 senden (Slave 0x10 << 1 | Read=1)
        if (!write_byte(0x21)) {
            // NACK!
            g_master_sda.store(false);
            wait_us(5);
            g_master_scl.store(true);
            wait_us(5);
            g_master_sda.store(true);
            wait_us(5);

            lock.unlock();
            wait_us(1000); // 1 ms wait in simulation time
            retries--;
            continue;
        }

        // Daten lesen
        for (size_t i = 0; i < expected_read; ++i) {
            bool send_ack = (i + 1 < expected_read);
            data[i] = read_byte(send_ack);
        }

        // Stop Condition
        g_master_sda.store(false);
        wait_us(5);
        g_master_scl.store(true);
        wait_us(5);
        g_master_sda.store(true);
        wait_us(5);

        success = true;
        break;
    }

    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration_us = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time).count();
    g_last_block_us.store(duration_us);

    // Restore simulator paused state
    sim_set_paused(was_paused);

    if (success) {
        if (duration_us > 2000) {
            DBG_LOG_EXT(LOG_WARN, "i2c", "bus", "I2C READ successful after retries, bus BLOCKED for %lld us (limit 2ms!)", (long long)duration_us);
        } else {
            DBG_LOG_EXT(LOG_INFO, "i2c", "bus", "I2C READ successful, bus blocked for %lld us", (long long)duration_us);
        }
    } else {
        *len = 0;
        DBG_LOG_EXT(LOG_ERROR, "i2c", "bus", "I2C READ FAILED (NACK) after 50 ms retries. Bus blocked for %lld us", (long long)duration_us);
    }

    return success;
}

extern "C" uint64_t virt_i2c_get_last_block_us(void)
{
    return g_last_block_us.load();
}