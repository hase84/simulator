#include "simdisplay.h"
#include <cstdint>
#include <cstring>


void DL1414::write_digit(uint8_t pos, uint8_t digit) {
    chr[pos] = digit;
}


void DL1414::get_buffer(char *buf) {
    buf[0] = chr[0];
    buf[1] = chr[1];
    buf[2] = chr[2];
    buf[3] = chr[3];
}


char DL1414::read_digit(uint8_t digit) {
    return chr[digit & 0x03];
}


SimDisplay::SimDisplay() {
    std::memset(dl1414, ' ', sizeof(dl1414));
}
SimDisplay::~SimDisplay() {}

void SimDisplay::write_digit_to_display(uint8_t pos, uint8_t ascii) 
{
    if (pos >= 128) return;
    uint8_t row = pos / 32;
    uint8_t col_in_row = pos % 32;
    uint8_t module = col_in_row / 4;
    uint8_t digit = col_in_row % 4;

    dl1414[row][module].write_digit(digit, ascii);
}

void SimDisplay::get_buffer(char *buf) {
    for (uint8_t row=0; row<4; row++) {
        for (uint8_t col=0; col<8; col++) {
                for(uint8_t digit=0; digit<4; digit++) {
                   buf[row*32 + col*4 + digit] = dl1414[row][col].read_digit(digit);
            } 
        }
    }
}