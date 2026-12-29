// SDK deko3d 0.5.0 instruction upload compatibility (single-block MME rewrite for Citron/Yuzu forks).
// Source reference: devkitPro/deko3d, commit 350f2b00a3e76ecd4f00191f8c5d6544ffbcb9db.
//
// Copyright (C) 2018-2020 fincs
//
// This software is provided 'as-is', without any express or implied
// warranty.  In no event will the authors be held liable for any
// damages arising from the use of this software.
//
// Permission is granted to anyone to use this software for any
// purpose, including commercial applications, and to alter it and
// redistribute it freely, subject to the following restrictions:
//
// 1. The origin of this software must not be misrepresented; you
//    must not claim that you wrote the original software. If you use
//    this software in a product, an acknowledgment in the product
//    documentation would be appreciated but is not required.
// 2. Altered source versions must be plainly marked as such, and
//    must not be misrepresented as being the original software.
// 3. This notice may not be removed or altered from any source
//    distribution.
// Altered expression: each original MME entrypoint receives the complete original
// suffix. The original instruction bytes and binding addresses are unchanged.

#include "fr3_mme_compat.hpp"

#include <switch.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

extern "C" void fr3_switch_log(const char* fmt, ...);

namespace fr3::deko_mme_compat {
namespace {

inline constexpr std::array<std::uint32_t, 181> kSourceMmeCode = {
    0x601u,0x4211u,0x701u,0xd74061u,0xb897u,0x1438551u,0x16807u,0x2841u,
    0x638c021u,0x10041u,0x2841u,0x1618021u,0x841u,0xd78021u,0x3041u,0x1614071u,
    0xffffff11u,0xfffeb817u,0xd0808912u,0xa897u,0x638c021u,0x100c1u,0x41u,0x601u,
    0x4211u,0x701u,0x17dc061u,0x301u,0xb897u,0x5434451u,0x1841u,0x2041u,
    0x1118021u,0x1841u,0x131d10u,0x16807u,0x638c021u,0x41u,0x1841u,0x2041u,
    0x1618021u,0x841u,0x17e0021u,0x3041u,0x1614071u,0xffffff11u,0xfffeb817u,0xd0808912u,
    0xa897u,0x638c021u,0x41u,0x41u,0x41u,0x14340f1u,0x1118071u,0x110071u,
    0x7400251u,0x331u,0x1041u,0x1841u,0x2310021u,0x841u,0x3400115u,0xffffc911u,
    0xffff8817u,0x1000f1u,0x11u,0x3460215u,0x3464315u,0x6380021u,0x1841u,0x2308042u,
    0x460080c2u,0x17804042u,0x3468f15u,0x201u,0x4bf10u,0x5f827u,0x3468821u,0x1231u,
    0x3480821u,0x1331u,0x27004712u,0x6003821u,0x7841u,0x1041u,0x200f821u,0x8897u,
    0x1841u,0xffffc911u,0x6380251u,0x1d007u,0x1f404712u,0x1331u,0x230c042u,0x4600c042u,
    0x24138a1u,0x44041u,0x2413bd1u,0x40041u,0x27004712u,0x6003a51u,0x8897u,0x7a31u,
    0x281u,0x201u,0xa51u,0x301u,0xffffd211u,0xffffd017u,0x18c1u,0x11u,
    0x210c4212u,0x819215u,0x15097u,0x19d0021u,0x1230215u,0x9097u,0x19d0021u,0xffffd211u,
    0x841u,0xffff9097u,0x1000911u,0x3498215u,0x48a10u,0x9097u,0x3498021u,0x8c1u,
    0x652c8071u,0x19c4071u,0x5360021u,0x404042u,0x424042u,0x444042u,0x464042u,0x484042u,
    0x4a4042u,0x4c40c2u,0x4e4042u,0x5a00021u,0x20211u,0x404312u,0x20425b12u,0x40445b12u,
    0x60465b12u,0xffffd211u,0x1841u,0xfffe9097u,0x7084112u,0x12cc251u,0x404742u,0x17807u,
    0x12e8021u,0x424042u,0x130c021u,0x1084042u,0x1380021u,0x444742u,0xb897u,0x5384021u,
    0x1008042u,0x1108042u,0x1088042u,0x1188042u,0x5598021u,0x1208042u,0x1308042u,0x12880c2u,
    0x1388042u,0x349c215u,0x48f10u,0xb897u,0xdd8021u,0x841u,0x349c0a1u,0x841u,
    0x1148115u,0x34a0215u,0x2ec021u,0x148990u,0x27004042u
};
inline constexpr std::array<std::uint32_t, 14> kSourceMmeEntries =
    {0,23,55,67,74,106,112,116,123,129,139,149,169,176};
inline constexpr std::size_t kInitialWords = 539;
inline constexpr std::size_t kRewrittenWords = 1480;
inline constexpr std::size_t kStorageWords = 1481;
inline constexpr std::size_t kPrivateBytes = 8192;
inline constexpr std::uint64_t kGpuMask = 0xffffffffffull;
inline constexpr std::uint64_t kDescFlags = 0x8000030000000000ull;

template <std::size_t Capacity = 64>
class MmeMappings {
    struct Record {
        std::uint32_t handle = 0;
        std::uint64_t cpu = 0, gpu = 0, size = 0;
        bool live = false, mapped = false, unusable = false;
    };
    std::array<Record, Capacity> records_{};
    bool overflow_ = false;
    Record* find(std::uint32_t h) noexcept {
        for (auto& r : records_) if (r.live && r.handle == h) return &r;
        return nullptr;
    }
public:
    void reset() noexcept { records_ = {}; overflow_ = false; }
    bool created(std::uint32_t handle, std::uint64_t size) noexcept {
        if (!handle || !size || size > kGpuMask || find(handle)) return false;
        for (auto& r : records_) {
            if (!r.live) { r = {handle, 0, 0, size, true, false, false}; return true; }
        }
        overflow_ = true;
        return false;
    }
    bool allocated(std::uint32_t h, std::uint64_t cpu) noexcept {
        auto* r = find(h);
        if (!r || !cpu || cpu > std::numeric_limits<std::uint64_t>::max() - r->size) return false;
        r->cpu = cpu;
        return true;
    }
    bool mapped(std::uint32_t h, std::uint64_t gpu, std::uint64_t offset,
                std::uint64_t size, std::uint32_t flags) noexcept {
        auto* r = find(h);
        if (!r) return false;
        if (r->unusable || r->mapped || offset || size || (flags != 0 && flags != 4) ||
            !gpu || gpu > kGpuMask || gpu > kGpuMask - r->size) {
            r->mapped = false; r->gpu = 0; r->unusable = true;
            return false;
        }
        r->gpu = gpu;
        r->mapped = true;
        return true;
    }
    void freed(std::uint32_t h) noexcept { if (auto* r = find(h)) *r = {}; }
    void unmapped(std::uint64_t gpu) noexcept {
        for (auto& r : records_) if (r.live && r.mapped && r.gpu == gpu) { r.mapped = false; r.gpu = 0; }
    }
    bool resolve(std::uint64_t gpu, std::uint64_t bytes, std::uint64_t& cpu) const noexcept {
        if (overflow_ || !bytes || gpu > kGpuMask) return false;
        bool found = false;
        std::uint64_t cand = 0;
        for (const auto& r : records_) {
            if (r.live && r.mapped && r.cpu && gpu >= r.gpu) {
                const auto off = gpu - r.gpu;
                if (off <= r.size && bytes <= r.size - off &&
                    r.cpu <= std::numeric_limits<std::uint64_t>::max() - off) {
                    if (found) return false;
                    found = true;
                    cand = r.cpu + off;
                }
            }
        }
        if (found) cpu = cand;
        return found;
    }
};

struct Scope {
    DkDevice device = nullptr;
    DkMemBlock memory = nullptr;
    MmeMappings<> mappings;
    bool active = false;
    bool attempted = false;
    bool submitted = false;
    bool blocked = false;
};

Scope g_scope;

void ResetSafe() noexcept {
    if (g_scope.memory) dkMemBlockDestroy(g_scope.memory);
    g_scope.memory = nullptr;
    g_scope.device = nullptr;
    g_scope.active = false;
    g_scope.attempted = false;
    g_scope.submitted = false;
    g_scope.blocked = false;
    g_scope.mappings.reset();
}

std::uint32_t Read32(const void* p, std::size_t off) noexcept {
    std::uint32_t v = 0;
    std::memcpy(&v, static_cast<const u8*>(p) + off, 4);
    return v;
}

std::uint64_t Read64(const void* p, std::size_t off) noexcept {
    std::uint64_t v = 0;
    std::memcpy(&v, static_cast<const u8*>(p) + off, 8);
    return v;
}

void Observe(std::uint32_t req, const void* before, const void* after) noexcept {
    bool ok = true;
    switch (req) {
        case 0xc0080101u: ok = g_scope.mappings.created(Read32(after, 4), Read32(after, 0)); break;
        case 0xc0200104u: ok = g_scope.mappings.allocated(Read32(before, 0), Read64(before, 24)); break;
        case 0xc0284106u:
            ok = g_scope.mappings.mapped(Read32(before, 8), Read64(after, 32),
                                         Read64(before, 16), Read64(before, 24), Read32(before, 0));
            break;
        case 0xc0180105u: g_scope.mappings.freed(Read32(before, 0)); break;
        case 0xc0084105u: g_scope.mappings.unmapped(Read64(before, 0)); break;
    }
    if (!ok) g_scope.blocked = true;
}

bool PlanRewrite(const std::uint32_t* first, const std::uint32_t* tail, std::uint32_t* out) noexcept {
    constexpr std::uint32_t kEngines[] = {
        0x60010000u, 0xb197u, 0x60012000u, 0xb1c0u,
        0x60018000u, 0xb0b5u, 0x60014000u, 0xa140u,
        0x60016000u, 0x902du
    };
    if (std::memcmp(first, kEngines, sizeof(kEngines)) != 0 ||
        first[10] != 0xa0b60045u || first[11] != 0u ||
        std::memcmp(first + 12, kSourceMmeCode.data(), kSourceMmeCode.size() * 4) != 0 ||
        first[193] != 0xa00f0047u || first[194] != 0u ||
        std::memcmp(first + 195, kSourceMmeEntries.data(), kSourceMmeEntries.size() * 4) != 0) {
        return false;
    }
    for (std::size_t i = 0; i < kInitialWords;) {
        const auto h = first[i];
        const auto mode = h >> 29;
        const auto cnt = (h >> 16) & 0x1fffu;
        if (mode == 4u || h == 0u) { ++i; continue; }
        if ((mode != 1u && mode != 3u && mode != 5u) || cnt > kInitialWords - i - 1) return false;
        i += cnt + 1;
    }
    std::size_t k = 0;
    for (std::size_t i = 0; i < 10; ++i) out[k++] = first[i];
    for (auto entry : kSourceMmeEntries) {
        out[k++] = (5u << 29) | ((1u + 181u - entry) << 16) | 0x45u;
        out[k++] = entry;
        for (std::size_t i = entry; i < kSourceMmeCode.size(); ++i) out[k++] = kSourceMmeCode[i];
    }
    for (std::size_t i = 193; i < kInitialWords; ++i) out[k++] = first[i];
    out[k] = *tail;
    return k == kRewrittenWords;
}

bool RewriteEntries(const void* entries, std::size_t bytes, std::uint64_t output[2]) noexcept {
    if (g_scope.blocked || !entries || bytes != 16) return false;
    std::uint64_t src[2];
    std::memcpy(src, entries, sizeof(src));
    if (((src[0] >> 42) & 0x1fffffu) != kInitialWords) return false;
    if (((src[1] >> 42) & 0x1fffffu) != 1u) return false;
    std::uint64_t first_cpu = 0, tail_cpu = 0;
    if (!g_scope.mappings.resolve(src[0] & kGpuMask, kInitialWords * 4, first_cpu) ||
        !g_scope.mappings.resolve(src[1] & kGpuMask, 4, tail_cpu) ||
        (first_cpu % 4) != 0 || (tail_cpu % 4) != 0) {
        return false;
    }
    static std::array<std::uint32_t, kStorageWords> planned;
    if (!PlanRewrite(reinterpret_cast<const std::uint32_t*>(first_cpu),
                     reinterpret_cast<const std::uint32_t*>(tail_cpu),
                     planned.data())) {
        return false;
    }
    DkMemBlockMaker mm;
    dkMemBlockMakerDefaults(&mm, g_scope.device, kPrivateBytes);
    mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuUncached;
    g_scope.memory = dkMemBlockCreate(&mm);
    if (!g_scope.memory) return false;
    void* cpu = dkMemBlockGetCpuAddr(g_scope.memory);
    const std::uint64_t out_gpu = dkMemBlockGetGpuAddr(g_scope.memory);
    if (!cpu || g_scope.blocked || out_gpu > kGpuMask || (out_gpu % 4) != 0 ||
        out_gpu > kGpuMask - kStorageWords * 4) {
        dkMemBlockDestroy(g_scope.memory);
        g_scope.memory = nullptr;
        return false;
    }
    output[0] = (src[0] & kDescFlags) | out_gpu | (static_cast<std::uint64_t>(kRewrittenWords) << 42);
    output[1] = (src[1] & kDescFlags) | (out_gpu + kRewrittenWords * 4) | (1ull << 42);
    std::memcpy(cpu, planned.data(), planned.size() * 4);
    __asm__ volatile("dsb st" ::: "memory");
    return true;
}

} // namespace

bool begin(DkDevice device) noexcept {
    if (!device || g_scope.active || g_scope.memory) return false;
    ResetSafe();
    g_scope.device = device;
    g_scope.active = true;
    return true;
}

bool cancel() noexcept {
    g_scope.active = false;
    if (g_scope.memory && g_scope.submitted) return false;
    ResetSafe();
    return true;
}

bool finish(DkQueue queue) noexcept {
    g_scope.active = false;
    if (!g_scope.memory || !g_scope.submitted) {
        ResetSafe();
        return true;
    }
    if (!queue || dkQueueIsInErrorState(queue)) return false;
    dkQueueWaitIdle(queue);
    if (dkQueueIsInErrorState(queue)) return false;
    // WaitIdle is void and can ignore a failed wait; require explicit non-default fence retirement.
    DkFence fence{}, empty{};
    dkQueueSignalFence(queue, &fence, true);
    dkQueueFlush(queue);
    if (dkQueueIsInErrorState(queue) ||
        std::memcmp(&fence, &empty, sizeof(fence)) == 0 ||
        dkFenceWait(&fence, -1) != DkResult_Success ||
        dkQueueIsInErrorState(queue)) {
        return false;
    }
    ResetSafe();
    return true;
}

} // namespace fr3::deko_mme_compat

