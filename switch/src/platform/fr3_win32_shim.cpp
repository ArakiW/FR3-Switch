// Nintendo Switch Win32 / VFS / Registry / Timer / Thread / COM / Winsock shim for FR3-SWITCH.
// Compiled as C++17 (standard 32-bit wchar_t; game's 16-bit wchar_t passed explicitly as uint16_t*).

#include <switch.h>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

extern "C" {
void fr3_switch_log(const char* fmt, ...);
int fr3_cfg_is_full_save(void);
bool fr3_switch_runtime_poll(void);
void fr3_input_poll_switch(void);
void* Direct3DCreate9(uint32_t sdk_version);
int32_t DirectInput8Create(void* hinst, uint32_t version, const void* riid, void** ppvOut, void* punkOuter);
int32_t DirectSoundCreate8(const void* pcGuidDevice, void** ppDS8, void* pUnkOuter);
}

namespace {

// ---------------------------------------------------------------------------
// 1. Case-insensitive Switch VFS (sdmc:/switch/fr3/game_data + romfs: fallback)
// ---------------------------------------------------------------------------
constexpr const char* kGameDataSdRoot = "sdmc:/switch/fr3/game_data";
constexpr const char* kGameDataRomfsRoot = "romfs:/game_data";
constexpr const char* kWriteRoot = "sdmc:/switch/fr3";

struct VfsState {
    RMutex lock{};
    bool indexed = false;
    std::string active_root;
    // Lowercase relative POSIX path ("3ddata/cars/05must/textures.dxt") -> exact real path on SD/RomFS
    std::unordered_map<std::string, std::string> file_map;
    std::unordered_map<std::string, std::string> dir_map;
};

VfsState g_vfs;

std::string NormalizeRel(const char* raw) {
    if (!raw) return "";
    std::string s = raw;
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    // Strip drive prefixes like "C:/" or leading "./" or "/"
    if (s.size() >= 2 && s[1] == ':') s.erase(0, 2);
    while (!s.empty() && s[0] == '/') s.erase(0, 1);
    while (s.size() >= 2 && s[0] == '.' && s[1] == '/') s.erase(0, 2);
    // Collapse "//"
    std::string out;
    out.reserve(s.size());
    bool prev_slash = false;
    for (char c : s) {
        if (c == '/') {
            if (!prev_slash) out.push_back(c);
            prev_slash = true;
        } else {
            out.push_back(c);
            prev_slash = false;
        }
    }
    while (!out.empty() && out.back() == '/') out.pop_back();
    return out;
}

std::string ToLowerAscii(const std::string& s) {
    std::string r = s;
    for (char& c : r) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return r;
}

bool DirExists(const char* path) {
    struct stat st{};
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

void EnsureParentDirs(const std::string& full_path) {
    size_t pos = full_path.find('/');
    while (pos != std::string::npos) {
        std::string sub = full_path.substr(0, pos);
        if (!sub.empty() && sub.back() != ':') {
            mkdir(sub.c_str(), 0777);
        }
        pos = full_path.find('/', pos + 1);
    }
}

void IndexDirectoryRecursive(const std::string& real_dir, const std::string& rel_prefix) {
    DIR* d = opendir(real_dir.c_str());
    if (!d) return;
    while (struct dirent* ent = readdir(d)) {
        const char* name = ent->d_name;
        if (!name || name[0] == '\0' || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
        std::string full = real_dir + "/" + name;
        std::string rel = rel_prefix.empty() ? std::string(name) : (rel_prefix + "/" + name);
        std::string low = ToLowerAscii(rel);

        bool is_dir = (ent->d_type == DT_DIR);
        if (ent->d_type == DT_UNKNOWN) {
            struct stat st{};
            if (stat(full.c_str(), &st) == 0) is_dir = S_ISDIR(st.st_mode);
        }
        if (is_dir) {
            g_vfs.dir_map[low] = full;
            IndexDirectoryRecursive(full, rel);
        } else {
            g_vfs.file_map[low] = full;
        }
    }
    closedir(d);
}

void EnsureVfsIndexedLocked() {
    if (g_vfs.indexed) return;
    g_vfs.indexed = true;
    bool has_romfs = false;
    bool has_sd = false;
    // 1. Base read-only layer: NCA RomFS (HOS 12.0+ LZ4-compressed transparent mount for installed NSP)
    if (DirExists(kGameDataRomfsRoot)) {
        g_vfs.active_root = kGameDataRomfsRoot;
        IndexDirectoryRecursive(kGameDataRomfsRoot, "");
        has_romfs = true;
    } else if (DirExists("romfs:/3DDATA")) {
        g_vfs.active_root = "romfs:";
        IndexDirectoryRecursive("romfs:", "");
        has_romfs = true;
    }
    // 2. Overlay layer: sdmc:/switch/fr3/game_data (supports standalone NRO and user SD overrides/MODs)
    if (DirExists(kGameDataSdRoot)) {
        if (!has_romfs) g_vfs.active_root = kGameDataSdRoot;
        IndexDirectoryRecursive(kGameDataSdRoot, "");
        has_sd = true;
    }
    if (g_vfs.active_root.empty()) {
        g_vfs.active_root = kGameDataSdRoot;
    }
    fr3_switch_log("[FR3-VFS] indexed romfs=%d sd=%d active_root=%s files=%zu dirs=%zu",
                   has_romfs ? 1 : 0, has_sd ? 1 : 0,
                   g_vfs.active_root.c_str(), g_vfs.file_map.size(), g_vfs.dir_map.size());
}

bool IsWriteTarget(const std::string& low_rel, bool for_write) {
    if (for_write) return true;
    if (low_rel.rfind("savedata", 0) == 0 ||
        low_rel == "debug.log" || low_rel == "debug.fil" ||
        low_rel.rfind("save", 0) == 0) {
        return true;
    }
    return false;
}

std::string ResolveVfsPath(const char* raw_path, bool for_write) {
    if (!raw_path || !raw_path[0]) return "";
    // Already has a Switch device prefix?
    if (strncmp(raw_path, "sdmc:", 5) == 0 || strncmp(raw_path, "romfs:", 6) == 0) {
        return std::string(raw_path);
    }

    rmutexLock(&g_vfs.lock);
    EnsureVfsIndexedLocked();

    std::string rel = NormalizeRel(raw_path);
    std::string low = ToLowerAscii(rel);

    if (IsWriteTarget(low, for_write)) {
        std::string target_rel = rel;
        // Isolate 100% Full Save in savedata_full/ so it NEVER overwrites the player's own savedata/!
        if (fr3_cfg_is_full_save() &&
            (low == "savedata" || low.rfind("savedata/", 0) == 0)) {
            target_rel = std::string("savedata_full") + rel.substr(8);
        }
        std::string sd_path = std::string(kWriteRoot) + "/" + target_rel;
        if (for_write) {
            EnsureParentDirs(sd_path);
        } else {
            struct stat st{};
            if (stat(sd_path.c_str(), &st) == 0) {
                rmutexUnlock(&g_vfs.lock);
                return sd_path;
            }
        }
        rmutexUnlock(&g_vfs.lock);
        return sd_path;
    }

    // Check writable overlay on sdmc:/switch/fr3/<rel> first for user saves/overrides
    auto it = g_vfs.file_map.find(low);
    if (it != g_vfs.file_map.end()) {
        std::string res = it->second;
        rmutexUnlock(&g_vfs.lock);
        return res;
    }
    auto dit = g_vfs.dir_map.find(low);
    if (dit != g_vfs.dir_map.end()) {
        std::string res = dit->second;
        rmutexUnlock(&g_vfs.lock);
        return res;
    }

    std::string fallback = g_vfs.active_root + "/" + rel;
    rmutexUnlock(&g_vfs.lock);
    return fallback;
}

// ---------------------------------------------------------------------------
// 2. Win32 Handle Table (Files, FileMappings, Events, Mutexes, Threads)
// ---------------------------------------------------------------------------
enum class HandleKind : uint32_t {
    File = 1,
    Mapping = 2,
    Event = 3,
    Mutex = 4,
    Thread = 5,
    RegKey = 6,
};

struct WinHandle {
    HandleKind kind;
    // File
    FILE* fp = nullptr;
    std::string path;
    // Mapping
    void* map_data = nullptr;
    size_t map_size = 0;
    // Event
    Mutex ev_mutex{};
    CondVar ev_cv{};
    bool ev_manual_reset = false;
    bool ev_signaled = false;
    // Thread
    Thread nx_thread{};
    void* stack_mem = nullptr;
    bool thread_started = false;
    // RegKey
    int reg_level = 0;
};

struct ThreadLaunchArgs {
    uint32_t (*fn)(void*);
    void* param;
};

void NxThreadTrampoline(void* arg) {
    auto* a = reinterpret_cast<ThreadLaunchArgs*>(arg);
    auto fn = a->fn;
    void* p = a->param;
    delete a;
    if (fn) fn(p);
}

// ---------------------------------------------------------------------------
// 3. Win32 Window & Message Queue
// ---------------------------------------------------------------------------
struct WinMsg {
    void* hwnd;
    uint32_t message;
    uintptr_t wParam;
    intptr_t lParam;
    uint32_t time;
    int32_t pt_x;
    int32_t pt_y;
};

using WndProcFn = intptr_t (*)(void*, uint32_t, uintptr_t, intptr_t);

struct MsgQueueState {
    Mutex lock{};
    CondVar cv{};
    std::vector<WinMsg> queue;
    WndProcFn main_wndproc = nullptr;
    void* main_hwnd = reinterpret_cast<void*>(0x10001000ULL);
    bool quit_posted = false;
    int exit_code = 0;
    uint32_t last_timer_ms = 0;
    bool timer_active = false;
    uint32_t timer_id = 1;
    uint32_t timer_period_ms = 100;
};

MsgQueueState g_mq;
std::atomic<bool> g_fr3_quitting{false};
std::vector<WinHandle*> g_created_threads;
std::unordered_map<std::string, WinHandle*> g_named_mutexes;
std::unordered_map<void*, size_t> g_mapped_views;

uint32_t MonotonicMs() {
    uint64_t ticks = armGetSystemTick();
    uint64_t freq = armGetSystemTickFreq();
    if (freq == 0) freq = 19200000ULL;
    uint64_t sec = ticks / freq;
    uint64_t rem = ticks % freq;
    return static_cast<uint32_t>(sec * 1000ULL + (rem * 1000ULL) / freq);
}

// ---------------------------------------------------------------------------
// 4. FindFirstFileA / FindNextFileA State
// ---------------------------------------------------------------------------
struct FindHandle {
    std::vector<std::pair<std::string, bool>> entries; // (name, is_dir)
    size_t index = 0;
};

struct Win32FileTime {
    uint32_t dwLowDateTime;
    uint32_t dwHighDateTime;
};

struct Win32FindDataA {
    uint32_t dwFileAttributes;
    Win32FileTime ftCreationTime;
    Win32FileTime ftLastAccessTime;
    Win32FileTime ftLastWriteTime;
    uint32_t nFileSizeHigh;
    uint32_t nFileSizeLow;
    uint32_t dwReserved0;
    uint32_t dwReserved1;
    char cFileName[260];
    char cAlternateFileName[14];
};

bool WildcardMatchCaseInsensitive(const char* pat, const char* str) {
    // Simple '*' and '?' glob matcher (case-insensitive)
    const char* star = nullptr;
    const char* ss = str;
    while (*str) {
        if (*pat == '*') {
            star = pat++;
            ss = str;
        } else if (*pat == '?' || std::tolower(static_cast<unsigned char>(*pat)) == std::tolower(static_cast<unsigned char>(*str))) {
            pat++;
            str++;
        } else if (star) {
            pat = star + 1;
            str = ++ss;
        } else {
            return false;
        }
    }
    while (*pat == '*') pat++;
    return *pat == '\0';
}

void FillFindData(Win32FindDataA* out, const std::string& name, bool is_dir) {
    memset(out, 0, sizeof(*out));
    out->dwFileAttributes = is_dir ? 0x10u : 0x80u;
    strncpy(out->cFileName, name.c_str(), sizeof(out->cFileName) - 1);
}

// ---------------------------------------------------------------------------
// 5. Minimal IDxDiagProvider / IDxDiagContainer COM implementation for GetDXVersion
//    Returns DX 9.0c cleanly so winmain.c never displays a "DirectX 9.0 required" dialog!
// ---------------------------------------------------------------------------
struct Fr3Guid {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
};

struct VariantStub {
    uint16_t vt;
    uint16_t r1, r2, r3;
    union {
        uint32_t ulVal;
        uint16_t* bstrVal;
        double dblVal;
    } u;
};

struct DxDiagContainerObj;
struct DxDiagContainerVtbl {
    int32_t (*QueryInterface)(DxDiagContainerObj*, const Fr3Guid*, void**);
    uint32_t (*AddRef)(DxDiagContainerObj*);
    uint32_t (*Release)(DxDiagContainerObj*);
    int32_t (*GetNumberOfChildContainers)(DxDiagContainerObj*, uint32_t*);
    int32_t (*EnumChildContainerNames)(DxDiagContainerObj*, uint32_t, uint16_t*, uint32_t);
    int32_t (*GetChildContainer)(DxDiagContainerObj*, const uint16_t*, DxDiagContainerObj**);
    int32_t (*GetNumberOfProps)(DxDiagContainerObj*, uint32_t*);
    int32_t (*EnumPropNames)(DxDiagContainerObj*, uint32_t, uint16_t*, uint32_t);
    int32_t (*GetProp)(DxDiagContainerObj*, const uint16_t*, VariantStub*);
};
struct DxDiagContainerObj { const DxDiagContainerVtbl* lpVtbl; };

struct DxDiagProviderObj;
struct DxDiagProviderVtbl {
    int32_t (*QueryInterface)(DxDiagProviderObj*, const Fr3Guid*, void**);
    uint32_t (*AddRef)(DxDiagProviderObj*);
    uint32_t (*Release)(DxDiagProviderObj*);
    int32_t (*Initialize)(DxDiagProviderObj*, void*);
    int32_t (*GetRootContainer)(DxDiagProviderObj*, DxDiagContainerObj**);
};
struct DxDiagProviderObj { const DxDiagProviderVtbl* lpVtbl; };

bool Utf16EqualsAscii(const uint16_t* w, const char* a) {
    if (!w || !a) return false;
    while (*w && *a) {
        if (static_cast<char>(*w) != *a) return false;
        ++w; ++a;
    }
    return *w == 0 && *a == 0;
}

uint16_t g_bstr_letter_c[2] = {'c', 0};

int32_t DxDiagCont_QI(DxDiagContainerObj* s, const Fr3Guid*, void** o) { *o = s; return 0; }
uint32_t DxDiagCont_AddRef(DxDiagContainerObj*) { return 1; }
uint32_t DxDiagCont_Release(DxDiagContainerObj*) { return 0; }
int32_t DxDiagCont_GetNumChild(DxDiagContainerObj*, uint32_t* n) { if (n) *n = 1; return 0; }
int32_t DxDiagCont_EnumChild(DxDiagContainerObj*, uint32_t, uint16_t* b, uint32_t) { if (b) b[0] = 0; return 0; }
int32_t DxDiagCont_GetChild(DxDiagContainerObj* s, const uint16_t*, DxDiagContainerObj** out) { *out = s; return 0; }
int32_t DxDiagCont_GetNumProp(DxDiagContainerObj*, uint32_t* n) { if (n) *n = 3; return 0; }
int32_t DxDiagCont_EnumProp(DxDiagContainerObj*, uint32_t, uint16_t* b, uint32_t) { if (b) b[0] = 0; return 0; }
int32_t DxDiagCont_GetProp(DxDiagContainerObj*, const uint16_t* name, VariantStub* v) {
    memset(v, 0, sizeof(*v));
    if (Utf16EqualsAscii(name, "dwDirectXVersionMajor")) {
        v->vt = 19; v->u.ulVal = 9; return 0;
    }
    if (Utf16EqualsAscii(name, "dwDirectXVersionMinor")) {
        v->vt = 19; v->u.ulVal = 0; return 0;
    }
    if (Utf16EqualsAscii(name, "szDirectXVersionLetter")) {
        v->vt = 8; v->u.bstrVal = g_bstr_letter_c; return 0;
    }
    return static_cast<int32_t>(0x80004005u);
}

const DxDiagContainerVtbl g_dxdiag_cont_vtbl = {
    DxDiagCont_QI, DxDiagCont_AddRef, DxDiagCont_Release,
    DxDiagCont_GetNumChild, DxDiagCont_EnumChild, DxDiagCont_GetChild,
    DxDiagCont_GetNumProp, DxDiagCont_EnumProp, DxDiagCont_GetProp
};
DxDiagContainerObj g_dxdiag_cont = { &g_dxdiag_cont_vtbl };

int32_t DxDiagProv_QI(DxDiagProviderObj* s, const Fr3Guid*, void** o) { *o = s; return 0; }
uint32_t DxDiagProv_AddRef(DxDiagProviderObj*) { return 1; }
uint32_t DxDiagProv_Release(DxDiagProviderObj*) { return 0; }
int32_t DxDiagProv_Init(DxDiagProviderObj*, void*) { return 0; }
int32_t DxDiagProv_GetRoot(DxDiagProviderObj*, DxDiagContainerObj** out) { *out = &g_dxdiag_cont; return 0; }

const DxDiagProviderVtbl g_dxdiag_prov_vtbl = {
    DxDiagProv_QI, DxDiagProv_AddRef, DxDiagProv_Release,
    DxDiagProv_Init, DxDiagProv_GetRoot
};
DxDiagProviderObj g_dxdiag_prov = { &g_dxdiag_prov_vtbl };

}  // namespace

// ---------------------------------------------------------------------------
// Exported C Symbols
// ---------------------------------------------------------------------------
extern "C" {

void fr3_win32_init(void) {
    rmutexInit(&g_vfs.lock);
    mutexInit(&g_mq.lock);
    condvarInit(&g_mq.cv);
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/fr3", 0777);
    mkdir("sdmc:/switch/fr3/SAVEDATA", 0777);
    mkdir("sdmc:/switch/fr3/savedata", 0777);
    mkdir("sdmc:/switch/fr3/savedata_full", 0777);
}

FILE* fr3_switch_fopen(const char* filename, const char* mode) {
    if (!filename || !mode) return nullptr;
    bool for_write = (strchr(mode, 'w') != nullptr || strchr(mode, 'a') != nullptr || strchr(mode, '+') != nullptr);
    std::string resolved = ResolveVfsPath(filename, for_write);
    FILE* fp = fopen(resolved.c_str(), mode);
    if (!fp && !for_write) {
        std::string rel = NormalizeRel(filename);
        std::string low = ToLowerAscii(rel);
        // Never fall back from savedata_full/ into personal savedata/!
        if (low != "savedata" && low.rfind("savedata/", 0) != 0) {
            std::string alt = std::string(kWriteRoot) + "/" + rel;
            if (alt != resolved) {
                fp = fopen(alt.c_str(), mode);
            }
        }
    }
    if (!fp && strstr(filename, "fr3_boot.log") == nullptr) {
        static std::atomic<int> s_fail_cnt{0};
        if (s_fail_cnt.fetch_add(1, std::memory_order_relaxed) < 60) {
            fr3_switch_log("[VFS-OPEN FAIL] %s (%s)", filename, mode);
        }
    }
    return fp;
}

int fr3_switch_unlink(const char* filename) {
    if (!filename) return -1;
    std::string resolved = ResolveVfsPath(filename, true);
    return unlink(resolved.c_str());
}

int fr3_switch_rename(const char* oldname, const char* newname) {
    if (!oldname || !newname) return -1;
    std::string o = ResolveVfsPath(oldname, true);
    std::string n = ResolveVfsPath(newname, true);
    return rename(o.c_str(), n.c_str());
}

// --- Win32 File / Memory-Map APIs ---
void* CreateFileA(const char* lpFileName, uint32_t dwDesiredAccess, uint32_t, void*,
                  uint32_t dwCreationDisposition, uint32_t, void*) {
    bool for_write = (dwDesiredAccess & 0x40000000u) != 0 || dwCreationDisposition == 2u;
    std::string resolved = ResolveVfsPath(lpFileName, for_write);
    const char* mode = for_write ? "wb" : "rb";
    FILE* fp = fopen(resolved.c_str(), mode);
    if (!fp) {
        static std::atomic<int> s_cf_fail{0};
        if (lpFileName && s_cf_fail.fetch_add(1, std::memory_order_relaxed) < 60) {
            fr3_switch_log("[VFS-CF FAIL] %s", lpFileName);
        }
        // Note: files.c tests `!file` (NULL), memcard.c tests `INVALID_HANDLE_VALUE`!
        // When dwDesiredAccess == 0 (memcard.c timestamp query), return INVALID_HANDLE_VALUE;
        // when GENERIC_READ (files.c mmap), return NULL!
        return (dwDesiredAccess == 0) ? reinterpret_cast<void*>(static_cast<intptr_t>(-1)) : nullptr;
    }
    auto* h = new WinHandle{};
    h->kind = HandleKind::File;
    h->fp = fp;
    h->path = resolved;
    return h;
}

void* CreateFileMappingA(void* hFile, void*, uint32_t, uint32_t, uint32_t, const char*) {
    auto* fh = reinterpret_cast<WinHandle*>(hFile);
    if (!fh || fh == reinterpret_cast<void*>(static_cast<intptr_t>(-1)) || fh->kind != HandleKind::File || !fh->fp) {
        return nullptr;
    }
    fseek(fh->fp, 0, SEEK_END);
    long sz = ftell(fh->fp);
    fseek(fh->fp, 0, SEEK_SET);
    if (sz <= 0) return nullptr;
    void* buf = malloc(static_cast<size_t>(sz));
    if (!buf) return nullptr;
    size_t got = fread(buf, 1, static_cast<size_t>(sz), fh->fp);
    if (got == 0) {
        free(buf);
        return nullptr;
    }
    auto* mh = new WinHandle{};
    mh->kind = HandleKind::Mapping;
    mh->map_data = buf;
    mh->map_size = got;
    return mh;
}

void* MapViewOfFile(void* hFileMappingObject, uint32_t, uint32_t, uint32_t, uint32_t) {
    auto* mh = reinterpret_cast<WinHandle*>(hFileMappingObject);
    if (!mh || mh->kind != HandleKind::Mapping) return nullptr;
    g_mapped_views[mh->map_data] = mh->map_size;
    return mh->map_data;
}

int UnmapViewOfFile(void* lpBaseAddress) {
    auto it = g_mapped_views.find(lpBaseAddress);
    if (it != g_mapped_views.end()) {
        g_mapped_views.erase(it);
    }
    return 1;
}

int CloseHandle(void* hObject) {
    if (!hObject || hObject == reinterpret_cast<void*>(static_cast<intptr_t>(-1))) return 0;
    auto* h = reinterpret_cast<WinHandle*>(hObject);
    switch (h->kind) {
        case HandleKind::File:
            if (h->fp) fclose(h->fp);
            delete h;
            return 1;
        case HandleKind::Mapping:
            if (h->map_data) free(h->map_data);
            delete h;
            return 1;
        case HandleKind::Event:
            delete h;
            return 1;
        case HandleKind::Mutex:
            return 1;
        case HandleKind::Thread:
            if (h->thread_started) {
                threadWaitForExit(&h->nx_thread);
                threadClose(&h->nx_thread);
            }
            if (h->stack_mem) free(h->stack_mem);
            delete h;
            return 1;
        default:
            delete h;
            return 1;
    }
}

uint32_t GetFileAttributesA(const char* lpFileName) {
    std::string resolved = ResolveVfsPath(lpFileName, false);
    struct stat st{};
    if (stat(resolved.c_str(), &st) != 0) return 0xFFFFFFFFu;
    if (S_ISDIR(st.st_mode)) return 0x10u;
    return 0x80u;
}

int GetFileTime(void* hFile, Win32FileTime* creation, Win32FileTime* access, Win32FileTime* write) {
    Win32FileTime zero{0x12345678u, 0x01DB0000u};
    if (creation) *creation = zero;
    if (access) *access = zero;
    if (write) *write = zero;
    return hFile != nullptr ? 1 : 0;
}

int FileTimeToLocalFileTime(const Win32FileTime* in, Win32FileTime* out) {
    if (in && out) *out = *in;
    return 1;
}

int FileTimeToSystemTime(const Win32FileTime*, void* st_out) {
    if (st_out) {
        uint16_t* s = reinterpret_cast<uint16_t*>(st_out);
        s[0] = 2026; s[1] = 1; s[2] = 0; s[3] = 1;
        s[4] = 12; s[5] = 0; s[6] = 0; s[7] = 0;
    }
    return 1;
}

void* FindFirstFileA(const char* lpFileName, Win32FindDataA* lpFindFileData) {
    if (!lpFileName || !lpFindFileData) return reinterpret_cast<void*>(static_cast<intptr_t>(-1));
    std::string rel = NormalizeRel(lpFileName);
    std::string dir_rel, pat;
    size_t slash = rel.rfind('/');
    if (slash == std::string::npos) {
        dir_rel = "";
        pat = rel;
    } else {
        dir_rel = rel.substr(0, slash);
        pat = rel.substr(slash + 1);
    }

    rmutexLock(&g_vfs.lock);
    EnsureVfsIndexedLocked();
    std::string real_dir = g_vfs.active_root;
    if (!dir_rel.empty()) {
        std::string low_dir = ToLowerAscii(dir_rel);
        auto it = g_vfs.dir_map.find(low_dir);
        if (it != g_vfs.dir_map.end()) {
            real_dir = it->second;
        } else {
            real_dir = std::string(kWriteRoot) + "/" + dir_rel;
            if (!DirExists(real_dir.c_str())) {
                real_dir = g_vfs.active_root + "/" + dir_rel;
            }
        }
    }
    rmutexUnlock(&g_vfs.lock);

    DIR* d = opendir(real_dir.c_str());
    if (!d) return reinterpret_cast<void*>(static_cast<intptr_t>(-1));

    auto* fh = new FindHandle{};
    while (struct dirent* ent = readdir(d)) {
        if (!ent->d_name || strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        if (WildcardMatchCaseInsensitive(pat.c_str(), ent->d_name)) {
            bool is_dir = (ent->d_type == DT_DIR);
            if (ent->d_type == DT_UNKNOWN) {
                struct stat st{};
                std::string full = real_dir + "/" + ent->d_name;
                if (stat(full.c_str(), &st) == 0) is_dir = S_ISDIR(st.st_mode);
            }
            fh->entries.emplace_back(ent->d_name, is_dir);
        }
    }
    closedir(d);

    if (fh->entries.empty()) {
        delete fh;
        return reinterpret_cast<void*>(static_cast<intptr_t>(-1));
    }
    FillFindData(lpFindFileData, fh->entries[0].first, fh->entries[0].second);
    fh->index = 1;
    return fh;
}

int FindNextFileA(void* hFindFile, Win32FindDataA* lpFindFileData) {
    if (!hFindFile || hFindFile == reinterpret_cast<void*>(static_cast<intptr_t>(-1)) || !lpFindFileData) return 0;
    auto* fh = reinterpret_cast<FindHandle*>(hFindFile);
    if (fh->index >= fh->entries.size()) return 0;
    FillFindData(lpFindFileData, fh->entries[fh->index].first, fh->entries[fh->index].second);
    fh->index++;
    return 1;
}

int FindClose(void* hFindFile) {
    if (!hFindFile || hFindFile == reinterpret_cast<void*>(static_cast<intptr_t>(-1))) return 0;
    delete reinterpret_cast<FindHandle*>(hFindFile);
    return 1;
}

uint32_t GetModuleFileNameA(void*, char* lpFilename, uint32_t nSize) {
    const char* s = "sdmc:\\switch\\fr3\\game_data\\fr3.exe";
    if (!lpFilename || nSize == 0) return 0;
    strncpy(lpFilename, s, nSize - 1);
    lpFilename[nSize - 1] = '\0';
    return static_cast<uint32_t>(strlen(lpFilename));
}

int SetCurrentDirectoryA(const char*) { return 1; }
uint32_t GetDriveTypeA(const char*) { return 3; /* DRIVE_FIXED */ }
uint32_t GetSystemDirectoryA(char* buf, uint32_t sz) {
    if (buf && sz > 0) strncpy(buf, "sdmc:/switch/fr3", sz - 1);
    return 16;
}

// --- Registry Shim (Switch 1280x720x32 High-Detail Defaults) ---
int32_t RegOpenKeyExA(void*, const char* sub_key, uint32_t, uint32_t, void** result) {
    if (!result) return 87;
    auto* h = new WinHandle{};
    h->kind = HandleKind::RegKey;
    h->reg_level = (sub_key && strstr(sub_key, "Ford Racing 3")) ? 3 : 1;
    *result = h;
    return 0; // ERROR_SUCCESS
}

int32_t RegCloseKey(void* hKey) {
    if (hKey && reinterpret_cast<uintptr_t>(hKey) > 0x10000ULL) {
        delete reinterpret_cast<WinHandle*>(hKey);
    }
    return 0;
}

int32_t RegFlushKey(void*) { return 0; }

int32_t RegEnumValueA(void*, uint32_t index, char* name, uint32_t* name_size, uint32_t*,
                      uint32_t* type, uint8_t* data, uint32_t* data_size) {
    struct RegEntry {
        const char* key;
        bool is_str;
        const char* sval;
        int32_t ival;
    };
    static const RegEntry kEntries[] = {
        { "Display Adapter",     true,  "Nintendo Switch Tegra X1 (deko3d)", 0 },
        { "Resolution",          true,  "1280 x 720 x 32",                   0 },
        { "Audio Adapter",       true,  "Nintendo Switch audout",            0 },
        { "Enable Sound",        false, nullptr,                             1 },
        { "Player Name",         true,  "Switch Player",                     0 },
        { "Port Number",         false, nullptr,                             2300 },
        { "Interface",           true,  "",                                  0 },
        { "Dynamic Shadows",     false, nullptr,                             1 },
        { "Environment Mapping", false, nullptr,                             1 },
        { "Model Detail Level",  false, nullptr,                             2 },
        { "Visual Range Level",  false, nullptr,                             2 },
        { "Depth of Field",      false, nullptr,                             0 },
        { "Heathaze",            false, nullptr,                             0 },
        { "Specular Bloom",      false, nullptr,                             1 },
    };
    constexpr uint32_t kCount = sizeof(kEntries) / sizeof(kEntries[0]);
    if (index >= kCount) return 259; // ERROR_NO_MORE_ITEMS

    const auto& e = kEntries[index];
    if (name && name_size && *name_size > 0) {
        strncpy(name, e.key, *name_size - 1);
        name[*name_size - 1] = '\0';
        *name_size = static_cast<uint32_t>(strlen(name));
    }
    if (e.is_str) {
        if (type) *type = 1; // REG_SZ
        if (data && data_size && *data_size > 0) {
            strncpy(reinterpret_cast<char*>(data), e.sval, *data_size - 1);
            data[*data_size - 1] = '\0';
            *data_size = static_cast<uint32_t>(strlen(e.sval) + 1);
        }
    } else {
        if (type) *type = 4; // REG_DWORD
        if (data && data_size && *data_size >= 4) {
            memcpy(data, &e.ival, 4);
            *data_size = 4;
        }
    }
    return 0; // ERROR_SUCCESS
}

// --- Timers & Sleep ---
int QueryPerformanceFrequency(int64_t* lpFrequency) {
    if (lpFrequency) {
        uint64_t f = armGetSystemTickFreq();
        *lpFrequency = static_cast<int64_t>(f ? f : 19200000ULL);
    }
    return 1;
}

int QueryPerformanceCounter(int64_t* lpPerformanceCount) {
    if (lpPerformanceCount) {
        *lpPerformanceCount = static_cast<int64_t>(armGetSystemTick());
    }
    return 1;
}

uint32_t timeGetTime(void) { return MonotonicMs(); }
uint32_t timeBeginPeriod(uint32_t) { return 0; }
uint32_t timeEndPeriod(uint32_t) { return 0; }
uint32_t timeGetDevCaps(void* ptc, uint32_t cbtc) {
    if (ptc && cbtc >= 8) {
        uint32_t* p = reinterpret_cast<uint32_t*>(ptc);
        p[0] = 1; p[1] = 1000000;
    }
    return 0;
}
uint32_t timeSetEvent(uint32_t, uint32_t, void*, uint32_t, uint32_t) { return 1; }
uint32_t timeKillEvent(uint32_t) { return 0; }

void Sleep(uint32_t dwMilliseconds) {
    if (dwMilliseconds == 0xFFFFFFFFu) {
        // INFINITE sleep (e.g. exit_application() waiting for main thread to finish)
        while (!g_mq.quit_posted && !g_fr3_quitting.load(std::memory_order_acquire)) {
            svcSleepThread(5000000LL);
        }
        return;
    }
    if (dwMilliseconds == 0) {
        svcSleepThread(0);
    } else {
        svcSleepThread(static_cast<int64_t>(dwMilliseconds) * 1000000LL);
    }
}

int fr3_win32_is_quitting(void) {
    return g_fr3_quitting.load(std::memory_order_acquire) ? 1 : 0;
}

void fr3_win32_join_all_threads(void) {
    g_fr3_quitting.store(true, std::memory_order_release);
    mutexLock(&g_mq.lock);
    g_mq.quit_posted = true;
    std::vector<WinHandle*> ths;
    ths.swap(g_created_threads);
    condvarWakeAll(&g_mq.cv);
    mutexUnlock(&g_mq.lock);

    for (WinHandle* h : ths) {
        if (h && h->kind == HandleKind::Thread && h->thread_started) {
            threadWaitForExit(&h->nx_thread);
            threadClose(&h->nx_thread);
            h->thread_started = false;
        }
    }
    fr3_switch_log("[FR3-WIN32] Joined %zu background game thread(s) cleanly", ths.size());
}

// --- Threads, Events, Mutexes ---
void* CreateThread(void*, uint32_t dwStackSize, uint32_t (*lpStartAddress)(void*),
                   void* lpParameter, uint32_t, uint32_t* lpThreadId) {
    size_t stack_sz = dwStackSize > (2 * 1024 * 1024) ? dwStackSize : (2 * 1024 * 1024);
    stack_sz = (stack_sz + 0xFFFu) & ~static_cast<size_t>(0xFFFu);
    void* stack_mem = aligned_alloc(0x1000, stack_sz);
    if (!stack_mem) return nullptr;

    auto* h = new WinHandle{};
    h->kind = HandleKind::Thread;
    h->stack_mem = stack_mem;
    auto* args = new ThreadLaunchArgs{ lpStartAddress, lpParameter };

    Result rc = threadCreate(&h->nx_thread, NxThreadTrampoline, args, stack_mem, stack_sz, 0x2C, -2);
    if (R_FAILED(rc)) {
        delete args;
        free(stack_mem);
        delete h;
        fr3_switch_log("[FR3-WIN32] CreateThread failed rc=0x%x", rc);
        return nullptr;
    }
    h->thread_started = true;
    mutexLock(&g_mq.lock);
    g_created_threads.push_back(h);
    mutexUnlock(&g_mq.lock);
    threadStart(&h->nx_thread);
    if (lpThreadId) *lpThreadId = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(h) & 0xFFFFFFFFu);
    return h;
}

void* CreateEventA(void*, int bManualReset, int bInitialState, const char*) {
    auto* h = new WinHandle{};
    h->kind = HandleKind::Event;
    mutexInit(&h->ev_mutex);
    condvarInit(&h->ev_cv);
    h->ev_manual_reset = (bManualReset != 0);
    h->ev_signaled = (bInitialState != 0);
    return h;
}

int SetEvent(void* hEvent) {
    auto* h = reinterpret_cast<WinHandle*>(hEvent);
    if (!h || h->kind != HandleKind::Event) return 0;
    mutexLock(&h->ev_mutex);
    h->ev_signaled = true;
    condvarWakeAll(&h->ev_cv);
    mutexUnlock(&h->ev_mutex);
    return 1;
}

uint32_t WaitForSingleObject(void* hHandle, uint32_t dwMilliseconds) {
    auto* h = reinterpret_cast<WinHandle*>(hHandle);
    if (!h) return 0xFFFFFFFFu;
    if (h->kind == HandleKind::Event) {
        mutexLock(&h->ev_mutex);
        if (!h->ev_signaled && dwMilliseconds > 0) {
            if (dwMilliseconds == 0xFFFFFFFFu) {
                while (!h->ev_signaled) condvarWait(&h->ev_cv, &h->ev_mutex);
            } else {
                condvarWaitTimeout(&h->ev_cv, &h->ev_mutex, static_cast<uint64_t>(dwMilliseconds) * 1000000ULL);
            }
        }
        bool ok = h->ev_signaled;
        if (ok && !h->ev_manual_reset) h->ev_signaled = false;
        mutexUnlock(&h->ev_mutex);
        return ok ? 0u : 0x00000102u; // WAIT_OBJECT_0 : WAIT_TIMEOUT
    }
    if (h->kind == HandleKind::Thread && h->thread_started) {
        threadWaitForExit(&h->nx_thread);
        return 0u;
    }
    return 0u;
}

void* OpenMutexA(uint32_t, int, const char* lpName) {
    if (!lpName) return nullptr;
    auto it = g_named_mutexes.find(lpName);
    return (it != g_named_mutexes.end()) ? it->second : nullptr;
}

void* CreateMutexA(void*, int, const char* lpName) {
    auto* h = new WinHandle{};
    h->kind = HandleKind::Mutex;
    if (lpName) g_named_mutexes[lpName] = h;
    return h;
}

uint32_t GetCurrentThreadId(void) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(threadGetSelf()) & 0xFFFFFFFFu);
}
void* GetCurrentThread(void) { return threadGetSelf(); }
int SetThreadPriority(void*, int) { return 1; }

// --- Memory & memstat.c replacement ---
struct MemoryStatusWin32 {
    uint32_t dwLength;
    uint32_t dwMemoryLoad;
    uint32_t dwTotalPhys;
    uint32_t dwAvailPhys;
    uint32_t dwTotalPageFile;
    uint32_t dwAvailPageFile;
    uint32_t dwTotalVirtual;
    uint32_t dwAvailVirtual;
};

void GlobalMemoryStatus(MemoryStatusWin32* lpBuffer) {
    if (!lpBuffer) return;
    lpBuffer->dwLength = sizeof(*lpBuffer);
    lpBuffer->dwMemoryLoad = 25;
    lpBuffer->dwTotalPhys = 0x70000000u;
    lpBuffer->dwAvailPhys = 0x50000000u;
    lpBuffer->dwTotalPageFile = 0x70000000u;
    lpBuffer->dwAvailPageFile = 0x50000000u;
    lpBuffer->dwTotalVirtual = 0x70000000u;
    lpBuffer->dwAvailVirtual = 0x50000000u;
}

void initialise_memory_status(void) {}

int IsBadReadPtr(const void* lp, uint32_t) { return lp == nullptr ? 1 : 0; }
int IsBadHugeWritePtr(void* lp, uint32_t) { return lp == nullptr ? 1 : 0; }

// --- Dynamic Library Loader ---
void* LoadLibraryA(const char* lpLibFileName) {
    fr3_switch_log("[FR3-WIN32] LoadLibraryA(%s)", lpLibFileName ? lpLibFileName : "NULL");
    return reinterpret_cast<void*>(0x20001000ULL);
}

int (*GetProcAddress(void*, const char* lpProcName))(void) {
    if (!lpProcName) return nullptr;
    if (strcmp(lpProcName, "Direct3DCreate9") == 0) {
        return reinterpret_cast<int (*)(void)>(&Direct3DCreate9);
    }
    if (strcmp(lpProcName, "DirectInput8Create") == 0) {
        return reinterpret_cast<int (*)(void)>(&DirectInput8Create);
    }
    if (strcmp(lpProcName, "DirectSoundCreate8") == 0) {
        return reinterpret_cast<int (*)(void)>(&DirectSoundCreate8);
    }
    // DirectDrawCreateEx / DirectDrawEnumerateExA: return non-null dummy so load_directx_libraries succeeds
    static int (*dummy_fn)(void) = []() -> int { return 0; };
    return dummy_fn;
}

int FreeLibrary(void*) { return 1; }

// --- COM / OLE / UTF-16 ---
int32_t CoInitialize(void*) { return 0; }
int32_t CoInitializeEx(void*, uint32_t) { return 0; }
void CoUninitialize(void) {}
void CoTaskMemFree(void*) {}
void VariantInit(VariantStub* v) { if (v) memset(v, 0, sizeof(*v)); }
int32_t VariantClear(VariantStub* v) { if (v) memset(v, 0, sizeof(*v)); return 0; }

int32_t CoCreateInstance(const Fr3Guid* rclsid, void*, uint32_t, const Fr3Guid*, void** ppv) {
    if (!ppv) return static_cast<int32_t>(0x80004003u);
    *ppv = nullptr;
    // CLSID_DxDiagProvider = 0xA65B8071
    if (rclsid && rclsid->Data1 == 0xA65B8071u) {
        *ppv = &g_dxdiag_prov;
        return 0;
    }
    // DirectShow FilterGraph / WMAsfReader / AviSplitter: gracefully return E_FAIL so wma.c & playmov.c skip cleanly!
    return static_cast<int32_t>(0x80004005u);
}

int WideCharToMultiByte(uint32_t, uint32_t, const uint16_t* w, int cchWideChar,
                        char* out, int cbMultiByte, const char*, int*) {
    if (!w) return 0;
    int len = 0;
    while ((cchWideChar < 0 || len < cchWideChar) && w[len] != 0) len++;
    if (cchWideChar < 0) len++; // include NUL
    if (!out || cbMultiByte == 0) return len;
    int n = (len < cbMultiByte) ? len : cbMultiByte;
    for (int i = 0; i < n; ++i) {
        uint16_t ch = w[i];
        out[i] = (ch < 128) ? static_cast<char>(ch) : '?';
    }
    if (n < cbMultiByte) out[n] = '\0';
    return n;
}

// --- Window / Message Loop (pumps Switch appletMainLoop + WM_TIMER for system_ticks!) ---
struct WndClassA {
    uint32_t style;
    WndProcFn lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    void* hInstance;
    void* hIcon;
    void* hCursor;
    void* hbrBackground;
    const char* lpszMenuName;
    const char* lpszClassName;
};

uint16_t RegisterClassA(const WndClassA* wc) {
    if (wc && wc->lpfnWndProc) g_mq.main_wndproc = wc->lpfnWndProc;
    return 1;
}
uint16_t RegisterClassExA(const void*) { return 1; }

void* CreateWindowExA(uint32_t, const char*, const char*, uint32_t, int, int, int, int,
                      void*, void*, void*, void*) {
    return g_mq.main_hwnd;
}

int ShowWindow(void*, int) { return 1; }
int SetForegroundWindow(void*) { return 1; }
int UpdateWindow(void*) { return 1; }
void* SetActiveWindow(void* w) { return w; }
void* GetDesktopWindow(void) { return g_mq.main_hwnd; }
void* SetCursor(void* c) { return c; }
void* LoadIconA(void*, const char*) { return reinterpret_cast<void*>(1); }
void* LoadCursorA(void*, const char*) { return reinterpret_cast<void*>(1); }
void* GetStockObject(int) { return reinterpret_cast<void*>(1); }
int GetClientRect(void*, int32_t* r) { if (r) { r[0]=0; r[1]=0; r[2]=1280; r[3]=720; } return 1; }
int GetWindowRect(void*, int32_t* r) { if (r) { r[0]=0; r[1]=0; r[2]=1280; r[3]=720; } return 1; }
int ClientToScreen(void*, int32_t*) { return 1; }
int CopyRect(int32_t* dst, const int32_t* src) { if (dst && src) memcpy(dst, src, 16); return 1; }
void* BeginPaint(void*, void* ps) { if (ps) memset(ps, 0, 64); return reinterpret_cast<void*>(1); }
int EndPaint(void*, const void*) { return 1; }
int SetWindowPos(void*, void*, int, int, int, int, uint32_t) { return 1; }
int GetWindowPlacement(void*, void* wp) { if (wp) memset(wp, 0, 44); return 1; }
int GetClassNameA(void*, char* b, int n) { if (b && n > 0) strncpy(b, "FR3", static_cast<size_t>(n - 1)); return 3; }

uint32_t SetTimer(void*, uint32_t nIDEvent, uint32_t uElapse, void*) {
    g_mq.timer_active = true;
    g_mq.timer_id = nIDEvent;
    g_mq.timer_period_ms = uElapse ? uElapse : 100;
    g_mq.last_timer_ms = MonotonicMs();
    return nIDEvent;
}
int KillTimer(void*, uint32_t) { g_mq.timer_active = false; return 1; }

int PostMessageA(void* hWnd, uint32_t Msg, uintptr_t wParam, intptr_t lParam) {
    mutexLock(&g_mq.lock);
    g_mq.queue.push_back(WinMsg{ hWnd ? hWnd : g_mq.main_hwnd, Msg, wParam, lParam, MonotonicMs(), 0, 0 });
    condvarWakeAll(&g_mq.cv);
    mutexUnlock(&g_mq.lock);
    return 1;
}

void PostQuitMessage(int nExitCode) {
    g_fr3_quitting.store(true, std::memory_order_release);
    mutexLock(&g_mq.lock);
    g_mq.quit_posted = true;
    g_mq.exit_code = nExitCode;
    g_mq.queue.push_back(WinMsg{ g_mq.main_hwnd, 0x0012u /* WM_QUIT */, static_cast<uintptr_t>(nExitCode), 0, MonotonicMs(), 0, 0 });
    condvarWakeAll(&g_mq.cv);
    mutexUnlock(&g_mq.lock);
}

intptr_t SendMessageA(void* hWnd, uint32_t Msg, uintptr_t wParam, intptr_t lParam) {
    if (g_mq.main_wndproc) {
        return g_mq.main_wndproc(hWnd ? hWnd : g_mq.main_hwnd, Msg, wParam, lParam);
    }
    return 0;
}

int GetMessageA(WinMsg* lpMsg, void*, uint32_t, uint32_t) {
    for (;;) {
        // Keep Switch applet lifecycle + controller polling alive on the main thread!
        if (!fr3_switch_runtime_poll()) {
            // Request clean game exit
            g_fr3_quitting.store(true, std::memory_order_release);
            if (g_mq.main_wndproc) {
                g_mq.main_wndproc(g_mq.main_hwnd, 0x0010u /* WM_CLOSE */, 0, 0);
            }
            if (lpMsg) {
                memset(lpMsg, 0, sizeof(*lpMsg));
                lpMsg->message = 0x0012u;
            }
            return 0;
        }
        fr3_input_poll_switch();

        // Synthesize 100ms WM_TIMER for systicks.c (updates system_ticks)
        if (g_mq.timer_active) {
            uint32_t now = MonotonicMs();
            if (now - g_mq.last_timer_ms >= g_mq.timer_period_ms) {
                g_mq.last_timer_ms = now;
                if (lpMsg) {
                    memset(lpMsg, 0, sizeof(*lpMsg));
                    lpMsg->hwnd = g_mq.main_hwnd;
                    lpMsg->message = 0x0113u; // WM_TIMER
                    lpMsg->wParam = g_mq.timer_id;
                    lpMsg->time = now;
                }
                return 1;
            }
        }

        mutexLock(&g_mq.lock);
        if (!g_mq.queue.empty()) {
            WinMsg m = g_mq.queue.front();
            g_mq.queue.erase(g_mq.queue.begin());
            mutexUnlock(&g_mq.lock);
            if (lpMsg) *lpMsg = m;
            return (m.message == 0x0012u) ? 0 : 1;
        }
        // Sleep up to 8ms (125 Hz) waiting for a message or next Switch applet/input poll tick
        condvarWaitTimeout(&g_mq.cv, &g_mq.lock, 8000000ULL);
        mutexUnlock(&g_mq.lock);
    }
}

int TranslateMessage(const WinMsg*) { return 1; }
intptr_t DispatchMessageA(const WinMsg* lpMsg) {
    if (lpMsg && g_mq.main_wndproc) {
        return g_mq.main_wndproc(lpMsg->hwnd, lpMsg->message, lpMsg->wParam, lpMsg->lParam);
    }
    return 0;
}
intptr_t DefWindowProcA(void*, uint32_t, uintptr_t, intptr_t) { return 0; }

int MessageBoxA(void*, const char* lpText, const char* lpCaption, uint32_t) {
    fr3_switch_log("[FR3-MSGBOX] %s: %s", lpCaption ? lpCaption : "", lpText ? lpText : "");
    return 1; // IDOK
}

uint32_t FormatMessageA(uint32_t, const void*, uint32_t msgId, uint32_t, char* buf, uint32_t sz, void*) {
    if (buf && sz > 0) {
        return static_cast<uint32_t>(snprintf(buf, sz, "Error 0x%08x", msgId));
    }
    return 0;
}

void* SetUnhandledExceptionFilter(void*) { return nullptr; }

// --- Dev Tool / Menu / Dialog / MCI / Version Stubs ---
void* CreateMenu(void) { return reinterpret_cast<void*>(1); }
void* CreatePopupMenu(void) { return reinterpret_cast<void*>(1); }
int AppendMenuA(void*, uint32_t, uintptr_t, const char*) { return 1; }
int SetMenu(void*, void*) { return 1; }
void* CreateFontIndirectA(const void*) { return reinterpret_cast<void*>(1); }
intptr_t DialogBoxParamA(void*, const char*, void*, void*, intptr_t) { return 2; /* IDCANCEL */ }
intptr_t SendDlgItemMessageA(void*, int, uint32_t, uintptr_t, intptr_t) { return 0; }
int GetOpenFileNameA(void*) { return 0; }
int GetSaveFileNameA(void*) { return 0; }
int GetScrollInfo(void*, int, void*) { return 0; }
int SetScrollInfo(void*, int, const void*, int) { return 0; }
int SetScrollRange(void*, int, int, int, int) { return 1; }
uint32_t mciSendCommandA(uint32_t, uint32_t, uintptr_t, uintptr_t) { return 0; }
uint32_t GetFileVersionInfoSizeA(const char*, uint32_t*) { return 0; }
int GetFileVersionInfoA(const char*, uint32_t, uint32_t, void*) { return 0; }
int VerQueryValueA(const void*, const char*, void**, uint32_t*) { return 0; }

// --- Winsock2 Clean Offline Stubs ---
int WSAStartup(uint16_t, void* wsa) { if (wsa) memset(wsa, 0, 400); return 0; }
int WSACleanup(void) { return 0; }
int WSAGetLastError(void) { return 10051; /* WSAENETUNREACH */ }
intptr_t socket(int, int, int) { return -1; }
intptr_t WSASocketA(int, int, int, void*, uint32_t, uint32_t) { return -1; }
int closesocket(intptr_t) { return 0; }
int bind(intptr_t, const void*, int) { return -1; }
int connect(intptr_t, const void*, int) { return -1; }
int send(intptr_t, const char*, int, int) { return -1; }
int recv(intptr_t, char*, int, int) { return -1; }
int sendto(intptr_t, const char*, int, int, const void*, int) { return -1; }
int recvfrom(intptr_t, char*, int, int, void*, int*) { return -1; }
int select(int, void*, void*, void*, const void*) { return 0; }
int __WSAFDIsSet(intptr_t, void*) { return 0; }
int shutdown(intptr_t, int) { return 0; }
int ioctlsocket(intptr_t, int32_t, uint32_t*) { return -1; }
int WSAIoctl(intptr_t, uint32_t, void*, uint32_t, void*, uint32_t, uint32_t*, void*, void*) { return -1; }
int gethostname(char* name, int namelen) {
    if (name && namelen > 0) strncpy(name, "switch", static_cast<size_t>(namelen - 1));
    return 0;
}
void* gethostbyname(const char*) { return nullptr; }
uint32_t inet_addr(const char*) { return 0xFFFFFFFFu; }
char* inet_ntoa(uint32_t) { static char buf[] = "0.0.0.0"; return buf; }

}  // extern "C"
