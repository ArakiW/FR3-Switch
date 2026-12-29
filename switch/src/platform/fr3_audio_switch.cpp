// Nintendo Switch audout (48000 Hz / 2ch / Int16) + DirectSound8 COM + a_stream WAV backend.
// Follows Switch production rules: 4 KiB aligned buffers, armDCacheFlush before append,
// Core 2 priority 0x28 mixer thread, Sleep/HOME Stop/Start recovery, NO audoutFlushAudioOutBuffers.

#include <switch.h>
#include "fr3_switch_cfg.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
void fr3_switch_log(const char* fmt, ...);
bool fr3_switch_consume_audio_resume(void);
FILE* fr3_switch_fopen(const char* filename, const char* mode);
}

namespace {

constexpr uint32_t kOutSampleRate = 48000;
constexpr uint32_t kNumSlots = 4;
constexpr uint32_t kFramesPerSlot = 1024; // 21.3 ms per buffer -> ~4096B aligned (1024 * 2ch * 2B = 4096 B exact!)
constexpr uint32_t kBytesPerSlot = kFramesPerSlot * 2 * sizeof(int16_t);
static_assert(kBytesPerSlot == 4096, "Slot must be exact multiple of 4096 bytes");

struct alignas(0x1000) AudioSlotBuffer {
    int16_t samples[kFramesPerSlot * 2];
};

// Shared PCM sample data (can be referenced by cloned/duplicated IDirectSoundBuffer8 instances!)
struct SharedPcmData {
    std::atomic<int32_t> refs{1};
    std::vector<uint8_t> bytes;
    uint16_t channels = 1;
    uint16_t bits_per_sample = 16;
    uint32_t sample_rate = 22050;
};

struct Fr3DSBuffer;

struct Fr3DSBufferVtbl {
    int32_t (*QueryInterface)(Fr3DSBuffer*, const void*, void**);
    uint32_t (*AddRef)(Fr3DSBuffer*);
    uint32_t (*Release)(Fr3DSBuffer*);
    int32_t (*GetCaps)(Fr3DSBuffer*, void*);
    int32_t (*GetCurrentPosition)(Fr3DSBuffer*, uint32_t*, uint32_t*);
    int32_t (*GetFormat)(Fr3DSBuffer*, void*, uint32_t, uint32_t*);
    int32_t (*GetVolume)(Fr3DSBuffer*, int32_t*);
    int32_t (*GetPan)(Fr3DSBuffer*, int32_t*);
    int32_t (*GetFrequency)(Fr3DSBuffer*, uint32_t*);
    int32_t (*GetStatus)(Fr3DSBuffer*, uint32_t*);
    int32_t (*Initialize)(Fr3DSBuffer*, void*, const void*);
    int32_t (*Lock)(Fr3DSBuffer*, uint32_t, uint32_t, void**, uint32_t*, void**, uint32_t*, uint32_t);
    int32_t (*Play)(Fr3DSBuffer*, uint32_t, uint32_t, uint32_t);
    int32_t (*SetCurrentPosition)(Fr3DSBuffer*, uint32_t);
    int32_t (*SetFormat)(Fr3DSBuffer*, const void*);
    int32_t (*SetVolume)(Fr3DSBuffer*, int32_t);
    int32_t (*SetPan)(Fr3DSBuffer*, int32_t);
    int32_t (*SetFrequency)(Fr3DSBuffer*, uint32_t);
    int32_t (*Stop)(Fr3DSBuffer*);
    int32_t (*Unlock)(Fr3DSBuffer*, void*, uint32_t, void*, uint32_t);
    int32_t (*Restore)(Fr3DSBuffer*);
    int32_t (*SetFX)(Fr3DSBuffer*, uint32_t, void*, uint32_t*);
    int32_t (*AcquireResources)(Fr3DSBuffer*, uint32_t, uint32_t, uint32_t*);
    int32_t (*GetObjectInPath)(Fr3DSBuffer*, const void*, uint32_t, const void*, void**);
};

struct Fr3DSBuffer {
    const Fr3DSBufferVtbl* lpVtbl;
    std::atomic<uint32_t> refcount{1};
    SharedPcmData* pcm = nullptr;
    uint32_t flags = 0;
    uint32_t frequency = 22050;
    int32_t volume_mb = 0;   // hundredths of dB [-10000..0]
    int32_t pan_mb = 0;      // hundredths of dB [-10000..+10000]
    float gain_l = 1.0f;
    float gain_r = 1.0f;
    float cur_gain_l = 0.0f;
    float cur_gain_r = 0.0f;
    double play_pos = 0.0;   // in source frames
    uint64_t play_start_ns = 0;
    uint64_t duration_ns = 0;
    bool playing = false;
    bool stopping = false;
    bool looping = false;
    bool in_mixer_list = false;
};

struct Fr3DS8;
struct Fr3DS8Vtbl {
    int32_t (*QueryInterface)(Fr3DS8*, const void*, void**);
    uint32_t (*AddRef)(Fr3DS8*);
    uint32_t (*Release)(Fr3DS8*);
    int32_t (*CreateSoundBuffer)(Fr3DS8*, const void*, Fr3DSBuffer**, void*);
    int32_t (*GetCaps)(Fr3DS8*, void*);
    int32_t (*DuplicateSoundBuffer)(Fr3DS8*, Fr3DSBuffer*, Fr3DSBuffer**);
    int32_t (*SetCooperativeLevel)(Fr3DS8*, void*, uint32_t);
};
struct Fr3DS8 {
    const Fr3DS8Vtbl* lpVtbl;
    std::atomic<uint32_t> refcount{1};
};

// DirectSound 3D Buffer & Listener minimal stubs (soundsys.c uses software 3D when hardware_3d=0)
struct Fr3DS3DStub {
    const void* lpVtbl;
    std::atomic<uint32_t> refcount{1};
};

// DirectSound FX (Echo / Distortion / I3DL2Reverb) singleton stub for tunnel/environment FX in seffects.c
struct Fr3DSFXStub;
struct Fr3DSFXStubVtbl {
    int32_t (*QueryInterface)(Fr3DSFXStub*, const void*, void**);
    uint32_t (*AddRef)(Fr3DSFXStub*);
    uint32_t (*Release)(Fr3DSFXStub*);
    int32_t (*SetAllParameters)(Fr3DSFXStub*, const void*);
    int32_t (*GetAllParameters)(Fr3DSFXStub*, void*);
};
struct Fr3DSFXStub {
    const Fr3DSFXStubVtbl* lpVtbl;
};

int32_t DSFX_QI(Fr3DSFXStub* s, const void*, void** out) { if (out) *out = s; return 0; }
uint32_t DSFX_AddRef(Fr3DSFXStub*) { return 1; }
uint32_t DSFX_Release(Fr3DSFXStub*) { return 1; }
int32_t DSFX_SetAllParameters(Fr3DSFXStub*, const void*) { return 0; }
int32_t DSFX_GetAllParameters(Fr3DSFXStub*, void*) { return 0; }

const Fr3DSFXStubVtbl g_dsfx_vtbl = {
    DSFX_QI, DSFX_AddRef, DSFX_Release, DSFX_SetAllParameters, DSFX_GetAllParameters
};
Fr3DSFXStub g_dsfx_stub = { &g_dsfx_vtbl };

// Native Switch streaming WAV music player (replaces PC DirectShow modules5/sound/pc/wma.c)
struct BgmStreamer {
    RMutex lock{};
    bool lock_init = false;
    FILE* fp = nullptr;
    uint16_t fmt_tag = 0;
    uint16_t channels = 2;
    uint16_t block_align = 256;
    uint16_t bits_per_sample = 16;
    uint32_t sample_rate = 44100;
    uint32_t file_data_left = 0;
    uint32_t fact_samples = 0;
    uint32_t emitted_frames = 0;
    std::vector<std::pair<int16_t, int16_t>> adpcm_coefs;

    static constexpr size_t kFileBufSize = 16384;
    uint8_t file_buf[kFileBufSize];
    size_t file_buf_pos = 0;
    size_t file_buf_len = 0;

    static constexpr size_t kPcmBufFrames = 4096;
    float pcm_l[kPcmBufFrames];
    float pcm_r[kPcmBufFrames];
    size_t pcm_avail = 0;
    double pcm_read_pos = 0.0;

