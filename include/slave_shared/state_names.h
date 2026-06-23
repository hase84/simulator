#pragma once

#include <stdint.h>
#include "engine_states.h"

// String-Repräsentationen für Zustände (müssen mit engine_states.h übereinstimmen)
static const char* const REQUEST_STATE_NAMES[] = {
    "UNSPECIFIED", "IDLE", "PENDING", "CONSUMED", "PROCESSED", "EXECUTED",
    "ERR_CONSUME", "ERR_PROCESS", "ERR_EXECUTE" // Index 0 für 0x00, dann 0x01, 0x02, ...
};

static const char* const RESPONSE_STATE_NAMES[] = {
    "UNSPECIFIED", "IDLE", "BUILDING", "COMMITTED", "FLUSHING",
    "ERR_FLUSH", "ERR_BUILD", "ERR_COMMIT" // Index 0 für 0x00, dann 0x01, 0x02, ...
};

static const char* const ENGINE_STATE_NAMES[] = {
    "UNSPECIFIED", "IDLE", "BUSY", "ERROR" // Index 0 für 0x00, dann 0x01, 0x02, ...
};

static const char* const TRANSPORT_STATE_NAMES[] = {
    "UNSPECIFIED", "IDLE", "BUSY", "ERROR"
};

// Helfer, um Namen vom Statuswert zu erhalten
#define GET_STATE_NAME(names_array, state_value) \
    ((state_value < (sizeof(names_array) / sizeof(names_array[0]))) ? names_array[state_value] : "UNKNOWN")