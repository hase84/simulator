#include "ram.h"
#include "views.h"
#include "request.h"
#include "response.h"
#include "engine.h"
#include "debug_macros.h"
#include "debug_io.h"
#include "engine_states.h"
#include "transport.h"
#include <stdbool.h>
#include <string.h>
#include <string>
#include <cstdio>

extern w32dl1414_request_view_t* request_view;
extern w32dl1414_engine_view_t* engine_view;
extern w32dl1414_response_view_t* response_view;
w32dl1414_transport_view_t* transport_view;

// Deklaration der Hilfsfunktion aus response.cpp
extern void response_set_error(uint8_t opcode, uint8_t error_code);

// --- VHIL USI Emulation Status ---
enum I2cSlaveState {
    I2C_STATE_IDLE,
    I2C_STATE_CHECK_ADDRESS,
    I2C_STATE_SEND_ACK,
    I2C_STATE_RECEIVE_BYTE,
    I2C_STATE_SEND_BYTE,
    I2C_STATE_RECEIVE_ACK
};

static usi_hw_regs_t hw_regs = {0, 0, 0, false, false};
static I2cSlaveState i2c_state = I2C_STATE_IDLE;
static bool slave_sda_drive = true; // true = Open (High), false = Pull Low

static uint8_t rx_buffer[64] = {0};
static uint8_t rx_index = 0;
static uint8_t rx_expected_len = 0;

static uint8_t tx_buffer[64] = {0};
static uint8_t tx_index = 0;
static uint8_t tx_len = 0;

static void set_transport_status(uint8_t new_status) {
    if (!transport_view) return;
    uint8_t old_status = transport_view->status;
    if (old_status == new_status) return;
    transport_view->status = new_status;

    char param_buf[256];
    std::string flags_str = "";
    if (new_status & TRANSPORT_FLAG_MAY_READ) flags_str += "|MAY_RD";
    if (new_status & TRANSPORT_FLAG_MAY_WRITE) flags_str += "|MAY_WR";
    std::snprintf(param_buf, sizeof(param_buf), " (Flags: 0x%02X%s, Err: 0x%02X)",
                  new_status & ~TRANSPORT_MASK_STATE, flags_str.c_str(), transport_view->error_code);
    DBG_LOG("flow", "[STEP] Layer 5 (TRANSPORT): TRANSPORT_STATUS: %s -> %s%s",
            debug_transport_state_name(old_status), debug_transport_state_name(new_status), param_buf);
}

void transport_layer_init() {
    request_view = SEG_VIEW_PTR(w32dl1414_ram, REQUEST, w32dl1414_request_view_t);
    engine_view = SEG_VIEW_PTR(w32dl1414_ram, ENGINE, w32dl1414_engine_view_t);
    response_view = SEG_VIEW_PTR(w32dl1414_ram, RESPONSE, w32dl1414_response_view_t);
    transport_view = SEG_VIEW_PTR(w32dl1414_ram, TRANSPORT, w32dl1414_transport_view_t);

    set_transport_status(TRANSPORT_STATUS_IDLE | TRANSPORT_FLAG_MAY_WRITE);
    
    memset(&hw_regs, 0, sizeof(hw_regs));
    hw_regs.sda_input = true;
    hw_regs.scl_input = true;
    i2c_state = I2C_STATE_IDLE;
    slave_sda_drive = true;
    
    DBG_LOG("init", "Transport layer (VHIL USI Emulation) initialized");
}