    float target_vol = 0.5f;
    float cur_vol = 0.0f;
    bool playing = false;
    bool paused = false;
    bool stopping = false;
    std::atomic<bool> finished_pending{false};
    void (*finished_cb)(void) = nullptr;
};

BgmStreamer g_bgm;

void EnsureBgmLockInit() {
    if (!g_bgm.lock_init) {
        rmutexInit(&g_bgm.lock);
        g_bgm.lock_init = true;
    }
}

void BgmCloseLocked() {
    if (g_bgm.fp) {
        fclose(g_bgm.fp);
        g_bgm.fp = nullptr;
    }
    g_bgm.file_data_left = 0;
    g_bgm.file_buf_pos = 0;
    g_bgm.file_buf_len = 0;
    g_bgm.pcm_avail = 0;
    g_bgm.pcm_read_pos = 0.0;
    g_bgm.emitted_frames = 0;
    g_bgm.fact_samples = 0;
    g_bgm.playing = false;
    g_bgm.paused = false;
    g_bgm.stopping = false;
    g_bgm.cur_vol = 0.0f;
}

// Audio Mixer & Switch audout state
struct MixerState {
    RMutex lock{};
    std::vector<Fr3DSBuffer*> buffers;
    bool audout_ready = false;
    std::atomic<bool> thread_running{false};
    std::atomic<uint64_t> last_release_ns{0};
    std::atomic<uint32_t> release_count{0};
    Thread mixer_thread{};
    alignas(0x1000) uint8_t mixer_stack[128 * 1024];
    AudioSlotBuffer slots[kNumSlots];
    AudioOutBuffer nx_bufs[kNumSlots];
    bool slot_released[kNumSlots];
};

MixerState g_mix;

void UpdateBufferGains(Fr3DSBuffer* b) {
    float vol = 0.0f;
    if (b->volume_mb > -9950) {
        vol = std::pow(10.0f, static_cast<float>(b->volume_mb) / 2000.0f);
        if (vol > 1.0f) vol = 1.0f;
    }
    float pan_l = 1.0f;
    float pan_r = 1.0f;
    if (b->pan_mb > 0) {
        pan_l = std::pow(10.0f, static_cast<float>(-b->pan_mb) / 2000.0f);
    } else if (b->pan_mb < 0) {
        pan_r = std::pow(10.0f, static_cast<float>(b->pan_mb) / 2000.0f);
    }
    b->gain_l = vol * pan_l;
    b->gain_r = vol * pan_r;
}

void ReleasePcm(SharedPcmData* p) {
    if (!p) return;
    if (p->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete p;
    }
}

#pragma pack(push, 1)
struct WaveFormatEx {
    uint16_t wFormatTag;
    uint16_t nChannels;
    uint32_t nSamplesPerSec;
    uint32_t nAvgBytesPerSec;
    uint16_t nBlockAlign;
    uint16_t wBitsPerSample;
    uint16_t cbSize;
};
#pragma pack(pop)
static_assert(sizeof(WaveFormatEx) == 18, "WaveFormatEx must match packed 18-byte mmreg.h layout");

static constexpr int32_t kMsAdpcmAdaptTable[16] = {
    230, 230, 230, 230, 307, 409, 512, 614,
    768, 614, 512, 409, 307, 230, 230, 230
};

static constexpr int16_t kMsAdpcmDefaultCoefs[7][2] = {
    { 256,    0 },
    { 512, -256 },
    {   0,    0 },
    { 192,   64 },
    { 240,    0 },
    { 460, -208 },
    { 392, -232 },
};

inline int16_t ClampInt16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return static_cast<int16_t>(v);
}

inline int16_t MsAdpcmDecodeNibble(uint8_t nibble, int32_t& samp1, int32_t& samp2,
                                   int32_t& delta, int32_t coef1, int32_t coef2) {
    int32_t sn = (nibble >= 8u) ? (static_cast<int32_t>(nibble) - 16) : static_cast<int32_t>(nibble);
    int32_t pred = ((samp1 * coef1) + (samp2 * coef2)) / 256;
    pred += sn * delta;
    int16_t out = ClampInt16(pred);
    samp2 = samp1;
    samp1 = out;
    delta = (kMsAdpcmAdaptTable[nibble & 0x0Fu] * delta) / 256;
    if (delta < 16) delta = 16;
    return out;
}

bool DecodeMsAdpcmToPcm16(const uint8_t* data, uint32_t data_len,
                          uint16_t channels, uint16_t block_align,
                          const std::vector<std::pair<int16_t, int16_t>>& coefs,
                          uint32_t fact_samples,
                          std::vector<uint8_t>& out_pcm_bytes) {
    if (!data || data_len == 0 || (channels != 1 && channels != 2) || block_align == 0) {
        return false;
    }
    const uint32_t hdr_bytes = (channels == 1) ? 7u : 14u;
    if (block_align < hdr_bytes) return false;

    const uint32_t num_blocks = (data_len + block_align - 1u) / block_align;
    const uint32_t est_frames_per_block = 2u + ((block_align - hdr_bytes) * 2u) / channels;
    std::vector<int16_t> samples;
    samples.reserve(static_cast<size_t>(num_blocks) * est_frames_per_block * channels);

    auto get_coef = [&](uint8_t idx) -> std::pair<int32_t, int32_t> {
        if (idx < coefs.size()) return { coefs[idx].first, coefs[idx].second };
        if (idx < 7u) return { kMsAdpcmDefaultCoefs[idx][0], kMsAdpcmDefaultCoefs[idx][1] };
        return { 256, 0 };
    };

    for (uint32_t off = 0; off < data_len; off += block_align) {
        const uint32_t bsz = std::min<uint32_t>(block_align, data_len - off);
        if (bsz < hdr_bytes) break;
        const uint8_t* b = data + off;

        if (channels == 1) {
            uint8_t pred_idx = b[0];
            int16_t d0 = 0, s1_raw = 0, s2_raw = 0;
            memcpy(&d0, b + 1, 2);
            memcpy(&s1_raw, b + 3, 2);
            memcpy(&s2_raw, b + 5, 2);
            auto [c1, c2] = get_coef(pred_idx);
            int32_t delta = (d0 < 16) ? 16 : static_cast<int32_t>(d0);
            int32_t samp1 = s1_raw;
            int32_t samp2 = s2_raw;

            // MS-ADPCM emits iSamp2 first, then iSamp1
            samples.push_back(s2_raw);
            samples.push_back(s1_raw);

            for (uint32_t j = 7u; j < bsz; ++j) {
                uint8_t byte = b[j];
                samples.push_back(MsAdpcmDecodeNibble((byte >> 4) & 0x0Fu, samp1, samp2, delta, c1, c2));
                samples.push_back(MsAdpcmDecodeNibble(byte & 0x0Fu,        samp1, samp2, delta, c1, c2));
            }
        } else {
            uint8_t p0 = b[0], p1 = b[1];
            int16_t d0 = 0, d1 = 0, s10 = 0, s11 = 0, s20 = 0, s21 = 0;
            memcpy(&d0,  b + 2,  2);
            memcpy(&d1,  b + 4,  2);
            memcpy(&s10, b + 6,  2);
            memcpy(&s11, b + 8,  2);
            memcpy(&s20, b + 10, 2);
            memcpy(&s21, b + 12, 2);
            auto [c10, c20] = get_coef(p0);
            auto [c11, c21] = get_coef(p1);
            int32_t delta0 = (d0 < 16) ? 16 : static_cast<int32_t>(d0);
            int32_t delta1 = (d1 < 16) ? 16 : static_cast<int32_t>(d1);
            int32_t samp1_0 = s10, samp2_0 = s20;
            int32_t samp1_1 = s11, samp2_1 = s21;

            samples.push_back(s20);
            samples.push_back(s21);
            samples.push_back(s10);
            samples.push_back(s11);

            for (uint32_t j = 14u; j < bsz; ++j) {
                uint8_t byte = b[j];
                int16_t out_l = MsAdpcmDecodeNibble((byte >> 4) & 0x0Fu, samp1_0, samp2_0, delta0, c10, c20);
                int16_t out_r = MsAdpcmDecodeNibble(byte & 0x0Fu,        samp1_1, samp2_1, delta1, c11, c21);
                samples.push_back(out_l);
                samples.push_back(out_r);
            }
        }
    }

    if (fact_samples > 0 && static_cast<size_t>(fact_samples) * channels < samples.size()) {
        samples.resize(static_cast<size_t>(fact_samples) * channels);
    }
    if (samples.empty()) return false;

    out_pcm_bytes.resize(samples.size() * sizeof(int16_t));
    memcpy(out_pcm_bytes.data(), samples.data(), out_pcm_bytes.size());
    return true;
}

inline void ReadPcmFrame(const uint8_t* raw, uint32_t idx, uint32_t ch, uint32_t bps,
                         float& out_l, float& out_r) {
    const uint32_t frame_bytes = bps * ch;
    if (bps == 2u) {
        const int16_t* s16 = reinterpret_cast<const int16_t*>(raw + idx * frame_bytes);
        out_l = static_cast<float>(s16[0]) * (1.0f / 32768.0f);
        out_r = (ch == 2u) ? (static_cast<float>(s16[1]) * (1.0f / 32768.0f)) : out_l;
    } else {
        const uint8_t* u8 = raw + idx * frame_bytes;
        out_l = (static_cast<float>(u8[0]) - 128.0f) * (1.0f / 128.0f);
        out_r = (ch == 2u) ? ((static_cast<float>(u8[1]) - 128.0f) * (1.0f / 128.0f)) : out_l;
    }
}

uint32_t BgmReadBytesLocked(uint8_t* dst, uint32_t want) {
    uint32_t got = 0;
    while (got < want) {
        size_t avail = g_bgm.file_buf_len - g_bgm.file_buf_pos;
        if (avail == 0) {
            if (!g_bgm.fp || g_bgm.file_data_left == 0) break;
            size_t to_read = std::min<size_t>(BgmStreamer::kFileBufSize, g_bgm.file_data_left);
            size_t n = fread(g_bgm.file_buf, 1, to_read, g_bgm.fp);
            if (n == 0) {
                g_bgm.file_data_left = 0;
                break;
            }
            g_bgm.file_data_left -= static_cast<uint32_t>(n);
            g_bgm.file_buf_pos = 0;
            g_bgm.file_buf_len = n;
            avail = n;
        }
        size_t take = std::min<size_t>(want - got, avail);
        memcpy(dst + got, g_bgm.file_buf + g_bgm.file_buf_pos, take);
        g_bgm.file_buf_pos += take;
        got += static_cast<uint32_t>(take);
    }
    return got;
}

