// Nintendo Switch Horizon OS runtime foundation for FR3-SWITCH:
// - Dynamic heap (__nx_heap_size = 0)
// - Emulator .tdata ThreadType name_pointer shield
// - Strong __syscall_thread_detach reaper (fixes libnx 4.12 ENOSYS=88)
// - Official APM boost (handheld 460.8 MHz / docked 768 MHz) + OnResume/InFocus reboost
// - AppletType guard & clean appletUnlockExit() before main() returns
// - GNU Build ID & crash-safe line-flushed boot log on sdmc:/switch/fr3/

#include <switch.h>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

// Dynamic process heap policy: 8-byte data object (NEVER --defsym!).
extern "C" {
    uint64_t __nx_heap_size = 0;
    alignas(16) uint8_t __nx_exception_stack[64 * 1024];
    uint64_t __nx_exception_stack_size = sizeof(__nx_exception_stack);
}

// Zero-alloc hex formatter for crash handler (NEVER call snprintf/malloc inside exception handler!)
static void AppendStr(char* dst, size_t& pos, size_t cap, const char* s) {
    while (*s && pos + 1 < cap) dst[pos++] = *s++;
}
static void AppendHex64(char* dst, size_t& pos, size_t cap, uint64_t v) {
    static constexpr char kHex[] = "0123456789abcdef";
    AppendStr(dst, pos, cap, "0x");
    for (int i = 60; i >= 0 && pos + 1 < cap; i -= 4) {
        dst[pos++] = kHex[(v >> i) & 0xfu];
    }
}

extern "C" void __libnx_exception_handler(ThreadExceptionDump* ctx) {
    static char msg[1024];
    size_t pos = 0;
    uint64_t base = reinterpret_cast<uint64_t>(&__nx_heap_size);
    AppendStr(msg, pos, sizeof(msg), "[FR3-CRASH] err=");
    AppendHex64(msg, pos, sizeof(msg), ctx->error_desc);
    AppendStr(msg, pos, sizeof(msg), " PC=");
    AppendHex64(msg, pos, sizeof(msg), ctx->pc.x);
    AppendStr(msg, pos, sizeof(msg), " LR=");
    AppendHex64(msg, pos, sizeof(msg), ctx->lr.x);
    AppendStr(msg, pos, sizeof(msg), " SP=");
    AppendHex64(msg, pos, sizeof(msg), ctx->sp.x);
    AppendStr(msg, pos, sizeof(msg), " FAR=");
    AppendHex64(msg, pos, sizeof(msg), ctx->far.x);
    AppendStr(msg, pos, sizeof(msg), " ESR=");
    AppendHex64(msg, pos, sizeof(msg), ctx->esr);
    AppendStr(msg, pos, sizeof(msg), " ref_sym=");
    AppendHex64(msg, pos, sizeof(msg), base);
    AppendStr(msg, pos, sizeof(msg), " X0=");
    AppendHex64(msg, pos, sizeof(msg), ctx->cpu_gprs[0].x);
    AppendStr(msg, pos, sizeof(msg), " X1=");
    AppendHex64(msg, pos, sizeof(msg), ctx->cpu_gprs[1].x);
    AppendStr(msg, pos, sizeof(msg), "\n");
    int fd = open("sdmc:/switch/fr3/fr3_boot.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        (void)write(fd, msg, pos);
        close(fd);
    }
    svcExitProcess();
}

// Pad .tdata bytes [0x010..0x210] so Horizon emulators inspecting nn::os::ThreadType::name_pointer
// at TPIDRRO_EL0 + 0x1F8 + 0x1A8 read zero instead of unmapped pointer garbage.
alignas(16) __attribute__((used)) thread_local uint8_t g_fr3_tls_nn_threadtype_pad[512] = {1};

// Linker symbol for GNU Build ID section (populated via --defsym).
extern "C" const uint8_t fr3_switch_build_id_begin[];