void transport_tick() {
    if (!request_view || !response_view || !transport_view) return;

    if (request_view->state >= REQUEST_ERROR_CONSUME) {
        DBG_WARN("transport", "Auto-recovering from request error (state %u)", (unsigned)request_view->state);
        response_set_error(request_view->opcode, PROTOCOL_STATUS_ERROR);
        request_reset(); 
        return;
    }

    uint8_t state = TRANSPORT_STATUS_IDLE;
    uint8_t flags = 0;

    const uint8_t req_state = request_view->state;
    const uint8_t res_state = response_view->state;

    if (req_state >= REQUEST_ERROR_CONSUME || res_state >= RESPONSE_ERROR_FLUSH) {
        state = TRANSPORT_STATUS_ERROR;
    } 
    else if (req_state != REQUEST_IDLE) {
        state = TRANSPORT_STATUS_BUSY;
    }
    else if (res_state != RESPONSE_IDLE && res_state != RESPONSE_COMMITTED) {
        state = TRANSPORT_STATUS_BUSY;
    }

    if (res_state == RESPONSE_COMMITTED) {
        flags |= TRANSPORT_FLAG_MAY_READ;
    }
    
    if (req_state == REQUEST_IDLE && res_state == RESPONSE_IDLE) {
        flags |= TRANSPORT_FLAG_MAY_WRITE;
    }

    set_transport_status(state | flags);
}

bool transport_get_sda_drive(void) {
    return slave_sda_drive;
}

static void trigger_usi_start_isr() {
    DBG_LOG("transport", "Start Condition Detected. State -> CHECK_ADDRESS");
    i2c_state = I2C_STATE_CHECK_ADDRESS;
    hw_regs.usisr = 0xF0; // Reset counter to 0, clear flags
    slave_sda_drive = true;
    rx_index = 0;
    rx_expected_len = 0;
}

static void trigger_usi_overflow_isr() {
    switch (i2c_state) {
        case I2C_STATE_CHECK_ADDRESS: {
            uint8_t addr_byte = hw_regs.usidr;
            uint8_t addr = addr_byte >> 1;
            bool is_read = (addr_byte & 0x01) == 0x01;
            
            DBG_LOG("transport", "Overflow CHECK_ADDRESS. usidr: 0x%02X, addr: 0x%02X, read: %d", 
                    addr_byte, addr, is_read);
            
            if (addr == 0x10) { // Default slave address
                i2c_state = I2C_STATE_SEND_ACK;
                slave_sda_drive = false; // Pull SDA Low for ACK
                hw_regs.usisr = 0x0D; // Counter to 13 (overflow after 3 edges: 8th falling, ACK rising, ACK falling)
                
                DBG_LOG("transport", "Address matched! State -> SEND_ACK");
                
                if (is_read) {
                    tx_len = 20;
                    response_flush(&tx_len, tx_buffer);
                    tx_index = 0;
                } else {
                    rx_index = 0;
                    rx_expected_len = 0;
                }
            } else {
                DBG_LOG("transport", "Address mismatch! Ignore.");
                i2c_state = I2C_STATE_IDLE;
                slave_sda_drive = true;
            }
            break;
        }
        
        case I2C_STATE_SEND_ACK: {
            DBG_LOG("transport", "Overflow SEND_ACK. tx_len: %d", tx_len);
            if (tx_len > 0) { // Reading mode
                if (tx_index < tx_len) {
                    i2c_state = I2C_STATE_SEND_BYTE;
                    hw_regs.usidr = tx_buffer[tx_index++];
                    hw_regs.usisr = 0x00; // Reset counter for 8 bits
                    slave_sda_drive = (hw_regs.usidr & 0x80) ? true : false;
                } else {
                    i2c_state = I2C_STATE_IDLE;
                    slave_sda_drive = true;
                    tx_len = 0;
                }
            } else { // Writing mode
                if (rx_index >= rx_expected_len + 2) {
                    DBG_LOG("transport", "All write bytes received. rx_index: %d, expected: %d. Consuming...", rx_index, rx_expected_len);
                    request_consume(rx_index, rx_buffer);
                    i2c_state = I2C_STATE_IDLE;
                    slave_sda_drive = true;
                } else {
                    i2c_state = I2C_STATE_RECEIVE_BYTE;
                    slave_sda_drive = true;
                    hw_regs.usisr = 0x00; // Reset counter for 8 bits
                }
            }
            break;
        }
        
        case I2C_STATE_RECEIVE_BYTE: {
            DBG_LOG("transport", "Overflow RECEIVE_BYTE. usidr: 0x%02X", hw_regs.usidr);
            if (rx_index < sizeof(rx_buffer)) {
                rx_buffer[rx_index++] = hw_regs.usidr;
                if (rx_index == 2) {
                    rx_expected_len = hw_regs.usidr;
                    if (rx_expected_len > 32) rx_expected_len = 32;
                    DBG_LOG("transport", "Length field read. rx_expected_len: %d", rx_expected_len);
                }
            }
            i2c_state = I2C_STATE_SEND_ACK;
            slave_sda_drive = false; // Pull SDA Low for ACK
            hw_regs.usisr = 0x0E; // Counter to 14 (1 bit)
            break;
        }
        
        case I2C_STATE_SEND_BYTE: {
            DBG_LOG("transport", "Overflow SEND_BYTE.");
            i2c_state = I2C_STATE_RECEIVE_ACK;
            slave_sda_drive = true; // Release SDA to read Master's ACK
            hw_regs.usisr = 0x0E; // Counter to 14 (1 bit)
            break;
        }
        
        case I2C_STATE_RECEIVE_ACK: {
            bool master_ack = (hw_regs.usidr & 0x01) == 0;
            DBG_LOG("transport", "Overflow RECEIVE_ACK. master_ack: %d", master_ack);
            if (master_ack && tx_index < tx_len) {
                i2c_state = I2C_STATE_SEND_BYTE;
                hw_regs.usidr = tx_buffer[tx_index++];
                hw_regs.usisr = 0x00; // Reset counter for 8 bits
                slave_sda_drive = (hw_regs.usidr & 0x80) ? true : false;
            } else {
                i2c_state = I2C_STATE_IDLE;
                slave_sda_drive = true;
                tx_len = 0;
            }
            break;
        }
        
        default:
            i2c_state = I2C_STATE_IDLE;
            slave_sda_drive = true;
            break;
    }
}