bool BgmDecodeChunkLocked() {
    size_t consumed = static_cast<size_t>(g_bgm.pcm_read_pos);
    if (consumed > 0) {
        if (consumed >= g_bgm.pcm_avail) {
            g_bgm.pcm_avail = 0;
            g_bgm.pcm_read_pos = 0.0;
        } else {
            size_t keep = g_bgm.pcm_avail - consumed;
            memmove(g_bgm.pcm_l, g_bgm.pcm_l + consumed, keep * sizeof(float));
            memmove(g_bgm.pcm_r, g_bgm.pcm_r + consumed, keep * sizeof(float));
            g_bgm.pcm_avail = keep;
            g_bgm.pcm_read_pos -= static_cast<double>(consumed);
        }
    }
    if (g_bgm.fact_samples > 0 && g_bgm.emitted_frames >= g_bgm.fact_samples) {
        return false;
    }

    auto push_frame = [&](int16_t sl, int16_t sr) {
        if (g_bgm.pcm_avail >= BgmStreamer::kPcmBufFrames) return;
        if (g_bgm.fact_samples > 0 && g_bgm.emitted_frames >= g_bgm.fact_samples) return;
        g_bgm.pcm_l[g_bgm.pcm_avail] = static_cast<float>(sl) * (1.0f / 32768.0f);
        g_bgm.pcm_r[g_bgm.pcm_avail] = static_cast<float>(sr) * (1.0f / 32768.0f);
        g_bgm.pcm_avail++;
        g_bgm.emitted_frames++;
    };

    if (g_bgm.fmt_tag == 0x0002u) {
        const uint32_t ch = (g_bgm.channels >= 2) ? 2u : 1u;
        const uint32_t hdr_bytes = (ch == 1u) ? 7u : 14u;
        const uint32_t ba = g_bgm.block_align;
        if (ba < hdr_bytes || ba > 4096u) return false;
        const uint32_t max_block_frames = 2u + ((ba - hdr_bytes) * 2u) / ch;
        if (g_bgm.pcm_avail + max_block_frames > BgmStreamer::kPcmBufFrames) {
            return g_bgm.pcm_avail > 0;
        }
        uint8_t blk[4096];
        const uint32_t bsz = BgmReadBytesLocked(blk, ba);
        if (bsz < hdr_bytes) return false;

        auto get_coef = [&](uint8_t idx) -> std::pair<int32_t, int32_t> {
            if (idx < g_bgm.adpcm_coefs.size()) return { g_bgm.adpcm_coefs[idx].first, g_bgm.adpcm_coefs[idx].second };
            if (idx < 7u) return { kMsAdpcmDefaultCoefs[idx][0], kMsAdpcmDefaultCoefs[idx][1] };
            return { 256, 0 };
        };

        const size_t before = g_bgm.pcm_avail;
        if (ch == 1u) {
            uint8_t pred_idx = blk[0];
            int16_t d0 = 0, s1_raw = 0, s2_raw = 0;
            memcpy(&d0, blk + 1, 2);
            memcpy(&s1_raw, blk + 3, 2);
            memcpy(&s2_raw, blk + 5, 2);
            auto [c1, c2] = get_coef(pred_idx);
            int32_t delta = (d0 < 16) ? 16 : static_cast<int32_t>(d0);
            int32_t samp1 = s1_raw, samp2 = s2_raw;
            push_frame(s2_raw, s2_raw);
            push_frame(s1_raw, s1_raw);
            for (uint32_t j = 7u; j < bsz; ++j) {
                uint8_t byte = blk[j];
                int16_t o0 = MsAdpcmDecodeNibble((byte >> 4) & 0x0Fu, samp1, samp2, delta, c1, c2);
                int16_t o1 = MsAdpcmDecodeNibble(byte & 0x0Fu,        samp1, samp2, delta, c1, c2);
                push_frame(o0, o0);
                push_frame(o1, o1);
            }
        } else {
            uint8_t p0 = blk[0], p1 = blk[1];
            int16_t d0 = 0, d1 = 0, s10 = 0, s11 = 0, s20 = 0, s21 = 0;
            memcpy(&d0,  blk + 2,  2);
            memcpy(&d1,  blk + 4,  2);
            memcpy(&s10, blk + 6,  2);
            memcpy(&s11, blk + 8,  2);
            memcpy(&s20, blk + 10, 2);
            memcpy(&s21, blk + 12, 2);
            auto [c10, c20] = get_coef(p0);
            auto [c11, c21] = get_coef(p1);
            int32_t delta0 = (d0 < 16) ? 16 : static_cast<int32_t>(d0);
            int32_t delta1 = (d1 < 16) ? 16 : static_cast<int32_t>(d1);
            int32_t samp1_0 = s10, samp2_0 = s20;
            int32_t samp1_1 = s11, samp2_1 = s21;
            push_frame(s20, s21);
            push_frame(s10, s11);
            for (uint32_t j = 14u; j < bsz; ++j) {
                uint8_t byte = blk[j];
                int16_t ol = MsAdpcmDecodeNibble((byte >> 4) & 0x0Fu, samp1_0, samp2_0, delta0, c10, c20);
                int16_t or_ = MsAdpcmDecodeNibble(byte & 0x0Fu,       samp1_1, samp2_1, delta1, c11, c21);
                push_frame(ol, or_);
            }
        }
        return g_bgm.pcm_avail > before;
    }

    if (g_bgm.fmt_tag == 0x0001u) {
        const uint32_t ch = (g_bgm.channels >= 2) ? 2u : 1u;
        const uint32_t bps = (g_bgm.bits_per_sample == 8) ? 1u : 2u;
        const uint32_t fb = ch * bps;
        const size_t space = BgmStreamer::kPcmBufFrames - g_bgm.pcm_avail;
        const uint32_t want_frames = static_cast<uint32_t>(std::min<size_t>(space, 512u));
        if (want_frames == 0) return g_bgm.pcm_avail > 0;
        uint8_t raw[512 * 4];
        const uint32_t got_bytes = BgmReadBytesLocked(raw, want_frames * fb);
        const uint32_t got_frames = got_bytes / fb;
        if (got_frames == 0) return false;
        for (uint32_t f = 0; f < got_frames; ++f) {
            if (g_bgm.fact_samples > 0 && g_bgm.emitted_frames >= g_bgm.fact_samples) break;
            float l = 0.0f, r = 0.0f;
            ReadPcmFrame(raw, f, ch, bps, l, r);
            g_bgm.pcm_l[g_bgm.pcm_avail] = l;
            g_bgm.pcm_r[g_bgm.pcm_avail] = r;
            g_bgm.pcm_avail++;
            g_bgm.emitted_frames++;
        }
        return true;
    }

    return false;
}

void MixBgmIntoAcc(float* acc, uint32_t frames) {
    if (!g_bgm.lock_init) return;
    rmutexLock(&g_bgm.lock);
    if (!g_bgm.playing) {
        rmutexUnlock(&g_bgm.lock);
        return;
    }
    if (g_bgm.paused && g_bgm.cur_vol <= 0.00001f) {
        rmutexUnlock(&g_bgm.lock);
        return;
    }

    const bool fading_out = g_bgm.stopping || g_bgm.paused;
    const float target_v = fading_out ? 0.0f : (g_bgm.target_vol * 0.65f);
    const uint32_t ramp_n = fading_out ? std::min<uint32_t>(frames, 64u) : frames;
    const float start_v = g_bgm.cur_vol;
    const float dv = (ramp_n > 0) ? ((target_v - start_v) / static_cast<float>(ramp_n)) : 0.0f;

    double step = static_cast<double>(g_bgm.sample_rate ? g_bgm.sample_rate : 44100u) /
                  static_cast<double>(kOutSampleRate);
    if (step < 0.05) step = 0.05;
    if (step > 4.0) step = 4.0;

    float v = start_v;
    bool ended_early = false;
    for (uint32_t i = 0; i < frames; ++i) {
        while (static_cast<size_t>(g_bgm.pcm_read_pos) + 1u >= g_bgm.pcm_avail) {
            if (!BgmDecodeChunkLocked()) break;
        }
        size_t idx0 = static_cast<size_t>(g_bgm.pcm_read_pos);
        if (idx0 >= g_bgm.pcm_avail) {
            // Reached end of BGM WAV stream
            fr3_switch_log("[FR3-BGM] EOF emitted=%u fact=%u left=%u rel=%u",
                           g_bgm.emitted_frames, g_bgm.fact_samples, g_bgm.file_data_left,
                           g_mix.release_count.load(std::memory_order_relaxed));
            BgmCloseLocked();
            g_bgm.finished_pending.store(true, std::memory_order_release);
            ended_early = true;
            break;
        }
        size_t idx1 = (idx0 + 1u < g_bgm.pcm_avail) ? (idx0 + 1u) : idx0;
        float frac = static_cast<float>(g_bgm.pcm_read_pos - static_cast<double>(idx0));
        float sl = g_bgm.pcm_l[idx0] + (g_bgm.pcm_l[idx1] - g_bgm.pcm_l[idx0]) * frac;
        float sr = g_bgm.pcm_r[idx0] + (g_bgm.pcm_r[idx1] - g_bgm.pcm_r[idx0]) * frac;

        if (i < ramp_n) {
            v += dv;
        } else {
            v = target_v;
        }
        acc[i * 2 + 0] += sl * v;
        acc[i * 2 + 1] += sr * v;
        g_bgm.pcm_read_pos += step;

        if (fading_out && (i + 1u) >= ramp_n) {
            if (g_bgm.stopping) {
                BgmCloseLocked();
            } else {
                g_bgm.cur_vol = 0.0f;
            }
            ended_early = true;
            break;
        }
    }
    if (!ended_early) {
        g_bgm.cur_vol = target_v;
    }
    rmutexUnlock(&g_bgm.lock);
}

