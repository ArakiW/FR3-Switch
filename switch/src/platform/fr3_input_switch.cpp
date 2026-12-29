// Nintendo Switch libnx Pad + DirectInput8 COM backend for FR3-SWITCH.
// Supports Handheld, Pro Controller, Joy-Con Dual, and GameCube analog triggers!
// Clean conflict-free mapping between UI navigation and in-race driving:
//   Menus: D-Pad / Left Stick -> Arrow keys, A -> JoyBtn0 (UI Select), B -> JoyBtn1 (UI Back)
//   Race:  ZR (or GC R-Trig) -> Accelerate (DIK_UP + Joy Y+), ZL -> Brake (DIK_DOWN + Joy Y-),
//          Left Stick X / D-Pad L/R -> Steer (analog Joy X + DIK_LEFT/RIGHT),
//          Y / A -> Handbrake, X -> Boost, R -> Gear Up, L -> Gear Down,
//          Minus -> Camera View, B -> Look Behind, Plus -> Pause (DIK_P).

#include <switch.h>
#include "fr3_switch_cfg.h"
#include "fr3_switch_overlay.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

extern "C" {
void fr3_switch_log(const char* fmt, ...);
void PostQuitMessage(int nExitCode);
extern void* gameflow;
int func_49c650(void); /* GAMEFLOW_STAGE_RACE == 15, GAMEFLOW_STAGE_UI == 24 (menus & pause) */
int func_49c660(void); /* RACE_STATE_TYPE_RUNNING == 3, RACE_STATE_TYPE_WAITING_TO_START == 6 */
}

