#include "simrunner.h"

int main() {
    SimRunner::Config cfg;
    cfg.slave_clock_khz = 8'000u;
    cfg.clock_hz = 0u;
    cfg.tick_hz = 1'000u;
    cfg.slave_step_budget = 0u;
    cfg.enable_slave_thread = true;

    SimRunner runner(cfg);
    return runner.run();
}