void MixIntoSlot(int16_t* dst_interleaved, uint32_t frames) {
    static float acc[kFramesPerSlot * 2];
    memset(acc, 0, frames * 2 * sizeof(float));

    rmutexLock(&g_mix.lock);
    for (Fr3DSBuffer* b : g_mix.buffers) {
        if (!b || !b->playing || !b->pcm || b->pcm->bytes.empty()) continue;
        SharedPcmData* pcm = b->pcm;
        uint32_t bps = (pcm->bits_per_sample == 8) ? 1u : 2u;
        uint32_t ch = (pcm->channels >= 2) ? 2u : 1u;
        uint32_t frame_bytes = bps * ch;
        uint32_t total_frames = static_cast<uint32_t>(pcm->bytes.size() / frame_bytes);
        if (total_frames == 0) {
            b->playing = false;
            b->stopping = false;
            b->cur_gain_l = 0.0f;
            b->cur_gain_r = 0.0f;
            continue;
        }

        uint32_t src_rate = b->frequency ? b->frequency : (pcm->sample_rate ? pcm->sample_rate : 22050u);
        double step = static_cast<double>(src_rate) / static_cast<double>(kOutSampleRate);
        if (step < 0.02) step = 0.02;
        if (step > 8.0) step = 8.0;

        const float target_gl = b->stopping ? 0.0f : (b->gain_l * 0.65f);
        const float target_gr = b->stopping ? 0.0f : (b->gain_r * 0.65f);
        const float start_gl = b->cur_gain_l;
        const float start_gr = b->cur_gain_r;

        if (target_gl <= 0.00001f && target_gr <= 0.00001f &&
            start_gl <= 0.00001f && start_gr <= 0.00001f) {
            b->cur_gain_l = 0.0f;
            b->cur_gain_r = 0.0f;
            if (b->stopping) {
                b->playing = false;
                b->stopping = false;
                continue;
            }
            b->play_pos += step * static_cast<double>(frames);
            if (b->play_pos >= static_cast<double>(total_frames)) {
                if (b->looping) {
                    b->play_pos = std::fmod(b->play_pos, static_cast<double>(total_frames));
                } else {
                    b->playing = false;
                }
            }
            continue;
        }

        // Fast 1.33 ms click-free stop fade, 2.0 ms crisp attack fade-in, full-slot smooth volume/pan glide
        uint32_t ramp_n = frames;
        if (b->stopping) {
            ramp_n = std::min<uint32_t>(frames, 64u);
        } else if (start_gl < 0.0005f && start_gr < 0.0005f) {
            ramp_n = std::min<uint32_t>(frames, 96u);
        }
        const float dgl = (ramp_n > 0) ? ((target_gl - start_gl) / static_cast<float>(ramp_n)) : 0.0f;
        const float dgr = (ramp_n > 0) ? ((target_gr - start_gr) / static_cast<float>(ramp_n)) : 0.0f;

        const uint8_t* raw = pcm->bytes.data();
        const double total_d = static_cast<double>(total_frames);
        float gl = start_gl;
        float gr = start_gr;
        bool ended_early = false;

        for (uint32_t i = 0; i < frames; ++i) {
            if (b->play_pos >= total_d) {
                if (b->looping) {
                    b->play_pos = std::fmod(b->play_pos, total_d);
                } else {
                    b->playing = false;
                    b->stopping = false;
                    b->cur_gain_l = 0.0f;
                    b->cur_gain_r = 0.0f;
                    ended_early = true;
                    break;
                }
            }

            uint32_t idx0 = static_cast<uint32_t>(b->play_pos);
            if (idx0 >= total_frames) idx0 = total_frames - 1u;
            float frac = static_cast<float>(b->play_pos - static_cast<double>(idx0));
            uint32_t idx1 = (idx0 + 1u < total_frames) ? (idx0 + 1u) : (b->looping ? 0u : idx0);

            float l0 = 0.0f, r0 = 0.0f, l1 = 0.0f, r1 = 0.0f;
            ReadPcmFrame(raw, idx0, ch, bps, l0, r0);
            if (idx1 != idx0) {
                ReadPcmFrame(raw, idx1, ch, bps, l1, r1);
            } else {
                l1 = l0;
                r1 = r0;
            }
            const float sl = l0 + (l1 - l0) * frac;
            const float sr = r0 + (r1 - r0) * frac;

            if (i < ramp_n) {
                gl += dgl;
                gr += dgr;
            } else {
                gl = target_gl;
                gr = target_gr;
            }

            acc[i * 2 + 0] += sl * gl;
            acc[i * 2 + 1] += sr * gr;
            b->play_pos += step;

            if (b->stopping && (i + 1u) >= ramp_n) {
                b->playing = false;
                b->stopping = false;
                b->cur_gain_l = 0.0f;
                b->cur_gain_r = 0.0f;
                ended_early = true;
                break;
            }
        }
        if (!ended_early) {
            b->cur_gain_l = target_gl;
            b->cur_gain_r = target_gr;
        }
    }
    rmutexUnlock(&g_mix.lock);

    // Mix streaming WAV BGM under its own mutex (no contention with SFX voice updates)
    MixBgmIntoAcc(acc, frames);

    const float master_vol = fr3_cfg_master_volume();
    for (uint32_t i = 0; i < frames * 2; ++i) {
        float v = acc[i] * master_vol;
        // Smooth soft-knee limiter above 0.85 to eliminate harsh multi-voice clipping crackles
        const float av = std::fabs(v);
        if (av > 0.85f) {
            const float excess = (av - 0.85f) / 0.145f;
            const float limited = 0.85f + 0.145f * std::tanh(excess);
            v = (v >= 0.0f) ? limited : -limited;
        }
        if (v > 0.999f) v = 0.999f;
        if (v < -0.999f) v = -0.999f;
        dst_interleaved[i] = static_cast<int16_t>(v * 32767.0f);
    }
}

void AudioMixerThreadEntry(void*) {
    constexpr uint64_t kSlotDurationNs = (static_cast<uint64_t>(kFramesPerSlot) * 1000000000ULL) / kOutSampleRate; // 21,333,333 ns
    uint64_t next_submit_ns = armTicksToNs(armGetSystemTick());

    while (g_mix.thread_running.load(std::memory_order_acquire)) {
        // Reclaim all released audout buffers (walk linked list if >1 released!)
        for (;;) {
            AudioOutBuffer* rel_buf = nullptr;
            u32 rel_count = 0;
            if (R_FAILED(audoutGetReleasedAudioOutBuffer(&rel_buf, &rel_count)) || rel_count == 0 || !rel_buf) {
                break;
            }
            const uint64_t now_ns = armTicksToNs(armGetSystemTick());
            g_mix.last_release_ns.store(now_ns, std::memory_order_release);
            const uint32_t prev_rel = g_mix.release_count.fetch_add(rel_count, std::memory_order_relaxed);
            if (prev_rel == 0) {
                fr3_switch_log("[FR3-AUDIO] audout active (first %u buffer(s) released)", rel_count);
            }
            for (AudioOutBuffer* cur = rel_buf; cur != nullptr; ) {
                AudioOutBuffer* next = cur->next;
                cur->next = nullptr;
                for (uint32_t s = 0; s < kNumSlots; ++s) {
                    if (&g_mix.nx_bufs[s] == cur) {
                        g_mix.slot_released[s] = true;
                        break;
                    }
                }
                cur = next;
            }
        }

        // Only recover audout on an actual Horizon OS Sleep/HOME resume event
        // (never on normal loading/emulator scheduler hiccups!)
        if (fr3_switch_consume_audio_resume()) {
            audoutStopAudioOut();
            audoutStartAudioOut();
            for (uint32_t s = 0; s < kNumSlots; ++s) {
                g_mix.nx_bufs[s].next = nullptr;
                g_mix.slot_released[s] = true;
            }
            next_submit_ns = armTicksToNs(armGetSystemTick());
        }

        // Realtime 48 kHz pacing guard: hardware audout paces naturally at 21.33 ms/slot,
        // while unpaced emulator Dummy backends release buffers immediately and would
        // otherwise spin Core 2 at 200x realtime and fast-forward BGM/SFX!
        uint64_t now_ns = armTicksToNs(armGetSystemTick());
        if (now_ns > next_submit_ns + kSlotDurationNs * (kNumSlots + 2ULL)) {
            next_submit_ns = now_ns;
        }
        const uint64_t max_ahead_ns = now_ns + kSlotDurationNs * kNumSlots;

        // Fill & submit any free slots without outrunning realtime 48 kHz
        bool submitted = false;
        for (uint32_t s = 0; s < kNumSlots; ++s) {
            if (!g_mix.slot_released[s]) continue;
            if (next_submit_ns > max_ahead_ns) break;
            MixIntoSlot(g_mix.slots[s].samples, kFramesPerSlot);
            armDCacheFlush(g_mix.slots[s].samples, kBytesPerSlot);
            g_mix.nx_bufs[s].next = nullptr;
            g_mix.nx_bufs[s].buffer = g_mix.slots[s].samples;
            g_mix.nx_bufs[s].buffer_size = kBytesPerSlot;
            g_mix.nx_bufs[s].data_size = kBytesPerSlot;
            g_mix.nx_bufs[s].data_offset = 0;
            if (R_SUCCEEDED(audoutAppendAudioOutBuffer(&g_mix.nx_bufs[s]))) {
                g_mix.slot_released[s] = false;
                next_submit_ns += kSlotDurationNs;
                submitted = true;
            }
        }

        if (!submitted) {
            svcSleepThread(5333333LL); // ~5.33 ms (187.5 Hz pacing)
        }
    }
}

