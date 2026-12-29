#pragma once

// libdeko3d 0.5.0 initial MME microcode upload compatibility wrapper.
// Prevents Citron / Yuzu-fork 0xC0000409 crash inside dkQueueCreate() by rewriting
// the single initial 539-word FillRegisters upload into a canonical 1,480-word stream
// inside a private 8,192-byte memblock, while remaining 100% transparent on real Switch
// hardware and Ryujinx.
//
// Derived from devkitPro/deko3d 0.5.0 (commit 350f2b00a3e76ecd4f00191f8c5d6544ffbcb9db)
// and AC-SWITCH mme_upload_compat (Copyright (C) 2018-2020 fincs, zlib license).

#include <deko3d.h>

namespace fr3::deko_mme_compat {

bool begin(DkDevice device) noexcept;
bool finish(DkQueue queue) noexcept;
bool cancel() noexcept;

} // namespace fr3::deko_mme_compat
