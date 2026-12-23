/*
 * LunaPulse - native PS4 application entry point
 *
 * This is the initial native bootstrap. It deliberately does not pretend
 * that packaged HTML is a browser: the graphics/input runtime will be added
 * in later project files using APIs supported by the OpenOrbis toolchain.
 */

#include <stdint.h>
#include <orbis/libkernel.h>

#define LUNAPULSE_TITLE "LunaPulse"
#define LOOP_DELAY_US  16000U

static volatile int g_running = 1;

static void log_startup(void)
{
    sceKernelDebugOutText(0, "[LunaPulse] " LUNAPULSE_TITLE " native bootstrap starting\n");
}

static void app_update(void)
{
    /*
     * Placeholder for the native frame/update loop.
     * Future files will connect video output, DualShock 4 input, and rendering.
     */
}

int main(void)
{
    log_startup();

    sceKernelDebugOutText(0, "[LunaPulse] Waiting for native UI modules.\n");

    while (g_running) {
        app_update();
        sceKernelUsleep(LOOP_DELAY_US);
    }

    sceKernelDebugOutText(0, "[LunaPulse] Shutdown requested.\n");
    return 0;
}
