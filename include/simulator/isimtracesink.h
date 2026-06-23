#pragma once

#include <cstdint>

struct ISimTraceSink {
    virtual ~ISimTraceSink() = default;
    virtual void on_tick_begin(uint64_t tick) = 0;
    virtual void on_step(uint64_t tick) = 0;
    virtual void on_tick_end(uint64_t tick) = 0;
};