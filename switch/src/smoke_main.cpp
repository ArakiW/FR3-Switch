// Phase 1 minimal deko3d bring-up smoke test NRO.
// Proves: SwitchWindows.cmake + uam.exe + libdeko3d 0.5.0 + 3 --wrap guards +
// 4 KiB alignment + 0x400 shader tail guard + explicit pitchStride +
// inline UBO (0x8e4) + split shader barrier + dsb st + clean appletUnlockExit().

#include <deko3d.h>
#include <switch.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include "fr3_embedded_shaders.h"

extern "C" {
bool fr3_switch_runtime_init(const char* tag);
bool fr3_switch_runtime_poll(void);
void fr3_switch_runtime_shutdown(void);
void fr3_switch_log(const char* fmt, ...);
void fr3_dk_emit_separate_alpha_blend_enable(DkCmdBuf obj);
void fr3_dk_safe_shader_barrier(DkCmdBuf cb);
void fr3_dk_drain_cpu_wc(void);
}

static constexpr uint32_t AlignUp(uint32_t v, uint32_t a) {
    return (v + (a - 1u)) & ~(a - 1u);
}

struct Vertex2D {
    float x, y, z, w;
    float r, g, b, a;
    float u, v;
};

struct alignas(256) Ubo2D {
    float screen_scale_bias[4];
};

struct alignas(256) UboFrag2D {
    float mode[4];
};

static constexpr uint32_t kWidth = 1280;
static constexpr uint32_t kHeight = 720;
static constexpr uint32_t kSwapchainCount = 4;  // Optimal for Switch: in_flight=2 + swapchain=4
static constexpr uint32_t kFramesInFlight = 2;

