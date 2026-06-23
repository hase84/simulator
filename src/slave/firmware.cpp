#include "ram.h"
#include "views.h"
#include "request.h"
#include "engine_states.h" // Für TRANSPORT_STATUS_IDLE
#include "transport.h"
#include "firmware.h"
#include "response.h"
#include "engine.h"
#include "vram.h"
#include "debug_macros.h"
#include "W32DL1414_prtcl.h"

extern w32dl1414_vram_view_t *vram_view;

void setup()
{
    ram_init();
    transport_layer_init();
    request_layer_init();
    response_layer_init();
    vram_init(); // Initialize VRAM first
    engine_layer_init();

    DBG_LOG("firmware", "Setup complete.");
}


void loop()
{
    // Den Transport-Status basierend auf den aktuellen Request/Response-Zuständen aktualisieren.
    // Dies muss immer zuerst geschehen, damit die Engine mit dem aktuellsten Transport-Status arbeitet.
    transport_tick(); 

    engine_tick();

    // Der VRAM-Flush wird jetzt von der Engine gesteuert, basierend auf display_refresh_mode
    // oder durch expliziten FLUSH-Opcode.
    // if (vram_view->display_refresh_mode == W32DL1414_REFRESH_MODE_AUTO) {
    //     vram_flush_to_hardware();
    // }
    
    // Der Auto-Flush gehört in die Haupt-Loop, damit er auch ohne Engine-Aktivität funktioniert.
    if (vram_view && vram_view->display_refresh_mode == W32DL1414_REFRESH_MODE_AUTO) {
        vram_flush_to_hardware();
    }
}