void transport_handle_pin_change(bool sda, bool scl) {
    bool sda_falling = hw_regs.sda_input && !sda;
    bool scl_rising  = !hw_regs.scl_input && scl;
    bool scl_falling = hw_regs.scl_input && !scl;

    if (sda_falling && scl && slave_sda_drive) {
        trigger_usi_start_isr();
    }
    
    if (scl_rising || scl_falling) {
        uint8_t count = hw_regs.usisr & 0x0F;
        
        if (scl_rising) {
            if (i2c_state == I2C_STATE_RECEIVE_BYTE || i2c_state == I2C_STATE_CHECK_ADDRESS || i2c_state == I2C_STATE_RECEIVE_ACK) {
                hw_regs.usidr = (hw_regs.usidr << 1) | (sda ? 0x01 : 0x00);
            }
        }
        
        if (scl_falling) {
            if (i2c_state == I2C_STATE_SEND_BYTE) {
                if ((count & 0x01) == 0x01) {
                    hw_regs.usidr <<= 1;
                    slave_sda_drive = (hw_regs.usidr & 0x80) ? true : false;
                }
            }
        }

        count = (count + 1) & 0x0F;
        hw_regs.usisr = (hw_regs.usisr & 0xF0) | count;

        if (count == 0) {
            trigger_usi_overflow_isr();
        }
    }

    hw_regs.sda_input = sda;
    hw_regs.scl_input = scl;
}

bool transport_write(uint8_t input_len, const uint8_t* input_buf) {
    if (!request_view || !engine_view || !response_view || !transport_view) {
        return false;
    }
    if (input_len == 0 || !input_buf) {
        return false;
    }
    if (!(transport_view->status & TRANSPORT_FLAG_MAY_WRITE)) {
        return false;
    }
    return request_consume(input_len, input_buf);
}

bool transport_read(uint8_t* output_buf, uint8_t* output_len) {
    if (!output_len || !output_buf || !request_view || !engine_view || !response_view || !transport_view) {
        if (output_len) *output_len = 0;
        return false;
    }
    if (transport_view->status & TRANSPORT_FLAG_MAY_READ) {
        return response_flush(output_len, output_buf);
    }
    *output_len = 0;
    return false;
}