// Strong __syscall_thread_detach override (libnx 4.12 weak NULL returns ENOSYS=88).
namespace {

struct DetachQueue {
    static constexpr int kMax = 64;
    Mutex lock;
    CondVar cv;
    pthread_t items[kMax];
    int head = 0;
    int tail = 0;
    int count = 0;
    bool started = false;
    Thread reaper_thread;
    alignas(0x1000) uint8_t reaper_stack[32 * 1024];
};

DetachQueue g_detach_q;

void DetachReaperEntry(void* /*arg*/) {
    for (;;) {
        mutexLock(&g_detach_q.lock);
        while (g_detach_q.count == 0) {
            condvarWait(&g_detach_q.cv, &g_detach_q.lock);
        }
        pthread_t th = g_detach_q.items[g_detach_q.head];
        g_detach_q.head = (g_detach_q.head + 1) % DetachQueue::kMax;
        g_detach_q.count--;
        mutexUnlock(&g_detach_q.lock);
        pthread_join(th, nullptr);
    }
}

void EnsureReaperStartedLocked() {
    if (g_detach_q.started) return;
    g_detach_q.started = true;
    Result rc = threadCreate(&g_detach_q.reaper_thread, DetachReaperEntry, nullptr,
                             g_detach_q.reaper_stack, sizeof(g_detach_q.reaper_stack),
                             0x3B, -2);
    if (R_SUCCEEDED(rc)) {
        threadStart(&g_detach_q.reaper_thread);
    }
}

struct AppletRuntimeState {
    AppletHookCookie hook_cookie{};
    Mutex log_lock{};
    bool log_lock_inited = false;
    Thread* main_thread = nullptr;
    bool apm_ok = false;
    bool exit_locked = false;
    std::atomic<bool> quit_requested{false};
    std::atomic<bool> reboost_pending{false};
    std::atomic<bool> audio_resume_pending{false};
    uint32_t active_perf_config = 0;
};

AppletRuntimeState g_rt;

void ApplyOfficialApmBoost() {
    if (!g_rt.apm_ok) return;
    // Never leave FastLoad active during rendering (locks GPU to 76.8 MHz!).
    appletSetCpuBoostMode(ApmCpuBoostMode_Normal);

    // Handheld cascade: 0x92220007 (460.8 GPU / 1600 EMC) -> 0x92220008 -> 0x00020004
    const uint32_t handheld_configs[] = {0x92220007u, 0x92220008u, 0x00020004u};
    for (uint32_t cfg : handheld_configs) {
        if (R_SUCCEEDED(apmSetPerformanceConfiguration(ApmPerformanceMode_Normal, cfg))) {
            g_rt.active_perf_config = cfg;
            break;
        }
    }
    // Docked: 1020 CPU / 768 GPU / 1600 EMC
    apmSetPerformanceConfiguration(ApmPerformanceMode_Boost, 0x00020004u);
}

void OnFr3AppletHook(AppletHookType hook, void* /*param*/) {
    if (hook == AppletHookType_OnExitRequest) {
        g_rt.quit_requested.store(true, std::memory_order_release);
    } else if (hook == AppletHookType_OnResume) {
        g_rt.reboost_pending.store(true, std::memory_order_release);
        g_rt.audio_resume_pending.store(true, std::memory_order_release);
    } else if (hook == AppletHookType_OnFocusState &&
               appletGetFocusState() == AppletFocusState_InFocus) {
        g_rt.reboost_pending.store(true, std::memory_order_release);
    }
}

void EnsureDir(const char* path) {
    mkdir(path, 0777);
}

}  // namespace

extern "C" int __syscall_thread_detach(pthread_t thread) {
    mutexLock(&g_detach_q.lock);
    EnsureReaperStartedLocked();
    if (g_detach_q.count >= DetachQueue::kMax) {
        mutexUnlock(&g_detach_q.lock);
        return -1;
    }
    g_detach_q.items[g_detach_q.tail] = thread;
    g_detach_q.tail = (g_detach_q.tail + 1) % DetachQueue::kMax;
    g_detach_q.count++;
    condvarWakeOne(&g_detach_q.cv);
    mutexUnlock(&g_detach_q.lock);
    return 0;
}

extern "C" void fr3_switch_log(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n >= static_cast<int>(sizeof(buf) - 2)) n = static_cast<int>(sizeof(buf) - 2);
    buf[n++] = '\n';
    buf[n] = '\0';

    // Crash-safe open+write+close per line (serialized across threads; never fflush(NULL)).
    if (g_rt.log_lock_inited) mutexLock(&g_rt.log_lock);
    int fd = open("sdmc:/switch/fr3/fr3_boot.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        (void)write(fd, buf, static_cast<size_t>(n));
        close(fd);
    }
    if (g_rt.log_lock_inited) mutexUnlock(&g_rt.log_lock);
}