bool EnsureAudoutStarted() {
    if (g_mix.audout_ready) return true;
    rmutexInit(&g_mix.lock);

    Result rc = audoutInitialize();
    if (R_FAILED(rc)) {
        fr3_switch_log("[FR3-AUDIO] audoutInitialize failed rc=0x%x (running silent)", rc);
        return false;
    }
    rc = audoutStartAudioOut();
    if (R_FAILED(rc)) {
        fr3_switch_log("[FR3-AUDIO] audoutStartAudioOut failed rc=0x%x", rc);
        audoutExit();
        return false;
    }

    for (uint32_t s = 0; s < kNumSlots; ++s) {
        memset(&g_mix.slots[s], 0, sizeof(g_mix.slots[s]));
        memset(&g_mix.nx_bufs[s], 0, sizeof(g_mix.nx_bufs[s]));
        g_mix.nx_bufs[s].buffer = g_mix.slots[s].samples;
        g_mix.nx_bufs[s].buffer_size = kBytesPerSlot;
        g_mix.nx_bufs[s].data_size = kBytesPerSlot;
        g_mix.slot_released[s] = true; // CRITICAL: initialize released=true!
    }

    g_mix.audout_ready = true;
    g_mix.thread_running.store(true, std::memory_order_release);
    rc = threadCreate(&g_mix.mixer_thread, AudioMixerThreadEntry, nullptr,
                      g_mix.mixer_stack, sizeof(g_mix.mixer_stack), 0x28, 2);
    if (R_FAILED(rc)) {
        // Fallback to any core (-2) if core 2 unavailable
        rc = threadCreate(&g_mix.mixer_thread, AudioMixerThreadEntry, nullptr,
                          g_mix.mixer_stack, sizeof(g_mix.mixer_stack), 0x28, -2);
    }
    if (R_SUCCEEDED(rc)) {
        threadStart(&g_mix.mixer_thread);
        fr3_switch_log("[FR3-AUDIO] audout started 48000 Hz / 2ch / Int16 (%u slots x %u frames)",
                       kNumSlots, kFramesPerSlot);
    } else {
        g_mix.thread_running.store(false, std::memory_order_release);
        fr3_switch_log("[FR3-AUDIO] mixer threadCreate failed rc=0x%x", rc);
    }
    return true;
}

// ---------------------------------------------------------------------------
// IDirectSoundBuffer8 COM Methods
// ---------------------------------------------------------------------------
extern const Fr3DSBufferVtbl g_dsbuf_vtbl;

int32_t DSB_QI(Fr3DSBuffer* self, const void*, void** out) {
    if (!out) return static_cast<int32_t>(0x80004003u);
    self->refcount.fetch_add(1);
    *out = self;
    return 0;
}
uint32_t DSB_AddRef(Fr3DSBuffer* self) { return self->refcount.fetch_add(1) + 1; }
uint32_t DSB_Release(Fr3DSBuffer* self) {
    uint32_t r = self->refcount.fetch_sub(1) - 1;
    if (r == 0) {
        rmutexLock(&g_mix.lock);
        auto it = std::find(g_mix.buffers.begin(), g_mix.buffers.end(), self);
        if (it != g_mix.buffers.end()) g_mix.buffers.erase(it);
        rmutexUnlock(&g_mix.lock);
        ReleasePcm(self->pcm);
        delete self;
    }
    return r;
}
int32_t DSB_GetCaps(Fr3DSBuffer* self, void* caps) {
    if (caps) {
        uint32_t* p = reinterpret_cast<uint32_t*>(caps);
        p[1] = self->flags;
        p[2] = self->pcm ? static_cast<uint32_t>(self->pcm->bytes.size()) : 0u;
    }
    return 0;
}
int32_t DSB_GetCurrentPosition(Fr3DSBuffer* self, uint32_t* play, uint32_t* write) {
    uint32_t fb = (self->pcm) ? (self->pcm->channels * (self->pcm->bits_per_sample / 8)) : 2;
    uint32_t pos = static_cast<uint32_t>(self->play_pos) * fb;
    if (play) *play = pos;
    if (write) *write = pos;
    return 0;
}
int32_t DSB_GetFormat(Fr3DSBuffer* self, void* out_fmt, uint32_t size, uint32_t* written) {
    if (!self) return static_cast<int32_t>(0x80070057u);
    constexpr uint32_t kNeed = sizeof(WaveFormatEx);
    if (!out_fmt) {
        if (written) *written = kNeed;
        return 0;
    }
    WaveFormatEx wfx{};
    wfx.wFormatTag = 1; // WAVE_FORMAT_PCM
    wfx.nChannels = (self->pcm && self->pcm->channels) ? self->pcm->channels : 1;
    wfx.nSamplesPerSec = (self->pcm && self->pcm->sample_rate) ? self->pcm->sample_rate : 22050u;
    wfx.wBitsPerSample = (self->pcm && self->pcm->bits_per_sample) ? self->pcm->bits_per_sample : 16;
    wfx.nBlockAlign = static_cast<uint16_t>(wfx.nChannels * (wfx.wBitsPerSample / 8u));
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
    wfx.cbSize = 0;
    uint32_t copy_n = (size < kNeed) ? size : kNeed;
    memcpy(out_fmt, &wfx, copy_n);
    if (written) *written = copy_n;
    return 0;
}
int32_t DSB_GetVolume(Fr3DSBuffer* self, int32_t* v) { if (v) *v = self->volume_mb; return 0; }
int32_t DSB_GetPan(Fr3DSBuffer* self, int32_t* p) { if (p) *p = self->pan_mb; return 0; }
int32_t DSB_GetFrequency(Fr3DSBuffer* self, uint32_t* f) { if (f) *f = self->frequency; return 0; }
void CheckBufferWallClockEnd(Fr3DSBuffer* self) {
    if (!self || !self->playing || self->looping) return;
    if (self->duration_ns == 0) {
        self->playing = false;
        return;
    }
    const uint64_t now = armTicksToNs(armGetSystemTick());
    const uint64_t last_rel = g_mix.last_release_ns.load(std::memory_order_acquire);
    const bool audout_draining = g_mix.audout_ready && last_rel != 0 &&
                                 now >= last_rel && (now - last_rel) < 350000000ULL;
    // When hardware audout is actively draining at 48 kHz, let MixIntoSlot finish sample-accurately
    // (only apply a generous +400 ms safety ceiling). When audout is silent/Dummy/stalled,
    // finish accurately at duration_ns so speech callbacks & race countdowns never hang!
    const uint64_t limit_ns = audout_draining ? (self->duration_ns + 400000000ULL) : self->duration_ns;
    if (now >= self->play_start_ns && (now - self->play_start_ns) >= limit_ns) {
        self->playing = false;
    }
}