int main(int /*argc*/, char* /*argv*/[]) {
    if (!fr3_switch_runtime_init("deko3d-smoke")) {
        return 0;
    }

    padConfigureInput(1, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadGc);
    PadState pad;
    padInitializeDefault(&pad);

    // 1. Create DkDevice
    DkDeviceMaker dev_maker;
    dkDeviceMakerDefaults(&dev_maker);
    DkDevice device = dkDeviceCreate(&dev_maker);

    // 2. Create Swapchain (LDR RGBA8, NO HwCompression on swapchain!) BEFORE dkQueueCreate
    DkImageLayout fb_layout;
    DkImageLayoutMaker fb_lm;
    dkImageLayoutMakerDefaults(&fb_lm, device);
    fb_lm.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine;
    fb_lm.format = DkImageFormat_RGBA8_Unorm;
    fb_lm.dimensions[0] = kWidth;
    fb_lm.dimensions[1] = kHeight;
    dkImageLayoutInitialize(&fb_layout, &fb_lm);

    uint32_t fb_size = AlignUp(static_cast<uint32_t>(dkImageLayoutGetSize(&fb_layout)), DK_MEMBLOCK_ALIGNMENT);
    DkMemBlockMaker fb_mm;
    dkMemBlockMakerDefaults(&fb_mm, device, fb_size * kSwapchainCount);
    fb_mm.flags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
    DkMemBlock fb_mem = dkMemBlockCreate(&fb_mm);

    DkImage fb_images[kSwapchainCount];
    const DkImage* fb_ptrs[kSwapchainCount];
    for (uint32_t i = 0; i < kSwapchainCount; ++i) {
        dkImageInitialize(&fb_images[i], &fb_layout, fb_mem, i * fb_size);
        fb_ptrs[i] = &fb_images[i];
    }

    DkSwapchainMaker sc_maker;
    dkSwapchainMakerDefaults(&sc_maker, device, nwindowGetDefault(), fb_ptrs, kSwapchainCount);
    DkSwapchain swapchain = dkSwapchainCreate(&sc_maker);

    // 3. Create Queue (after swapchain!)
    DkQueueMaker q_maker;
    dkQueueMakerDefaults(&q_maker, device);
    q_maker.flags = DkQueueFlags_Graphics;
    DkQueue queue = dkQueueCreate(&q_maker);

    // 4. Shader code heap (4 KiB aligned + 0x400 DK_SHADER_CODE_UNUSABLE_SIZE tail guard!)
    uint32_t vs_off = 0;
    uint32_t ps_off = AlignUp(static_cast<uint32_t>(fr3_dksh_vs_ui_2d_size), DK_SHADER_CODE_ALIGNMENT);
    uint32_t code_total = AlignUp(ps_off + static_cast<uint32_t>(fr3_dksh_ps_ui_2d_size) + DK_SHADER_CODE_UNUSABLE_SIZE,
                                  DK_MEMBLOCK_ALIGNMENT);
    DkMemBlockMaker code_mm;
    dkMemBlockMakerDefaults(&code_mm, device, code_total);
    code_mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code;
    DkMemBlock code_mem = dkMemBlockCreate(&code_mm);
    auto* code_cpu = static_cast<uint8_t*>(dkMemBlockGetCpuAddr(code_mem));
    std::memcpy(code_cpu + vs_off, fr3_dksh_vs_ui_2d_data, fr3_dksh_vs_ui_2d_size);
    std::memcpy(code_cpu + ps_off, fr3_dksh_ps_ui_2d_data, fr3_dksh_ps_ui_2d_size);

    DkShader vs_ui, ps_ui;
    DkShaderMaker sm;
    dkShaderMakerDefaults(&sm, code_mem, vs_off);
    dkShaderInitialize(&vs_ui, &sm);
    dkShaderMakerDefaults(&sm, code_mem, ps_off);
    dkShaderInitialize(&ps_ui, &sm);

    // 5. Command buffer memory + Upload ring (for VB + inline UBOs)
    static constexpr uint32_t kCmdMemPerFrame = 64 * 1024;
    DkMemBlockMaker cmd_mm;
    dkMemBlockMakerDefaults(&cmd_mm, device, kCmdMemPerFrame * kFramesInFlight);
    cmd_mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    DkMemBlock cmd_mem = dkMemBlockCreate(&cmd_mm);

    static constexpr uint32_t kDataSize = AlignUp(64 * 1024, DK_MEMBLOCK_ALIGNMENT);
    DkMemBlockMaker data_mm;
    dkMemBlockMakerDefaults(&data_mm, device, kDataSize);
    data_mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    DkMemBlock data_mem = dkMemBlockCreate(&data_mm);

    auto* data_cpu = static_cast<uint8_t*>(dkMemBlockGetCpuAddr(data_mem));
    DkGpuAddr data_gpu = dkMemBlockGetGpuAddr(data_mem);

    // Place a test quad in VB (offset 0) + UBOs at 256B aligned offsets
    Vertex2D quad[6] = {
        {320.f, 180.f, 0.f, 1.f, 0.10f, 0.45f, 0.95f, 1.f, 0.f, 0.f},
        {960.f, 180.f, 0.f, 1.f, 0.95f, 0.25f, 0.15f, 1.f, 1.f, 0.f},
        {960.f, 540.f, 0.f, 1.f, 0.95f, 0.85f, 0.15f, 1.f, 1.f, 1.f},
        {320.f, 180.f, 0.f, 1.f, 0.10f, 0.45f, 0.95f, 1.f, 0.f, 0.f},
        {960.f, 540.f, 0.f, 1.f, 0.95f, 0.85f, 0.15f, 1.f, 1.f, 1.f},
        {320.f, 540.f, 0.f, 1.f, 0.15f, 0.90f, 0.40f, 1.f, 0.f, 1.f},
    };
    std::memcpy(data_cpu, quad, sizeof(quad));

    uint32_t ubo_vs_off = 4096;
    uint32_t ubo_ps_off = 4352;
    Ubo2D ubo_vs{{2.0f / kWidth, -2.0f / kHeight, -1.0f, 1.0f}};
    UboFrag2D ubo_ps{{0.0f, 0.0f, 0.0f, 0.0f}};
    std::memcpy(data_cpu + ubo_vs_off, &ubo_vs, sizeof(ubo_vs));
    std::memcpy(data_cpu + ubo_ps_off, &ubo_ps, sizeof(ubo_ps));

    DkCmdBufMaker cb_maker;
    dkCmdBufMakerDefaults(&cb_maker, device);
    DkCmdBuf cmdbufs[kFramesInFlight];
    DkFence fences[kFramesInFlight];
    bool fence_used[kFramesInFlight] = {false, false};
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        cmdbufs[i] = dkCmdBufCreate(&cb_maker);
    }

    fr3_switch_log("[FR3-SWITCH] deko3d smoke initialized: %ux%u swapchain=%u vs=%zuB ps=%zuB",
                   kWidth, kHeight, kSwapchainCount, fr3_dksh_vs_ui_2d_size, fr3_dksh_ps_ui_2d_size);

    uint32_t frame = 0;
    while (fr3_switch_runtime_poll()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) {
            break;
        }

        uint32_t slot_idx = frame % kFramesInFlight;
        if (fence_used[slot_idx]) {
            dkFenceWait(&fences[slot_idx], -1);
        }

        int image_slot = -1;
        DkFence acquire_fence;
        dkSwapchainAcquireImage(swapchain, &image_slot, &acquire_fence);

        DkCmdBuf cb = cmdbufs[slot_idx];
        dkCmdBufClear(cb);
        dkCmdBufAddMemory(cb, cmd_mem, slot_idx * kCmdMemPerFrame, kCmdMemPerFrame);

        fr3_dk_emit_separate_alpha_blend_enable(cb);
        fr3_dk_safe_shader_barrier(cb);

        DkImageView color_view;
        dkImageViewDefaults(&color_view, &fb_images[image_slot]);
        const DkImageView* color_views[] = {&color_view};
        dkCmdBufBindRenderTargets(cb, color_views, 1, nullptr);

        DkViewport vp{0.f, 0.f, static_cast<float>(kWidth), static_cast<float>(kHeight), 0.f, 1.f};
        DkScissor sc{0, 0, kWidth, kHeight};
        dkCmdBufSetViewports(cb, 0, &vp, 1);
        dkCmdBufSetScissors(cb, 0, &sc, 1);

        float pulse = 0.08f + 0.04f * std::sin(static_cast<float>(frame) * 0.05f);
        dkCmdBufClearColorFloat(cb, 0, DkColorMask_RGBA, 0.04f, pulse, 0.16f, 1.0f);

        DkRasterizerState rast;
        dkRasterizerStateDefaults(&rast);
        rast.cullMode = DkFace_None;
        dkCmdBufBindRasterizerState(cb, &rast);

        DkDepthStencilState ds;
        dkDepthStencilStateDefaults(&ds);
        ds.depthTestEnable = false;
        ds.depthWriteEnable = false;
        dkCmdBufBindDepthStencilState(cb, &ds);

        DkColorState color_state;
        dkColorStateDefaults(&color_state);
        dkCmdBufBindColorState(cb, &color_state);

        DkColorWriteState cw_state;
        dkColorWriteStateDefaults(&cw_state);
        dkCmdBufBindColorWriteState(cb, &cw_state);

        const DkShader* shaders[] = {&vs_ui, &ps_ui};
        dkCmdBufBindShaders(cb, DkStageFlag_GraphicsMask, shaders, 2);

        // Bind UBOs + push constants inline (0x8e4 path, direct_ubo=0)
        dkCmdBufBindUniformBuffer(cb, DkStage_Vertex, 0, data_gpu + ubo_vs_off, sizeof(Ubo2D));
        dkCmdBufBindUniformBuffer(cb, DkStage_Fragment, 1, data_gpu + ubo_ps_off, sizeof(UboFrag2D));
        dkCmdBufPushConstants(cb, data_gpu + ubo_vs_off, sizeof(Ubo2D), 0, sizeof(Ubo2D), &ubo_vs);
        dkCmdBufPushConstants(cb, data_gpu + ubo_ps_off, sizeof(UboFrag2D), 0, sizeof(UboFrag2D), &ubo_ps);

        DkVtxAttribState attribs[3] = {
            {0, 0, offsetof(Vertex2D, x), DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0},
            {0, 0, offsetof(Vertex2D, r), DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0},
            {0, 0, offsetof(Vertex2D, u), DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0},
        };
        DkVtxBufferState vbuf_state{sizeof(Vertex2D), 0};
        dkCmdBufBindVtxAttribState(cb, attribs, 3);
        dkCmdBufBindVtxBufferState(cb, &vbuf_state, 1);
        dkCmdBufBindVtxBuffer(cb, 0, data_gpu, sizeof(quad));
        dkCmdBufDraw(cb, DkPrimitive_Triangles, 6, 1, 0, 0);

        DkCmdList list = dkCmdBufFinishList(cb);
        fr3_dk_drain_cpu_wc();
        dkQueueWaitFence(queue, &acquire_fence);
        dkQueueSubmitCommands(queue, list);
        dkQueueSignalFence(queue, &fences[slot_idx], false);
        fence_used[slot_idx] = true;
        dkQueuePresentImage(queue, swapchain, image_slot);

        if (frame == 0 || frame == 60) {
            fr3_switch_log("[FR3-SWITCH] deko3d smoke rendered frame %u", frame);
        }
        ++frame;
    }

    // Drain fences before freeing GPU memory (never trust dkQueueWaitIdle alone)
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        if (fence_used[i]) {
            dkFenceWait(&fences[i], -1);
        }
    }
    dkQueueWaitIdle(queue);
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        dkCmdBufDestroy(cmdbufs[i]);
    }
    dkSwapchainDestroy(swapchain);
    dkQueueDestroy(queue);
    dkMemBlockDestroy(data_mem);
    dkMemBlockDestroy(cmd_mem);
    dkMemBlockDestroy(code_mem);
    dkMemBlockDestroy(fb_mem);
    dkDeviceDestroy(device);

    fr3_switch_runtime_shutdown();
    return 0;
}
