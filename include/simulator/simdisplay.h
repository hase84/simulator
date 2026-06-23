#pragma once

#include <stdalign.h>
#include <atomic>


/* ======================================
 * dl1414 command offsets
 * =================================== */
#define CMD_OFFSET_ROW              0x01
#define CMD_OFFSET_COL              0x04
#define CMD_OFFSET_DIGIT            0x07
#define CMD_OFFSET_ASCII            0x09


struct DL1414 {
    char chr[4];

    void get_buffer(char *buf);
    void write_digit(uint8_t pos, uint8_t digit); 
    char read_digit(uint8_t digit);
};



class SimDisplay {

public:
    SimDisplay();
    ~SimDisplay();

    void write_digit_to_display(uint8_t pos, uint8_t ascii);
    void get_buffer(char *buf);

private:

    DL1414 dl1414[4][8];



};