int32_t DSB_GetStatus(Fr3DSBuffer* self, uint32_t* st) {
    CheckBufferWallClockEnd(self);
    const bool active = self->playing && !self->stopping;
    if (st) *st = active ? (self->looping ? 5u : 1u) : 0u;
    return 0;
}
int32_t DSB_Initialize(Fr3DSBuffer*, void*, const void*) { return 0; }
int32_t DSB_Lock(Fr3DSBuffer* self, uint32_t offset, uint32_t size, void** data1, uint32_t* size1,
                 void** data2, uint32_t* size2, uint32_t flags) {
    if (!self->pcm) return static_cast<int32_t>(0x80004005u);
    if ((flags & 2u) || size == 0) { // DSBLOCK_ENTIREBUFFER
        offset = 0;
        size = static_cast<uint32_t>(self->pcm->bytes.size());
    }
    if (offset > self->pcm->bytes.size()) offset = 0;
    if (offset + size > self->pcm->bytes.size()) size = static_cast<uint32_t>(self->pcm->bytes.size() - offset);
    if (data1) *data1 = self->pcm->bytes.data() + offset;
    if (size1) *size1 = size;
    if (data2) *data2 = nullptr;
    if (size2) *size2 = 0;
    return 0;
}
int32_t DSB_Play(Fr3DSBuffer* self, uint32_t, uint32_t, uint32_t flags) {
    rmutexLock(&g_mix.lock);
    if (!self->playing || self->stopping) {
        self->cur_gain_l = 0.0f;
        self->cur_gain_r = 0.0f;
    }
    self->stopping = false;
    self->looping = (flags & 1u) != 0;
    self->play_start_ns = armTicksToNs(armGetSystemTick());
    if (self->pcm && !self->pcm->bytes.empty()) {
        uint32_t bps = (self->pcm->bits_per_sample == 8) ? 1u : 2u;
        uint32_t ch = (self->pcm->channels >= 2) ? 2u : 1u;
        uint32_t total_frames = static_cast<uint32_t>(self->pcm->bytes.size() / (bps * ch));
        if (!self->looping && self->play_pos >= static_cast<double>(total_frames)) {
            self->play_pos = 0.0;
        }
        uint32_t rate = self->frequency ? self->frequency : (self->pcm->sample_rate ? self->pcm->sample_rate : 22050u);
        double rem_frames = std::max(0.0, static_cast<double>(total_frames) - self->play_pos);
        self->duration_ns = static_cast<uint64_t>((rem_frames / static_cast<double>(rate)) * 1e9) + 50000000ULL;
    } else {
        self->duration_ns = 0;
    }
    self->playing = true;
    rmutexUnlock(&g_mix.lock);
    return 0;
}
int32_t DSB_SetCurrentPosition(Fr3DSBuffer* self, uint32_t pos_bytes) {
    rmutexLock(&g_mix.lock);
    if (self->stopping) {
        self->playing = false;
        self->stopping = false;
        self->cur_gain_l = 0.0f;
        self->cur_gain_r = 0.0f;
    }
    uint32_t fb = (self->pcm && self->pcm->bits_per_sample >= 8)
        ? (self->pcm->channels * (self->pcm->bits_per_sample / 8)) : 2u;
    self->play_pos = fb ? static_cast<double>(pos_bytes / fb) : 0.0;
    rmutexUnlock(&g_mix.lock);
    return 0;
}
int32_t DSB_SetFormat(Fr3DSBuffer* self, const void* raw_fmt) {
    if (!self || !raw_fmt || !self->pcm) return 0;
    const auto* wfx = reinterpret_cast<const WaveFormatEx*>(raw_fmt);
    rmutexLock(&g_mix.lock);
    if (wfx->nChannels == 1 || wfx->nChannels == 2) self->pcm->channels = wfx->nChannels;
    if (wfx->wBitsPerSample == 8 || wfx->wBitsPerSample == 16) self->pcm->bits_per_sample = wfx->wBitsPerSample;
    if (wfx->nSamplesPerSec >= 4000 && wfx->nSamplesPerSec <= 192000) {
        self->pcm->sample_rate = wfx->nSamplesPerSec;
        self->frequency = wfx->nSamplesPerSec;
    }
    rmutexUnlock(&g_mix.lock);
    return 0;
}
int32_t DSB_SetVolume(Fr3DSBuffer* self, int32_t vol) {
    rmutexLock(&g_mix.lock);
    self->volume_mb = vol;
    UpdateBufferGains(self);
    rmutexUnlock(&g_mix.lock);
    return 0;
}
int32_t DSB_SetPan(Fr3DSBuffer* self, int32_t pan) {
    rmutexLock(&g_mix.lock);
    self->pan_mb = pan;
    UpdateBufferGains(self);
    rmutexUnlock(&g_mix.lock);
    return 0;
}
int32_t DSB_SetFrequency(Fr3DSBuffer* self, uint32_t freq) {
    rmutexLock(&g_mix.lock);
    if (freq >= 100 && freq <= 200000) self->frequency = freq;
    rmutexUnlock(&g_mix.lock);
    return 0;
}
int32_t DSB_Stop(Fr3DSBuffer* self) {
    rmutexLock(&g_mix.lock);
    if (self->playing && !self->stopping && g_mix.audout_ready &&
        (self->cur_gain_l > 0.001f || self->cur_gain_r > 0.001f)) {
        self->stopping = true;
    } else {
        self->playing = false;
        self->stopping = false;
        self->cur_gain_l = 0.0f;
        self->cur_gain_r = 0.0f;
    }
    rmutexUnlock(&g_mix.lock);
    return 0;
}
int32_t DSB_Unlock(Fr3DSBuffer*, void*, uint32_t, void*, uint32_t) { return 0; }
int32_t DSB_Restore(Fr3DSBuffer*) { return 0; }
int32_t DSB_SetFX(Fr3DSBuffer*, uint32_t count, void*, uint32_t* results) {
    if (results) {
        for (uint32_t i = 0; i < count; ++i) results[i] = 0u; // DSFXR_PRESENT
    }
    return 0; // DS_OK (prevents seffects.c tunnel reverb/echo fatal error)
}
int32_t DSB_AcquireResources(Fr3DSBuffer*, uint32_t, uint32_t, uint32_t*) { return 0; }
int32_t DSB_GetObjectInPath(Fr3DSBuffer*, const void*, uint32_t, const void*, void** out) {
    if (!out) return static_cast<int32_t>(0x80070057u);
    *out = &g_dsfx_stub;
    return 0; // DS_OK
}

const Fr3DSBufferVtbl g_dsbuf_vtbl = {
    DSB_QI, DSB_AddRef, DSB_Release,
    DSB_GetCaps, DSB_GetCurrentPosition, DSB_GetFormat, DSB_GetVolume, DSB_GetPan, DSB_GetFrequency,
    DSB_GetStatus, DSB_Initialize, DSB_Lock, DSB_Play, DSB_SetCurrentPosition, DSB_SetFormat,
    DSB_SetVolume, DSB_SetPan, DSB_SetFrequency, DSB_Stop, DSB_Unlock, DSB_Restore,
    DSB_SetFX, DSB_AcquireResources, DSB_GetObjectInPath
};

// ---------------------------------------------------------------------------
// IDirectSound8 COM Methods
// ---------------------------------------------------------------------------
struct DSBufferDesc {
    uint32_t dwSize;
    uint32_t dwFlags;
    uint32_t dwBufferBytes;
    uint32_t dwReserved;
    WaveFormatEx* lpwfxFormat;
};

int32_t DS8_QI(Fr3DS8* s, const void*, void** o) { s->refcount.fetch_add(1); *o = s; return 0; }
uint32_t DS8_AddRef(Fr3DS8* s) { return s->refcount.fetch_add(1) + 1; }
uint32_t DS8_Release(Fr3DS8* s) {
    uint32_t r = s->refcount.fetch_sub(1) - 1;
    if (r == 0) delete s;
    return r;
}
int32_t DS8_CreateSoundBuffer(Fr3DS8*, const void* raw_desc, Fr3DSBuffer** out_buf, void*) {
    if (!raw_desc || !out_buf) return static_cast<int32_t>(0x80070057u);
    const auto* desc = reinterpret_cast<const DSBufferDesc*>(raw_desc);
    auto* buf = new Fr3DSBuffer{};
    buf->lpVtbl = &g_dsbuf_vtbl;
    buf->flags = desc->dwFlags;
    auto* pcm = new SharedPcmData{};
    if (desc->dwBufferBytes > 0) {
        pcm->bytes.resize(desc->dwBufferBytes, 0);
    }
    if (desc->lpwfxFormat) {
        pcm->channels = desc->lpwfxFormat->nChannels ? desc->lpwfxFormat->nChannels : 1;
        pcm->bits_per_sample = desc->lpwfxFormat->wBitsPerSample ? desc->lpwfxFormat->wBitsPerSample : 16;
        pcm->sample_rate = desc->lpwfxFormat->nSamplesPerSec ? desc->lpwfxFormat->nSamplesPerSec : 22050;
    }
    buf->frequency = pcm->sample_rate;
    buf->pcm = pcm;
    UpdateBufferGains(buf);

    rmutexLock(&g_mix.lock);
    g_mix.buffers.push_back(buf);
    buf->in_mixer_list = true;
    rmutexUnlock(&g_mix.lock);

    *out_buf = buf;
    return 0;
}
int32_t DS8_GetCaps(Fr3DS8*, void* caps) {
    if (caps) {
        memset(caps, 0, 96);
        uint32_t* p = reinterpret_cast<uint32_t*>(caps);
        p[0] = 96;      // dwSize
        p[2] = 100;     // dwMinSecondarySampleRate
        p[3] = 100000;  // dwMaxSecondarySampleRate
        p[4] = 1;       // dwPrimaryBuffers
        // Leave dwFreeHw3DAllBuffers = 0 so soundsys.c computes full software 3D attenuation/panning!
    }
    return 0;
}
int32_t DS8_DuplicateSoundBuffer(Fr3DS8*, Fr3DSBuffer* orig, Fr3DSBuffer** dup) {
    if (!orig || !dup) return static_cast<int32_t>(0x80070057u);
    auto* buf = new Fr3DSBuffer{};
    buf->lpVtbl = &g_dsbuf_vtbl;
    buf->flags = orig->flags;
    buf->frequency = orig->frequency;
    buf->volume_mb = orig->volume_mb;
    buf->pan_mb = orig->pan_mb;
    buf->pcm = orig->pcm;
    if (buf->pcm) buf->pcm->refs.fetch_add(1);
    UpdateBufferGains(buf);

    rmutexLock(&g_mix.lock);
    g_mix.buffers.push_back(buf);
    buf->in_mixer_list = true;
    rmutexUnlock(&g_mix.lock);

    *dup = buf;
    return 0;
}
int32_t DS8_SetCooperativeLevel(Fr3DS8*, void*, uint32_t) { return 0; }

const Fr3DS8Vtbl g_ds8_vtbl = {
    DS8_QI, DS8_AddRef, DS8_Release,
    DS8_CreateSoundBuffer, DS8_GetCaps, DS8_DuplicateSoundBuffer, DS8_SetCooperativeLevel
};

// ---------------------------------------------------------------------------
// a_stream.c Native WAV Replacement (used for announcer speech streams)
// ---------------------------------------------------------------------------
struct Fr3AudioStreamSegment {
    Fr3DSBuffer* buf = nullptr;
    Fr3AudioStreamSegment* next = nullptr;
};

struct Fr3AudioStream {
    Fr3AudioStreamSegment* segments = nullptr;
    Fr3AudioStreamSegment* active = nullptr;
    float volume = 1.0f;
};

