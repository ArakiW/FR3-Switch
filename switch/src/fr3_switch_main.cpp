// Nintendo Switch entry point for Ford Racing 3 (FR3-SWITCH).
// Strictly enforces Horizon OS lifecycle rules:
//   1. Reject LibraryApplet mode (~370 MiB) cleanly.
//   2. Initialize APM official boost, VFS, input, and optional RomFS.
//   3. Run FR3's WinMain() (which boots the game thread + deko3d + audout).
//   4. Tear down audio, deko3d, and call appletUnlockExit() BEFORE main() returns!

#include <switch.h>
#include <cstdint>

#include "platform/fr3_switch_cfg.h"
#include "platform/fr3_cjk_font.h"

extern "C" {
bool fr3_switch_runtime_init(const char* tag);
void fr3_switch_runtime_shutdown(void);
void fr3_switch_log(const char* fmt, ...);
void fr3_win32_init(void);
void fr3_win32_join_all_threads(void);
void fr3_input_init_switch(void);
void fr3_audio_shutdown(void);
void fr3_deko_shutdown(void);

int WinMain(void* instance, void* previous, char* cmdline, int show);
}

int main(int /*argc*/, char** /*argv*/) {
    if (!fr3_switch_runtime_init("fr3-switch-game")) {
        return 1;
    }

    // Mount embedded NCA RomFS when launched as an installed NSP (gracefully returns error if absent on NRO).
    Result romfs_rc = romfsInit();
    bool romfs_ok = R_SUCCEEDED(romfs_rc);
    fr3_switch_log("[FR3-MAIN] isNso=%d romfsInit=%d (rc=0x%x)", envIsNso() ? 1 : 0, romfs_ok ? 1 : 0, romfs_rc);

    fr3_win32_init();
    fr3_cfg_load();
    fr3_cjk_font_init();
    fr3_input_init_switch();

    fr3_switch_log("[FR3-MAIN] Entering FR3 WinMain()...");
    char empty_cmdline[1] = { '\0' };
    int ret = WinMain(reinterpret_cast<void*>(0x00400000ULL), nullptr, empty_cmdline, 1);
    fr3_switch_log("[FR3-MAIN] WinMain() returned %d", ret);

    // Wait for FR3's game thread to exit cleanly BEFORE destroying audout/deko3d!
    fr3_win32_join_all_threads();
    fr3_audio_shutdown();
    fr3_deko_shutdown();
    fr3_cjk_font_shutdown();
    if (romfs_ok) {
        romfsExit();
    }
    // CRITICAL: Must run BEFORE main() returns so appletUnlockExit() prevents HOME blue-LED hang!
    fr3_switch_runtime_shutdown();
    return 0;
}