namespace {

// DirectInput DIK scan codes used by FR3 controls.c
constexpr uint8_t kDIK_ESCAPE   = 0x01;
constexpr uint8_t kDIK_BACK     = 0x0e;
constexpr uint8_t kDIK_P        = 0x19;
constexpr uint8_t kDIK_RETURN   = 0x1c;
constexpr uint8_t kDIK_COMMA    = 0x33;
constexpr uint8_t kDIK_PERIOD   = 0x34;
constexpr uint8_t kDIK_SPACE    = 0x39;
constexpr uint8_t kDIK_RCONTROL = 0x9d;
constexpr uint8_t kDIK_UP       = 0xc8;
constexpr uint8_t kDIK_LEFT     = 0xcb;
constexpr uint8_t kDIK_RIGHT    = 0xcd;
constexpr uint8_t kDIK_DOWN     = 0xd0;

struct SwitchInputState {
    bool initialized = false;
    PadState pad{};
    RMutex pad_lock{};
    RMutex lock{};
    uint8_t keys[256]{};
    // DIJOYSTATE2 binary layout matching include/joystick.h
    int32_t joy_lx = 32768;
    int32_t joy_ly = 32768;
    int32_t joy_lz = 32768;
    uint32_t joy_pov[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
    uint8_t joy_buttons[128]{};

    // 6-Axis IMU Steering Wheel (Handheld, Pro Controller, Joy-Con Dual / Single)
    bool gyro_ready = false;
    bool has_handheld = false;
    bool has_fullkey = false;
    bool has_joydual = false;
    bool has_joyleft = false;
    bool has_joyright = false;
    HidSixAxisSensorHandle h_handheld{};
    HidSixAxisSensorHandle h_fullkey{};
    HidSixAxisSensorHandle h_joydual[2]{};
    HidSixAxisSensorHandle h_joyleft{};
    HidSixAxisSensorHandle h_joyright{};
    float gyro_filtered = 0.0f;

    // Cross-thread steering & throttle/brake telemetry consumed by model.c & overlay
    std::atomic<float> analog_steer{0.0f};
    std::atomic<int>   dpad_steering{0};
    std::atomic<float> analog_accel{0.0f};
    std::atomic<float> analog_brake{0.0f};
    std::atomic<float> gyro_angle_deg{0.0f};
    std::atomic<int>   gyro_connected{0};
};

SwitchInputState g_in;

void InitSixAxisHandle(HidSixAxisSensorHandle* out, s32 count, HidNpadIdType id, HidNpadStyleTag style, bool& ok_flag) {
    if (R_SUCCEEDED(hidGetSixAxisSensorHandles(out, count, id, style))) {
        bool started_any = false;
        for (s32 i = 0; i < count; ++i) {
            if (R_SUCCEEDED(hidStartSixAxisSensor(out[i]))) {
                hidEnableSixAxisSensorFusion(out[i], true);
                hidSetGyroscopeZeroDriftMode(out[i], HidGyroscopeZeroDriftMode_Standard);
                started_any = true;
            }
        }
        ok_flag = started_any;
    }
}

bool ReadSixAxisAccelForStyle(u32 style_set, float& out_ax, float& out_ay, float& out_az) {
    auto read_one = [](HidSixAxisSensorHandle h, float& ax, float& ay, float& az) -> bool {
        HidSixAxisSensorState st{};
        if (hidGetSixAxisSensorStates(h, &st, 1) == 0) return false;
        if ((st.attributes & HidSixAxisSensorAttribute_IsConnected) == 0) return false;
        const float mag2 = st.acceleration.x * st.acceleration.x +
                           st.acceleration.y * st.acceleration.y +
                           st.acceleration.z * st.acceleration.z;
        // Sanity bounds: gravity is ~1.0 G (reject uninitialized 0-vector on emulators)
        if (mag2 < 0.08f || mag2 > 16.0f) return false;
        ax = st.acceleration.x;
        ay = st.acceleration.y;
        az = st.acceleration.z;
        return true;
    };

    if ((style_set & HidNpadStyleTag_NpadHandheld) && g_in.has_handheld) {
        if (read_one(g_in.h_handheld, out_ax, out_ay, out_az)) return true;
    }
    if ((style_set & HidNpadStyleTag_NpadFullKey) && g_in.has_fullkey) {
        if (read_one(g_in.h_fullkey, out_ax, out_ay, out_az)) return true;
    }
    if ((style_set & HidNpadStyleTag_NpadJoyDual) && g_in.has_joydual) {
        float ax0 = 0, ay0 = 0, az0 = 0, ax1 = 0, ay1 = 0, az1 = 0;
        bool ok0 = read_one(g_in.h_joydual[0], ax0, ay0, az0);
        bool ok1 = read_one(g_in.h_joydual[1], ax1, ay1, az1);
        if (ok0 && ok1) {
            out_ax = 0.5f * (ax0 + ax1);
            out_ay = 0.5f * (ay0 + ay1);
            out_az = 0.5f * (az0 + az1);
            return true;
        }
        if (ok0) { out_ax = ax0; out_ay = ay0; out_az = az0; return true; }
        if (ok1) { out_ax = ax1; out_ay = ay1; out_az = az1; return true; }
    }
    if ((style_set & HidNpadStyleTag_NpadJoyLeft) && g_in.has_joyleft) {
        if (read_one(g_in.h_joyleft, out_ax, out_ay, out_az)) return true;
    }
    if ((style_set & HidNpadStyleTag_NpadJoyRight) && g_in.has_joyright) {
        if (read_one(g_in.h_joyright, out_ax, out_ay, out_az)) return true;
    }
    return false;
}

// COM interfaces matching include/dinput.h & include/joystick.h
enum class DeviceKind { Keyboard, Mouse, Joystick };

struct Fr3DIDevice;
struct Fr3DIDeviceVtbl {
    int32_t (*QueryInterface)(Fr3DIDevice*, const void*, void**);
    uint32_t (*AddRef)(Fr3DIDevice*);
    uint32_t (*Release)(Fr3DIDevice*);
    int32_t (*GetCapabilities)(Fr3DIDevice*, void*);
    int32_t (*EnumObjects)(Fr3DIDevice*, void*, void*, uint32_t);
    int32_t (*GetProperty)(Fr3DIDevice*, const void*, void*);
    int32_t (*SetProperty)(Fr3DIDevice*, const void*, const void*);
    int32_t (*Acquire)(Fr3DIDevice*);
    int32_t (*Unacquire)(Fr3DIDevice*);
    int32_t (*GetDeviceState)(Fr3DIDevice*, uint32_t, void*);
    int32_t (*GetDeviceData)(Fr3DIDevice*, uint32_t, void*, uint32_t*, uint32_t);
    int32_t (*SetDataFormat)(Fr3DIDevice*, const void*);
    int32_t (*SetEventNotification)(Fr3DIDevice*, void*);
    int32_t (*SetCooperativeLevel)(Fr3DIDevice*, void*, uint32_t);
    int32_t (*GetObjectInfo)(Fr3DIDevice*, void*, uint32_t, uint32_t);
    int32_t (*GetDeviceInfo)(Fr3DIDevice*, void*);
    int32_t (*RunControlPanel)(Fr3DIDevice*, void*, uint32_t);
    int32_t (*Initialize)(Fr3DIDevice*, void*, uint32_t, const void*);
    int32_t (*CreateEffect)(Fr3DIDevice*, const void*, const void*, void**, void*);
    int32_t (*EnumEffects)(Fr3DIDevice*, void*, void*, uint32_t);
    int32_t (*GetEffectInfo)(Fr3DIDevice*, void*, const void*);
    int32_t (*GetForceFeedbackState)(Fr3DIDevice*, uint32_t*);
    int32_t (*SendForceFeedbackCommand)(Fr3DIDevice*, uint32_t);
    int32_t (*EnumCreatedEffectObjects)(Fr3DIDevice*, void*, void*, uint32_t);
    int32_t (*Escape)(Fr3DIDevice*, void*);
    int32_t (*Poll)(Fr3DIDevice*);
};

struct Fr3DIDevice {
    const Fr3DIDeviceVtbl* lpVtbl;
    std::atomic<uint32_t> refcount{1};
    DeviceKind kind = DeviceKind::Keyboard;
};

struct Fr3DI8;
struct Fr3DI8Vtbl {
    int32_t (*QueryInterface)(Fr3DI8*, const void*, void**);
    uint32_t (*AddRef)(Fr3DI8*);
    uint32_t (*Release)(Fr3DI8*);
    int32_t (*CreateDevice)(Fr3DI8*, const void*, Fr3DIDevice**, void*);
    int32_t (*EnumDevices)(Fr3DI8*, uint32_t, void*, void*, uint32_t);
};
struct Fr3DI8 {
    const Fr3DI8Vtbl* lpVtbl;
    std::atomic<uint32_t> refcount{1};
};

// DirectInput structs matching include/joystick.h
struct Fr3Guid {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
};

struct Fr3DIDevCaps {
    uint32_t dwSize;
    uint32_t dwFlags;
    uint32_t dwDevType;
    uint32_t dwAxes;
    uint32_t dwButtons;
    uint32_t dwPOVs;
    uint32_t dwFFSamplePeriod;
    uint32_t dwFFMinTimeResolution;
    uint32_t dwFirmwareRevision;
    uint32_t dwHardwareRevision;
    uint32_t dwFFDriverVersion;
};

struct Fr3DIDeviceInstance {
    uint32_t dwSize;
    Fr3Guid guidInstance;
    Fr3Guid guidProduct;
    uint32_t dwDevType;
    char tszInstanceName[260];
    char tszProductName[260];
    Fr3Guid guidFFDriver;
    uint16_t wUsagePage;
    uint16_t wUsage;
};

struct Fr3DIDeviceObjectInstance {
    uint32_t dwSize;
    Fr3Guid guidType;
    uint32_t dwOfs;
};

struct Fr3DIPropHeader {
    uint32_t dwSize;
    uint32_t dwHeaderSize;
    uint32_t dwObj;
    uint32_t dwHow;
};

struct Fr3DIPropRange {
    Fr3DIPropHeader diph;
    int32_t lMin;
    int32_t lMax;
};

struct Fr3DIJoyState2 {
    int32_t lX, lY, lZ, lRx, lRy, lRz;
    int32_t rglSlider[2];
    uint32_t rgdwPOV[4];
    uint8_t rgbButtons[128];
    int32_t velocity[8];
    int32_t acceleration[8];
    int32_t force[8];
};

constexpr Fr3Guid kSwitchPadGuid = {
    0x53574954u, 0x4348u, 0x5041u, {0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01}
};

extern const Fr3DIDeviceVtbl g_didev_vtbl;

int32_t DIDev_QI(Fr3DIDevice* s, const void*, void** o) { s->refcount.fetch_add(1); *o = s; return 0; }
uint32_t DIDev_AddRef(Fr3DIDevice* s) { return s->refcount.fetch_add(1) + 1; }
uint32_t DIDev_Release(Fr3DIDevice* s) {
    uint32_t r = s->refcount.fetch_sub(1) - 1;
    if (r == 0) delete s;
    return r;
}
int32_t DIDev_GetCaps(Fr3DIDevice* s, void* raw) {
    if (!raw) return static_cast<int32_t>(0x80070057u);
    auto* c = reinterpret_cast<Fr3DIDevCaps*>(raw);
    c->dwFlags = 0;
    if (s->kind == DeviceKind::Joystick) {
        c->dwDevType = 0x14; // DI8DEVTYPE_JOYSTICK
        c->dwAxes = 3;
        c->dwButtons = 12;
        c->dwPOVs = 1;
    } else if (s->kind == DeviceKind::Keyboard) {
        c->dwDevType = 0x13;
        c->dwButtons = 128;
    } else {
        c->dwDevType = 0x12;
        c->dwAxes = 2;
        c->dwButtons = 2;
    }
    return 0;
}
int32_t DIDev_EnumObjects(Fr3DIDevice* s, void* cb_ptr, void* ref, uint32_t) {
    if (s->kind != DeviceKind::Joystick || !cb_ptr) return 0;
    auto cb = reinterpret_cast<int (*)(const Fr3DIDeviceObjectInstance*, void*)>(cb_ptr);
    const uint32_t offsets[3] = { 0, 4, 8 }; // lX, lY, lZ
    for (uint32_t ofs : offsets) {
        Fr3DIDeviceObjectInstance obj{};
        obj.dwSize = sizeof(obj);
        obj.dwOfs = ofs;
        if (!cb(&obj, ref)) break;
    }
    return 0;
}
int32_t DIDev_GetProperty(Fr3DIDevice*, const void* prop, void* hdr) {
    if (prop == reinterpret_cast<const void*>(4) && hdr) { // DIPROP_RANGE
        auto* r = reinterpret_cast<Fr3DIPropRange*>(hdr);
        r->lMin = 0;
        r->lMax = 0xFFFF;
    }
    return 0;
}
int32_t DIDev_SetProperty(Fr3DIDevice*, const void*, const void*) { return 0; }
int32_t DIDev_Acquire(Fr3DIDevice*) { return 0; }
int32_t DIDev_Unacquire(Fr3DIDevice*) { return 0; }

int32_t DIDev_GetDeviceState(Fr3DIDevice* s, uint32_t size, void* data) {
    if (!data) return static_cast<int32_t>(0x80070057u);
    rmutexLock(&g_in.lock);
    if (s->kind == DeviceKind::Keyboard) {
        uint32_t n = size < 256 ? size : 256;
        memcpy(data, g_in.keys, n);
    } else if (s->kind == DeviceKind::Joystick && size >= sizeof(Fr3DIJoyState2)) {
        auto* js = reinterpret_cast<Fr3DIJoyState2*>(data);
        memset(js, 0, sizeof(*js));
        js->lX = g_in.joy_lx;
        js->lY = g_in.joy_ly;
        js->lZ = g_in.joy_lz;
        js->lRx = 32768;
        js->lRy = 32768;
        js->lRz = 32768;
        memcpy(js->rgdwPOV, g_in.joy_pov, sizeof(js->rgdwPOV));
        memcpy(js->rgbButtons, g_in.joy_buttons, sizeof(js->rgbButtons));
    } else {
        memset(data, 0, size);
    }
    rmutexUnlock(&g_in.lock);
    return 0;
}
int32_t DIDev_GetDeviceData(Fr3DIDevice*, uint32_t, void*, uint32_t* count, uint32_t) {
    if (count) *count = 0;
    return 0;
}
int32_t DIDev_SetDataFormat(Fr3DIDevice*, const void*) { return 0; }
int32_t DIDev_SetEventNotification(Fr3DIDevice*, void*) { return 0; }
int32_t DIDev_SetCooperativeLevel(Fr3DIDevice*, void*, uint32_t) { return 0; }
int32_t DIDev_GetObjectInfo(Fr3DIDevice*, void*, uint32_t, uint32_t) { return 0; }
int32_t DIDev_GetDeviceInfo(Fr3DIDevice* s, void* raw) {
    if (raw) {
        auto* inst = reinterpret_cast<Fr3DIDeviceInstance*>(raw);
        inst->dwSize = sizeof(*inst);
        inst->guidInstance = kSwitchPadGuid;
        inst->guidProduct = kSwitchPadGuid;
        inst->dwDevType = (s->kind == DeviceKind::Joystick) ? 0x14u : 0x13u;
        strncpy(inst->tszInstanceName, "Nintendo Switch Controller", sizeof(inst->tszInstanceName) - 1);
        strncpy(inst->tszProductName, "Nintendo Switch Controller", sizeof(inst->tszProductName) - 1);
    }
    return 0;
}
int32_t DIDev_RunControlPanel(Fr3DIDevice*, void*, uint32_t) { return 0; }
int32_t DIDev_Initialize(Fr3DIDevice*, void*, uint32_t, const void*) { return 0; }
int32_t DIDev_CreateEffect(Fr3DIDevice*, const void*, const void*, void** o, void*) { if (o) *o = nullptr; return static_cast<int32_t>(0x80004001u); }
int32_t DIDev_EnumEffects(Fr3DIDevice*, void*, void*, uint32_t) { return 0; }
int32_t DIDev_GetEffectInfo(Fr3DIDevice*, void*, const void*) { return 0; }
int32_t DIDev_GetForceFeedbackState(Fr3DIDevice*, uint32_t* s) { if (s) *s = 0; return 0; }
int32_t DIDev_SendForceFeedbackCommand(Fr3DIDevice*, uint32_t) { return 0; }
int32_t DIDev_EnumCreatedEffectObjects(Fr3DIDevice*, void*, void*, uint32_t) { return 0; }
int32_t DIDev_Escape(Fr3DIDevice*, void*) { return 0; }
int32_t DIDev_Poll(Fr3DIDevice*) { return 0; }

const Fr3DIDeviceVtbl g_didev_vtbl = {
    DIDev_QI, DIDev_AddRef, DIDev_Release,
    DIDev_GetCaps, DIDev_EnumObjects, DIDev_GetProperty, DIDev_SetProperty,
    DIDev_Acquire, DIDev_Unacquire, DIDev_GetDeviceState, DIDev_GetDeviceData,
    DIDev_SetDataFormat, DIDev_SetEventNotification, DIDev_SetCooperativeLevel,
    DIDev_GetObjectInfo, DIDev_GetDeviceInfo, DIDev_RunControlPanel, DIDev_Initialize,
    DIDev_CreateEffect, DIDev_EnumEffects, DIDev_GetEffectInfo, DIDev_GetForceFeedbackState,
    DIDev_SendForceFeedbackCommand, DIDev_EnumCreatedEffectObjects, DIDev_Escape, DIDev_Poll
};

int32_t DI8_QI(Fr3DI8* s, const void*, void** o) { s->refcount.fetch_add(1); *o = s; return 0; }
uint32_t DI8_AddRef(Fr3DI8* s) { return s->refcount.fetch_add(1) + 1; }
uint32_t DI8_Release(Fr3DI8* s) {
    uint32_t r = s->refcount.fetch_sub(1) - 1;
    if (r == 0) delete s;
    return r;
}
int32_t DI8_CreateDevice(Fr3DI8*, const void* raw_guid, Fr3DIDevice** out_dev, void*) {
    if (!out_dev) return static_cast<int32_t>(0x80070057u);
    auto* d = new Fr3DIDevice{};
    d->lpVtbl = &g_didev_vtbl;
    const auto* g = reinterpret_cast<const Fr3Guid*>(raw_guid);
    if (g && g->Data1 == 0x6F1D2B61u) {
        d->kind = DeviceKind::Keyboard;
    } else if (g && g->Data1 == 0x6F1D2B60u) {
        d->kind = DeviceKind::Mouse;
    } else {
        d->kind = DeviceKind::Joystick;
    }
    *out_dev = d;
    return 0;
}
int32_t DI8_EnumDevices(Fr3DI8*, uint32_t dev_type, void* cb_ptr, void* ref, uint32_t) {
    if (dev_type == 4 && cb_ptr) { // DI8DEVCLASS_GAMECTRL
        auto cb = reinterpret_cast<int (*)(const Fr3DIDeviceInstance*, void*)>(cb_ptr);
        Fr3DIDeviceInstance inst{};
        inst.dwSize = sizeof(inst);
        inst.guidInstance = kSwitchPadGuid;
        inst.guidProduct = kSwitchPadGuid;
        inst.dwDevType = 0x14u;
        strncpy(inst.tszInstanceName, "Nintendo Switch Controller", sizeof(inst.tszInstanceName) - 1);
        strncpy(inst.tszProductName, "Nintendo Switch Controller", sizeof(inst.tszProductName) - 1);
        cb(&inst, ref);
    }
    return 0;
}

const Fr3DI8Vtbl g_di8_vtbl = {
    DI8_QI, DI8_AddRef, DI8_Release,
    DI8_CreateDevice, DI8_EnumDevices
};

}  // namespace

extern "C" {

void fr3_input_init_switch(void) {
    if (g_in.initialized) return;
    rmutexInit(&g_in.pad_lock);
    rmutexInit(&g_in.lock);
    // CRITICAL: Include HidNpadStyleTag_NpadGc for GameCube analog triggers!
    padConfigureInput(1, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadGc);
    padInitializeDefault(&g_in.pad);

    // Initialize native Nintendo Switch 6-Axis IMU handles for Steering Wheel mode
    InitSixAxisHandle(&g_in.h_handheld, 1, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld, g_in.has_handheld);
    InitSixAxisHandle(&g_in.h_fullkey,  1, HidNpadIdType_No1,      HidNpadStyleTag_NpadFullKey,  g_in.has_fullkey);
    InitSixAxisHandle(g_in.h_joydual,   2, HidNpadIdType_No1,      HidNpadStyleTag_NpadJoyDual,  g_in.has_joydual);
    InitSixAxisHandle(&g_in.h_joyleft,  1, HidNpadIdType_No1,      HidNpadStyleTag_NpadJoyLeft,  g_in.has_joyleft);
    InitSixAxisHandle(&g_in.h_joyright, 1, HidNpadIdType_No1,      HidNpadStyleTag_NpadJoyRight, g_in.has_joyright);
    g_in.gyro_ready = (g_in.has_handheld || g_in.has_fullkey || g_in.has_joydual || g_in.has_joyleft || g_in.has_joyright);
    fr3_switch_log("[FR3-INPUT] Pad + 6-Axis Gyro ready (handheld=%d pro=%d dual=%d jl=%d jr=%d)",
                   g_in.has_handheld ? 1 : 0, g_in.has_fullkey ? 1 : 0, g_in.has_joydual ? 1 : 0,
                   g_in.has_joyleft ? 1 : 0, g_in.has_joyright ? 1 : 0);
    g_in.initialized = true;
}

float fr3_input_get_analog_steer(void) {
    return g_in.analog_steer.load(std::memory_order_acquire);
}

int fr3_input_is_dpad_steering(void) {
    return g_in.dpad_steering.load(std::memory_order_acquire);
}

float fr3_input_get_analog_accel(void) {
    return g_in.analog_accel.load(std::memory_order_acquire);
}

float fr3_input_get_analog_brake(void) {
    return g_in.analog_brake.load(std::memory_order_acquire);
}

float fr3_input_get_gyro_deg(void) {
    return g_in.gyro_angle_deg.load(std::memory_order_acquire);
}

int fr3_input_is_gyro_connected(void) {
    return g_in.gyro_connected.load(std::memory_order_acquire);
}

void fr3_input_poll_switch(void) {
    if (!g_in.initialized) fr3_input_init_switch();
    rmutexLock(&g_in.pad_lock);
    padUpdate(&g_in.pad);

    u64 k = padGetButtons(&g_in.pad);
    HidAnalogStickState lstick = padGetStickPos(&g_in.pad, 0);
    HidAnalogStickState rstick = padGetStickPos(&g_in.pad, 1);
    const u32 style_set = padGetStyleSet(&g_in.pad);
    const float gc_l_raw = (style_set & HidNpadStyleTag_NpadGc)
        ? (static_cast<float>(padGetGcTriggerPos(&g_in.pad, 0)) / 32767.0f) : 0.0f;
    const float gc_r_raw = (style_set & HidNpadStyleTag_NpadGc)
        ? (static_cast<float>(padGetGcTriggerPos(&g_in.pad, 1)) / 32767.0f) : 0.0f;

    // Sample active 6-Axis IMU accelerometer for steering-wheel roll tilt
    float acc_x = 0.0f, acc_y = 0.0f, acc_z = -1.0f;
    const bool imu_ok = g_in.gyro_ready && ReadSixAxisAccelForStyle(style_set, acc_x, acc_y, acc_z);
    rmutexUnlock(&g_in.pad_lock);

    g_in.gyro_connected.store(imu_ok ? 1 : 0, std::memory_order_release);

    // Emergency clean exit combo: L + R + Plus + Minus
    if ((k & (HidNpadButton_L | HidNpadButton_R | HidNpadButton_Plus | HidNpadButton_Minus)) ==
        (HidNpadButton_L | HidNpadButton_R | HidNpadButton_Plus | HidNpadButton_Minus)) {
        fr3_switch_log("[FR3-INPUT] L+R+Plus+Minus clean exit triggered");
        PostQuitMessage(0);
    }

    // Intercept pad for the Switch interactive submenu (L+R+Minus / L+R+X / L+R+Y)
    if (fr3_overlay_handle_pad(k, lstick.x, lstick.y)) {
        g_in.gyro_filtered = 0.0f;
        g_in.analog_steer.store(0.0f, std::memory_order_release);
        g_in.dpad_steering.store(0, std::memory_order_release);
        g_in.analog_accel.store(0.0f, std::memory_order_release);
        g_in.analog_brake.store(0.0f, std::memory_order_release);
        rmutexLock(&g_in.lock);
        memset(g_in.keys, 0, sizeof(g_in.keys));
        g_in.joy_lx = 32768;
        g_in.joy_ly = 32768;
        g_in.joy_lz = 32768;
        g_in.joy_pov[0] = 0xFFFFFFFFu;
        memset(g_in.joy_buttons, 0, sizeof(g_in.joy_buttons));
        rmutexUnlock(&g_in.lock);
        return;
    }

    // Smooth analog stick deadzone [0.10 .. 0.98] -> [-1.0 .. +1.0]
    float lx_raw = static_cast<float>(lstick.x) / 32767.0f;
    float ly_raw = static_cast<float>(lstick.y) / 32767.0f;
    float lx = 0.0f;
    if (std::fabs(lx_raw) > 0.10f) {
        float mag = std::min(1.0f, (std::fabs(lx_raw) - 0.10f) / 0.88f);
        lx = (lx_raw >= 0.0f) ? mag : -mag;
    }
    float ly = (std::fabs(ly_raw) >= 0.12f) ? ly_raw : 0.0f;

    // Smooth analog right stick Y deadzone [0.12 .. 0.96] -> throttle (up) / brake (down)
    float ry_raw = static_cast<float>(rstick.y) / 32767.0f;
    float rstick_accel = 0.0f;
    float rstick_brake = 0.0f;
    if (ry_raw > 0.12f) {
        rstick_accel = std::min(1.0f, (ry_raw - 0.12f) / 0.84f);
    } else if (ry_raw < -0.12f) {
        rstick_brake = std::min(1.0f, (-ry_raw - 0.12f) / 0.84f);
    }

    // Analog throttle/brake from Right Stick Y, ZR/ZL, or GameCube analog triggers
    float accel = (k & HidNpadButton_ZR) ? 1.0f : 0.0f;
    float brake = (k & HidNpadButton_ZL) ? 1.0f : 0.0f;
    if (gc_r_raw > 0.08f) accel = std::max(accel, gc_r_raw);
    if (gc_l_raw > 0.08f) brake = std::max(brake, gc_l_raw);
    if (rstick_accel > 0.0f) accel = std::max(accel, rstick_accel);
    if (rstick_brake > 0.0f) brake = std::max(brake, rstick_brake);

    // Exact active-driving check: stage == GAMEFLOW_STAGE_RACE (15) AND race_state == RUNNING (3) or WAITING_TO_START (6).
    // Paused race transitions stage -> GAMEFLOW_STAGE_UI (24), cleanly restoring menu A/B navigation!
    const int gf_stage = (gameflow != nullptr) ? func_49c650() : 0;
    const int race_st  = (gameflow != nullptr) ? func_49c660() : 4;
    const bool in_race = (gf_stage == 15) && (race_st == 3 || race_st == 6);
    g_in.analog_accel.store(in_race ? accel : 0.0f, std::memory_order_release);
    g_in.analog_brake.store(in_race ? brake : 0.0f, std::memory_order_release);

    // Compute pitch-invariant steering-wheel roll angle from Switch 6-Axis IMU
    // Standard Switch HID frame: +X = Right, +Y = Top, +Z = Out of screen, flat gravity = (0, 0, -1).
    // Turning wheel clockwise (RIGHT) drops +X toward gravity -> acc_x > 0 -> positive steer!
    float gyro_steer = 0.0f;
    if (imu_ok) {
        const float planar = std::sqrt(acc_y * acc_y + acc_z * acc_z);
        const float roll_rad = std::atan2(acc_x, (planar > 0.05f) ? planar : 0.05f);
        const float roll_deg = roll_rad * (180.0f / 3.14159265f);
        g_in.gyro_angle_deg.store(roll_deg, std::memory_order_release);

        if (in_race && fr3_cfg_gyro_enabled()) {
            constexpr float kDeadzoneDeg = 3.5f;
            const float sens = std::max(0.5f, std::min(2.0f, fr3_cfg_gyro_sensitivity()));
            const float full_lock_deg = std::max(16.0f, 38.0f / sens);
            float target = 0.0f;
            const float adeg = std::fabs(roll_deg);
            if (adeg > kDeadzoneDeg) {
                float t = std::min(1.0f, (adeg - kDeadzoneDeg) / (full_lock_deg - kDeadzoneDeg));
                // Smooth progressive steering curve (high precision near straight, full lock cleanly reachable)
                t = 0.72f * t + 0.28f * t * t;
                target = (roll_deg >= 0.0f) ? t : -t;
            }
            // Fast low-pass smoothing (~25 ms settling at 125 Hz poll) removes micro-jitter
            g_in.gyro_filtered += (target - g_in.gyro_filtered) * 0.32f;
            if (std::fabs(g_in.gyro_filtered) < 0.005f) g_in.gyro_filtered = 0.0f;
            gyro_steer = g_in.gyro_filtered;
        } else {
            g_in.gyro_filtered = 0.0f;
        }
    } else {
        g_in.gyro_angle_deg.store(0.0f, std::memory_order_release);
        g_in.gyro_filtered = 0.0f;
    }

    const bool dpad_left  = (k & HidNpadButton_Left) != 0;
    const bool dpad_right = (k & HidNpadButton_Right) != 0;

    uint8_t new_keys[256]{};
    // Menu navigation & Keyboard_1 driving:
    // - In menus / pause / finish (!in_race): D-Pad + Left Stick navigate; A=Select (DIK_RETURN), B=Back (DIK_ESCAPE).
    // - In active driving (in_race): D-Pad drives crisp DIK_LEFT/RIGHT; Left Stick & 6-Axis Gyro drive analog steering;
    //   Right Stick Y + ZR/ZL drive analog throttle & brake; Minus cycles Camera View (DIK_RETURN + JoyBtn2);
    //   A/Y = Handbrake (DIK_SPACE), B/StickR = Look Behind (DIK_BACK), Plus = Pause (DIK_P).
    if ((k & HidNpadButton_Up) || (!in_race && ly > 0.45f) || (in_race && (k & HidNpadButton_ZR)))    new_keys[kDIK_UP] = 0x80;
    if ((k & HidNpadButton_Down) || (!in_race && ly < -0.45f) || (in_race && (k & HidNpadButton_ZL))) new_keys[kDIK_DOWN] = 0x80;
    if (dpad_left  || (!in_race && lx < -0.30f)) new_keys[kDIK_LEFT] = 0x80;
    if (dpad_right || (!in_race && lx >  0.30f)) new_keys[kDIK_RIGHT] = 0x80;
    if (in_race) {
        if (k & (HidNpadButton_Y | HidNpadButton_A)) new_keys[kDIK_SPACE] = 0x80;    // Handbrake
        if (k & (HidNpadButton_B | HidNpadButton_StickR)) new_keys[kDIK_BACK] = 0x80; // Look Behind
        if (k & HidNpadButton_Minus)                 new_keys[kDIK_RETURN] = 0x80;   // Camera View (KEYBOARD_1)
    } else {
        if (k & HidNpadButton_A)                     new_keys[kDIK_RETURN] = 0x80;   // UI Confirm / Enter
        if (k & HidNpadButton_B)                     new_keys[kDIK_ESCAPE] = 0x80;   // UI Back / Escape
    }
    if (k & HidNpadButton_Plus)   new_keys[kDIK_P] = 0x80;        // Pause Race
    if (k & HidNpadButton_X)      new_keys[kDIK_RCONTROL] = 0x80; // Boost
    if (k & HidNpadButton_R)      new_keys[kDIK_PERIOD] = 0x80;   // Gear Up
    if (k & HidNpadButton_L)      new_keys[kDIK_COMMA] = 0x80;    // Gear Down

    // Combine D-Pad, Left Stick, and 6-Axis Gyro Steering Wheel with clean manual-input priority:
    // D-Pad > Left Stick > 6-Axis Gyro
    float combined_steer = 0.0f;
    if (dpad_left && !dpad_right)       combined_steer = -1.0f;
    else if (dpad_right && !dpad_left)  combined_steer =  1.0f;
    else if (std::fabs(lx) > 0.01f)     combined_steer = lx;
    else if (in_race)                   combined_steer = gyro_steer;

    g_in.dpad_steering.store((in_race && (dpad_left || dpad_right)) ? 1 : 0, std::memory_order_release);
    g_in.analog_steer.store(in_race ? combined_steer : 0.0f, std::memory_order_release);

    // Joystick 0 state (analog steering + triggers + non-conflicting UI Select/Back on A/B)
    int32_t j_lx = static_cast<int32_t>((combined_steer * 0.5f + 0.5f) * 65535.0f);
    if (j_lx < 0) j_lx = 0; if (j_lx > 65535) j_lx = 65535;

    // joystick.c computes value = 1.0f - (lY / 65535.0f), so 0 = full throttle, 65535 = full brake!
    // Only drive analog throttle/brake on j_ly during active races so ZR/ZL never scroll UI menus!
    float tb = in_race ? (brake - accel) : 0.0f; // -1.0 (accel) .. +1.0 (brake)
    int32_t j_ly = static_cast<int32_t>((tb * 0.5f + 0.5f) * 65535.0f);
    if (j_ly < 0) j_ly = 0; if (j_ly > 65535) j_ly = 65535;

    uint8_t j_btns[128]{};
    if (k & HidNpadButton_A)     j_btns[0] = 0x80; // UI Select / Handbrake
    if (k & HidNpadButton_B)     j_btns[1] = 0x80; // UI Back / Look Behind
    if (k & HidNpadButton_Minus) j_btns[2] = 0x80; // Change View
    if (k & HidNpadButton_X)     j_btns[4] = 0x80; // Boost
    if (k & HidNpadButton_R)     j_btns[5] = 0x80; // Gear Up
    if (k & HidNpadButton_L)     j_btns[6] = 0x80; // Gear Down

    rmutexLock(&g_in.lock);
    memcpy(g_in.keys, new_keys, sizeof(g_in.keys));
    g_in.joy_lx = j_lx;
    g_in.joy_ly = j_ly;
    g_in.joy_lz = 32768;
    // Keep POV centered so D-pad doesn't double-fire with DIK arrows in menus!
    g_in.joy_pov[0] = 0xFFFFFFFFu;
    memcpy(g_in.joy_buttons, j_btns, sizeof(g_in.joy_buttons));
    rmutexUnlock(&g_in.lock);
}

int32_t DirectInput8Create(void*, uint32_t, const void*, void** ppvOut, void*) {
    if (!ppvOut) return static_cast<int32_t>(0x80070057u);
    fr3_input_init_switch();
    auto* di = new Fr3DI8{};
    di->lpVtbl = &g_di8_vtbl;
    *ppvOut = di;
    return 0;
}

}  // extern "C"
