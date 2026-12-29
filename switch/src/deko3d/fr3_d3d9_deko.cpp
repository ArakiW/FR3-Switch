// Native Nintendo Switch libdeko3d 0.5.0 Direct3D 9 Backend for Ford Racing 3 (FR3-SWITCH)
//
// Implements all IDirect3D9 / IDirect3DDevice9 / Buffer / Texture / CubeTexture / Surface / Query
// COM vtables called by modules5/graphics/pc and modules5/3d/pc directly on GM20B Maxwell via deko3d.
//
// Enforces all Switch deko3d 0.5.0 production invariants:
//   - Three-pool isolation: ShaderCodeHeap (4 KiB + 0x400 tail guard), UploadRing (2x16 MiB,
//     never wraps inside a frame), ImageSlabPool (16 MiB slabs, never 1 DkMemBlock per texture).
//   - Explicit ilm.pitchStride on pitch-linear images (2023-11-26 libdeko3d.a fix).
//   - DkTileSize_OneGob when block height <= 8 or 3D/1D textures.
//   - Direct hardware BC1/BC2/BC3 (DXT1/3/5) uploads + RGBA8/RGB565/RGB5A1/RGBA4 support.
//   - Inline 0x8e4 UBO updates (dkCmdBufPushConstants, direct_ubo=0), split shader barrier,
//     EmitSeparateAlphaBlendEnable(), dsb st before dkQueueSubmitCommands().
//   - kFramesInFlight = 2 + kNumSwapchainBuffers = 4; LDR swapchain WITHOUT HwCompression.

#include "fr3_d3d9_deko.h"
#include "fr3_mme_compat.hpp"
#include "fr3_embedded_shaders.h"
#include "fr3_shader_hashes.h"
#include "../platform/fr3_switch_cfg.h"
#include "../platform/fr3_switch_overlay.h"

#include <deko3d.h>
#include <switch.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
void fr3_switch_log(const char *fmt, ...);
void fr3_dk_emit_separate_alpha_blend_enable(DkCmdBuf obj);
void fr3_dk_barrier_l2_then_tex_desc(DkCmdBuf cb);
void fr3_dk_safe_shader_barrier(DkCmdBuf cb);
void fr3_dk_drain_cpu_wc(void);
}

namespace {

static constexpr uint32_t AlignUp(uint32_t v, uint32_t a) {
    return (v + (a - 1u)) & ~(a - 1u);
}

static constexpr uint32_t kDefaultWidth = 1280;
static constexpr uint32_t kDefaultHeight = 720;
static constexpr uint32_t kSwapchainCount = 3;
static constexpr uint32_t kFramesInFlight = 2;
static constexpr uint32_t kCmdMemPerFrame = 8 * 1024 * 1024;    // 8 MiB cmdbuf per in-flight frame
static constexpr uint32_t kUploadPerFrame = 32 * 1024 * 1024;   // 32 MiB dynamic upload ring per frame
static constexpr uint32_t kImageSlabSize  = 16 * 1024 * 1024;   // 16 MiB GPU texture slab
static constexpr uint32_t kMaxImageSlabs  = 32;                 // up to 512 MiB VRAM (+ fence-deferred recycle)
static constexpr uint32_t kBufSlabSize    = 16 * 1024 * 1024;   // 16 MiB persistent static VB/IB slab
static constexpr uint32_t kMaxBufSlabs    = 16;                 // up to 256 MiB static geometry (+ recycle)
static constexpr uint32_t kMaxDescriptors = 4096;
static constexpr uint32_t kMaxSamplers    = 64;

// D3D9 constants used by FR3
static constexpr int D3DFMT_A8R8G8B8 = 21;
static constexpr int D3DFMT_X8R8G8B8 = 22;
static constexpr int D3DFMT_R5G6B5   = 23;
static constexpr int D3DFMT_X1R5G5B5 = 24;
static constexpr int D3DFMT_A1R5G5B5 = 25;
static constexpr int D3DFMT_A4R4G4B4 = 26;
static constexpr int D3DFMT_A8       = 28;
static constexpr int D3DFMT_D24S8    = 75;
static constexpr int D3DFMT_D16      = 80;
static constexpr int D3DFMT_DXT1     = 0x31545844;
static constexpr int D3DFMT_DXT2     = 0x32545844;
static constexpr int D3DFMT_DXT3     = 0x33545844;
static constexpr int D3DFMT_DXT4     = 0x34545844;
static constexpr int D3DFMT_DXT5     = 0x35545844;

static constexpr int D3DPT_POINTLIST     = 1;
static constexpr int D3DPT_LINELIST      = 2;
static constexpr int D3DPT_LINESTRIP     = 3;
static constexpr int D3DPT_TRIANGLELIST  = 4;
static constexpr int D3DPT_TRIANGLESTRIP = 5;
static constexpr int D3DPT_TRIANGLEFAN   = 6;

// Uniform buffer structs matching our compiled GLSL 4.60 shaders
struct alignas(256) VsUboData {
    float c[96][4];
    float misc[4]; // x=flip_y, y=pretransformed_2d, z=inv_w, w=inv_h
};

struct alignas(256) PsUboData {
    float c[32][4];
    float fog_color[4];  // rgb, w=fog_enable
    float alpha_test[4]; // x=alpha_ref, y=alpha_enable, z=0, w=0
};

struct alignas(256) FfpVsUboData {
    float world[16];
    float view[16];
    float proj[16];
    float screen[4];     // 2/w, -2/h, -1, 1
    float flags[4];      // x=pretrans2d, y=lighting, z=fog_start, w=fog_end
    float ambient[4];    // rgb, w=fog_enable
    float light_dir[4];
    float light_diff[4];
    float mat_diff[4];
    float has_color[4];  // x=has_vcolor, y=flip_y
};

struct alignas(256) FfpPsUboData {
    float color_ops[4];    // x=s0, y=s1, z=s2, w=s3
    float alpha_ops[4];    // x=s0, y=s1, z=s2, w=s3
    float stage_arg2[4];   // x=s0_base_is_tfactor, y=s1_arg2, z=s2_arg2, w=s3_arg2
    float stage_proj[4];   // x=s0_proj, y=s1_proj, z=s2_proj, w=s3_proj
    float tfactor[4];
    float fog_color[4];
    float alpha_test[4];   // x=alpha_ref, y=alpha_func (D3DCMPFUNC 1..8)
    float pad[4];
};

// Forward-declared COM object types
struct D3DObject;
struct D3DDevice;
struct D3DBuffer;
struct D3DTexture;
struct D3DQuery;
struct D3DVertexDecl;
struct D3DShaderObj;

// Slab allocator for GPU block-linear images (never 1 DkMemBlock per texture!)
struct ImageSlab {
    DkMemBlock block = nullptr;
    uint32_t offset = 0;
    uint32_t size = 0;
    uint32_t live_count = 0;
};

// Persistent slab allocator for static vertex/index buffers (eliminates per-frame re-upload!)
struct BufSlab {
    DkMemBlock block = nullptr;
    uint8_t *cpu = nullptr;
    DkGpuAddr gpu = 0;
    uint32_t offset = 0;
    uint32_t size = 0;
    uint32_t live_count = 0;
};

struct D3DBuffer {
    void **lpVtbl;
    uint32_t ref_count;
    bool is_index;
    uint32_t byte_size;
    uint32_t usage;
    uint32_t fvf;
    int format;
    std::vector<uint8_t> shadow; // CpuCached shadow (NEVER read WC memory!)
    int static_slab_idx;         // >=0 when promoted into persistent BufSlab
    DkGpuAddr static_gpu_addr;   // GPU address inside persistent BufSlab
    bool ever_relocked;          // Demoted to dynamic upload ring if locked after first upload
    bool dirty;
    uint32_t last_upload_frame;
    DkGpuAddr frame_gpu_addr;
};

struct D3DTexture {
    void **lpVtbl;
    uint32_t ref_count;
    bool is_cube;
    bool is_rt;
    bool is_depth;
    bool is_backbuffer;
    uint32_t width;
    uint32_t height;
    uint32_t levels;
    int d3d_format;
    DkImageFormat dk_format;
    DkImage image;
    DkImageLayout layout;
    bool has_gpu_image;
    int slab_idx;       // owning ImageSlab index (-1 if none/swapchain)
    uint32_t desc_slot; // index in image descriptor heap
    std::vector<uint8_t> cpu_pixels; // staging buffer for LockRect / UnlockRect
    uint32_t cpu_pitch;
    bool dirty;
    bool upload_queued;
    bool needs_rt_barrier;
};

struct D3DVertexElem {
    uint16_t stream;
    uint16_t offset;
    uint8_t type;
    uint8_t method;
    uint8_t usage;
    uint8_t usage_index;
};

struct D3DVertexDecl {
    void **lpVtbl;
    uint32_t ref_count;
    std::vector<DkVtxAttribState> attribs;
    uint32_t stride_hint;
};

struct D3DShaderObj {
    void **lpVtbl;
    uint32_t ref_count;
    bool is_ps;
    int table_index; // index into kFr3VsTable / kFr3PsTable (-1 if unmatched)
};

struct D3DQuery {
    void **lpVtbl;
    uint32_t ref_count;
    int type;
};

struct D3DObject {
    void **lpVtbl;
    uint32_t ref_count;
};

struct D3DDevice {
    void **lpVtbl;
    uint32_t ref_count;
};

// Global deko3d device + D3D9 pipeline state
struct DekoState {
    bool initialized = false;
    uint32_t width = kDefaultWidth;
    uint32_t height = kDefaultHeight;

    DkDevice device = nullptr;
    DkQueue queue = nullptr;
    DkSwapchain swapchain = nullptr;

    DkMemBlock fb_mem = nullptr;
    DkImage fb_images[kSwapchainCount]{};
    DkMemBlock depth_mem = nullptr;
    DkImage depth_image{};

    DkMemBlock shader_mem = nullptr;
    DkShader vs_shaders[32]{};
    DkShader ps_ez_shaders[16]{};
    DkShader ps_at_shaders[16]{};
    DkShader vs_ffp{};
    DkShader ps_ffp_ez{};
    DkShader ps_ffp_at{};
    DkShader vs_ui{};
    DkShader ps_ui{};

    DkMemBlock cmd_mem = nullptr;
    DkCmdBuf cmdbufs[kFramesInFlight]{};
    DkFence fences[kFramesInFlight]{};
    bool fence_used[kFramesInFlight]{};

    DkMemBlock upload_mem = nullptr;
    uint8_t *upload_cpu = nullptr;
    DkGpuAddr upload_gpu = 0;
    uint32_t upload_cursor = 0;

    DkMemBlock desc_mem = nullptr;
    DkImageDescriptor *img_descs = nullptr;
    DkSamplerDescriptor *samp_descs = nullptr;
    DkGpuAddr img_desc_gpu = 0;
    DkGpuAddr samp_desc_gpu = 0;
    uint32_t next_img_desc = 1; // slot 0 reserved for default 1x1 white texture
    std::vector<uint32_t> free_img_descs;
    std::vector<uint32_t> pending_free_img_descs[kFramesInFlight];
    std::vector<int> pending_free_img_slabs[kFramesInFlight];
    std::vector<int> pending_free_buf_slabs[kFramesInFlight];
    std::vector<D3DTexture *> pending_tex_uploads;
    std::vector<uint8_t> mip_discard_buf;

    ImageSlab image_slabs[kMaxImageSlabs]{};
    uint32_t num_image_slabs = 0;
    BufSlab buf_slabs[kMaxBufSlabs]{};
    uint32_t num_buf_slabs = 0;

    bool descs_dirty = false;
    bool static_bufs_dirty = false;
    uint32_t peak_upload_used = 0;
    uint32_t alloc_upload_fails = 0;

    // Frame state
    uint32_t frame_index = 0;
    uint32_t slot_idx = 0;
    int acquired_image = -1;
    DkFence acquire_fence{};
    bool frame_open = false;
    bool in_scene = false;

    // Constant buffer backing slots inside upload ring (for inline 0x8e4 PushConstants!)
    DkMemBlock ubo_mem = nullptr;
    DkGpuAddr ubo_gpu = 0;

    // Default white 1x1 texture
    D3DTexture *white_tex = nullptr;
    D3DTexture backbuffer_wrapper{};
    D3DTexture depth_wrapper{};

    // Current D3D9 pipeline state
    D3DTexture *cur_rt = nullptr;
    D3DTexture *cur_ds = nullptr;
    D3DTexture *bound_tex[8]{};
    D3DBuffer *stream_vb[8]{};
    uint32_t stream_offset[8]{};
    uint32_t stream_stride[8]{};
    D3DBuffer *bound_ib = nullptr;
    D3DVertexDecl *cur_decl = nullptr;
    uint32_t cur_fvf = 0x142;
    D3DShaderObj *cur_vs = nullptr;
    D3DShaderObj *cur_ps = nullptr;

    uint32_t rs[256]{};
    uint32_t tss[8][32]{};
    uint32_t samp[8][16]{};

    VsUboData vs_ubo{};
    PsUboData ps_ubo{};
    FfpVsUboData ffp_vs_ubo{};
    FfpPsUboData ffp_ps_ubo{};

    // Switch Overlay Submenu double-buffered RGBA8 texture (1280x720, uploaded ONLY on dirty gen!)
    DkImage overlay_images[kFramesInFlight]{};
    DkImageLayout overlay_layout{};
    uint32_t overlay_desc_slots[kFramesInFlight]{};
    uint32_t overlay_uploaded_gen[kFramesInFlight]{};
    bool overlay_ready = false;

    uint32_t last_sampler_rev = 0xFFFFFFFFu;
    float smoothed_fps = 60.0f;
    float smoothed_ms = 16.67f;

