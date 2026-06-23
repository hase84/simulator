// virt_i2c.cpp
#include "virt_i2c.h"
#include "transport.h"
#include "debug_macros.h"

#include <cstdint>
#include <cstddef>
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>
#include <cstring>

namespace {
    std::thread g_slave_thread;
    std::atomic<bool> g_running{false};
    std::mutex g_bus_mutex;
    bool g_bus_busy = false;
    std::atomic<uint64_t> g_last_block_us{0};
}

static void slave_loop()
{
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

static bool try_enter_bus()
{
    std::lock_guard<std::mutex> lock(g_bus_mutex);
    if (g_bus_busy) return false;
    g_bus_busy = true;
    return true;
}

static void leave_bus()
{
    std::lock_guard<std::mutex> lock(g_bus_mutex);
    g_bus_busy = false;
}

extern "C" bool virt_i2c_write(const uint8_t* data, size_t len)
{
    if (!data || len == 0) return false;

    DBG_DBG("virt_i2c", "Master attempting write lock...");
    // Wir warten jetzt, bis der Bus frei ist, anstatt sofort abzubrechen
    std::lock_guard<std::mutex> lock(g_bus_mutex);
    DBG_DBG("virt_i2c", "Bus acquired for write (len=%zu)", len);

    uint8_t out_len = 0;
    uint8_t out_buf[64] = {0};

    auto start_time = std::chrono::high_resolution_clock::now();
    transport_request_handler((uint8_t)len, data, &out_len, out_buf);
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration_us = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time).count();
    g_last_block_us.store(duration_us);

    if (duration_us > 2000) {
        DBG_LOG_EXT(LOG_WARN, "i2c", "bus", "Bus BLOCKED for %lld us during WRITE (limit 2ms!)", (long long)duration_us);
    } else {
        DBG_LOG_EXT(LOG_INFO, "i2c", "bus", "Bus blocked for %lld us during WRITE", (long long)duration_us);
    }

    DBG_DBG("virt_i2c", "Bus left after write");
    return true;
}

extern "C" bool virt_i2c_read(uint8_t* data, size_t* len)
{
    if (!data || !len) return false;

    std::lock_guard<std::mutex> lock(g_bus_mutex);
    DBG_DBG("virt_i2c", "Bus acquired for read (max_len=%zu)", *len);

    uint8_t out_len = 64;   // oder sizeof(out_buf)
    uint8_t out_buf[64] = {0};

    auto start_time = std::chrono::high_resolution_clock::now();
    transport_request_handler(0u, nullptr, &out_len, out_buf);
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration_us = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time).count();
    g_last_block_us.store(duration_us);

    if (duration_us > 2000) {
        DBG_LOG_EXT(LOG_WARN, "i2c", "bus", "Bus BLOCKED for %lld us during READ (limit 2ms!)", (long long)duration_us);
    } else {
        DBG_LOG_EXT(LOG_INFO, "i2c", "bus", "Bus blocked for %lld us during READ", (long long)duration_us);
    }

    size_t n = (size_t)out_len; // out_len kommt vom Slave und ist die tatsächliche Länge der Antwort
    if (n > *len) n = *len;     // Begrenze auf die Puffergröße des Masters
    if (n > 0) std::memcpy(data, out_buf, n);

    *len = n;
    DBG_DBG("virt_i2c", "Bus left after read");
    return true;
}

extern "C" uint64_t virt_i2c_get_last_block_us(void)
{
    return g_last_block_us.load();
}