#include <cstdio>
#include <cstdint>
#include <cstring>

#include "core/engine.h"
#include "core/ram.h"
#include "core/request.h"
#include "core/response.h"
#include "core/transport.h"
#include "core/protocol.h"

static void dump_bytes(const uint8_t* data, size_t size)
{
    for (size_t i = 0; i < size; ++i) {
        std::printf("%02X ", data[i]);
    }
    if (size > 0) {
        std::printf("\n");
    }
}

int main()
{
    engine_layer_init();
    request_layer_init();
    response_layer_init();
    transport_layer_init();
    protocol_layer_init();

    std::printf("Simulator initialized.\n");

    uint8_t request_buffer[] = { PROTOCOL_OPCODE_WRITE, 0u };
    uint8_t output_buffer[64] = {0};
    uint8_t output_len = 0;

    transport_request_handler(static_cast<uint8_t>(sizeof(request_buffer)), request_buffer, &output_len, output_buffer);
    std::printf("transport_request_handler returned output_len=%u\n", output_len);
    dump_bytes(output_buffer, output_len);

    transport_request_handler(0, nullptr, &output_len, output_buffer);
    std::printf("transport_request_handler flush returned output_len=%u\n", output_len);
    dump_bytes(output_buffer, output_len);

    return 0;
}