    DkViewport cur_vp{0.f, 0.f, static_cast<float>(kDefaultWidth), static_cast<float>(kDefaultHeight), 0.f, 1.f};
    bool rt_dirty = true;
    bool vp_is_pretrans = false;
    uint32_t draw_calls_this_frame = 0;
    uint64_t last_present_ticks = 0;
};

DekoState g_dk;
D3DObject g_d3d_obj{};
D3DDevice g_d3d_dev{};

static uint64_t Fnv1a64(const uint8_t *p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

static size_t MeasureD3D9BytecodeSize(const void *bytecode) {
    if (!bytecode) return 0;
    const uint32_t *w = static_cast<const uint32_t *>(bytecode);
    // Walk until 0x0000FFFF end token (bounded safely at 2048 dwords)
    for (size_t i = 1; i < 2048; ++i) {
        if (w[i] == 0x0000FFFFu) {
            return (i + 1) * 4u;
        }
    }
    return 0;
}

static uint32_t D3DFormatBpp(int fmt) {
    switch (fmt) {
        case D3DFMT_A8R8G8B8:
        case D3DFMT_X8R8G8B8:
        case D3DFMT_D24S8:
            return 4;
        case D3DFMT_R5G6B5:
        case D3DFMT_X1R5G5B5:
        case D3DFMT_A1R5G5B5:
        case D3DFMT_A4R4G4B4:
        case D3DFMT_D16:
            return 2;
        case D3DFMT_A8:
            return 1;
        default:
            return 4;
    }
}

static bool IsDxtFormat(int fmt) {
    return fmt == D3DFMT_DXT1 || fmt == D3DFMT_DXT2 || fmt == D3DFMT_DXT3 ||
           fmt == D3DFMT_DXT4 || fmt == D3DFMT_DXT5;
}

static bool Needs16BitToRgba8Expand(int fmt) {
    return fmt == D3DFMT_R5G6B5 || fmt == D3DFMT_X1R5G5B5 ||
           fmt == D3DFMT_A1R5G5B5 || fmt == D3DFMT_A4R4G4B4;
}

static DkImageFormat TranslateD3DFormat(int fmt) {
    switch (fmt) {
        case D3DFMT_DXT1: return DkImageFormat_RGBA_BC1;
        case D3DFMT_DXT2:
        case D3DFMT_DXT3: return DkImageFormat_RGBA_BC2;
        case D3DFMT_DXT4:
        case D3DFMT_DXT5: return DkImageFormat_RGBA_BC3;
        case D3DFMT_A8: return DkImageFormat_R8_Unorm;
        case D3DFMT_D24S8: return DkImageFormat_Z24S8;
        case D3DFMT_D16: return DkImageFormat_Z16;
        // All 16-bit D3D9 packed formats (R5G6B5, X1R5G5B5, A1R5G5B5, A4R4G4B4) have
        // bit layouts incompatible with deko3d/Vulkan RGBA4/RGB5A1/RGB565 -> expand cleanly to RGBA8!
        case D3DFMT_R5G6B5:
        case D3DFMT_X1R5G5B5:
        case D3DFMT_A1R5G5B5:
        case D3DFMT_A4R4G4B4:
        case D3DFMT_A8R8G8B8:
        case D3DFMT_X8R8G8B8:
        default:
            return DkImageFormat_RGBA8_Unorm;
    }
}

static void SetIdentityMat4(float m[16]) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// Allocate from current frame's upload ring (NEVER wraps inside a frame!)
static bool AllocUpload(uint32_t size, uint32_t align, uint8_t **out_cpu, DkGpuAddr *out_gpu) {
    uint32_t slice_base = g_dk.slot_idx * kUploadPerFrame;
    uint32_t cur = AlignUp(g_dk.upload_cursor, align);
    if (cur + size > kUploadPerFrame) {
        if (++g_dk.alloc_upload_fails <= 16u) {
            fr3_switch_log("[DEKO3D] ERROR: AllocUpload OOM! req=%u align=%u cur=%u limit=%u (fails=%u)",
                           size, align, cur, kUploadPerFrame, g_dk.alloc_upload_fails);
        }
        return false;
    }
    g_dk.upload_cursor = cur + size;
    if (g_dk.upload_cursor > g_dk.peak_upload_used) {
        g_dk.peak_upload_used = g_dk.upload_cursor;
    }
    *out_cpu = g_dk.upload_cpu + slice_base + cur;
    *out_gpu = g_dk.upload_gpu + slice_base + cur;
    return true;
}

// Allocate GPU block-linear image storage from 16 MiB slabs (with refcount for fence-deferred recycle)
static bool AllocImageSlab(uint32_t size, uint32_t align, DkMemBlock *out_block, uint32_t *out_offset, int *out_slab_idx) {
    uint32_t aligned_sz = AlignUp(size, std::max<uint32_t>(align, 256u));
    for (uint32_t i = 0; i < g_dk.num_image_slabs; ++i) {
        uint32_t off = AlignUp(g_dk.image_slabs[i].offset, std::max<uint32_t>(align, 256u));
        if (off + aligned_sz <= g_dk.image_slabs[i].size) {
            g_dk.image_slabs[i].offset = off + aligned_sz;
            g_dk.image_slabs[i].live_count++;
            *out_block = g_dk.image_slabs[i].block;
            *out_offset = off;
            if (out_slab_idx) *out_slab_idx = static_cast<int>(i);
            return true;
        }
    }
    if (g_dk.num_image_slabs >= kMaxImageSlabs) {
        fr3_switch_log("[DEKO3D] ERROR: ImageSlabPool exhausted (%u slabs)!", g_dk.num_image_slabs);
        return false;
    }
    uint32_t slab_sz = std::max<uint32_t>(kImageSlabSize, AlignUp(aligned_sz, DK_MEMBLOCK_ALIGNMENT));
    DkMemBlockMaker mm;
    dkMemBlockMakerDefaults(&mm, g_dk.device, slab_sz);
    mm.flags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
    DkMemBlock blk = dkMemBlockCreate(&mm);
    if (!blk) {
        fr3_switch_log("[DEKO3D] ERROR: dkMemBlockCreate failed for ImageSlab (%u B)", slab_sz);
        return false;
    }
    int idx = static_cast<int>(g_dk.num_image_slabs++);
    ImageSlab &s = g_dk.image_slabs[idx];
    s.block = blk;
    s.size = slab_sz;
    s.offset = aligned_sz;
    s.live_count = 1;
    *out_block = blk;
    *out_offset = 0;
    if (out_slab_idx) *out_slab_idx = idx;
    return true;
}

// Allocate persistent GPU storage for static VBs/IBs (256 B aligned to isolate L2 lines)
static bool AllocBufSlab(uint32_t size, uint8_t **out_cpu, DkGpuAddr *out_gpu, int *out_slab_idx) {
    uint32_t aligned_sz = AlignUp(size, 256u);
    for (uint32_t i = 0; i < g_dk.num_buf_slabs; ++i) {
        uint32_t off = AlignUp(g_dk.buf_slabs[i].offset, 256u);
        if (off + aligned_sz <= g_dk.buf_slabs[i].size) {
            g_dk.buf_slabs[i].offset = off + aligned_sz;
            g_dk.buf_slabs[i].live_count++;
            *out_cpu = g_dk.buf_slabs[i].cpu + off;
            *out_gpu = g_dk.buf_slabs[i].gpu + off;
            *out_slab_idx = static_cast<int>(i);
            return true;
        }
    }
    if (g_dk.num_buf_slabs >= kMaxBufSlabs) {
        return false;
    }
    uint32_t slab_sz = std::max<uint32_t>(kBufSlabSize, AlignUp(aligned_sz, DK_MEMBLOCK_ALIGNMENT));
    DkMemBlockMaker mm;
    dkMemBlockMakerDefaults(&mm, g_dk.device, slab_sz);
    mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    DkMemBlock blk = dkMemBlockCreate(&mm);
    if (!blk) return false;
    int idx = static_cast<int>(g_dk.num_buf_slabs++);
    BufSlab &s = g_dk.buf_slabs[idx];
    s.block = blk;
    s.cpu = static_cast<uint8_t *>(dkMemBlockGetCpuAddr(blk));
    s.gpu = dkMemBlockGetGpuAddr(blk);
    s.size = slab_sz;
    s.offset = aligned_sz;
    s.live_count = 1;
    *out_cpu = s.cpu;
    *out_gpu = s.gpu;
    *out_slab_idx = idx;
    return true;
}

static void QueueTextureUpload(D3DTexture *t) {
    if (!t || !t->dirty || t->upload_queued || t->is_depth || t->is_backbuffer || t->cpu_pixels.empty()) return;
    t->upload_queued = true;
    g_dk.pending_tex_uploads.push_back(t);
}

static void CreateGpuImageForTexture(D3DTexture *tex);
static bool RecordTextureCopyNoBarrier(DkCmdBuf cb, D3DTexture *tex, uint32_t *out_bytes);

static void FlushPendingTextureUploads(DkCmdBuf cb) {
    uint32_t uploaded = 0;
    uint32_t total_bytes = 0;
    std::vector<D3DTexture *> deferred;

    if (g_dk.white_tex && g_dk.white_tex->dirty) {
        uint32_t sz = 0;
        if (RecordTextureCopyNoBarrier(cb, g_dk.white_tex, &sz)) {
            uploaded++;
            total_bytes += sz;
        }
    }

    if (!g_dk.pending_tex_uploads.empty()) {
        std::vector<D3DTexture *> batch;
        batch.swap(g_dk.pending_tex_uploads);
        for (D3DTexture *t : batch) {
            if (!t) continue;
            t->upload_queued = false;
            if (!t->dirty || t->cpu_pixels.empty()) continue;
            // Reserve 8 MiB headroom in the 32 MiB ring for per-frame dynamic draws & UI
            if (g_dk.upload_cursor > (kUploadPerFrame - 8u * 1024u * 1024u)) {
                t->upload_queued = true;
                deferred.push_back(t);
                continue;
            }
            uint32_t sz = 0;
            if (RecordTextureCopyNoBarrier(cb, t, &sz)) {
                uploaded++;
                total_bytes += sz;
            }
        }
        if (!deferred.empty()) {
            g_dk.pending_tex_uploads.insert(g_dk.pending_tex_uploads.end(), deferred.begin(), deferred.end());
        }
    }

    if (uploaded > 0 || g_dk.descs_dirty) {
        fr3_dk_drain_cpu_wc();
        fr3_dk_barrier_l2_then_tex_desc(cb);
        g_dk.descs_dirty = false;
        if (uploaded >= 8u) {
            fr3_switch_log("[DEKO3D] Batch uploaded %u tex (%u B), ring=%u/%u B, img_slabs=%u, buf_slabs=%u, descs=%u/%u (free=%zu)",
                           uploaded, total_bytes, g_dk.upload_cursor, kUploadPerFrame,
                           g_dk.num_image_slabs, g_dk.num_buf_slabs,
                           g_dk.next_img_desc, kMaxDescriptors, g_dk.free_img_descs.size());
        }
    }
}

static DkCmdBuf CurrentCmdBuf() {
    return g_dk.cmdbufs[g_dk.slot_idx];
}

static void RebuildSamplersIfDirty(DkCmdBuf cb) {
    if (g_dk.last_sampler_rev == g_fr3_cfg.sampler_rev) return;
    g_dk.last_sampler_rev = g_fr3_cfg.sampler_rev;
    float af = static_cast<float>(g_fr3_cfg.aniso_level);
    if (af < 1.0f) af = 1.0f;
    if (af > 16.0f) af = 16.0f;
    bool allow_lin = (g_fr3_cfg.bilinear_filter != 0);

    for (uint32_t i = 0; i < 8; ++i) {
        DkSampler samp;
        dkSamplerDefaults(&samp);
        bool cu = (i & 1u) != 0;
        bool cv = (i & 2u) != 0;
        bool lin = ((i & 4u) != 0) && allow_lin;
        samp.wrapMode[0] = cu ? DkWrapMode_ClampToEdge : DkWrapMode_Repeat;
        samp.wrapMode[1] = cv ? DkWrapMode_ClampToEdge : DkWrapMode_Repeat;
        samp.minFilter = lin ? DkFilter_Linear : DkFilter_Nearest;
        samp.magFilter = lin ? DkFilter_Linear : DkFilter_Nearest;
        samp.mipFilter = DkMipFilter_None; // All textures use mipLevels=1
        samp.maxAnisotropy = lin ? af : 1.0f;
        dkSamplerDescriptorInitialize(&g_dk.samp_descs[i], &samp);
    }
    fr3_dk_drain_cpu_wc();
    g_dk.descs_dirty = true;
    if (cb) {
        fr3_dk_barrier_l2_then_tex_desc(cb);
        g_dk.descs_dirty = false;
    }
}

static void EnsureFrameOpen() {
    if (!g_dk.initialized || g_dk.frame_open) return;

    g_dk.slot_idx = g_dk.frame_index % kFramesInFlight;
    if (g_dk.fence_used[g_dk.slot_idx]) {
        dkFenceWait(&g_dk.fences[g_dk.slot_idx], -1);
    }

    // Safely reclaim descriptors & slabs retired by this completed GPU frame slot!
    if (!g_dk.pending_free_img_descs[g_dk.slot_idx].empty()) {
        for (uint32_t slot : g_dk.pending_free_img_descs[g_dk.slot_idx]) {
            g_dk.free_img_descs.push_back(slot);
        }
        g_dk.pending_free_img_descs[g_dk.slot_idx].clear();
    }
    if (!g_dk.pending_free_img_slabs[g_dk.slot_idx].empty()) {
        for (int sidx : g_dk.pending_free_img_slabs[g_dk.slot_idx]) {
            if (sidx >= 0 && static_cast<uint32_t>(sidx) < g_dk.num_image_slabs) {
                if (g_dk.image_slabs[sidx].live_count > 0) g_dk.image_slabs[sidx].live_count--;
                if (g_dk.image_slabs[sidx].live_count == 0) g_dk.image_slabs[sidx].offset = 0;
            }
        }
        g_dk.pending_free_img_slabs[g_dk.slot_idx].clear();
    }
    if (!g_dk.pending_free_buf_slabs[g_dk.slot_idx].empty()) {
        for (int sidx : g_dk.pending_free_buf_slabs[g_dk.slot_idx]) {
            if (sidx >= 0 && static_cast<uint32_t>(sidx) < g_dk.num_buf_slabs) {
                if (g_dk.buf_slabs[sidx].live_count > 0) g_dk.buf_slabs[sidx].live_count--;
                if (g_dk.buf_slabs[sidx].live_count == 0) g_dk.buf_slabs[sidx].offset = 0;
            }
        }
        g_dk.pending_free_buf_slabs[g_dk.slot_idx].clear();
    }

    if (!g_dk.swapchain) return;
    g_dk.acquired_image = -1;
    dkSwapchainAcquireImage(g_dk.swapchain, &g_dk.acquired_image, &g_dk.acquire_fence);
    if (g_dk.acquired_image < 0 || g_dk.acquired_image >= static_cast<int>(kSwapchainCount)) {
        fr3_switch_log("[DEKO3D] ERROR: invalid acquired_image=%d", g_dk.acquired_image);
        return;
    }
    g_dk.backbuffer_wrapper.image = g_dk.fb_images[g_dk.acquired_image];
    g_dk.backbuffer_wrapper.has_gpu_image = true;
    g_dk.upload_cursor = 0;
    g_dk.draw_calls_this_frame = 0;

    DkCmdBuf cb = CurrentCmdBuf();
    dkCmdBufClear(cb);
    dkCmdBufAddMemory(cb, g_dk.cmd_mem, g_dk.slot_idx * kCmdMemPerFrame, kCmdMemPerFrame);

    // Mandatory libdeko3d 0.5.0 per-frame safety preamble (L2 flush+inv FIRST, then L1/TIC/TSC/Shader!)
    fr3_dk_emit_separate_alpha_blend_enable(cb);
    fr3_dk_drain_cpu_wc();
    fr3_dk_safe_shader_barrier(cb);
    g_dk.descs_dirty = false;
    g_dk.static_bufs_dirty = false;

    RebuildSamplersIfDirty(cb);

    dkCmdBufBindImageDescriptorSet(cb, g_dk.img_desc_gpu, kMaxDescriptors);
    dkCmdBufBindSamplerDescriptorSet(cb, g_dk.samp_desc_gpu, kMaxSamplers);

    g_dk.frame_open = true;
    g_dk.rt_dirty = true;
    g_dk.vp_is_pretrans = false;

    // Upload all queued textures cleanly at top-of-frame before any 3D draws begin!
    FlushPendingTextureUploads(cb);
}

static void FlushRenderTargets(DkCmdBuf cb, bool is_pretrans = false) {
    if (!g_dk.rt_dirty && g_dk.vp_is_pretrans == is_pretrans) return;
    g_dk.rt_dirty = false;
    g_dk.vp_is_pretrans = is_pretrans;

    D3DTexture *rt = g_dk.cur_rt ? g_dk.cur_rt : &g_dk.backbuffer_wrapper;
    D3DTexture *ds = g_dk.cur_ds ? g_dk.cur_ds : &g_dk.depth_wrapper;

    DkImageView cv{};
    dkImageViewDefaults(&cv, &rt->image);
    const DkImageView *cvs[] = {&cv};
    if (rt && rt->is_rt && !rt->is_backbuffer) {
        rt->needs_rt_barrier = true;
    }

    DkImageView dv{};
    if (ds && ds->has_gpu_image) {
        dkImageViewDefaults(&dv, &ds->image);
        dkCmdBufBindRenderTargets(cb, cvs, 1, &dv);
    } else {
        dkCmdBufBindRenderTargets(cb, cvs, 1, nullptr);
    }

    DkViewport vp;
    DkScissor sc;
    if (is_pretrans) {
        // Direct3D 9 spec: pre-transformed (D3DFVF_XYZRHW / pretrans.vso) vertices are in
        // direct render-target pixel coordinates and bypass viewport scale/offset completely!
        vp = {0.f, 0.f, static_cast<float>(rt->width), static_cast<float>(rt->height), 0.f, 1.f};
        if (rt == &g_dk.backbuffer_wrapper && fr3_cfg_is_43()) {
            sc = {160u, 0u, 960u, rt->height};
        } else {
            sc = {0u, 0u, rt->width, rt->height};
        }
    } else {
        vp = g_dk.cur_vp;
        if (vp.width <= 0.f || vp.height <= 0.f) {
            vp = {0.f, 0.f, static_cast<float>(rt->width), static_cast<float>(rt->height), 0.f, 1.f};
        }
        sc = {
            static_cast<uint32_t>(std::max(0.f, vp.x)),
            static_cast<uint32_t>(std::max(0.f, vp.y)),
            static_cast<uint32_t>(std::max(1.f, vp.width)),
            static_cast<uint32_t>(std::max(1.f, vp.height)),
        };
        if (rt == &g_dk.backbuffer_wrapper && fr3_cfg_is_43()) {
            uint32_t sx0 = std::max<uint32_t>(sc.x, 160u);
            uint32_t sx1 = std::min<uint32_t>(sc.x + sc.width, 1120u);
            sc.x = sx0;
            sc.width = (sx1 > sx0) ? (sx1 - sx0) : 1u;
        }
    }
    dkCmdBufSetViewports(cb, 0, &vp, 1);
    dkCmdBufSetScissors(cb, 0, &sc, 1);
}

static void CreateGpuImageForTexture(D3DTexture *tex) {
    if (tex->has_gpu_image || tex->width == 0 || tex->height == 0) return;

    DkImageLayoutMaker lm;
    dkImageLayoutMakerDefaults(&lm, g_dk.device);
    lm.type = DkImageType_2D;
    lm.format = tex->dk_format;
    lm.dimensions[0] = tex->width;
    lm.dimensions[1] = tex->height;
    lm.dimensions[2] = 1;
    lm.mipLevels = 1; // base level upload (clean & fast)
    lm.flags = DkImageFlags_BlockLinear;
    if (tex->is_rt) {
        lm.flags |= DkImageFlags_UsageRender | DkImageFlags_Usage2DEngine;
    } else if (tex->is_depth) {
        lm.flags |= DkImageFlags_UsageRender;
    }
    // Mandatory libdeko3d 0.5.0 Bug guard: h_blk <= 8 -> force DkTileSize_OneGob!
    uint32_t h_blocks = IsDxtFormat(tex->d3d_format) ? ((tex->height + 3u) / 4u) : tex->height;
    if (h_blocks <= 8u) {
        lm.flags |= DkImageFlags_CustomTileSize;
        lm.tileSize = DkTileSize_OneGob;
    }

    dkImageLayoutInitialize(&tex->layout, &lm);
    uint32_t img_sz = static_cast<uint32_t>(dkImageLayoutGetSize(&tex->layout));
    uint32_t img_align = static_cast<uint32_t>(dkImageLayoutGetAlignment(&tex->layout));
    DkMemBlock blk = nullptr;
    uint32_t off = 0;
    int slab_idx = -1;
    if (!AllocImageSlab(img_sz, img_align, &blk, &off, &slab_idx)) {
        return;
    }
    dkImageInitialize(&tex->image, &tex->layout, blk, off);
    tex->has_gpu_image = true;
    tex->slab_idx = slab_idx;

    if (!tex->is_depth) {
        uint32_t slot = 0;
        bool has_slot = false;
        if (!g_dk.free_img_descs.empty()) {
            slot = g_dk.free_img_descs.back();
            g_dk.free_img_descs.pop_back();
            has_slot = true;
        } else if (g_dk.next_img_desc < kMaxDescriptors) {
            slot = g_dk.next_img_desc++;
            has_slot = true;
        } else {
            fr3_switch_log("[DEKO3D] ERROR: Image descriptor heap exhausted (%u)!", kMaxDescriptors);
        }
        if (has_slot) {
            tex->desc_slot = slot;
            DkImageView view;
            dkImageViewDefaults(&view, &tex->image);
            // CPU-uploaded D3D9 A8R8G8B8 / X8R8G8B8 pixels are BGRA8 in memory -> swizzle on sample.
            // GPU render targets (is_rt) are already rendered in RGBA8 order -> NEVER swap R & B!
            if (tex->is_rt) {
                if (tex->d3d_format == D3DFMT_X8R8G8B8) {
                    view.swizzle[3] = DkImageSwizzle_One;
                }
            } else if (tex->d3d_format == D3DFMT_A8R8G8B8) {
                view.swizzle[0] = DkImageSwizzle_Blue;
                view.swizzle[1] = DkImageSwizzle_Green;
                view.swizzle[2] = DkImageSwizzle_Red;
                view.swizzle[3] = DkImageSwizzle_Alpha;
            } else if (tex->d3d_format == D3DFMT_X8R8G8B8) {
                view.swizzle[0] = DkImageSwizzle_Blue;
                view.swizzle[1] = DkImageSwizzle_Green;
                view.swizzle[2] = DkImageSwizzle_Red;
                view.swizzle[3] = DkImageSwizzle_One;
            } else if (tex->d3d_format == D3DFMT_A8) {
                view.swizzle[0] = DkImageSwizzle_One;
                view.swizzle[1] = DkImageSwizzle_One;
                view.swizzle[2] = DkImageSwizzle_One;
                view.swizzle[3] = DkImageSwizzle_Red;
            }
            dkImageDescriptorInitialize(&g_dk.img_descs[tex->desc_slot], &view, false, false);
            fr3_dk_drain_cpu_wc();
            g_dk.descs_dirty = true;
        }
    }
}

static bool RecordTextureCopyNoBarrier(DkCmdBuf cb, D3DTexture *tex, uint32_t *out_bytes) {
    if (!tex || !tex->dirty || tex->cpu_pixels.empty()) return false;
    CreateGpuImageForTexture(tex);
    if (!tex->has_gpu_image) return false;

    uint8_t *dst_cpu = nullptr;
    DkGpuAddr dst_gpu = 0;
    uint32_t copy_sz = 0;

    if (Needs16BitToRgba8Expand(tex->d3d_format)) {
        const uint32_t npx = tex->width * tex->height;
        copy_sz = npx * 4u;
        if (!AllocUpload(copy_sz, 256u, &dst_cpu, &dst_gpu)) {
            return false;
        }
        const uint16_t *src = reinterpret_cast<const uint16_t *>(tex->cpu_pixels.data());
        const int fmt = tex->d3d_format;
        for (uint32_t i = 0; i < npx; ++i) {
            uint16_t p = src[i];
            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (fmt == D3DFMT_R5G6B5) {
                uint32_t r5 = (p >> 11) & 0x1fu;
                uint32_t g6 = (p >> 5)  & 0x3fu;
                uint32_t b5 =  p        & 0x1fu;
                r = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
                g = static_cast<uint8_t>((g6 << 2) | (g6 >> 4));
                b = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
                a = 255;
            } else if (fmt == D3DFMT_A1R5G5B5 || fmt == D3DFMT_X1R5G5B5) {
                uint32_t a1 = (fmt == D3DFMT_A1R5G5B5) ? ((p >> 15) & 1u) : 1u;
                uint32_t r5 = (p >> 10) & 0x1fu;
                uint32_t g5 = (p >> 5)  & 0x1fu;
                uint32_t b5 =  p        & 0x1fu;
                r = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
                g = static_cast<uint8_t>((g5 << 3) | (g5 >> 2));
                b = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
                a = a1 ? 255 : 0;
            } else { // D3DFMT_A4R4G4B4
                uint32_t a4 = (p >> 12) & 0xfu;
                uint32_t r4 = (p >> 8)  & 0xfu;
                uint32_t g4 = (p >> 4)  & 0xfu;
                uint32_t b4 =  p        & 0xfu;
                r = static_cast<uint8_t>((r4 << 4) | r4);
                g = static_cast<uint8_t>((g4 << 4) | g4);
                b = static_cast<uint8_t>((b4 << 4) | b4);
                a = static_cast<uint8_t>((a4 << 4) | a4);
            }
            dst_cpu[i * 4 + 0] = r;
            dst_cpu[i * 4 + 1] = g;
            dst_cpu[i * 4 + 2] = b;
            dst_cpu[i * 4 + 3] = a;
        }
    } else {
        copy_sz = static_cast<uint32_t>(tex->cpu_pixels.size());
        if (!AllocUpload(copy_sz, 256u, &dst_cpu, &dst_gpu)) {
            return false;
        }
        std::memcpy(dst_cpu, tex->cpu_pixels.data(), copy_sz);
    }

    DkCopyBuf src_buf{dst_gpu, 0, 0}; // rowLength=0, imageHeight=0 uses exact tight layout (avoids byte/pixel trap!)
    DkImageView dst_view;
    dkImageViewDefaults(&dst_view, &tex->image);
    // Mandatory non-null dstRect (Release libdeko3d crashes on NULL!)
    DkImageRect rect{0, 0, 0, tex->width, tex->height, 1};
    dkCmdBufCopyBufferToImage(cb, &src_buf, &dst_view, &rect, 0);
    tex->dirty = false;
    if (out_bytes) *out_bytes = copy_sz;
    return true;
}

static void UploadTextureIfDirty(D3DTexture *tex) {
    if (!tex || !tex->dirty || tex->cpu_pixels.empty()) return;
    EnsureFrameOpen();
    if (!g_dk.frame_open) return;
    DkCmdBuf cb = CurrentCmdBuf();
    uint32_t sz = 0;
    if (RecordTextureCopyNoBarrier(cb, tex, &sz)) {
        fr3_dk_drain_cpu_wc();
        fr3_dk_barrier_l2_then_tex_desc(cb);
        g_dk.descs_dirty = false;
    }
}

static DkBlendOp TranslateBlendOp(uint32_t d3d_op) {
    switch (d3d_op) {
        case 1: return DkBlendOp_Add;
        case 2: return DkBlendOp_Sub;
        case 3: return DkBlendOp_RevSub;
        case 4: return DkBlendOp_Min;
        case 5: return DkBlendOp_Max;
        default: return DkBlendOp_Add;
    }
}

static DkBlendFactor TranslateBlendFactor(uint32_t d3d_bf) {
    switch (d3d_bf) {
        case 1: return DkBlendFactor_Zero;
        case 2: return DkBlendFactor_One;
        case 3: return DkBlendFactor_SrcColor;
        case 4: return DkBlendFactor_InvSrcColor;
        case 5: return DkBlendFactor_SrcAlpha;
        case 6: return DkBlendFactor_InvSrcAlpha;
        case 7: return DkBlendFactor_DstAlpha;
        case 8: return DkBlendFactor_InvDstAlpha;
        case 9: return DkBlendFactor_DstColor;
        case 10: return DkBlendFactor_InvDstColor;
        case 11: return DkBlendFactor_SrcAlphaSaturate;
        default: return DkBlendFactor_One;
    }
}

static DkCompareOp TranslateCompareOp(uint32_t d3d_cmp) {
    switch (d3d_cmp) {
        case 1: return DkCompareOp_Never;
        case 2: return DkCompareOp_Less;
        case 3: return DkCompareOp_Equal;
        case 4: return DkCompareOp_Lequal;
        case 5: return DkCompareOp_Greater;
        case 6: return DkCompareOp_NotEqual;
        case 7: return DkCompareOp_Gequal;
        case 8: return DkCompareOp_Always;
        default: return DkCompareOp_Lequal;
    }
}

static DkPrimitive TranslatePrimitive(int pt) {
    switch (pt) {
        case D3DPT_POINTLIST: return DkPrimitive_Points;
        case D3DPT_LINELIST: return DkPrimitive_Lines;
        case D3DPT_LINESTRIP: return DkPrimitive_LineStrip;
        case D3DPT_TRIANGLELIST: return DkPrimitive_Triangles;
        case D3DPT_TRIANGLESTRIP: return DkPrimitive_TriangleStrip;
        case D3DPT_TRIANGLEFAN: return DkPrimitive_TriangleFan;
        default: return DkPrimitive_Triangles;
    }
}

static uint32_t PrimCountToVertCount(int pt, uint32_t prim_count) {
    switch (pt) {
        case D3DPT_POINTLIST: return prim_count;
        case D3DPT_LINELIST: return prim_count * 2u;
        case D3DPT_LINESTRIP: return prim_count + 1u;
        case D3DPT_TRIANGLELIST: return prim_count * 3u;
        case D3DPT_TRIANGLESTRIP:
        case D3DPT_TRIANGLEFAN: return prim_count + 2u;
        default: return prim_count * 3u;
    }
}

static void BindCommonDrawState(DkCmdBuf cb, bool use_fvf_fallback, uint32_t fvf_override) {
    bool use_vs_prog_early = (!use_fvf_fallback && g_dk.cur_vs && g_dk.cur_vs->table_index >= 0);
    uint32_t eff_fvf_early = fvf_override ? fvf_override : g_dk.cur_fvf;
    bool is_pretrans = use_vs_prog_early ? (g_dk.cur_vs->table_index == 14) : ((eff_fvf_early & 0x04u) != 0);
    FlushRenderTargets(cb, is_pretrans);

    // Upload any dirty bound textures & flush RT->texture / descriptor / static-buf barriers
    bool need_rt_barrier = false;
    for (int s = 0; s < 4; ++s) {
        if (g_dk.bound_tex[s]) {
            if (g_dk.bound_tex[s]->dirty) {
                UploadTextureIfDirty(g_dk.bound_tex[s]);
            }
            if (g_dk.bound_tex[s]->needs_rt_barrier) {
                g_dk.bound_tex[s]->needs_rt_barrier = false;
                need_rt_barrier = true;
            }
        }
    }
    if (need_rt_barrier || g_dk.descs_dirty || g_dk.static_bufs_dirty) {
        fr3_dk_drain_cpu_wc();
        fr3_dk_barrier_l2_then_tex_desc(cb);
        g_dk.descs_dirty = false;
        g_dk.static_bufs_dirty = false;
    }

    // Rasterizer state
    DkRasterizerState rast;
    dkRasterizerStateDefaults(&rast);
    uint32_t cull = g_dk.rs[0x16]; // D3DRS_CULLMODE: 1=NONE, 2=CW, 3=CCW
    if (cull == 1) rast.cullMode = DkFace_None;
    else if (cull == 2) rast.cullMode = DkFace_Front;
    else rast.cullMode = DkFace_Back;
    rast.frontFace = DkFrontFace_CW;
    dkCmdBufBindRasterizerState(cb, &rast);

    // Depth-stencil state (deko3d defaults ON/ON, so always bind explicitly!)
    DkDepthStencilState ds;
    dkDepthStencilStateDefaults(&ds);
    ds.depthTestEnable = (g_dk.rs[7] != 0);     // D3DRS_ZENABLE
    ds.depthWriteEnable = (g_dk.rs[0xe] != 0);  // D3DRS_ZWRITEENABLE
    ds.depthCompareOp = TranslateCompareOp(g_dk.rs[0x17] ? g_dk.rs[0x17] : 4); // D3DRS_ZFUNC
    dkCmdBufBindDepthStencilState(cb, &ds);

    // Blend & color write state
    DkColorState cs;
    dkColorStateDefaults(&cs);
    bool blend_en = (g_dk.rs[0x1b] != 0); // D3DRS_ALPHABLENDENABLE
    dkColorStateSetBlendEnable(&cs, 0, blend_en);
    dkCmdBufBindColorState(cb, &cs);

    if (blend_en) {
        DkBlendState bs;
        dkBlendStateDefaults(&bs);
        DkBlendOp bop = TranslateBlendOp(g_dk.rs[0xab] ? g_dk.rs[0xab] : 1u);
        bs.colorBlendOp = bop;
        bs.alphaBlendOp = bop;
        bs.srcColorBlendFactor = TranslateBlendFactor(g_dk.rs[0x13] ? g_dk.rs[0x13] : 5);
        bs.dstColorBlendFactor = TranslateBlendFactor(g_dk.rs[0x14] ? g_dk.rs[0x14] : 6);
        bs.srcAlphaBlendFactor = bs.srcColorBlendFactor;
        bs.dstAlphaBlendFactor = bs.dstColorBlendFactor;
        dkCmdBufBindBlendStates(cb, 0, &bs, 1);
    }

    DkColorWriteState cws;
    dkColorWriteStateDefaults(&cws);
    uint32_t cwm = g_dk.rs[0xa8]; // D3DRS_COLORWRITEENABLE (0xf default)
    dkColorWriteStateSetMask(&cws, 0, cwm & 0xfu);
    dkCmdBufBindColorWriteState(cb, &cws);

    // Bind textures & samplers (slots 0..3)
    DkResHandle handles[4];
    for (int s = 0; s < 4; ++s) {
        uint32_t img_id = (g_dk.bound_tex[s] && g_dk.bound_tex[s]->has_gpu_image)
                              ? g_dk.bound_tex[s]->desc_slot
                              : 0u;
        // Sampler index: bit0=clampU, bit1=clampV, bit2=linear
        uint32_t cu = (g_dk.samp[s][1] == 3) ? 1u : 0u;
        uint32_t cv = (g_dk.samp[s][2] == 3) ? 2u : 0u;
        uint32_t lin = (g_dk.samp[s][5] != 1) ? 4u : 0u;
        uint32_t samp_id = cu | cv | lin;
        handles[s] = dkMakeTextureHandle(img_id, samp_id);
    }
    dkCmdBufBindTextures(cb, DkStage_Fragment, 0, handles, 4);

    // Select VS + PS shaders (EarlyZ vs AlphaTest!)
    uint32_t raw_afunc = g_dk.rs[0x19] ? g_dk.rs[0x19] : 8u; // D3DRS_ALPHAFUNC (default ALWAYS=8)
    bool alpha_test = (g_dk.rs[0xf] != 0) && (raw_afunc != 8u); // D3DRS_ALPHATESTENABLE
    float alpha_ref = static_cast<float>(g_dk.rs[0x18] & 0xffu) / 255.0f;
    float alpha_func_f = alpha_test ? static_cast<float>(raw_afunc) : 0.0f;
    uint32_t fog_c = g_dk.rs[0x22]; // D3DRS_FOGCOLOR (ARGB)
    float fog_r = ((fog_c >> 16) & 0xffu) / 255.0f;
    float fog_g = ((fog_c >> 8) & 0xffu) / 255.0f;
    float fog_b = (fog_c & 0xffu) / 255.0f;
    float fog_en = (g_dk.rs[0x1c] != 0) ? 1.0f : 0.0f;

    bool use_vs_prog = (!use_fvf_fallback && g_dk.cur_vs && g_dk.cur_vs->table_index >= 0);
    bool use_ps_prog = (!use_fvf_fallback && g_dk.cur_ps && g_dk.cur_ps->table_index >= 0);

    const DkShader *vs_ptr = use_vs_prog ? &g_dk.vs_shaders[g_dk.cur_vs->table_index] : &g_dk.vs_ffp;
    const DkShader *ps_ptr = use_ps_prog
        ? (alpha_test ? &g_dk.ps_at_shaders[g_dk.cur_ps->table_index] : &g_dk.ps_ez_shaders[g_dk.cur_ps->table_index])
        : (alpha_test ? &g_dk.ps_ffp_at : &g_dk.ps_ffp_ez);

    const DkShader *shaders[2] = {vs_ptr, ps_ptr};
    dkCmdBufBindShaders(cb, DkStageFlag_GraphicsMask, shaders, 2);

    // Push constants via inline 0x8e4 (direct_ubo=0 — mandatory for Tegra X1!)
    if (use_vs_prog) {
        g_dk.vs_ubo.misc[0] = 1.0f; // Verified on Ryujinx Vulkan: +1 maps top (+1 NDC) to upper-left
        g_dk.vs_ubo.misc[1] = (g_dk.cur_vs->table_index == 14) ? 1.0f : 0.0f; // pretrans.vso
        g_dk.vs_ubo.misc[2] = 1.0f / static_cast<float>(g_dk.cur_rt ? g_dk.cur_rt->width : g_dk.width);
        g_dk.vs_ubo.misc[3] = 1.0f / static_cast<float>(g_dk.cur_rt ? g_dk.cur_rt->height : g_dk.height);
        dkCmdBufBindUniformBuffer(cb, DkStage_Vertex, 0, g_dk.ubo_gpu, sizeof(VsUboData));
        dkCmdBufPushConstants(cb, g_dk.ubo_gpu, sizeof(VsUboData), 0, sizeof(VsUboData), &g_dk.vs_ubo);
    } else {
        uint32_t fvf = fvf_override ? fvf_override : g_dk.cur_fvf;
        bool pretrans = ((fvf & 0x04u) != 0); // D3DFVF_XYZRHW
        bool has_col  = ((fvf & 0x40u) != 0); // D3DFVF_DIFFUSE
        float rtw = static_cast<float>(g_dk.cur_rt ? g_dk.cur_rt->width : g_dk.width);
        float rth = static_cast<float>(g_dk.cur_rt ? g_dk.cur_rt->height : g_dk.height);
        g_dk.ffp_vs_ubo.screen[0] = 2.0f / rtw;
        g_dk.ffp_vs_ubo.screen[1] = -2.0f / rth;
        g_dk.ffp_vs_ubo.screen[2] = -1.0f;
        g_dk.ffp_vs_ubo.screen[3] = 1.0f;
        g_dk.ffp_vs_ubo.flags[0] = pretrans ? 1.0f : 0.0f;
        g_dk.ffp_vs_ubo.flags[1] = (g_dk.rs[0x89] != 0) ? 1.0f : 0.0f;
        g_dk.ffp_vs_ubo.ambient[3] = fog_en;
        g_dk.ffp_vs_ubo.has_color[0] = has_col ? 1.0f : 0.0f;
        // Verified visually on Switch deko3d: screen=(2/w, -2/h, -1, 1) maps y=0->+1 (top), y=h->-1 (bottom)
        g_dk.ffp_vs_ubo.has_color[1] = 1.0f;
        dkCmdBufBindUniformBuffer(cb, DkStage_Vertex, 0, g_dk.ubo_gpu, sizeof(FfpVsUboData));
        dkCmdBufPushConstants(cb, g_dk.ubo_gpu, sizeof(FfpVsUboData), 0, sizeof(FfpVsUboData), &g_dk.ffp_vs_ubo);
    }

    DkGpuAddr ps_ubo_gpu = g_dk.ubo_gpu + 2048u;
    if (use_ps_prog) {
        g_dk.ps_ubo.fog_color[0] = fog_r;
        g_dk.ps_ubo.fog_color[1] = fog_g;
        g_dk.ps_ubo.fog_color[2] = fog_b;
        g_dk.ps_ubo.fog_color[3] = fog_en;
        g_dk.ps_ubo.alpha_test[0] = alpha_ref;
        g_dk.ps_ubo.alpha_test[1] = alpha_func_f;
        dkCmdBufBindUniformBuffer(cb, DkStage_Fragment, 1, ps_ubo_gpu, sizeof(PsUboData));
        dkCmdBufPushConstants(cb, ps_ubo_gpu, sizeof(PsUboData), 0, sizeof(PsUboData), &g_dk.ps_ubo);
    } else {
        auto encode_color_op = [](int s) -> float {
            uint32_t cop = g_dk.tss[s][1]; // D3DTSS_COLOROP
            if (cop <= 1 || !g_dk.bound_tex[s]) return 0.0f;
            if (cop == 0x1a) return 9.0f;  // D3DTOP_LERP (26)
            if (cop == 0x19) return 8.0f;  // D3DTOP_MULTIPLYADD (25)
            if (cop == 0x0d) return 7.0f;  // D3DTOP_BLENDTEXTUREALPHA (13)
            if (cop == 0x0a) return 6.0f;  // D3DTOP_SUBTRACT (10)
            if (cop == 5)    return 5.0f;  // D3DTOP_MODULATE2X (5)
            if (cop == 3)    return 4.0f;  // D3DTOP_SELECTARG2 (3)
            if (cop == 7)    return 3.0f;  // D3DTOP_ADD (7)
            if (cop == 2) {
                uint32_t a1 = g_dk.tss[s][2] & 0xfu;
                return (a1 == 2u) ? 2.0f : 0.0f; // TEX vs CURRENT
            }
            return 1.0f;                   // D3DTOP_MODULATE (4)
        };
        auto encode_alpha_op = [](int s) -> float {
            uint32_t aop = g_dk.tss[s][4]; // D3DTSS_ALPHAOP
            if (aop <= 1 || !g_dk.bound_tex[s]) return 0.0f;
            if (aop == 0x19) return 4.0f;  // D3DTOP_MULTIPLYADD (25: CUR.a + TEX.a * ARG2.a)
            if (aop == 7)    return 5.0f;  // D3DTOP_ADD (7)
            if (aop == 3) {                // D3DTOP_SELECTARG2 (3)
                uint32_t a2 = g_dk.tss[s][6] & 0xfu;
                return (a2 == 1u) ? 0.0f : 3.0f; // keep CURRENT vs ARG2
            }
            if (aop == 2) {                // D3DTOP_SELECTARG1 (2)
                uint32_t a1 = g_dk.tss[s][5] & 0xfu;
                return (a1 == 2u) ? 2.0f : 0.0f; // TEX.a vs CURRENT.a
            }
            return 1.0f;                   // D3DTOP_MODULATE (4)
        };
        auto encode_stage_arg2 = [](int s) -> float {
            // Prefer explicit COLORARG2 if COLOROP uses it, else ALPHAARG2 (e.g. 4-tap shadow blur uses DIFFUSE!)
            uint32_t cop = g_dk.tss[s][1];
            uint32_t aop = g_dk.tss[s][4];
            uint32_t a2 = (cop == 0x19 || cop == 0x1a || cop == 3)
                              ? (g_dk.tss[s][3] & 0xfu)
                              : ((aop == 0x19 || aop == 4 || aop == 3) ? (g_dk.tss[s][6] & 0xfu) : (g_dk.tss[s][3] & 0xfu));
            if (a2 == 0u) return 3.0f; // D3DTA_DIFFUSE
            if (a2 == 4u) return 2.0f; // D3DTA_SPECULAR
            if (a2 == 3u) return 1.0f; // D3DTA_TFACTOR
            return 0.0f;               // D3DTA_CURRENT
        };
        bool color_stopped = false;
        bool alpha_stopped = false;
        for (int s = 0; s < 4; ++s) {
            // D3D9 spec: D3DTSS_COLOROP == D3DTOP_DISABLE (1) immediately disables stage s
            // and ALL higher stages (for both color AND alpha). Prevents stale stages 2..3
            // left by 3dshadow.c (4-tap blur) from overwriting 1-stage track/tree RGB!
            if (g_dk.tss[s][1] <= 1u) {
                color_stopped = true;
                alpha_stopped = true;
            } else if (g_dk.tss[s][4] <= 1u) {
                alpha_stopped = true;
            }
            g_dk.ffp_ps_ubo.color_ops[s] = color_stopped ? 0.0f : encode_color_op(s);
            g_dk.ffp_ps_ubo.alpha_ops[s] = alpha_stopped ? 0.0f : encode_alpha_op(s);
            g_dk.ffp_ps_ubo.stage_proj[s] = (!color_stopped && (g_dk.tss[s][0x18] & 0x100u) != 0) ? 1.0f : 0.0f;
        }
        g_dk.ffp_ps_ubo.stage_arg2[0] = ((g_dk.tss[0][2] & 0xfu) == 3u || (g_dk.tss[0][3] & 0xfu) == 3u) ? 1.0f : 0.0f;
        g_dk.ffp_ps_ubo.stage_arg2[1] = encode_stage_arg2(1);
        g_dk.ffp_ps_ubo.stage_arg2[2] = encode_stage_arg2(2);
        g_dk.ffp_ps_ubo.stage_arg2[3] = encode_stage_arg2(3);
        uint32_t tf = g_dk.rs[0x3c]; // D3DRS_TEXTUREFACTOR
        g_dk.ffp_ps_ubo.tfactor[0] = ((tf >> 16) & 0xffu) / 255.0f;
        g_dk.ffp_ps_ubo.tfactor[1] = ((tf >> 8) & 0xffu) / 255.0f;
        g_dk.ffp_ps_ubo.tfactor[2] = (tf & 0xffu) / 255.0f;
        g_dk.ffp_ps_ubo.tfactor[3] = ((tf >> 24) & 0xffu) / 255.0f;
        g_dk.ffp_ps_ubo.fog_color[0] = fog_r;
        g_dk.ffp_ps_ubo.fog_color[1] = fog_g;
        g_dk.ffp_ps_ubo.fog_color[2] = fog_b;
        g_dk.ffp_ps_ubo.fog_color[3] = fog_en;
        g_dk.ffp_ps_ubo.alpha_test[0] = alpha_ref;
        g_dk.ffp_ps_ubo.alpha_test[1] = alpha_func_f;
        dkCmdBufBindUniformBuffer(cb, DkStage_Fragment, 1, ps_ubo_gpu, sizeof(FfpPsUboData));
        dkCmdBufPushConstants(cb, ps_ubo_gpu, sizeof(FfpPsUboData), 0, sizeof(FfpPsUboData), &g_dk.ffp_ps_ubo);
    }

    // Bind vertex attribute layout (either VertexDeclaration or FVF, locations 0..10)
    DkVtxAttribState attribs[11]{};
    for (int i = 0; i < 11; ++i) {
        attribs[i].bufferId = 0;
        attribs[i].isFixed = 1;
        attribs[i].size = DkVtxAttribSize_4x32;
        attribs[i].type = DkVtxAttribType_Float;
    }

    if (!use_fvf_fallback && g_dk.cur_decl && !g_dk.cur_decl->attribs.empty()) {
        for (size_t i = 0; i < g_dk.cur_decl->attribs.size() && i < 11; ++i) {
            attribs[i] = g_dk.cur_decl->attribs[i];
        }
    } else {
        uint32_t fvf = fvf_override ? fvf_override : g_dk.cur_fvf;
        uint32_t off = 0;
        if (fvf & 0x04u) { // XYZRHW
            attribs[0] = {0, 0, off, DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0};
            off += 16;
        } else { // XYZ
            attribs[0] = {0, 0, off, DkVtxAttribSize_3x32, DkVtxAttribType_Float, 0};
            off += 12;
        }
        if (fvf & 0x10u) { // NORMAL
            attribs[3] = {0, 0, off, DkVtxAttribSize_3x32, DkVtxAttribType_Float, 0};
            off += 12;
        }
        if (fvf & 0x40u) { // DIFFUSE (D3DCOLOR BGRA -> uploaded isBgra=0, swizzled .bgra in VS!)
            attribs[5] = {0, 0, off, DkVtxAttribSize_4x8, DkVtxAttribType_Unorm, 0};
            off += 4;
        }
        if (fvf & 0x80u) { // SPECULAR (D3DCOLOR BGRA -> uploaded isBgra=0, swizzled .bgra in VS!)
            attribs[6] = {0, 0, off, DkVtxAttribSize_4x8, DkVtxAttribType_Unorm, 0};
            off += 4;
        }
        uint32_t tex_cnt = (fvf >> 8) & 0xfu;
        for (uint32_t t = 0; t < tex_cnt && t < 4; ++t) {
            attribs[7 + t] = {0, 0, off, DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0};
            off += 8;
        }
    }
    dkCmdBufBindVtxAttribState(cb, attribs, 11);
}

static DkGpuAddr UploadBufferForFrame(D3DBuffer *buf) {
    if (!buf || buf->shadow.empty()) return 0;
    // Fast path 1: already promoted to persistent static GPU slab
    if (!buf->dirty && buf->static_gpu_addr != 0) {
        return buf->static_gpu_addr;
    }
    // Fast path 2: promote non-dynamic static VBs/IBs (usage does NOT have D3DUSAGE_DYNAMIC=0x200)
    if ((buf->usage & 0x200u) == 0u && !buf->ever_relocked && buf->static_slab_idx < 0) {
        uint8_t *slab_cpu = nullptr;
        DkGpuAddr slab_gpu = 0;
        int slab_idx = -1;
        if (AllocBufSlab(buf->byte_size, &slab_cpu, &slab_gpu, &slab_idx)) {
            std::memcpy(slab_cpu, buf->shadow.data(), buf->byte_size);
            buf->static_slab_idx = slab_idx;
            buf->static_gpu_addr = slab_gpu;
            buf->dirty = false;
            fr3_dk_drain_cpu_wc();
            g_dk.static_bufs_dirty = true;
            return slab_gpu;
        }
    }
    // Fast path 3: dynamic buffer already uploaded this frame
    if (!buf->dirty && buf->last_upload_frame == g_dk.frame_index && buf->frame_gpu_addr != 0) {
        return buf->frame_gpu_addr;
    }
    uint8_t *dst_cpu = nullptr;
    DkGpuAddr dst_gpu = 0;
    if (!AllocUpload(buf->byte_size, 256u, &dst_cpu, &dst_gpu)) {
        return 0;
    }
    std::memcpy(dst_cpu, buf->shadow.data(), buf->byte_size);
    buf->dirty = false;
    buf->last_upload_frame = g_dk.frame_index;
    buf->frame_gpu_addr = dst_gpu;
    return dst_gpu;
}

// ============================================================================
// COM Vtable Implementations (IDirect3D9, IDirect3DDevice9, Buffer, Texture, Query)
// ============================================================================

static unsigned long Buf_Release(D3DBuffer *b) {
    if (!b) return 0;
    if (--b->ref_count == 0) {
        if (b->static_slab_idx >= 0) {
            g_dk.pending_free_buf_slabs[g_dk.slot_idx].push_back(b->static_slab_idx);
            b->static_slab_idx = -1;
            b->static_gpu_addr = 0;
        }
        for (int s = 0; s < 8; ++s) {
            if (g_dk.stream_vb[s] == b) g_dk.stream_vb[s] = nullptr;
        }
        if (g_dk.bound_ib == b) g_dk.bound_ib = nullptr;
        delete b;
        return 0;
    }
    return b->ref_count;
}
static void Buf_PreLoad(D3DBuffer * /*b*/) {}
static long Buf_Lock(D3DBuffer *b, int offset, int size, void **data, int /*flags*/) {
    if (!b || !data) return -1;
    if (offset < 0 || static_cast<uint32_t>(offset) >= b->byte_size) offset = 0;
    (void)size;
    if (b->static_slab_idx >= 0) {
        // Mutating a previously static buffer -> defer-free static slab ref and fall back to ring
        g_dk.pending_free_buf_slabs[g_dk.slot_idx].push_back(b->static_slab_idx);
        b->static_slab_idx = -1;
        b->static_gpu_addr = 0;
        b->ever_relocked = true;
    }
    *data = b->shadow.data() + offset;
    b->dirty = true;
    return 0;
}
static long Buf_Unlock(D3DBuffer *b) {
    if (b) b->dirty = true;
    return 0;
}

static void *g_buf_vtbl[16];

static long Tex_Release(D3DTexture *t) {
    if (!t || t->is_backbuffer) return 0;
    if (--t->ref_count == 0) {
        if (t->upload_queued) {
            auto &q = g_dk.pending_tex_uploads;
            q.erase(std::remove(q.begin(), q.end(), t), q.end());
            t->upload_queued = false;
        }
        if (!t->is_depth && t->has_gpu_image && t->desc_slot > 0) {
            // Defer descriptor slot reuse until this GPU frame's fence retires!
            g_dk.pending_free_img_descs[g_dk.slot_idx].push_back(t->desc_slot);
        }
        if (t->slab_idx >= 0) {
            g_dk.pending_free_img_slabs[g_dk.slot_idx].push_back(t->slab_idx);
            t->slab_idx = -1;
        }
        for (int s = 0; s < 8; ++s) {
            if (g_dk.bound_tex[s] == t) g_dk.bound_tex[s] = nullptr;
        }
        delete t;
        return 0;
    }
    return static_cast<long>(t->ref_count);
}
static void Tex_PreLoad(D3DTexture *t) {
    if (t && t->dirty) QueueTextureUpload(t);
}
static long Tex_GetSurfaceLevel(D3DTexture *t, unsigned int /*level*/, D3DTexture **surf) {
    if (!t || !surf) return -1;
    t->ref_count++;
    *surf = t;
    return 0;
}

static void *g_tex_vtbl[24];

static unsigned long Res_Release(void *obj) {
    if (!obj) return 0;
    auto *sh = static_cast<D3DShaderObj *>(obj);
    if (--sh->ref_count == 0) {
        delete sh;
        return 0;
    }
    return sh->ref_count;
}
static void *g_res_vtbl[8];

static unsigned long Query_Release(D3DQuery *q) {
    if (!q) return 0;
    if (--q->ref_count == 0) {
        delete q;
        return 0;
    }
    return q->ref_count;
}
static long Query_Issue(D3DQuery * /*q*/, int /*flags*/) { return 0; }
static long Query_GetData(D3DQuery * /*q*/, void *data, int size, int /*flags*/) {
    if (data && size >= 4) {
        uint32_t visible = 1000u;
        std::memcpy(data, &visible, 4);
    }
    return 0; // S_OK
}
static void *g_query_vtbl[12];

// IDirect3D9 methods
struct D3DDisplayMode {
    uint32_t Width;
    uint32_t Height;
    uint32_t RefreshRate;
    int Format;
};

static long D3D9_GetAdapterDisplayMode(D3DObject * /*d3d*/, int /*adapter*/, D3DDisplayMode *mode) {
    if (mode) {
        mode->Width = g_dk.width;
        mode->Height = g_dk.height;
        mode->RefreshRate = 60;
        mode->Format = D3DFMT_X8R8G8B8;
    }
    return 0;
}
static long D3D9_CheckDeviceType(D3DObject *, int, int, int, int, int) { return 0; }
static long D3D9_CheckDeviceFormat(D3DObject *, int, int, int, int, int, int format) {
    // Support standard RGB/DXT/Depth formats cleanly
    switch (format) {
        case D3DFMT_A8R8G8B8:
        case D3DFMT_X8R8G8B8:
        case D3DFMT_R5G6B5:
        case D3DFMT_X1R5G5B5:
        case D3DFMT_A1R5G5B5:
        case D3DFMT_A4R4G4B4:
        case D3DFMT_A8:
        case D3DFMT_DXT1:
        case D3DFMT_DXT2:
        case D3DFMT_DXT3:
        case D3DFMT_DXT4:
        case D3DFMT_DXT5:
        case D3DFMT_D24S8:
        case D3DFMT_D16:
            return 0;
        default:
            return -1;
    }
}
static long D3D9_CheckDepthStencilMatch(D3DObject *, int, int, int, int, int) { return 0; }

// Matches d3dcaps.c D3D_CAPS (304 bytes of uint32_t)
struct D3DCaps9 {
    int DeviceType;
    uint32_t AdapterOrdinal;
    uint32_t Caps, Caps2, Caps3, PresentationIntervals, CursorCaps;
    uint32_t DevCaps, PrimitiveMiscCaps, RasterCaps, ZCmpCaps;
    uint32_t SrcBlendCaps, DestBlendCaps, AlphaCmpCaps, ShadeCaps;
    uint32_t TextureCaps, TextureFilterCaps, CubeTextureFilterCaps, VolumeTextureFilterCaps;
    uint32_t TextureAddressCaps, VolumeTextureAddressCaps, LineCaps;
    int MaxTextureWidth, MaxTextureHeight;
    uint32_t x_60[12];
    uint32_t TextureOpCaps;
    uint32_t MaxTextureBlendStages;
    int MaxSimultaneousTextures;
    uint32_t x_9c[10];
    uint32_t VertexShaderVersion;
    uint32_t MaxVertexShaderConst;
    uint32_t PixelShaderVersion;
    uint32_t x_d0[24];
};

static void FillSwitchCaps(D3DCaps9 *caps) {
    if (!caps) return;
    std::memset(caps, 0, sizeof(*caps));
    caps->DeviceType = 1; // HAL
    caps->DevCaps = 0x00010000u | 0x00020000u | 0x00040000u; // HWTRANSFORMANDLIGHT | PUREDEVICE
    caps->PrimitiveMiscCaps = 0x00000080u | 0x00000800u;     // COLORWRITEENABLE | BLENDOP
    caps->RasterCaps = 0x00000100u | 0x00000080u;            // FOGTABLE | FOGVERTEX
    caps->SrcBlendCaps = 0x1FFFu;
    caps->DestBlendCaps = 0x1FFFu;
    caps->TextureCaps = 0x00000001u | 0x00000002u | 0x00000004u | 0x00000800u; // PERSP|ALPHA|CUBEMAP
    caps->TextureFilterCaps = 0x03030700u;
    caps->TextureOpCaps = 0xFFFFFFFFu;
    caps->MaxTextureWidth = 4096;
    caps->MaxTextureHeight = 4096;
    caps->MaxTextureBlendStages = 8;
    caps->MaxSimultaneousTextures = 8;
    caps->VertexShaderVersion = 0xFFFE0101u; // vs_1_1
    caps->MaxVertexShaderConst = 96;
    caps->PixelShaderVersion = 0xFFFF0200u;  // ps_2_0
}

static long D3D9_GetDeviceCaps(D3DObject *, int, int, D3DCaps9 *caps) {
    FillSwitchCaps(caps);
    return 0;
}

static void *g_d3d9_vtbl[20];

// IDirect3DDevice9 methods (slots 0..118)
static unsigned long Dev_Release(D3DDevice *) { return 1; }
static long Dev_GetDeviceCaps(D3DDevice *, D3DCaps9 *caps) { FillSwitchCaps(caps); return 0; }
static long Dev_GetBackBuffer(D3DDevice *, int, int, int, void **surf) {
    if (surf) *surf = &g_dk.backbuffer_wrapper;
    return 0;
}

static long Dev_CreateTexture(D3DDevice *, int width, int height, int levels, int usage, int format, int /*pool*/,
                              D3DTexture **out_tex, void * /*handle*/) {
    if (!out_tex) return -1;
    auto *t = new D3DTexture{};
    t->lpVtbl = g_tex_vtbl;
    t->ref_count = 1;
    t->slab_idx = -1;
    t->width = static_cast<uint32_t>(std::max(1, width));
    t->height = static_cast<uint32_t>(std::max(1, height));
    t->levels = static_cast<uint32_t>(std::max(1, levels));
    t->is_rt = ((usage & 1) != 0);
    t->d3d_format = format;
    t->dk_format = TranslateD3DFormat(format);
    if (IsDxtFormat(format)) {
        uint32_t bw = (t->width + 3u) / 4u;
        uint32_t bh = (t->height + 3u) / 4u;
        uint32_t bpb = (format == D3DFMT_DXT1) ? 8u : 16u;
        t->cpu_pitch = bw * bpb;
        t->cpu_pixels.resize(t->cpu_pitch * bh, 0);
    } else {
        t->cpu_pitch = t->width * D3DFormatBpp(format);
        t->cpu_pixels.resize(t->cpu_pitch * t->height, 0);
    }
    CreateGpuImageForTexture(t);
    *out_tex = t;
    return 0;
}

static long Dev_CreateCubeTexture(D3DDevice *dev, int size, int levels, int usage, int format, int pool,
                                  D3DTexture **out_tex, void *handle) {
    long rc = Dev_CreateTexture(dev, size, size, levels, usage, format, pool, out_tex, handle);
    if (rc == 0 && *out_tex) (*out_tex)->is_cube = true;
    return rc;
}

static long Dev_CreateVertexBuffer(D3DDevice *, int length, int usage, int fvf, int /*pool*/,
                                   D3DBuffer **out_buf, void * /*handle*/) {
    if (!out_buf) return -1;
    auto *b = new D3DBuffer{};
    b->lpVtbl = g_buf_vtbl;
    b->ref_count = 1;
    b->is_index = false;
    b->static_slab_idx = -1;
    b->byte_size = static_cast<uint32_t>(std::max(16, length));
    b->usage = static_cast<uint32_t>(usage);
    b->fvf = static_cast<uint32_t>(fvf);
    b->shadow.resize(b->byte_size, 0);
    b->dirty = true;
    *out_buf = b;
    return 0;
}

static long Dev_CreateIndexBuffer(D3DDevice *, int length, int usage, int format, int /*pool*/,
                                  D3DBuffer **out_buf, void * /*handle*/) {
    if (!out_buf) return -1;
    auto *b = new D3DBuffer{};
    b->lpVtbl = g_buf_vtbl;
    b->ref_count = 1;
    b->is_index = true;
    b->static_slab_idx = -1;
    b->byte_size = static_cast<uint32_t>(std::max(16, length));
    b->usage = static_cast<uint32_t>(usage);
    b->format = format;
    b->shadow.resize(b->byte_size, 0);
    b->dirty = true;
    *out_buf = b;
    return 0;
}

static long Dev_CreateRenderTarget(D3DDevice *dev, int w, int h, int fmt, int, int, int,
                                   D3DTexture **out_surf, void *handle) {
    return Dev_CreateTexture(dev, w, h, 1, 1 /*RENDERTARGET*/, fmt, 0, out_surf, handle);
}

static long Dev_CreateDepthStencilSurface(D3DDevice *, int w, int h, int fmt, int, int, int,
                                          D3DTexture **out_surf, void *) {
    if (!out_surf) return -1;
    auto *t = new D3DTexture{};
    t->lpVtbl = g_tex_vtbl;
    t->ref_count = 1;
    t->is_depth = true;
    t->slab_idx = -1;
    t->width = static_cast<uint32_t>(std::max(1, w));
    t->height = static_cast<uint32_t>(std::max(1, h));
    t->d3d_format = fmt;
    t->dk_format = TranslateD3DFormat(fmt);
    CreateGpuImageForTexture(t);
    *out_surf = t;
    return 0;
}

static long Dev_SetRenderTarget(D3DDevice *, int index, D3DTexture *surf) {
    if (index == 0) {
        g_dk.cur_rt = surf ? surf : &g_dk.backbuffer_wrapper;
        g_dk.cur_vp = {
            0.f, 0.f,
            static_cast<float>(g_dk.cur_rt->width),
            static_cast<float>(g_dk.cur_rt->height),
            0.f, 1.f
        };
        g_dk.rt_dirty = true;
    }
    return 0;
}
static long Dev_GetRenderTarget(D3DDevice *, int index, D3DTexture **surf) {
    if (index == 0 && surf) {
        *surf = g_dk.cur_rt ? g_dk.cur_rt : &g_dk.backbuffer_wrapper;
    }
    return 0;
}
static long Dev_SetDepthStencilSurface(D3DDevice *, D3DTexture *surf) {
    g_dk.cur_ds = surf;
    g_dk.rt_dirty = true;
    return 0;
}
static long Dev_GetDepthStencilSurface(D3DDevice *, D3DTexture **surf) {
    if (surf) *surf = g_dk.cur_ds ? g_dk.cur_ds : &g_dk.depth_wrapper;
    return 0;
}

static long Dev_BeginScene(D3DDevice *) {
    EnsureFrameOpen();
    g_dk.in_scene = true;
    return 0;
}
static long Dev_EndScene(D3DDevice *) {
    g_dk.in_scene = false;
    return 0;
}

static long Dev_Clear(D3DDevice *, unsigned long /*count*/, void * /*rects*/, unsigned long flags,
                      unsigned long colour, float z, unsigned long stencil) {
    EnsureFrameOpen();
    DkCmdBuf cb = CurrentCmdBuf();
    FlushRenderTargets(cb);
    if (flags & 1u) { // D3DCLEAR_TARGET
        float a = ((colour >> 24) & 0xffu) / 255.0f;
        float r = ((colour >> 16) & 0xffu) / 255.0f;
        float g = ((colour >> 8) & 0xffu) / 255.0f;
        float b = (colour & 0xffu) / 255.0f;
        dkCmdBufClearColorFloat(cb, 0, DkColorMask_RGBA, r, g, b, a);
    }
    if (flags & 6u) { // D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL
        dkCmdBufClearDepthStencil(cb, (flags & 2u) != 0, z, (flags & 4u) ? 0xffu : 0u, static_cast<uint8_t>(stencil));
    }
    return 0;
}

static long Dev_SetTransform(D3DDevice *, int state, const float *matrix) {
    if (!matrix) return 0;
    if (state == 256) std::memcpy(g_dk.ffp_vs_ubo.world, matrix, 64);
    else if (state == 2) std::memcpy(g_dk.ffp_vs_ubo.view, matrix, 64);
    else if (state == 3) std::memcpy(g_dk.ffp_vs_ubo.proj, matrix, 64);
    return 0;
}

struct D3DViewport9 {
    uint32_t X, Y, Width, Height;
    float MinZ, MaxZ;
};
static long Dev_SetViewport(D3DDevice *, const D3DViewport9 *vp) {
    if (vp) {
        g_dk.cur_vp = {
            static_cast<float>(vp->X),
            static_cast<float>(vp->Y),
            static_cast<float>(vp->Width),
            static_cast<float>(vp->Height),
            vp->MinZ,
            vp->MaxZ,
        };
        g_dk.rt_dirty = true;
    }
    return 0;
}

static long Dev_SetMaterial(D3DDevice *, const float *mat) {
    if (mat) {
        std::memcpy(g_dk.ffp_vs_ubo.mat_diff, mat, 16);
    }
    return 0;
}

struct D3DLight9 {
    int Type;
    float Diffuse[4], Specular[4], Ambient[4];
    float Position[3], Direction[3];
    float Range, Falloff, Att0, Att1, Att2, Theta, Phi;
};
static long Dev_SetLight(D3DDevice *, int index, const D3DLight9 *light) {
    if (index == 0 && light) {
        std::memcpy(g_dk.ffp_vs_ubo.light_diff, light->Diffuse, 16);
        g_dk.ffp_vs_ubo.light_dir[0] = light->Direction[0];
        g_dk.ffp_vs_ubo.light_dir[1] = light->Direction[1];
        g_dk.ffp_vs_ubo.light_dir[2] = light->Direction[2];
        g_dk.ffp_vs_ubo.light_dir[3] = 0.0f;
    }
    return 0;
}
static long Dev_LightEnable(D3DDevice *, unsigned long, int) { return 0; }

static long Dev_SetRenderState(D3DDevice *, int state, unsigned long value) {
    if (state >= 0 && state < 256) {
        g_dk.rs[state] = static_cast<uint32_t>(value);
        if (state == 0x8b) { // D3DRS_AMBIENT
            g_dk.ffp_vs_ubo.ambient[0] = ((value >> 16) & 0xffu) / 255.0f;
            g_dk.ffp_vs_ubo.ambient[1] = ((value >> 8) & 0xffu) / 255.0f;
            g_dk.ffp_vs_ubo.ambient[2] = (value & 0xffu) / 255.0f;
        } else if (state == 0x24) { // D3DRS_FOGSTART
            float f = 0.f; uint32_t u = static_cast<uint32_t>(value); std::memcpy(&f, &u, 4);
            g_dk.ffp_vs_ubo.flags[2] = f;
        } else if (state == 0x25) { // D3DRS_FOGEND
            float f = 1000.f; uint32_t u = static_cast<uint32_t>(value); std::memcpy(&f, &u, 4);
            g_dk.ffp_vs_ubo.flags[3] = f;
        }
    }
    return 0;
}
static long Dev_GetRenderState(D3DDevice *, int state, uint32_t *value) {
    if (value) *value = (state >= 0 && state < 256) ? g_dk.rs[state] : 0;
    return 0;
}

static long Dev_SetTexture(D3DDevice *, unsigned long stage, D3DTexture *tex) {
    if (stage < 8) g_dk.bound_tex[stage] = tex;
    return 0;
}
static long Dev_GetTextureStageState(D3DDevice *, unsigned long stage, int state, uint32_t *value) {
    if (value) *value = (stage < 8 && state >= 0 && state < 32) ? g_dk.tss[stage][state] : 0;
    return 0;
}
static long Dev_SetTextureStageState(D3DDevice *, unsigned long stage, int state, unsigned long value) {
    if (stage < 8 && state >= 0 && state < 32) g_dk.tss[stage][state] = static_cast<uint32_t>(value);
    return 0;
}
static long Dev_SetSamplerState(D3DDevice *, unsigned long stage, int state, unsigned long value) {
    if (stage < 8 && state >= 0 && state < 16) g_dk.samp[stage][state] = static_cast<uint32_t>(value);
    return 0;
}
static long Dev_ValidateDevice(D3DDevice *, uint32_t *passes) {
    if (passes) *passes = 1;
    return 0;
}
static long Dev_SetSoftwareVertexProcessing(D3DDevice *, int) { return 0; }

static long Dev_DrawPrimitive(D3DDevice *, int pt, int first_vertex, int num_prims) {
    if (num_prims <= 0 || !g_dk.stream_vb[0]) return 0;
    EnsureFrameOpen();
    DkGpuAddr vb_gpu = UploadBufferForFrame(g_dk.stream_vb[0]);
    if (!vb_gpu) return 0;

    DkCmdBuf cb = CurrentCmdBuf();
    BindCommonDrawState(cb, false, 0);

    uint32_t vb_off = std::min(g_dk.stream_offset[0], g_dk.stream_vb[0]->byte_size);
    DkVtxBufferState vbs{g_dk.stream_stride[0] ? g_dk.stream_stride[0] : 24u, 0};
    dkCmdBufBindVtxBufferState(cb, &vbs, 1);
    dkCmdBufBindVtxBuffer(cb, 0, vb_gpu + vb_off, g_dk.stream_vb[0]->byte_size - vb_off);

    uint32_t vcnt = PrimCountToVertCount(pt, static_cast<uint32_t>(num_prims));
    dkCmdBufDraw(cb, TranslatePrimitive(pt), vcnt, 1, static_cast<uint32_t>(first_vertex), 0);
    g_dk.draw_calls_this_frame++;
    return 0;
}

static long Dev_DrawIndexedPrimitive(D3DDevice *, int pt, int base_vertex, int /*min_v*/,
                                     int /*num_v*/, int start_index, int num_prims) {
    if (num_prims <= 0 || !g_dk.stream_vb[0] || !g_dk.bound_ib) return 0;
    EnsureFrameOpen();
    DkGpuAddr vb_gpu = UploadBufferForFrame(g_dk.stream_vb[0]);
    DkGpuAddr ib_gpu = UploadBufferForFrame(g_dk.bound_ib);
    if (!vb_gpu || !ib_gpu) return 0;

    DkCmdBuf cb = CurrentCmdBuf();
    BindCommonDrawState(cb, false, 0);

    uint32_t vb_off = std::min(g_dk.stream_offset[0], g_dk.stream_vb[0]->byte_size);
    DkVtxBufferState vbs{g_dk.stream_stride[0] ? g_dk.stream_stride[0] : 24u, 0};
    dkCmdBufBindVtxBufferState(cb, &vbs, 1);
    dkCmdBufBindVtxBuffer(cb, 0, vb_gpu + vb_off, g_dk.stream_vb[0]->byte_size - vb_off);

    DkIdxFormat ifmt = (g_dk.bound_ib->format == 102 /*D3DFMT_INDEX32*/) ? DkIdxFormat_Uint32 : DkIdxFormat_Uint16;
    dkCmdBufBindIdxBuffer(cb, ifmt, ib_gpu);

    uint32_t icnt = PrimCountToVertCount(pt, static_cast<uint32_t>(num_prims));
    dkCmdBufDrawIndexed(cb, TranslatePrimitive(pt), icnt, 1, static_cast<uint32_t>(start_index), base_vertex, 0);
    g_dk.draw_calls_this_frame++;
    return 0;
}

static long Dev_DrawPrimitiveUP(D3DDevice *, int pt, unsigned int num_prims, const void *verts, unsigned int stride) {
    if (num_prims == 0 || !verts || stride == 0) return 0;
    EnsureFrameOpen();
    uint32_t vcnt = PrimCountToVertCount(pt, num_prims);
    uint32_t bytes = vcnt * stride;
    uint8_t *dst_cpu = nullptr;
    DkGpuAddr dst_gpu = 0;
    if (!AllocUpload(bytes, 16u, &dst_cpu, &dst_gpu)) return 0;
    std::memcpy(dst_cpu, verts, bytes);

    DkCmdBuf cb = CurrentCmdBuf();
    bool fvf_only = (!g_dk.cur_vs && !g_dk.cur_ps);
    BindCommonDrawState(cb, fvf_only, g_dk.cur_decl ? 0u : g_dk.cur_fvf);
    DkVtxBufferState vbs{stride, 0};
    dkCmdBufBindVtxBufferState(cb, &vbs, 1);
    dkCmdBufBindVtxBuffer(cb, 0, dst_gpu, bytes);
    dkCmdBufDraw(cb, TranslatePrimitive(pt), vcnt, 1, 0, 0);
    g_dk.draw_calls_this_frame++;
    return 0;
}

static long Dev_CreateVertexDeclaration(D3DDevice *, const D3DVertexElem *elems, D3DVertexDecl **out_decl) {
    if (!out_decl) return -1;
    auto *d = new D3DVertexDecl{};
    d->lpVtbl = g_res_vtbl;
    d->ref_count = 1;
    d->attribs.resize(11);
    for (int i = 0; i < 11; ++i) {
        d->attribs[i] = {0, 1, 0, DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0};
    }
    if (elems) {
        for (int i = 0; i < 32; ++i) {
            if (elems[i].stream == 0xFF || elems[i].type == 17 /*UNUSED*/) break;
            int loc = -1;
            switch (elems[i].usage) {
                case 0: loc = 0; break;                         // POSITION -> v0
                case 1: loc = 1; break;                         // BLENDWEIGHT -> v1
                case 2: loc = 2; break;                         // BLENDINDICES -> v2
                case 3: loc = 3; break;                         // NORMAL -> v3
                case 10: loc = (elems[i].usage_index == 0) ? 5 : 6; break; // COLOR -> v5..6
                case 5: loc = 7 + std::min<int>(elems[i].usage_index, 3); break; // TEXCOORD -> v7..10
                case 6: loc = 8; break;                         // TANGENT -> v8
                case 7: loc = 9; break;                         // BINORMAL -> v9
                default: break;
            }
            if (loc < 0 || loc >= 11) continue;
            DkVtxAttribState st{};
            st.bufferId = elems[i].stream & 0x1fu;
            st.isFixed = 0;
            st.offset = elems[i].offset;
            if (elems[i].type == 1 /*FLOAT2*/) { st.size = DkVtxAttribSize_2x32; st.type = DkVtxAttribType_Float; }
            else if (elems[i].type == 2 /*FLOAT3*/) { st.size = DkVtxAttribSize_3x32; st.type = DkVtxAttribType_Float; }
            else if (elems[i].type == 3 /*FLOAT4*/) { st.size = DkVtxAttribSize_4x32; st.type = DkVtxAttribType_Float; }
            else if (elems[i].type == 4 /*D3DCOLOR*/) { st.size = DkVtxAttribSize_4x8; st.type = DkVtxAttribType_Unorm; st.isBgra = 0; }
            else if (elems[i].type == 5 /*UBYTE4*/) { st.size = DkVtxAttribSize_4x8; st.type = DkVtxAttribType_Uscaled; st.isBgra = 0; }
            else { st.size = DkVtxAttribSize_4x32; st.type = DkVtxAttribType_Float; }
            d->attribs[loc] = st;
        }
    }
    *out_decl = d;
    return 0;
}

static long Dev_SetVertexDeclaration(D3DDevice *, D3DVertexDecl *decl) {
    g_dk.cur_decl = decl;
    if (decl) g_dk.cur_fvf = 0; // D3D9: VertexDeclaration supersedes FVF (never inherit stale 2D XYZRHW!)
    return 0;
}
static long Dev_SetFVF(D3DDevice *, unsigned long fvf) { g_dk.cur_fvf = static_cast<uint32_t>(fvf); g_dk.cur_decl = nullptr; return 0; }

static long Dev_CreateVertexShader(D3DDevice *, const void *bytecode, D3DShaderObj **out_sh) {
    if (!out_sh) return -1;
    auto *sh = new D3DShaderObj{};
    sh->lpVtbl = g_res_vtbl;
    sh->ref_count = 1;
    sh->is_ps = false;
    sh->table_index = fr3_deko_match_vs_bytecode(bytecode);
    if (sh->table_index < 0) fr3_switch_log("[DEKO3D] WARN: unmatched VS bytecode!");
    *out_sh = sh;
    return 0;
}
static long Dev_SetVertexShader(D3DDevice *, D3DShaderObj *sh) { g_dk.cur_vs = sh; return 0; }
static long Dev_SetVertexShaderConstantF(D3DDevice *, int first, const float *data, int count) {
    if (!data || first < 0 || count <= 0) return 0;
    int end = std::min(96, first + count);
    if (end > first) {
        std::memcpy(&g_dk.vs_ubo.c[first][0], data, static_cast<size_t>(end - first) * 16u);
    }
    return 0;
}
static long Dev_GetVertexShaderConstantF(D3DDevice *, int first, float *data, int count) {
    if (!data || first < 0 || count <= 0) return 0;
    int end = std::min(96, first + count);
    if (end > first) {
        std::memcpy(data, &g_dk.vs_ubo.c[first][0], static_cast<size_t>(end - first) * 16u);
    }
    return 0;
}

static long Dev_SetStreamSource(D3DDevice *, unsigned long stream, D3DBuffer *buf, unsigned long offset, unsigned long stride) {
    if (stream < 8) {
        g_dk.stream_vb[stream] = buf;
        g_dk.stream_offset[stream] = static_cast<uint32_t>(offset);
        g_dk.stream_stride[stream] = static_cast<uint32_t>(stride);
    }
    return 0;
}
static long Dev_SetIndices(D3DDevice *, D3DBuffer *ib) { g_dk.bound_ib = ib; return 0; }

static long Dev_CreatePixelShader(D3DDevice *, const void *bytecode, D3DShaderObj **out_sh) {
    if (!out_sh) return -1;
    auto *sh = new D3DShaderObj{};
    sh->lpVtbl = g_res_vtbl;
    sh->ref_count = 1;
    sh->is_ps = true;
    sh->table_index = fr3_deko_match_ps_bytecode(bytecode);
    if (sh->table_index < 0) fr3_switch_log("[DEKO3D] WARN: unmatched PS bytecode!");
    *out_sh = sh;
    return 0;
}
static long Dev_SetPixelShader(D3DDevice *, D3DShaderObj *sh) { g_dk.cur_ps = sh; return 0; }
static long Dev_SetPixelShaderConstantF(D3DDevice *, int first, const float *data, int count) {
    if (!data || first < 0 || count <= 0) return 0;
    int end = std::min(32, first + count);
    if (end > first) {
        std::memcpy(&g_dk.ps_ubo.c[first][0], data, static_cast<size_t>(end - first) * 16u);
    }
    return 0;
}
static long Dev_CreateQuery(D3DDevice *, int type, D3DQuery **out_q) {
    if (!out_q) return -1;
    auto *q = new D3DQuery{};
    q->lpVtbl = g_query_vtbl;
    q->ref_count = 1;
    q->type = type;
    *out_q = q;
    return 0;
}

static void *g_dev_vtbl[128];

static void InitVtables() {
    std::memset(g_buf_vtbl, 0, sizeof(g_buf_vtbl));
    g_buf_vtbl[2]  = reinterpret_cast<void *>(Buf_Release);
    g_buf_vtbl[9]  = reinterpret_cast<void *>(Buf_PreLoad);
    g_buf_vtbl[11] = reinterpret_cast<void *>(Buf_Lock);
    g_buf_vtbl[12] = reinterpret_cast<void *>(Buf_Unlock);

    std::memset(g_tex_vtbl, 0, sizeof(g_tex_vtbl));
    g_tex_vtbl[2]  = reinterpret_cast<void *>(Tex_Release);
    g_tex_vtbl[9]  = reinterpret_cast<void *>(Tex_PreLoad);
    g_tex_vtbl[18] = reinterpret_cast<void *>(Tex_GetSurfaceLevel);

    std::memset(g_res_vtbl, 0, sizeof(g_res_vtbl));
    g_res_vtbl[2]  = reinterpret_cast<void *>(Res_Release);

    std::memset(g_query_vtbl, 0, sizeof(g_query_vtbl));
    g_query_vtbl[2] = reinterpret_cast<void *>(Query_Release);
    g_query_vtbl[6] = reinterpret_cast<void *>(Query_Issue);
    g_query_vtbl[7] = reinterpret_cast<void *>(Query_GetData);

    std::memset(g_d3d9_vtbl, 0, sizeof(g_d3d9_vtbl));
    g_d3d9_vtbl[8]  = reinterpret_cast<void *>(D3D9_GetAdapterDisplayMode);
    g_d3d9_vtbl[9]  = reinterpret_cast<void *>(D3D9_CheckDeviceType);
    g_d3d9_vtbl[10] = reinterpret_cast<void *>(D3D9_CheckDeviceFormat);
    g_d3d9_vtbl[12] = reinterpret_cast<void *>(D3D9_CheckDepthStencilMatch);
    g_d3d9_vtbl[14] = reinterpret_cast<void *>(D3D9_GetDeviceCaps);

    std::memset(g_dev_vtbl, 0, sizeof(g_dev_vtbl));
    g_dev_vtbl[2]   = reinterpret_cast<void *>(Dev_Release);
    g_dev_vtbl[7]   = reinterpret_cast<void *>(Dev_GetDeviceCaps);
    g_dev_vtbl[18]  = reinterpret_cast<void *>(Dev_GetBackBuffer);
    g_dev_vtbl[23]  = reinterpret_cast<void *>(Dev_CreateTexture);
    g_dev_vtbl[25]  = reinterpret_cast<void *>(Dev_CreateCubeTexture);
    g_dev_vtbl[26]  = reinterpret_cast<void *>(Dev_CreateVertexBuffer);
    g_dev_vtbl[27]  = reinterpret_cast<void *>(Dev_CreateIndexBuffer);
    g_dev_vtbl[28]  = reinterpret_cast<void *>(Dev_CreateRenderTarget);
    g_dev_vtbl[29]  = reinterpret_cast<void *>(Dev_CreateDepthStencilSurface);
    g_dev_vtbl[37]  = reinterpret_cast<void *>(Dev_SetRenderTarget);
    g_dev_vtbl[38]  = reinterpret_cast<void *>(Dev_GetRenderTarget);
    g_dev_vtbl[39]  = reinterpret_cast<void *>(Dev_SetDepthStencilSurface);
    g_dev_vtbl[40]  = reinterpret_cast<void *>(Dev_GetDepthStencilSurface);
    g_dev_vtbl[41]  = reinterpret_cast<void *>(Dev_BeginScene);
    g_dev_vtbl[42]  = reinterpret_cast<void *>(Dev_EndScene);
    g_dev_vtbl[43]  = reinterpret_cast<void *>(Dev_Clear);
    g_dev_vtbl[44]  = reinterpret_cast<void *>(Dev_SetTransform);
    g_dev_vtbl[47]  = reinterpret_cast<void *>(Dev_SetViewport);
    g_dev_vtbl[49]  = reinterpret_cast<void *>(Dev_SetMaterial);
    g_dev_vtbl[51]  = reinterpret_cast<void *>(Dev_SetLight);
    g_dev_vtbl[53]  = reinterpret_cast<void *>(Dev_LightEnable);
    g_dev_vtbl[57]  = reinterpret_cast<void *>(Dev_SetRenderState);
    g_dev_vtbl[58]  = reinterpret_cast<void *>(Dev_GetRenderState);
    g_dev_vtbl[65]  = reinterpret_cast<void *>(Dev_SetTexture);
    g_dev_vtbl[66]  = reinterpret_cast<void *>(Dev_GetTextureStageState);
    g_dev_vtbl[67]  = reinterpret_cast<void *>(Dev_SetTextureStageState);
    g_dev_vtbl[69]  = reinterpret_cast<void *>(Dev_SetSamplerState);
    g_dev_vtbl[70]  = reinterpret_cast<void *>(Dev_ValidateDevice);
    g_dev_vtbl[77]  = reinterpret_cast<void *>(Dev_SetSoftwareVertexProcessing);
    g_dev_vtbl[81]  = reinterpret_cast<void *>(Dev_DrawPrimitive);
    g_dev_vtbl[82]  = reinterpret_cast<void *>(Dev_DrawIndexedPrimitive);
    g_dev_vtbl[83]  = reinterpret_cast<void *>(Dev_DrawPrimitiveUP);
    g_dev_vtbl[86]  = reinterpret_cast<void *>(Dev_CreateVertexDeclaration);
    g_dev_vtbl[87]  = reinterpret_cast<void *>(Dev_SetVertexDeclaration);
    g_dev_vtbl[89]  = reinterpret_cast<void *>(Dev_SetFVF);
    g_dev_vtbl[91]  = reinterpret_cast<void *>(Dev_CreateVertexShader);
    g_dev_vtbl[92]  = reinterpret_cast<void *>(Dev_SetVertexShader);
    g_dev_vtbl[94]  = reinterpret_cast<void *>(Dev_SetVertexShaderConstantF);
    g_dev_vtbl[95]  = reinterpret_cast<void *>(Dev_GetVertexShaderConstantF);
    g_dev_vtbl[100] = reinterpret_cast<void *>(Dev_SetStreamSource);
    g_dev_vtbl[104] = reinterpret_cast<void *>(Dev_SetIndices);
    g_dev_vtbl[106] = reinterpret_cast<void *>(Dev_CreatePixelShader);
    g_dev_vtbl[107] = reinterpret_cast<void *>(Dev_SetPixelShader);
    g_dev_vtbl[109] = reinterpret_cast<void *>(Dev_SetPixelShaderConstantF);
    g_dev_vtbl[118] = reinterpret_cast<void *>(Dev_CreateQuery);

    g_d3d_obj.lpVtbl = g_d3d9_vtbl;
    g_d3d_obj.ref_count = 1;
    g_d3d_dev.lpVtbl = g_dev_vtbl;
    g_d3d_dev.ref_count = 1;
}

static void LoadAllPrecompiledShaders() {
    uint32_t total = 0;
    auto add_size = [&](size_t sz) -> uint32_t {
        uint32_t off = AlignUp(total, DK_SHADER_CODE_ALIGNMENT);
        total = off + static_cast<uint32_t>(sz);
        return off;
    };

    uint32_t vs_offs[32]{};
    uint32_t ps_ez_offs[16]{};
    uint32_t ps_at_offs[16]{};
    for (size_t i = 0; i < kFr3VsCount; ++i) vs_offs[i] = add_size(kFr3VsTable[i].dksh_size);
    for (size_t i = 0; i < kFr3PsCount; ++i) {
        ps_ez_offs[i] = add_size(kFr3PsTable[i].ez_size);
        ps_at_offs[i] = add_size(kFr3PsTable[i].at_size);
    }
    uint32_t ffp_vs_off    = add_size(fr3_dksh_vs_ffp_main_size);
    uint32_t ffp_ps_ez_off = add_size(fr3_dksh_ps_ffp_main_ez_size);
    uint32_t ffp_ps_at_off = add_size(fr3_dksh_ps_ffp_main_at_size);
    uint32_t ui_vs_off     = add_size(fr3_dksh_vs_ui_2d_size);
    uint32_t ui_ps_off     = add_size(fr3_dksh_ps_ui_2d_size);

    // Mandatory 0x400 tail guard + 4 KiB alignment!
    uint32_t heap_size = AlignUp(total + DK_SHADER_CODE_UNUSABLE_SIZE, DK_MEMBLOCK_ALIGNMENT);
    DkMemBlockMaker mm;
    dkMemBlockMakerDefaults(&mm, g_dk.device, heap_size);
    mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code;
    g_dk.shader_mem = dkMemBlockCreate(&mm);
    auto *cpu = static_cast<uint8_t *>(dkMemBlockGetCpuAddr(g_dk.shader_mem));

    auto init_sh = [&](DkShader &dst, uint32_t off, const uint8_t *src, size_t sz) {
        std::memcpy(cpu + off, src, sz);
        DkShaderMaker sm;
        dkShaderMakerDefaults(&sm, g_dk.shader_mem, off);
        dkShaderInitialize(&dst, &sm);
    };

    for (size_t i = 0; i < kFr3VsCount; ++i) {
        init_sh(g_dk.vs_shaders[i], vs_offs[i], kFr3VsTable[i].dksh_data, kFr3VsTable[i].dksh_size);
    }
    for (size_t i = 0; i < kFr3PsCount; ++i) {
        init_sh(g_dk.ps_ez_shaders[i], ps_ez_offs[i], kFr3PsTable[i].ez_data, kFr3PsTable[i].ez_size);
        init_sh(g_dk.ps_at_shaders[i], ps_at_offs[i], kFr3PsTable[i].at_data, kFr3PsTable[i].at_size);
    }
    init_sh(g_dk.vs_ffp, ffp_vs_off, fr3_dksh_vs_ffp_main_data, fr3_dksh_vs_ffp_main_size);
    init_sh(g_dk.ps_ffp_ez, ffp_ps_ez_off, fr3_dksh_ps_ffp_main_ez_data, fr3_dksh_ps_ffp_main_ez_size);
    init_sh(g_dk.ps_ffp_at, ffp_ps_at_off, fr3_dksh_ps_ffp_main_at_data, fr3_dksh_ps_ffp_main_at_size);
    init_sh(g_dk.vs_ui, ui_vs_off, fr3_dksh_vs_ui_2d_data, fr3_dksh_vs_ui_2d_size);
    init_sh(g_dk.ps_ui, ui_ps_off, fr3_dksh_ps_ui_2d_data, fr3_dksh_ps_ui_2d_size);

    fr3_switch_log("[DEKO3D] Loaded %zu VS + %zu*2 PS + 5 FFP/UI Maxwell shaders in %u B code heap",
                   kFr3VsCount, kFr3PsCount, heap_size);
}

} // namespace

extern "C" {

int fr3_deko_match_vs_bytecode(const void *bytecode) {
    size_t sz = MeasureD3D9BytecodeSize(bytecode);
    if (sz == 0) return -1;
    uint64_t h = Fnv1a64(static_cast<const uint8_t *>(bytecode), sz);
    for (size_t i = 0; i < kFr3VsCount; ++i) {
        if (kFr3VsTable[i].hash == h) return static_cast<int>(i);
    }
    return -1;
}

int fr3_deko_match_ps_bytecode(const void *bytecode) {
    size_t sz = MeasureD3D9BytecodeSize(bytecode);
    if (sz == 0) return -1;
    uint64_t h = Fnv1a64(static_cast<const uint8_t *>(bytecode), sz);
    for (size_t i = 0; i < kFr3PsCount; ++i) {
        if (kFr3PsTable[i].hash == h) return static_cast<int>(i);
    }
    return -1;
}

int fr3_deko_init(int width, int height) {
    if (g_dk.initialized) return 1;
    InitVtables();

    g_dk.width  = (width  > 0) ? static_cast<uint32_t>(width)  : kDefaultWidth;
    g_dk.height = (height > 0) ? static_cast<uint32_t>(height) : kDefaultHeight;

    // Default D3D9 states
    g_dk.rs[7] = 1;      // ZENABLE
    g_dk.rs[0xe] = 1;    // ZWRITEENABLE
    g_dk.rs[0x16] = 3;   // CULLMODE_CCW
    g_dk.rs[0x17] = 4;   // ZFUNC_LESSEQUAL
    g_dk.rs[0xa8] = 0xf; // COLORWRITEENABLE_ALL
    SetIdentityMat4(g_dk.ffp_vs_ubo.world);
    SetIdentityMat4(g_dk.ffp_vs_ubo.view);
    SetIdentityMat4(g_dk.ffp_vs_ubo.proj);
    g_dk.ffp_vs_ubo.mat_diff[0] = g_dk.ffp_vs_ubo.mat_diff[1] =
        g_dk.ffp_vs_ubo.mat_diff[2] = g_dk.ffp_vs_ubo.mat_diff[3] = 1.0f;
    g_dk.ffp_vs_ubo.ambient[0] = g_dk.ffp_vs_ubo.ambient[1] = g_dk.ffp_vs_ubo.ambient[2] = 0.4f;

    DkDeviceMaker dm;
    dkDeviceMakerDefaults(&dm);
    dm.flags = DkDeviceFlags_OriginUpperLeft | DkDeviceFlags_DepthZeroToOne;
    dm.cbDebug = [](void *, const char *ctx, DkResult res, const char *msg) {
        fr3_switch_log("[DEKO3D-DBG] ctx=%s res=0x%08x msg=%s",
                       ctx ? ctx : "?", static_cast<unsigned>(res), msg ? msg : "?");
    };
    g_dk.device = dkDeviceCreate(&dm);
    if (!g_dk.device) {
        fr3_switch_log("[DEKO3D] FATAL: dkDeviceCreate failed!");
        return 0;
    }

    // Swapchain (LDR RGBA8_Unorm, NO HwCompression!) created BEFORE dkQueueCreate!
    DkImageLayout fb_layout;
    DkImageLayoutMaker fb_lm;
    dkImageLayoutMakerDefaults(&fb_lm, g_dk.device);
    fb_lm.type = DkImageType_2D;
    fb_lm.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine;
    fb_lm.format = DkImageFormat_RGBA8_Unorm;
    fb_lm.dimensions[0] = g_dk.width;
    fb_lm.dimensions[1] = g_dk.height;
    fb_lm.mipLevels = 1;
    dkImageLayoutInitialize(&fb_layout, &fb_lm);

    uint32_t fb_align = std::max<uint32_t>(DK_MEMBLOCK_ALIGNMENT,
                                           static_cast<uint32_t>(dkImageLayoutGetAlignment(&fb_layout)));
    uint32_t fb_sz = AlignUp(static_cast<uint32_t>(dkImageLayoutGetSize(&fb_layout)), fb_align);
    uint32_t fb_total = AlignUp(fb_sz * kSwapchainCount, DK_MEMBLOCK_ALIGNMENT);
    DkMemBlockMaker fb_mm;
    dkMemBlockMakerDefaults(&fb_mm, g_dk.device, fb_total);
    fb_mm.flags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
    g_dk.fb_mem = dkMemBlockCreate(&fb_mm);
    if (!g_dk.fb_mem) {
        fr3_switch_log("[DEKO3D] FATAL: fb_mem alloc failed (%u B)", fb_total);
        return 0;
    }

    const DkImage *fb_ptrs[kSwapchainCount];
    for (uint32_t i = 0; i < kSwapchainCount; ++i) {
        dkImageInitialize(&g_dk.fb_images[i], &fb_layout, g_dk.fb_mem, i * fb_sz);
        fb_ptrs[i] = &g_dk.fb_images[i];
    }

    DkSwapchainMaker scm;
    dkSwapchainMakerDefaults(&scm, g_dk.device, nwindowGetDefault(), fb_ptrs, kSwapchainCount);
    g_dk.swapchain = dkSwapchainCreate(&scm);
    if (!g_dk.swapchain) {
        fr3_switch_log("[DEKO3D] FATAL: dkSwapchainCreate failed!");
        return 0;
    }

    // Depth-stencil buffer (Z24S8 without HwCompression for broad emulator+HW compatibility)
    DkImageLayout ds_layout;
    DkImageLayoutMaker ds_lm;
    dkImageLayoutMakerDefaults(&ds_lm, g_dk.device);
    ds_lm.type = DkImageType_2D;
    ds_lm.flags = DkImageFlags_UsageRender;
    ds_lm.format = DkImageFormat_Z24S8;
    ds_lm.dimensions[0] = g_dk.width;
    ds_lm.dimensions[1] = g_dk.height;
    ds_lm.mipLevels = 1;
    dkImageLayoutInitialize(&ds_layout, &ds_lm);
    uint32_t ds_align = std::max<uint32_t>(DK_MEMBLOCK_ALIGNMENT,
                                           static_cast<uint32_t>(dkImageLayoutGetAlignment(&ds_layout)));
    uint32_t ds_sz = AlignUp(static_cast<uint32_t>(dkImageLayoutGetSize(&ds_layout)), ds_align);
    DkMemBlockMaker ds_mm;
    dkMemBlockMakerDefaults(&ds_mm, g_dk.device, ds_sz);
    ds_mm.flags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
    g_dk.depth_mem = dkMemBlockCreate(&ds_mm);
    if (!g_dk.depth_mem) {
        fr3_switch_log("[DEKO3D] FATAL: depth_mem alloc failed (%u B)", ds_sz);
        return 0;
    }
    dkImageInitialize(&g_dk.depth_image, &ds_layout, g_dk.depth_mem, 0);

    g_dk.backbuffer_wrapper.lpVtbl = g_tex_vtbl;
    g_dk.backbuffer_wrapper.is_backbuffer = true;
    g_dk.backbuffer_wrapper.is_rt = true;
    g_dk.backbuffer_wrapper.width = g_dk.width;
    g_dk.backbuffer_wrapper.height = g_dk.height;
    g_dk.backbuffer_wrapper.d3d_format = D3DFMT_A8R8G8B8;

    g_dk.depth_wrapper.lpVtbl = g_tex_vtbl;
    g_dk.depth_wrapper.is_backbuffer = true;
    g_dk.depth_wrapper.is_depth = true;
    g_dk.depth_wrapper.width = g_dk.width;
    g_dk.depth_wrapper.height = g_dk.height;
    g_dk.depth_wrapper.image = g_dk.depth_image;
    g_dk.depth_wrapper.has_gpu_image = true;
    g_dk.cur_rt = &g_dk.backbuffer_wrapper;
    g_dk.cur_ds = &g_dk.depth_wrapper;
    g_dk.cur_vp = {0.f, 0.f, static_cast<float>(g_dk.width), static_cast<float>(g_dk.height), 0.f, 1.f};

    // Graphics queue (created AFTER swapchain; MME upload compat prevents Citron 0xC0000409!)
    DkQueueMaker qm;
    dkQueueMakerDefaults(&qm, g_dk.device);
    qm.flags = DkQueueFlags_Graphics;
    const bool mme_begun = fr3::deko_mme_compat::begin(g_dk.device);
    g_dk.queue = dkQueueCreate(&qm);
    if (!g_dk.queue) {
        if (mme_begun) fr3::deko_mme_compat::cancel();
        fr3_switch_log("[DEKO3D] FATAL: dkQueueCreate failed!");
        return 0;
    }
    if (mme_begun && !fr3::deko_mme_compat::finish(g_dk.queue)) {
        fr3_switch_log("[DEKO3D] WARN: MME init upload fence did not retire cleanly");
    }
    dkSwapchainSetSwapInterval(g_dk.swapchain, 1u);

    // Command buffers, UploadRing, Descriptor Heap, Inline UBO block
    DkMemBlockMaker cm_mm;
    dkMemBlockMakerDefaults(&cm_mm, g_dk.device, kCmdMemPerFrame * kFramesInFlight);
    cm_mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    g_dk.cmd_mem = dkMemBlockCreate(&cm_mm);

    DkCmdBufMaker cbm;
    dkCmdBufMakerDefaults(&cbm, g_dk.device);
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        g_dk.cmdbufs[i] = dkCmdBufCreate(&cbm);
    }

    DkMemBlockMaker up_mm;
    dkMemBlockMakerDefaults(&up_mm, g_dk.device, kUploadPerFrame * kFramesInFlight);
    up_mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    g_dk.upload_mem = dkMemBlockCreate(&up_mm);
    g_dk.upload_cpu = static_cast<uint8_t *>(dkMemBlockGetCpuAddr(g_dk.upload_mem));
    g_dk.upload_gpu = dkMemBlockGetGpuAddr(g_dk.upload_mem);

    uint32_t img_desc_bytes  = AlignUp(kMaxDescriptors * sizeof(DkImageDescriptor), 256u);
    uint32_t samp_desc_bytes = AlignUp(kMaxSamplers * sizeof(DkSamplerDescriptor), 256u);
    uint32_t desc_total = AlignUp(img_desc_bytes + samp_desc_bytes, DK_MEMBLOCK_ALIGNMENT);
    DkMemBlockMaker desc_mm;
    dkMemBlockMakerDefaults(&desc_mm, g_dk.device, desc_total);
    desc_mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_ZeroFillInit;
    g_dk.desc_mem = dkMemBlockCreate(&desc_mm);
    auto *desc_cpu = static_cast<uint8_t *>(dkMemBlockGetCpuAddr(g_dk.desc_mem));
    g_dk.img_descs = reinterpret_cast<DkImageDescriptor *>(desc_cpu);
    g_dk.samp_descs = reinterpret_cast<DkSamplerDescriptor *>(desc_cpu + img_desc_bytes);
    g_dk.img_desc_gpu = dkMemBlockGetGpuAddr(g_dk.desc_mem);
    g_dk.samp_desc_gpu = g_dk.img_desc_gpu + img_desc_bytes;

    // Pre-initialize 8 sampler combinations (clampU | clampV | linear + 8x AF!)
    for (uint32_t i = 0; i < 8; ++i) {
        DkSampler samp;
        dkSamplerDefaults(&samp);
        bool cu = (i & 1u) != 0;
        bool cv = (i & 2u) != 0;
        bool lin = (i & 4u) != 0;
        samp.wrapMode[0] = cu ? DkWrapMode_ClampToEdge : DkWrapMode_Repeat;
        samp.wrapMode[1] = cv ? DkWrapMode_ClampToEdge : DkWrapMode_Repeat;
        samp.minFilter = lin ? DkFilter_Linear : DkFilter_Nearest;
        samp.magFilter = lin ? DkFilter_Linear : DkFilter_Nearest;
        samp.mipFilter = DkMipFilter_None;
        samp.maxAnisotropy = lin ? 8.0f : 1.0f;
        dkSamplerDescriptorInitialize(&g_dk.samp_descs[i], &samp);
    }

    DkMemBlockMaker ubo_mm;
    dkMemBlockMakerDefaults(&ubo_mm, g_dk.device, DK_MEMBLOCK_ALIGNMENT);
    ubo_mm.flags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    g_dk.ubo_mem = dkMemBlockCreate(&ubo_mm);
    g_dk.ubo_gpu = dkMemBlockGetGpuAddr(g_dk.ubo_mem);

    LoadAllPrecompiledShaders();

    // Default 1x1 white texture at descriptor slot 0
    g_dk.next_img_desc = 0;
    Dev_CreateTexture(&g_d3d_dev, 1, 1, 1, 0, D3DFMT_A8R8G8B8, 0, &g_dk.white_tex, nullptr);
    if (g_dk.white_tex) {
        std::memset(g_dk.white_tex->cpu_pixels.data(), 0xff, g_dk.white_tex->cpu_pixels.size());
        g_dk.white_tex->dirty = true;
    }

    // Double-buffered 1280x720 RGBA8 texture for Switch Overlay Submenu & Status Pill
    {
        DkImageLayoutMaker olm;
        dkImageLayoutMakerDefaults(&olm, g_dk.device);
        olm.type = DkImageType_2D;
        olm.format = DkImageFormat_RGBA8_Unorm;
        olm.dimensions[0] = g_dk.width;
        olm.dimensions[1] = g_dk.height;
        olm.dimensions[2] = 1;
        olm.mipLevels = 1;
        olm.flags = DkImageFlags_BlockLinear;
        dkImageLayoutInitialize(&g_dk.overlay_layout, &olm);
        uint32_t o_sz = static_cast<uint32_t>(dkImageLayoutGetSize(&g_dk.overlay_layout));
        uint32_t o_al = static_cast<uint32_t>(dkImageLayoutGetAlignment(&g_dk.overlay_layout));
        bool all_ok = true;
        for (uint32_t i = 0; i < kFramesInFlight; ++i) {
            DkMemBlock blk = nullptr;
            uint32_t off = 0;
            int o_slab = -1;
            if (!AllocImageSlab(o_sz, o_al, &blk, &off, &o_slab) || g_dk.next_img_desc >= kMaxDescriptors) {
                all_ok = false;
                break;
            }
            dkImageInitialize(&g_dk.overlay_images[i], &g_dk.overlay_layout, blk, off);
            uint32_t slot = g_dk.next_img_desc++;
            g_dk.overlay_desc_slots[i] = slot;
            g_dk.overlay_uploaded_gen[i] = 0;
            DkImageView view;
            dkImageViewDefaults(&view, &g_dk.overlay_images[i]);
            dkImageDescriptorInitialize(&g_dk.img_descs[slot], &view, false, false);
        }
        g_dk.overlay_ready = all_ok;
        fr3_dk_drain_cpu_wc();
        g_dk.descs_dirty = true;
    }
    g_dk.last_sampler_rev = 0xFFFFFFFFu;
    RebuildSamplersIfDirty(nullptr);

    g_dk.initialized = true;
    fr3_switch_log("[DEKO3D] Initialized native Maxwell backend %ux%u (swapchain=%u in_flight=%u) fb=%p ds=%p sh=%p cmd=%p up=%p desc=%p ubo=%p img_gpu=0x%llx samp_gpu=0x%llx ubo_gpu=0x%llx",
                   g_dk.width, g_dk.height, kSwapchainCount, kFramesInFlight,
                   (void*)g_dk.fb_mem, (void*)g_dk.depth_mem, (void*)g_dk.shader_mem,
                   (void*)g_dk.cmd_mem, (void*)g_dk.upload_mem, (void*)g_dk.desc_mem, (void*)g_dk.ubo_mem,
                   (unsigned long long)g_dk.img_desc_gpu, (unsigned long long)g_dk.samp_desc_gpu, (unsigned long long)g_dk.ubo_gpu);
    return 1;
}

struct Ui2DVert {
    float x, y, z, w;
    float r, g, b, a;
    float u, v;
};

static void EmitUi2DPass(DkCmdBuf cb, const Ui2DVert *verts, uint32_t vert_count,
                         uint32_t desc_slot, float mode_x, bool alpha_blend) {
    uint32_t bytes = vert_count * sizeof(Ui2DVert);
    uint8_t *dst_cpu = nullptr;
    DkGpuAddr dst_gpu = 0;
    if (!AllocUpload(bytes, 16u, &dst_cpu, &dst_gpu)) return;
    std::memcpy(dst_cpu, verts, bytes);

    DkImageView cv{};
    dkImageViewDefaults(&cv, &g_dk.backbuffer_wrapper.image);
    const DkImageView *cvs[] = {&cv};
    dkCmdBufBindRenderTargets(cb, cvs, 1, nullptr);

    DkViewport vp{0.f, 0.f, static_cast<float>(g_dk.width), static_cast<float>(g_dk.height), 0.f, 1.f};
    DkScissor sc{0u, 0u, g_dk.width, g_dk.height};
    dkCmdBufSetViewports(cb, 0, &vp, 1);
    dkCmdBufSetScissors(cb, 0, &sc, 1);

    DkRasterizerState rast;
    dkRasterizerStateDefaults(&rast);
    rast.cullMode = DkFace_None;
    dkCmdBufBindRasterizerState(cb, &rast);

    DkDepthStencilState ds;
    dkDepthStencilStateDefaults(&ds);
    ds.depthTestEnable = false;
    ds.depthWriteEnable = false;
    dkCmdBufBindDepthStencilState(cb, &ds);

    DkColorState cs;
    dkColorStateDefaults(&cs);
    dkColorStateSetBlendEnable(&cs, 0, alpha_blend);
    dkCmdBufBindColorState(cb, &cs);
    if (alpha_blend) {
        DkBlendState bs;
        dkBlendStateDefaults(&bs);
        bs.srcColorBlendFactor = DkBlendFactor_SrcAlpha;
        bs.dstColorBlendFactor = DkBlendFactor_InvSrcAlpha;
        bs.srcAlphaBlendFactor = DkBlendFactor_One;
        bs.dstAlphaBlendFactor = DkBlendFactor_InvSrcAlpha;
        dkCmdBufBindBlendStates(cb, 0, &bs, 1);
    }

    DkColorWriteState cws;
    dkColorWriteStateDefaults(&cws);
    dkColorWriteStateSetMask(&cws, 0, 0xfu);
    dkCmdBufBindColorWriteState(cb, &cws);

    const DkShader *shaders[2] = {&g_dk.vs_ui, &g_dk.ps_ui};
    dkCmdBufBindShaders(cb, DkStageFlag_GraphicsMask, shaders, 2);

    float vs_scale_bias[4] = {
        2.0f / static_cast<float>(g_dk.width),
        -2.0f / static_cast<float>(g_dk.height),
        -1.0f,
        1.0f
    };
    float ps_mode[4] = { mode_x, 0.0f, 0.0f, 0.0f };
    DkGpuAddr ui_vs_ubo = g_dk.ubo_gpu + 3072u;
    DkGpuAddr ui_ps_ubo = g_dk.ubo_gpu + 3328u;
    dkCmdBufBindUniformBuffer(cb, DkStage_Vertex, 0, ui_vs_ubo, 256u);
    dkCmdBufPushConstants(cb, ui_vs_ubo, 256u, 0, 16u, vs_scale_bias);
    dkCmdBufBindUniformBuffer(cb, DkStage_Fragment, 1, ui_ps_ubo, 256u);
    dkCmdBufPushConstants(cb, ui_ps_ubo, 256u, 0, 16u, ps_mode);

    DkResHandle h = dkMakeTextureHandle(desc_slot, 3u /*clampU+clampV+point 1:1*/);
    dkCmdBufBindTextures(cb, DkStage_Fragment, 0, &h, 1);

    DkVtxAttribState attribs[3]{};
    attribs[0] = {0, 0, 0u,  DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0};
    attribs[1] = {0, 0, 16u, DkVtxAttribSize_4x32, DkVtxAttribType_Float, 0};
    attribs[2] = {0, 0, 32u, DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0};
    dkCmdBufBindVtxAttribState(cb, attribs, 3);

    DkVtxBufferState vbs{sizeof(Ui2DVert), 0};
    dkCmdBufBindVtxBufferState(cb, &vbs, 1);
    dkCmdBufBindVtxBuffer(cb, 0, dst_gpu, bytes);
    dkCmdBufDraw(cb, DkPrimitive_Triangles, vert_count, 1, 0, 0);
    g_dk.rt_dirty = true;
}

static void CompositePillarboxAndOverlay(DkCmdBuf cb) {
    // 1. In 4:3 Classic mode, paint crisp pure-black sidebars [0..160) and [1120..1280)
    if (fr3_cfg_is_43()) {
        const float W = static_cast<float>(g_dk.width);
        const float H = static_cast<float>(g_dk.height);
        const Ui2DVert bars[12] = {
            {   0.f, 0.f, 0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            { 160.f, 0.f, 0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            { 160.f, H,   0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            {   0.f, 0.f, 0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            { 160.f, H,   0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            {   0.f, H,   0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },

            { 1120.f, 0.f, 0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            { W,      0.f, 0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            { W,      H,   0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            { 1120.f, 0.f, 0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            { W,      H,   0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
            { 1120.f, H,   0.f, 1.f,  0.f, 0.f, 0.f, 1.f,  0.f, 0.f },
        };
        EmitUi2DPass(cb, bars, 12u, 0u, 0.0f /*color-only*/, false);
    }

    // 2. Composite Switch interactive submenu / top-left status pill / toast
    if (!g_dk.overlay_ready) return;
    uint32_t ow = 0, oh = 0, gen = 0;
    float dx = 0.f, dy = 0.f;
    int is_menu = 0;
    const uint8_t *rgba = fr3_overlay_prepare_rgba(&ow, &oh, &dx, &dy, &gen, &is_menu);
    if (!rgba || ow == 0 || oh == 0) return;

    uint32_t slot = g_dk.slot_idx;
    if (g_dk.overlay_uploaded_gen[slot] != gen) {
        uint32_t sz = ow * oh * 4u;
        uint8_t *dst_cpu = nullptr;
        DkGpuAddr dst_gpu = 0;
        if (AllocUpload(sz, 256u, &dst_cpu, &dst_gpu)) {
            std::memcpy(dst_cpu, rgba, sz);
            DkCopyBuf src_buf{dst_gpu, 0, 0};
            DkImageView dst_view;
            dkImageViewDefaults(&dst_view, &g_dk.overlay_images[slot]);
            DkImageRect rect{0, 0, 0, ow, oh, 1};
            dkCmdBufCopyBufferToImage(cb, &src_buf, &dst_view, &rect, 0);
            fr3_dk_drain_cpu_wc();
            fr3_dk_barrier_l2_then_tex_desc(cb);
            g_dk.overlay_uploaded_gen[slot] = gen;
        }
    }

    float u1 = static_cast<float>(ow) / static_cast<float>(g_dk.width);
    float v1 = static_cast<float>(oh) / static_cast<float>(g_dk.height);
    float x0 = dx, y0 = dy, x1 = dx + static_cast<float>(ow), y1 = dy + static_cast<float>(oh);
    float br = 1.0f;
    float pass_mode = 2.0f; /* tex-only */
    bool pass_blend = true;
    if (is_menu == 2 && fr3_overlay_is_boot_splash_active(&br)) {
        pass_mode = 1.0f; /* tex * v_color for smooth hardware fade-in/out */
        pass_blend = false;
    }
    const Ui2DVert quad[6] = {
        { x0, y0, 0.f, 1.f,  br, br, br, 1.f,  0.f, 0.f },
        { x1, y0, 0.f, 1.f,  br, br, br, 1.f,  u1,  0.f },
        { x1, y1, 0.f, 1.f,  br, br, br, 1.f,  u1,  v1  },
        { x0, y0, 0.f, 1.f,  br, br, br, 1.f,  0.f, 0.f },
        { x1, y1, 0.f, 1.f,  br, br, br, 1.f,  u1,  v1  },
        { x0, y1, 0.f, 1.f,  br, br, br, 1.f,  0.f, v1  },
    };
    EmitUi2DPass(cb, quad, 6u, g_dk.overlay_desc_slots[slot], pass_mode, pass_blend);
}

void fr3_deko_play_boot_splash_3s(void) {
    if (!g_dk.initialized || !g_dk.overlay_ready) return;
    extern int fr3_switch_is_quitting(void);
    extern int fr3_win32_is_quitting(void);

    fr3_switch_log("[SPLASH] Showing 3.0s opening dedication splash: 由 ArakiW 敬献");
    const uint64_t t_start = armGetSystemTick();
    constexpr double kTotalMs = 3000.0;
    constexpr double kFadeMs  = 400.0;
    for (;;) {
        if (fr3_switch_is_quitting() || fr3_win32_is_quitting()) break;
        const double elapsed_ms = static_cast<double>(armTicksToNs(armGetSystemTick() - t_start)) * 1e-6;
        if (elapsed_ms >= kTotalMs) break;
        float br = 1.0f;
        if (elapsed_ms < kFadeMs) {
            br = static_cast<float>(elapsed_ms / kFadeMs);
        } else if (elapsed_ms > kTotalMs - kFadeMs) {
            br = static_cast<float>((kTotalMs - elapsed_ms) / kFadeMs);
        }
        fr3_overlay_set_boot_splash(1, br);
        fr3_deko_present();
    }
    fr3_overlay_set_boot_splash(0, 1.0f);
    // Present 1 clean black frame before handing off to Title screen
    if (!fr3_switch_is_quitting() && !fr3_win32_is_quitting()) {
        EnsureFrameOpen();
        if (g_dk.frame_open) {
            DkCmdBuf cb = CurrentCmdBuf();
            DkImageView cv{};
            dkImageViewDefaults(&cv, &g_dk.backbuffer_wrapper.image);
            const DkImageView *cvs[] = {&cv};
            dkCmdBufBindRenderTargets(cb, cvs, 1, nullptr);
            dkCmdBufClearColorFloat(cb, 0, DkColorMask_RGBA, 0.0f, 0.0f, 0.0f, 1.0f);
        }
        fr3_deko_present();
    }
}

void fr3_deko_present(void) {
    if (!g_dk.initialized) return;
    EnsureFrameOpen();
    if (!g_dk.frame_open) return;
    if (g_dk.white_tex && g_dk.white_tex->dirty) {
        UploadTextureIfDirty(g_dk.white_tex);
    }

    fr3_overlay_update_telemetry(g_dk.smoothed_fps, g_dk.smoothed_ms, g_dk.draw_calls_this_frame);

    DkCmdBuf cb = CurrentCmdBuf();
    CompositePillarboxAndOverlay(cb);

    DkCmdList list = dkCmdBufFinishList(cb);
    fr3_dk_drain_cpu_wc(); // Mandatory dsb st before submit!
    dkQueueWaitFence(g_dk.queue, &g_dk.acquire_fence);
    dkQueueSubmitCommands(g_dk.queue, list);
    dkQueueSignalFence(g_dk.queue, &g_dk.fences[g_dk.slot_idx], false);
    dkQueueFlush(g_dk.queue);
    g_dk.fence_used[g_dk.slot_idx] = true;

    // Zero-lag pre-present microsecond frame pacer honoring Switch submenu fps_cap (60/40/30/0)
    uint64_t target_ns = 0ULL;
    if (g_fr3_cfg.fps_cap == 60)      target_ns = 16600000ULL;
    else if (g_fr3_cfg.fps_cap == 40) target_ns = 24950000ULL;
    else if (g_fr3_cfg.fps_cap == 30) target_ns = 33250000ULL;

    uint64_t now = armGetSystemTick();
    if (target_ns != 0ULL && g_dk.last_present_ticks != 0) {
        uint64_t elapsed_ns = armTicksToNs(now - g_dk.last_present_ticks);
        if (elapsed_ns < target_ns) {
            uint64_t rem = target_ns - elapsed_ns;
            if (rem > 1500000ULL) {
                svcSleepThread(static_cast<s64>(rem - 1000000ULL));
            }
        }
    }
    dkQueuePresentImage(g_dk.queue, g_dk.swapchain, g_dk.acquired_image);
    uint64_t present_now = armGetSystemTick();
    double dt_ms = (g_dk.last_present_ticks != 0)
        ? (static_cast<double>(armTicksToNs(present_now - g_dk.last_present_ticks)) * 1e-6)
        : 16.67;
    if (dt_ms > 0.5 && dt_ms < 500.0) {
        g_dk.smoothed_ms = g_dk.smoothed_ms * 0.85f + static_cast<float>(dt_ms) * 0.15f;
        g_dk.smoothed_fps = (g_dk.smoothed_ms > 0.1f) ? (1000.0f / g_dk.smoothed_ms) : 60.0f;
    }
    if (g_dk.frame_index == 0) {
        fr3_switch_log("[DEKO3D] First frame presented (draws=%u upload_used=%u)",
                       g_dk.draw_calls_this_frame, g_dk.upload_cursor);
    }
    g_dk.last_present_ticks = present_now;
    g_dk.frame_open = false;
    g_dk.frame_index++;
}

void fr3_deko_shutdown(void) {
    if (!g_dk.initialized) return;
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        if (g_dk.fence_used[i]) dkFenceWait(&g_dk.fences[i], -1);
    }
    dkQueueWaitIdle(g_dk.queue);
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        if (g_dk.cmdbufs[i]) dkCmdBufDestroy(g_dk.cmdbufs[i]);
    }
    if (g_dk.swapchain) dkSwapchainDestroy(g_dk.swapchain);
    if (g_dk.queue) dkQueueDestroy(g_dk.queue);
    for (uint32_t i = 0; i < g_dk.num_image_slabs; ++i) {
        if (g_dk.image_slabs[i].block) dkMemBlockDestroy(g_dk.image_slabs[i].block);
    }
    for (uint32_t i = 0; i < g_dk.num_buf_slabs; ++i) {
        if (g_dk.buf_slabs[i].block) dkMemBlockDestroy(g_dk.buf_slabs[i].block);
    }
    if (g_dk.ubo_mem) dkMemBlockDestroy(g_dk.ubo_mem);
    if (g_dk.desc_mem) dkMemBlockDestroy(g_dk.desc_mem);
    if (g_dk.upload_mem) dkMemBlockDestroy(g_dk.upload_mem);
    if (g_dk.cmd_mem) dkMemBlockDestroy(g_dk.cmd_mem);
    if (g_dk.shader_mem) dkMemBlockDestroy(g_dk.shader_mem);
    if (g_dk.depth_mem) dkMemBlockDestroy(g_dk.depth_mem);
    if (g_dk.fb_mem) dkMemBlockDestroy(g_dk.fb_mem);
    if (g_dk.device) dkDeviceDestroy(g_dk.device);
    g_dk.initialized = false;
}

void *fr3_deko_get_d3d_object(void) { return &g_d3d_obj; }
void *fr3_deko_get_d3d_device(void) { return &g_d3d_dev; }
void *fr3_deko_get_backbuffer_surface(void) { return &g_dk.backbuffer_wrapper; }
void *fr3_deko_get_depth_surface(void) { return &g_dk.depth_wrapper; }

int fr3_deko_lock_texture(void *tex_p, int level, unsigned char **data, int *pitch) {
    auto *t = static_cast<D3DTexture *>(tex_p);
    if (!t || t->cpu_pixels.empty()) return 0;
    if (level > 0) {
        // Base mip level 0 is uploaded to GPU; direct sub-mips to a safe scratch buffer
        // so mip level 1..N writes NEVER clobber mip level 0!
        uint32_t mw = std::max<uint32_t>(1u, t->width >> level);
        uint32_t mh = std::max<uint32_t>(1u, t->height >> level);
        uint32_t mpitch = 0;
        uint32_t mbytes = 0;
        if (IsDxtFormat(t->d3d_format)) {
            uint32_t bw = (mw + 3u) / 4u;
            uint32_t bh = (mh + 3u) / 4u;
            uint32_t bpb = (t->d3d_format == D3DFMT_DXT1) ? 8u : 16u;
            mpitch = bw * bpb;
            mbytes = mpitch * bh;
        } else {
            mpitch = mw * D3DFormatBpp(t->d3d_format);
            mbytes = mpitch * mh;
        }
        if (g_dk.mip_discard_buf.size() < mbytes) {
            g_dk.mip_discard_buf.resize(std::max<uint32_t>(mbytes, 256u * 1024u), 0);
        }
        if (data) *data = g_dk.mip_discard_buf.data();
        if (pitch) *pitch = static_cast<int>(mpitch);
        return 1;
    }
    if (data) *data = t->cpu_pixels.data();
    if (pitch) *pitch = static_cast<int>(t->cpu_pitch);
    t->dirty = true;
    return 1;
}

int fr3_deko_unlock_texture(void *tex_p, int level) {
    auto *t = static_cast<D3DTexture *>(tex_p);
    if (!t) return 0;
    if (level == 0) {
        t->dirty = true;
        QueueTextureUpload(t);
    }
    return 1;
}

int fr3_deko_lock_surface(void *surf_p, unsigned char **data, int *pitch) {
    return fr3_deko_lock_texture(surf_p, 0, data, pitch);
}
int fr3_deko_unlock_surface(void *surf_p) {
    return fr3_deko_unlock_texture(surf_p, 0);
}
int fr3_deko_lock_cube_texture(void *tex_p, int face, unsigned char **data, int *pitch) {
    return fr3_deko_lock_texture(tex_p, face > 0 ? 1 : 0, data, pitch);
}
int fr3_deko_unlock_cube_texture(void *tex_p, int face) {
    return fr3_deko_unlock_texture(tex_p, face > 0 ? 1 : 0);
}

void *fr3_deko_create_offscreen_surface(int width, int height, int /*flag*/) {
    D3DTexture *t = nullptr;
    Dev_CreateTexture(&g_d3d_dev, width, height, 1, 1, D3DFMT_A8R8G8B8, 0, &t, nullptr);
    return t;
}

void fr3_deko_release_surface(void *surf_p) {
    Tex_Release(static_cast<D3DTexture *>(surf_p));
}

} // extern "C"