bool LoadWavIntoBuffer(const char* filename, Fr3DSBuffer** out_buf) {
    FILE* fp = fr3_switch_fopen(filename, "rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 44) { fclose(fp); return false; }
    std::vector<uint8_t> raw(static_cast<size_t>(sz));
    if (fread(raw.data(), 1, raw.size(), fp) != raw.size()) { fclose(fp); return false; }
    fclose(fp);

    if (memcmp(raw.data(), "RIFF", 4) != 0 || memcmp(raw.data() + 8, "WAVE", 4) != 0) return false;
    uint16_t fmt_tag = 1, ch = 1, block_align = 2, bits = 16;
    uint32_t rate = 22050;
    uint32_t fact_samples = 0;
    std::vector<std::pair<int16_t, int16_t>> adpcm_coefs;
    const uint8_t* data_ptr = nullptr;
    uint32_t data_len = 0;

    size_t pos = 12;
    while (pos + 8 <= raw.size()) {
        uint32_t cid = 0, csz = 0;
        memcpy(&cid, raw.data() + pos, 4);
        memcpy(&csz, raw.data() + pos + 4, 4);
        pos += 8;
        if (pos + csz > raw.size()) csz = static_cast<uint32_t>(raw.size() - pos);
        if (cid == 0x20746d66u && csz >= 16) { // "fmt "
            memcpy(&fmt_tag,     raw.data() + pos + 0,  2);
            memcpy(&ch,          raw.data() + pos + 2,  2);
            memcpy(&rate,        raw.data() + pos + 4,  4);
            memcpy(&block_align, raw.data() + pos + 12, 2);
            memcpy(&bits,        raw.data() + pos + 14, 2);
            if (fmt_tag == 0x0002u && csz >= 22) {
                uint16_t ncoef = 0;
                memcpy(&ncoef, raw.data() + pos + 20, 2);
                adpcm_coefs.clear();
                for (uint16_t k = 0; k < ncoef && (22u + (k + 1u) * 4u) <= csz; ++k) {
                    int16_t c1 = 0, c2 = 0;
                    memcpy(&c1, raw.data() + pos + 22u + k * 4u, 2);
                    memcpy(&c2, raw.data() + pos + 24u + k * 4u, 2);
                    adpcm_coefs.emplace_back(c1, c2);
                }
            }
        } else if (cid == 0x74636166u && csz >= 4) { // "fact"
            memcpy(&fact_samples, raw.data() + pos, 4);
        } else if (cid == 0x61746164u) { // "data"
            data_ptr = raw.data() + pos;
            data_len = csz;
        }
        pos += (csz + 1u) & ~1u;
    }
    if (!data_ptr || data_len == 0) return false;

    auto* pcm = new SharedPcmData{};
    pcm->channels = (ch >= 2) ? 2 : 1;
    pcm->sample_rate = rate ? rate : 22050;

    if (fmt_tag == 0x0002u) {
        // Retail FR3 speech / announcer / countdown WAVs use 4-bit Microsoft ADPCM!
        pcm->bits_per_sample = 16;
        if (!DecodeMsAdpcmToPcm16(data_ptr, data_len, pcm->channels, block_align,
                                  adpcm_coefs, fact_samples, pcm->bytes)) {
            fr3_switch_log("[FR3-AUDIO] MS-ADPCM decode failed for %s (ch=%u blk=%u len=%u)",
                           filename, ch, block_align, data_len);
            delete pcm;
            return false;
        }
        static std::atomic<uint32_t> s_adpcm_log_count{0};
        if (s_adpcm_log_count.fetch_add(1, std::memory_order_relaxed) < 5) {
            fr3_switch_log("[FR3-AUDIO] Decoded MS-ADPCM '%s' ch=%u rate=%u -> %zu PCM bytes",
                           filename, pcm->channels, pcm->sample_rate, pcm->bytes.size());
        }
    } else if (fmt_tag == 0x0001u) {
        pcm->bits_per_sample = (bits == 8) ? 8 : 16;
        pcm->bytes.assign(data_ptr, data_ptr + data_len);
    } else {
        fr3_switch_log("[FR3-AUDIO] Unsupported WAV format tag=0x%x for %s", fmt_tag, filename);
        delete pcm;
        return false;
    }

    auto* buf = new Fr3DSBuffer{};
    buf->lpVtbl = &g_dsbuf_vtbl;
    buf->pcm = pcm;
    buf->frequency = pcm->sample_rate;
    UpdateBufferGains(buf);

    rmutexLock(&g_mix.lock);
    g_mix.buffers.push_back(buf);
    buf->in_mixer_list = true;
    rmutexUnlock(&g_mix.lock);

    *out_buf = buf;
    return true;
}

}  // namespace