extern "C" Result __real_nvIoctl(u32, u32, void*);
extern "C" Result __real_nvIoctl2(u32, u32, void*, const void*, std::size_t);

extern "C" Result __wrap_nvIoctl(u32 fd, u32 request, void* argp) {
    using namespace fr3::deko_mme_compat;
    const bool tracked = g_scope.active && !g_scope.blocked && argp &&
        (request == 0xc0080101u || request == 0xc0200104u ||
         request == 0xc0284106u || request == 0xc0180105u || request == 0xc0084105u);
    u8 before[40];
    if (tracked) {
        std::size_t sz = (request >> 16) & 0x3fffu;
        if (sz > sizeof(before)) sz = sizeof(before);
        std::memcpy(before, argp, sz);
    }
    const Result rc = __real_nvIoctl(fd, request, argp);
    if (tracked && R_SUCCEEDED(rc)) {
        Observe(request, before, argp);
    }
    return rc;
}

extern "C" Result __wrap_nvIoctl2(u32 fd, u32 request, void* argp, const void* entries, std::size_t bytes) {
    using namespace fr3::deko_mme_compat;
    if (!g_scope.active || g_scope.attempted || request != 0xc018481bu || !argp) {
        return __real_nvIoctl2(fd, request, argp, entries, bytes);
    }
    g_scope.attempted = true;
    if (bytes != 16 || Read32(argp, 8) != 2 || Read32(argp, 12) != 4 || Read64(argp, 16) != 0) {
        return __real_nvIoctl2(fd, request, argp, entries, bytes);
    }
    std::uint64_t rewritten[2];
    if (!RewriteEntries(entries, bytes, rewritten)) {
        return __real_nvIoctl2(fd, request, argp, entries, bytes);
    }
    u8 fixed[24];
    std::memcpy(fixed, argp, sizeof(fixed));
    const std::uint64_t orig_ptr = Read64(argp, 0);
    const std::uint64_t local_ptr = reinterpret_cast<std::uint64_t>(rewritten);
    std::memcpy(fixed, &local_ptr, 8);
    const Result rc = __real_nvIoctl2(fd, request, fixed, rewritten, bytes);
    std::memcpy(fixed, &orig_ptr, 8);
    std::memcpy(argp, fixed, sizeof(fixed));
    g_scope.submitted = R_SUCCEEDED(rc);
    fr3_switch_log("[DEKO3D] MME init rewrite active (8192 B, rc=0x%x)", static_cast<unsigned>(rc));
    if (!g_scope.submitted && g_scope.memory) {
        dkMemBlockDestroy(g_scope.memory);
        g_scope.memory = nullptr;
    }
    return rc;
}
