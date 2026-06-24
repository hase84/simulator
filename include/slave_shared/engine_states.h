#pragma once

#include <stdint.h>

// Request States
#define REQUEST_UNSPECIFIED     0x00
#define REQUEST_IDLE            0x01
#define REQUEST_PENDING         0x02
#define REQUEST_CONSUMED        0x03
#define REQUEST_PROCESSED       0x04
#define REQUEST_EXECUTED        0x05
#define REQUEST_ERROR_CONSUME   0x06
#define REQUEST_ERROR_PROCESS   0x07
#define REQUEST_ERROR_EXECUTE   0x08

// Response States
#define RESPONSE_UNSPECIFIED    0x00
#define RESPONSE_IDLE           0x01
#define RESPONSE_BUILDING       0x02
#define RESPONSE_COMMITTED      0x03
#define RESPONSE_FLUSHING       0x04
#define RESPONSE_ERROR_FLUSH    0x05
#define RESPONSE_ERROR_BUILD    0x06
#define RESPONSE_ERROR_COMMIT   0x07

// Engine States (Consolidated)
#define ENGINE_STATE_UNSPECIFIED   0x00
#define ENGINE_STATE_IDLE          0x01
#define ENGINE_STATE_SCROLLING     0x02
#define ENGINE_STATE_WRITING       0x03
#define ENGINE_STATE_CLEARING      0x04
#define ENGINE_STATE_FLUSHING      0x05
#define ENGINE_STATE_ERROR         0x06

// Legacy aliases for backward compatibility/simplicity
#define ENGINE_IDLE                ENGINE_STATE_IDLE
#define ENGINE_BUSY                0x02
#define ENGINE_ERROR               ENGINE_STATE_ERROR

// Transport Status
#define TRANSPORT_STATUS_UNSPECIFIED 0x00
#define TRANSPORT_STATUS_IDLE        0x01
#define TRANSPORT_STATUS_BUSY        0x02
#define TRANSPORT_STATUS_ERROR       0x03

#define TRANSPORT_MASK_STATE         0x03
#define TRANSPORT_FLAG_MAY_READ      0x04
#define TRANSPORT_FLAG_MAY_WRITE     0x08

// Protocol Opcodes
#define PROTOCOL_OPCODE_NOP            0x01
#define PROTOCOL_OPCODE_PING           0x02
#define W32DL1414_OPCODE_RESET         0xFF // Alias für PROTOCOL_OPCODE_RESET
#define PROTOCOL_OPCODE_RESET          0xFF

// Protocol Frame Types
#define PROTOCOL_FRAME_TYPE_UNSPECIFIED     0x00
#define PROTOCOL_FRAME_TYPE_DIRECT_RESPONSE 0xD0
#define PROTOCOL_FRAME_TYPE_RESPONSE        0xD1
#define PROTOCOL_FRAME_TYPE_ERROR           0xE0

// Protocol Response Status Codes
#define PROTOCOL_STATUS_UNSPECIFIED    0x00
#define PROTOCOL_STATUS_OK             0x01
#define PROTOCOL_STATUS_NOOP           0x02
#define PROTOCOL_STATUS_PONG           0x03
#define PROTOCOL_STATUS_BUSY           0x11
#define PROTOCOL_STATUS_ERROR          0x20
#define PROTOCOL_STATUS_UNKNOWN_OPCODE 0x82