extern "C" {

int32_t DirectSoundEnumerateA(int (*cb)(void*, const char*, const char*, void*), void* ctx) {
    if (cb) {
        uint8_t fake_guid[16] = {1};
        cb(fake_guid, "Nintendo Switch audout", "audout", ctx);
    }
    return 0;
}

int32_t DirectSoundCreate8(const void*, void** ppDS8, void*) {
    if (!ppDS8) return static_cast<int32_t>(0x80070057u);
    EnsureAudoutStarted();
    auto* ds = new Fr3DS8{};
    ds->lpVtbl = &g_ds8_vtbl;
    *ppDS8 = ds;
    return 0;
}

void fr3_audio_shutdown(void) {
    if (g_mix.audout_ready) {
        g_mix.thread_running.store(false, std::memory_order_release);
        threadWaitForExit(&g_mix.mixer_thread);
        threadClose(&g_mix.mixer_thread);
        // HOS 3.0+ safe shutdown: Stop -> Exit (NEVER audoutFlushAudioOutBuffers!)
        audoutStopAudioOut();
        audoutExit();
        g_mix.audout_ready = false;
    }
    if (g_bgm.lock_init) {
        rmutexLock(&g_bgm.lock);
        BgmCloseLocked();
        g_bgm.finished_cb = nullptr;
        rmutexUnlock(&g_bgm.lock);
    }
}

// --- Native replacement for modules5/sound/pc/a_stream.c ---
void initialise_audio_stream_system(void) { EnsureAudoutStarted(); }
void deinitialise_audio_stream_system(void) {}

void* create_audio_stream(void) {
    return new Fr3AudioStream{};
}

void destroy_audio_stream(void* vstream) {
    auto* s = reinterpret_cast<Fr3AudioStream*>(vstream);
    if (!s) return;
    auto* seg = s->segments;
    while (seg) {
        auto* next = seg->next;
        if (seg->buf) DSB_Release(seg->buf);
        delete seg;
        seg = next;
    }
    delete s;
}

void* load_audio_stream_segment(void* vstream, char* filename) {
    auto* s = reinterpret_cast<Fr3AudioStream*>(vstream);
    if (!s || !filename) return nullptr;
    Fr3DSBuffer* buf = nullptr;
    if (!LoadWavIntoBuffer(filename, &buf)) return nullptr;
    // Apply the stream's configured volume immediately to newly loaded speech segments
    int32_t mb = (s->volume <= 0.001f) ? -10000 : static_cast<int32_t>(2000.0f * std::log10(std::min(s->volume, 1.0f)));
    DSB_SetVolume(buf, mb);
    auto* seg = new Fr3AudioStreamSegment{};
    seg->buf = buf;
    seg->next = s->segments;
    s->segments = seg;
    return seg;
}

int update_audio_stream(void* vstream) {
    auto* s = reinterpret_cast<Fr3AudioStream*>(vstream);
    if (!s || !s->active || !s->active->buf) return 0;
    CheckBufferWallClockEnd(s->active->buf);
    if (!s->active->buf->playing || s->active->buf->stopping) {
        s->active = nullptr;
        return 1; // segment ended
    }
    return 0;
}

void play_audio_stream(void* vstream, void* vseg) {
    auto* s = reinterpret_cast<Fr3AudioStream*>(vstream);
    auto* seg = reinterpret_cast<Fr3AudioStreamSegment*>(vseg);
    if (!s || !seg || !seg->buf) return;
    if (s->active && s->active->buf) DSB_Stop(s->active->buf);
    s->active = seg;
    DSB_SetCurrentPosition(seg->buf, 0);
    DSB_Play(seg->buf, 0, 0, 0);
}

void pause_audio_stream(void* vstream, void* vseg) {
    auto* seg = reinterpret_cast<Fr3AudioStreamSegment*>(vseg);
    if (seg && seg->buf) DSB_Stop(seg->buf);
    (void)vstream;
}

void resume_audio_stream(void* vstream, void* vseg) {
    auto* s = reinterpret_cast<Fr3AudioStream*>(vstream);
    auto* seg = reinterpret_cast<Fr3AudioStreamSegment*>(vseg);
    if (s && seg && seg->buf) {
        s->active = seg;
        DSB_Play(seg->buf, 0, 0, 0);
    }
}

void stop_audio_stream(void* vstream) {
    auto* s = reinterpret_cast<Fr3AudioStream*>(vstream);
    if (s && s->active && s->active->buf) {
        DSB_Stop(s->active->buf);
        s->active = nullptr;
    }
}

void set_audio_stream_volume(void* vstream, float volume) {
    auto* s = reinterpret_cast<Fr3AudioStream*>(vstream);
    if (!s) return;
    s->volume = volume;
    int32_t mb = (volume <= 0.001f) ? -10000 : static_cast<int32_t>(2000.0f * std::log10(std::min(volume, 1.0f)));
    for (auto* seg = s->segments; seg; seg = seg->next) {
        if (seg->buf) DSB_SetVolume(seg->buf, mb);
    }
}

int get_audio_stream_playing(void* vstream, void* vseg) {
    auto* seg = reinterpret_cast<Fr3AudioStreamSegment*>(vseg);
    (void)vstream;
    if (seg && seg->buf) CheckBufferWallClockEnd(seg->buf);
    return (seg && seg->buf && seg->buf->playing && !seg->buf->stopping) ? 1 : 0;
}

// --- Native replacement for modules5/sound/pc/wma.c (streaming retail .WAV BGM) ---
void initialise_wma_system(void) {
    EnsureAudoutStarted();
    EnsureBgmLockInit();
    rmutexLock(&g_bgm.lock);
    g_bgm.finished_cb = nullptr;
    g_bgm.finished_pending.store(false, std::memory_order_release);
    rmutexUnlock(&g_bgm.lock);
}

void deinitialise_wma_system(void) {
    if (!g_bgm.lock_init) return;
    rmutexLock(&g_bgm.lock);
    BgmCloseLocked();
    g_bgm.finished_cb = nullptr;
    g_bgm.finished_pending.store(false, std::memory_order_release);
    rmutexUnlock(&g_bgm.lock);
}

void play_wma_file(char* filename) {
    if (!filename || !filename[0]) return;
    EnsureAudoutStarted();
    EnsureBgmLockInit();

    // Stop any current track cleanly before opening the next WAV
    rmutexLock(&g_bgm.lock);
    BgmCloseLocked();
    g_bgm.finished_pending.store(false, std::memory_order_release);
    rmutexUnlock(&g_bgm.lock);

    // Map ".WMA"/".wma" -> ".WAV" (retail ships matching MS-ADPCM 44.1 kHz stereo .WAVs!)
    std::string wav_path(filename);
    if (wav_path.size() >= 4) {
        std::string ext = wav_path.substr(wav_path.size() - 4);
        if ((ext[0] == '.') &&
            (ext[1] == 'w' || ext[1] == 'W') &&
            (ext[2] == 'm' || ext[2] == 'M') &&
            (ext[3] == 'a' || ext[3] == 'A')) {
            wav_path.replace(wav_path.size() - 4, 4, ".WAV");
        }
    }

    FILE* fp = fr3_switch_fopen(wav_path.c_str(), "rb");
    if (!fp) {
        fr3_switch_log("[FR3-BGM] Failed to open '%s' (from '%s')", wav_path.c_str(), filename);
        return;
    }

    uint8_t riff[12];
    if (fread(riff, 1, 12, fp) != 12 || memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
        fr3_switch_log("[FR3-BGM] Invalid RIFF/WAVE header in '%s'", wav_path.c_str());
        fclose(fp);
        return;
    }

    uint16_t fmt_tag = 0, ch = 2, block_align = 256, bits = 16;
    uint32_t rate = 44100, fact_samples = 0, data_len = 0;
    long data_offset = -1;
    std::vector<std::pair<int16_t, int16_t>> coefs;

    while (true) {
        uint8_t chdr[8];
        if (fread(chdr, 1, 8, fp) != 8) break;
        uint32_t cid = 0, csz = 0;
        memcpy(&cid, chdr, 4);
        memcpy(&csz, chdr + 4, 4);
        long cstart = ftell(fp);

        if (cid == 0x20746d66u && csz >= 16) { // "fmt "
            uint32_t read_sz = std::min<uint32_t>(csz, 256u);
            uint8_t fbuf[256];
            if (fread(fbuf, 1, read_sz, fp) == read_sz) {
                memcpy(&fmt_tag,     fbuf + 0,  2);
                memcpy(&ch,          fbuf + 2,  2);
                memcpy(&rate,        fbuf + 4,  4);
                memcpy(&block_align, fbuf + 12, 2);
                memcpy(&bits,        fbuf + 14, 2);
                if (fmt_tag == 0x0002u && read_sz >= 22) {
                    uint16_t ncoef = 0;
                    memcpy(&ncoef, fbuf + 20, 2);
                    coefs.clear();
                    for (uint16_t k = 0; k < ncoef && (22u + (k + 1u) * 4u) <= read_sz; ++k) {
                        int16_t c1 = 0, c2 = 0;
                        memcpy(&c1, fbuf + 22u + k * 4u, 2);
                        memcpy(&c2, fbuf + 24u + k * 4u, 2);
                        coefs.emplace_back(c1, c2);
                    }
                }
            }
        } else if (cid == 0x74636166u && csz >= 4) { // "fact"
            (void)fread(&fact_samples, 1, 4, fp);
        } else if (cid == 0x61746164u) { // "data"
            data_offset = cstart;
            data_len = csz;
            break;
        }
        long next_pos = cstart + static_cast<long>((csz + 1u) & ~1u);
        if (fseek(fp, next_pos, SEEK_SET) != 0) break;
    }

    if (data_offset < 0 || data_len == 0 || (fmt_tag != 0x0001u && fmt_tag != 0x0002u)) {
        fr3_switch_log("[FR3-BGM] Unsupported or missing data chunk in '%s' (fmt=%u len=%u)",
                       wav_path.c_str(), fmt_tag, data_len);
        fclose(fp);
        return;
    }

    if (fseek(fp, data_offset, SEEK_SET) != 0) {
        fclose(fp);
        return;
    }

    // Pre-fill initial 16 KiB block off the mixer lock so first audio callback has zero I/O stall
    uint8_t pre_buf[BgmStreamer::kFileBufSize];
    size_t pre_want = std::min<size_t>(BgmStreamer::kFileBufSize, data_len);
    size_t pre_got = fread(pre_buf, 1, pre_want, fp);

    rmutexLock(&g_bgm.lock);
    BgmCloseLocked();
    g_bgm.fp = fp;
    g_bgm.fmt_tag = fmt_tag;
    g_bgm.channels = (ch >= 2) ? 2 : 1;
    g_bgm.block_align = block_align;
    g_bgm.bits_per_sample = (bits == 8) ? 8 : 16;
    g_bgm.sample_rate = rate ? rate : 44100u;
    g_bgm.fact_samples = fact_samples;
    g_bgm.emitted_frames = 0;
    g_bgm.adpcm_coefs = std::move(coefs);
    memcpy(g_bgm.file_buf, pre_buf, pre_got);
    g_bgm.file_buf_pos = 0;
    g_bgm.file_buf_len = pre_got;
    g_bgm.file_data_left = data_len - static_cast<uint32_t>(pre_got);
    g_bgm.pcm_avail = 0;
    g_bgm.pcm_read_pos = 0.0;
    g_bgm.cur_vol = 0.0f; // smooth fade-in
    g_bgm.paused = false;
    g_bgm.stopping = false;
    g_bgm.playing = true;
    g_bgm.finished_pending.store(false, std::memory_order_release);
    rmutexUnlock(&g_bgm.lock);

    fr3_switch_log("[FR3-BGM] Playing '%s' (%u Hz %uch %s, %u bytes, vol=%.2f)",
                   wav_path.c_str(), g_bgm.sample_rate, g_bgm.channels,
                   (fmt_tag == 0x0002u) ? "MS-ADPCM" : "PCM", data_len, g_bgm.target_vol);
}

void stop_wma_file(void) {
    if (!g_bgm.lock_init) return;
    rmutexLock(&g_bgm.lock);
    g_bgm.finished_pending.store(false, std::memory_order_release);
    if (g_bgm.playing && !g_bgm.paused && g_mix.audout_ready && g_bgm.cur_vol > 0.001f) {
        g_bgm.stopping = true;
    } else {
        BgmCloseLocked();
    }
    rmutexUnlock(&g_bgm.lock);
}

void pause_wma_file(void) {
    if (!g_bgm.lock_init) return;
    rmutexLock(&g_bgm.lock);
    if (g_bgm.playing && !g_bgm.stopping) {
        g_bgm.paused = true;
    }
    rmutexUnlock(&g_bgm.lock);
}

void resume_wma_file(void) {
    if (!g_bgm.lock_init) return;
    rmutexLock(&g_bgm.lock);
    if (g_bgm.playing && !g_bgm.stopping) {
        g_bgm.paused = false;
    }
    rmutexUnlock(&g_bgm.lock);
}

int get_wma_file_playing(void) {
    if (!g_bgm.lock_init) return 0;
    rmutexLock(&g_bgm.lock);
    int res = (g_bgm.playing && !g_bgm.paused && !g_bgm.stopping) ? 1 : 0;
    rmutexUnlock(&g_bgm.lock);
    return res;
}

void set_wma_volume(float volume) {
    EnsureBgmLockInit();
    float v = volume;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    // Match FR3 sound_volume_table perceptual curve: 10^(-1000*log2(1/v)/2000) = v^1.660964
    float linear = (v <= 0.001f) ? 0.0f : std::pow(v, 1.660964f);
    rmutexLock(&g_bgm.lock);
    g_bgm.target_vol = linear;
    rmutexUnlock(&g_bgm.lock);
}

void update_wma_system(void) {
    if (!g_bgm.lock_init) return;
    if (g_bgm.finished_pending.exchange(false, std::memory_order_acq_rel)) {
        void (*cb)(void) = nullptr;
        rmutexLock(&g_bgm.lock);
        cb = g_bgm.finished_cb;
        rmutexUnlock(&g_bgm.lock);
        if (cb) cb();
    }
}

void register_wma_finished_callback_function(void (*function)(void)) {
    EnsureBgmLockInit();
    rmutexLock(&g_bgm.lock);
    g_bgm.finished_cb = function;
    rmutexUnlock(&g_bgm.lock);
}

}  // extern "C"
