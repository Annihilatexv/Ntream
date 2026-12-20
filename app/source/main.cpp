#include <switch.h>
#include <cstdio>
#include <ntream/http.hpp>

int main() {
    consoleInit(nullptr);
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    const Result sockets = socketInitializeDefault();
    const bool networkReady = R_SUCCEEDED(sockets) && ntream::initializeHttp();
    std::printf("Ntream v0.0.3 - HTTPS verification\n");
    std::printf("A: test HTTPS (may take 20 seconds)\n");
    std::printf("TLS trust: system (libnx SSL)\n");
    if (!networkReady) std::printf("Network initialization failed\n");
    std::printf("Press + to exit.\n");
    while (appletMainLoop()) {
        padUpdate(&pad);
        const auto buttons = padGetButtonsDown(&pad);
        if (buttons & HidNpadButton_Plus) break;
        if ((buttons & HidNpadButton_A) && networkReady) {
            std::printf("Testing HTTPS...\n");
            consoleUpdate(nullptr);
            const auto response = ntream::httpsGet("https://example.com/");
            std::printf("HTTP %ld, bytes %zu, %s\n", response.status,
                response.body.size(), response.ok() ? "PASS" : response.error.c_str());
        }
        consoleUpdate(nullptr);
    }
    if (networkReady) ntream::shutdownHttp();
    if (R_SUCCEEDED(sockets)) socketExit();
    consoleExit(nullptr);
    return 0;
}
