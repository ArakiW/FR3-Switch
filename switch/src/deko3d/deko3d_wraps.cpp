// Mandatory libdeko3d 0.5.0 hardware & emulator safety guards for Nintendo Switch.
// Verified against libdeko3d.a (2023-11-26, commit 4d7bbd6) and Tegra X1 GM20B Maxwell.
//
// Linker flags required:
//   -Wl,--wrap=nvGpuChannelGetErrorNotification
//   -Wl,--wrap=dkCmdBufBindStorageBuffers
//   -Wl,--wrap=dkCmdBufBindBlendStates

#include <deko3d.h>
#include <switch.h>
#include <cstdint>
#include <cstring>

// 1) Zero-initialize NvNotification so stubbed emulator ioctls never leave stack garbage
//    that triggers spurious Queue::checkError() GPU fault aborts.
extern "C" Result __real_nvGpuChannelGetErrorNotification(NvGpuChannel* c, NvNotification* notif);
extern "C" Result __wrap_nvGpuChannelGetErrorNotification(NvGpuChannel* c, NvNotification* notif) {
    if (notif) {
        std::memset(notif, 0, sizeof(*notif));
    }
    return __real_nvGpuChannelGetErrorNotification(c, notif);
}

// 2) Inject missing PipeNop (0x8000068B) in dkCmdBufBindStorageBuffers.
//    libdeko3d 0.5.0 emits PipeNop in BindTextures/BindImages/PushConstants but omits it for SSBOs.
//    m_cmdPos @ +112, m_cmdEnd @ +120 in DkCmdBufImpl.
extern "C" void __real_dkCmdBufBindStorageBuffers(DkCmdBuf obj, DkStage stage,
                                                  uint32_t firstId, DkBufExtents const buffers[],
                                                  uint32_t numBuffers);
extern "C" void __wrap_dkCmdBufBindStorageBuffers(DkCmdBuf obj, DkStage stage,
                                                  uint32_t firstId, DkBufExtents const buffers[],
                                                  uint32_t numBuffers) {
    __real_dkCmdBufBindStorageBuffers(obj, stage, firstId, buffers, numBuffers);
    if (!obj || stage >= DkStage_Compute || numBuffers == 0) {
        return;
    }
    auto* raw = reinterpret_cast<uint8_t*>(obj);
    uint32_t*& cmd_pos = *reinterpret_cast<uint32_t**>(raw + 112);
    uint32_t* const cmd_end = *reinterpret_cast<uint32_t* const*>(raw + 120);
    const uint32_t nwords = 2u + numBuffers * 4u;
    if (!cmd_pos || !cmd_end || cmd_pos >= cmd_end) {
        return;
    }
    uint32_t* base = cmd_pos - nwords;
    if ((base[0] & 0xFFFFu) == 0x0E06u && (base[1] & 0xFFFFu) == 0x08E4u) {
        std::memmove(base + 2, base + 1, static_cast<size_t>(nwords - 1u) * sizeof(uint32_t));
        base[1] = 0x8000068Bu; /* CmdInline(3D, PipeNop{}, 0) */
        cmd_pos += 1;
    }
}

// 3) Fix libdeko3d 0.5.0 Bug A in dkCmdBufBindBlendStates (+0xc0):
//    dstColorBlendFactor was erroneously written into 0x786+i*8 (DST_ALPHA).
extern "C" void __real_dkCmdBufBindBlendStates(DkCmdBuf obj, uint32_t firstId,
                                               DkBlendState const states[], uint32_t numStates);
extern "C" void __wrap_dkCmdBufBindBlendStates(DkCmdBuf obj, uint32_t firstId,
                                               DkBlendState const states[], uint32_t numStates) {
    __real_dkCmdBufBindBlendStates(obj, firstId, states, numStates);
    if (!obj || !states || numStates == 0) {
        return;
    }
    auto* raw = reinterpret_cast<uint8_t*>(obj);
    uint32_t* const cmd_pos = *reinterpret_cast<uint32_t* const*>(raw + 112);
    if (!cmd_pos) {
        return;
    }
    uint32_t* base = cmd_pos - numStates * 7u;
    for (uint32_t i = 0; i < numStates; ++i) {
        const uint32_t expected_hdr = 0x20060000u | ((0x781u + ((firstId + i) << 3)) & 0x1FFFu);
        if (base[i * 7u + 0u] != expected_hdr) {
            continue;
        }
        const uint32_t dst_a = static_cast<uint32_t>(states[i].dstAlphaBlendFactor) & 0x3Fu;
        base[i * 7u + 6u] = (dst_a > 0x1Fu) ? ((dst_a & 0x1Fu) | 0xC000u) : dst_a;
    }
}

// 4) Enable per-target separate alpha blend (0x80010780..0x800107B8) omitted by libdeko3d setup3DEngine().
extern "C" void fr3_dk_emit_separate_alpha_blend_enable(DkCmdBuf obj) {
    if (!obj) {
        return;
    }
    auto* raw = reinterpret_cast<uint8_t*>(obj);
    uint32_t*& cmd_pos = *reinterpret_cast<uint32_t**>(raw + 112);
    uint32_t* const cmd_end = *reinterpret_cast<uint32_t* const*>(raw + 120);
    if (!cmd_pos || !cmd_end || (cmd_end - cmd_pos) < 8) {
        return;
    }
    for (uint32_t i = 0; i < 8u; ++i) {
        *cmd_pos++ = 0x80010780u + (i << 3);
    }
}

// 5) Strict hardware-ordered cache barriers for real Tegra X1 GM20B Maxwell.
//    Disassembly of libdeko3d 0.5.0 dkCmdBufBarrier() proves L1/Shader/TIC/TSC invalidates
//    (0x4a2/0x369/0x50a/0x509) are emitted BEFORE L2_SYSMEM_FLUSH+INVALIDATE (0x2001c00b).
//    Always drain & flush/invalidate L2 FIRST (with GPFIFO sync), THEN invalidate L1/TIC/TSC/Shader!
extern "C" void fr3_dk_barrier_l2_then_tex_desc(DkCmdBuf cb) {
    dkCmdBufBarrier(cb, DkBarrier_Full, DkInvalidateFlags_L2Cache);
    dkCmdBufBarrier(cb, DkBarrier_None, DkInvalidateFlags_Image | DkInvalidateFlags_Descriptors);
}

extern "C" void fr3_dk_safe_shader_barrier(DkCmdBuf cb) {
    dkCmdBufBarrier(cb, DkBarrier_Full, DkInvalidateFlags_L2Cache);
    dkCmdBufBarrier(cb, DkBarrier_None,
                    DkInvalidateFlags_Image | DkInvalidateFlags_Descriptors | DkInvalidateFlags_Shader);
}

// 6) Drain Cortex-A57 Write-Combining buffers before dkQueueSubmitCommands().
extern "C" void fr3_dk_drain_cpu_wc(void) {
    __asm__ volatile("dsb st" ::: "memory");
}