extern "C" void fr3_switch_format_build_id(char* out, size_t out_size) {
    if (!out || out_size < 41) return;
    // ELF NT_GNU_BUILD_ID note: namesz(4), descsz(4), type(4), "GNU\0"(4), desc[descsz]
    const uint32_t* hdr = reinterpret_cast<const uint32_t*>(fr3_switch_build_id_begin);
    uint32_t namesz = hdr[0];
    uint32_t descsz = hdr[1];
    if (namesz > 32 || descsz == 0 || descsz > 32) {
        std::snprintf(out, out_size, "unknown");
        return;
    }
    uint32_t desc_off = 12u + ((namesz + 3u) & ~3u);
    const uint8_t* desc = fr3_switch_build_id_begin + desc_off;
    size_t pos = 0;
    for (uint32_t i = 0; i < descsz && (pos + 2) < out_size; ++i) {
        pos += static_cast<size_t>(std::snprintf(out + pos, out_size - pos, "%02x", desc[i]));
    }
}

extern "C" bool fr3_switch_runtime_init(const char* tag) {
    mutexInit(&g_rt.log_lock);
    g_rt.log_lock_inited = true;
    g_rt.main_thread = threadGetSelf();

    EnsureDir("sdmc:/switch");
    EnsureDir("sdmc:/switch/fr3");
    unlink("sdmc:/switch/fr3/fr3_boot.log");

    mutexInit(&g_detach_q.lock);
    condvarInit(&g_detach_q.cv);

    char build_id[80];
    fr3_switch_format_build_id(build_id, sizeof(build_id));
    AppletType atype = appletGetAppletType();
    u32 hos_ver = hosversionGet();

    fr3_switch_log("[FR3-SWITCH] tag=%s build_id=%s applet_type=%d hos=%u.%u.%u",
                   tag ? tag : "app", build_id, static_cast<int>(atype),
                   HOSVER_MAJOR(hos_ver), HOSVER_MINOR(hos_ver), HOSVER_MICRO(hos_ver));

    if (atype == AppletType_LibraryApplet) {
        fr3_switch_log("[FR3-SWITCH] ERROR: Launched in LibraryApplet mode (~370 MiB). Use Title Takeover (hold R) or installed NSP.");
        return false;
    }

    if (R_SUCCEEDED(appletLockExit())) {
        g_rt.exit_locked = true;
    }
    appletHook(&g_rt.hook_cookie, OnFr3AppletHook, nullptr);

    if (R_SUCCEEDED(apmInitialize())) {
        g_rt.apm_ok = true;
        ApplyOfficialApmBoost();
        fr3_switch_log("[FR3-SWITCH] APM initialized, handheld perf_cfg=0x%08x", g_rt.active_perf_config);
    } else {
        fr3_switch_log("[FR3-SWITCH] WARN: apmInitialize failed (normal on some emulators)");
    }

    return true;
}

extern "C" bool fr3_switch_consume_audio_resume(void) {
    return g_rt.audio_resume_pending.exchange(false, std::memory_order_acq_rel);
}

extern "C" bool fr3_switch_is_quitting(void) {
    return g_rt.quit_requested.load(std::memory_order_acquire);
}

extern "C" bool fr3_switch_runtime_poll(void) {
    if (g_rt.quit_requested.load(std::memory_order_acquire)) {
        return false;
    }
    // CRITICAL: appletMainLoop() uses a single non-thread-safe am IPC session!
    // Only ever pump appletMainLoop() on the main thread; worker threads read atomic quit_requested.
    if (g_rt.main_thread && threadGetSelf() != g_rt.main_thread) {
        return true;
    }
    if (g_rt.reboost_pending.exchange(false, std::memory_order_acq_rel)) {
        ApplyOfficialApmBoost();
        fr3_switch_log("[FR3-SWITCH] Re-applied APM boost after resume/focus");
    }
    if (!appletMainLoop()) {
        g_rt.quit_requested.store(true, std::memory_order_release);
        return false;
    }
    return true;
}

extern "C" void fr3_switch_runtime_shutdown(void) {
    fr3_switch_log("[FR3-SWITCH] Clean shutdown begin");
    appletUnhook(&g_rt.hook_cookie);
    if (g_rt.apm_ok) {
        apmExit();
        g_rt.apm_ok = false;
    }
    // CRITICAL: appletUnlockExit() MUST be called BEFORE main() returns to prevent HOME blue-LED hang!
    if (g_rt.exit_locked) {
        appletUnlockExit();
        g_rt.exit_locked = false;
    }
    fr3_switch_log("[FR3-SWITCH] Clean shutdown complete");
}
