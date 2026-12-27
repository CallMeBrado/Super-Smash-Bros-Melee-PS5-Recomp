# SPDX-License-Identifier: GPL-3.0-or-later
"""Adapt the pinned EXI runtime for Melee memory cards and sound settings."""
from pathlib import Path

from tools.game import require, write


# Keep rollback bytes with the device, not in a process-wide slot. The pinned
# MemCard class already owns a variable-length EXI program buffer. Prefix it
# with a snapshot while an erased sector is in flight. No class layout change
# is required in the upstream EXI code or the profile storage implementation.
SECTOR = r"""
namespace {
constexpr size_t sector_bytes = 8192, page_bytes = 128;
static_assert(sector_bytes == 64 * page_bytes);
struct SectorProgress {
    uint64_t pages;
    uint32_t base;
};
constexpr size_t prefix = sizeof(SectorProgress) + sector_bytes;
}
"""

COMMANDS = r"""    const bool staging = prog_.size() >= prefix;
    SectorProgress sector{};
    if (staging) memcpy(&sector, prog_.data(), sizeof sector);
    auto restore = [&] {
        memcpy(&data_[sector.base], prog_.data() + sizeof sector, sector_bytes);
        dirty_ = false;
        prog_.clear();
    };
    switch (cmd_) {
    case CMD_SECTOR_ERASE:
        if (pos_ >= 3) {
            // A retry or different erase cannot publish the interrupted block.
            if (staging) restore();
            sector.pages = 0;
            sector.base = addr_ & ~0x1FFFu & (uint32_t)(data_.size() - 1);
            prog_.resize(prefix);
            memcpy(prog_.data(), &sector, sizeof sector);
            memcpy(prog_.data() + sizeof sector, &data_[sector.base], sector_bytes);
            memset(&data_[sector.base], 0xFF, sector_bytes);
            irq = true;
        }
        break;
    case CMD_PAGE_PROGRAM: {
        const size_t start = staging ? prefix : 0;
        const size_t count = prog_.size() - start;
        if (pos_ < 5 || !count) break;
        irq = true;
        const uint32_t a = addr_ & (uint32_t)(data_.size() - 1);
        if (staging) {
            if ((a & ~0x1FFFu) != sector.base || a % page_bytes || count != page_bytes) {
                status_ |= ST_PROG_ERR;
                break;
            }
            // Every page and interrupt is visible immediately to the guest.
            // Duplicate writes do not count as additional completed pages.
            memcpy(&data_[a], prog_.data() + start, page_bytes);
            sector.pages |= UINT64_C(1) << ((a - sector.base) / page_bytes);
            memcpy(prog_.data(), &sector, sizeof sector);
            if (sector.pages != UINT64_MAX) break;
            dirty_ = true;
            flush(); // Complete the atomic file replacement before the final IRQ.
            // If storage failed, the SDK can retry the last page. Retain
            // both the complete candidate and rollback copy. Only a new
            // program IRQ can try another flush, never a status transfer.
            if (dirty_) dirty_ = false;
            else prog_.clear();
        } else {
            // Standalone page programs retain the runtime's wrap semantics.
            for (size_t i = 0; i < count; ++i)
                data_[(a & ~0x7Fu) | ((a + i) & 0x7F)] = prog_[i];
            dirty_ = true;
            flush();
        }
        break;
    }
    case CMD_CHIP_ERASE:
        prog_.clear();
        memset(data_.data(), 0xFF, data_.size());
        dirty_ = true;
        flush();
        irq = true;
        break;
    }"""


def generate(rt: Path, out: Path) -> Path:
    """Keep the pinned bus, serial and formatting code and use guest/save_card.cpp for storage."""
    code = (rt/'hw/memcard.cpp').read_text(encoding='utf-8')
    for first, last in [('MemCard::MemCard(', 'static void put16('),
                        ('void MemCard::flush()', 'void MemCard::select()')]:
        begin = code.index(first)
        code = code[:begin] + code[code.index(last, begin):]
    code = code.replace('#include "../', '#include "').replace(
        '#include "memcard.h"', '#include "hw/memcard.h"')
    begin = code.index('    switch (cmd_)', code.index('bool MemCard::deselect() {'))
    end = code.index('    if (dirty_) flush();', begin) + len('    if (dirty_) flush();')
    code = code[:begin] + COMMANDS + code[end:]
    for before, after in [
        ('void MemCard::select() {', SECTOR + '\nvoid MemCard::select() {'),
        ('    prog_.clear();\n}\n\nbool MemCard::deselect()',
         '    prog_.resize(prog_.size() >= prefix ? prefix : 0);\n}\n\nbool MemCard::deselect()'),
        ('else if (prog_.size() < 128)', 'else if (pos_ < 5 + page_bytes)'),
    ]:
        require(code.count(before) == 1, 'Unexpected memory card implementation in pinned runtime')
        code = code.replace(before, after)
    path = out/'memcard.cpp'
    write(path, code)
    return path


def generate_exi(rt: Path, out: Path) -> Path:
    """Restore the audio preference before the runtime computes the SRAM checksum."""
    code = (rt/'hw/exi.cpp').read_text(encoding='utf-8').replace('#include "../', '#include "')
    for before, after in [
        ('#include "memcard.h"', '#include "hw/memcard.h"\n#include "save_card.h"\n#include "sound.h"'),
        ('static void sram_init() {', """static constexpr uint8_t stereo_bit = 0x04;
static bool saved_stereo;

static void sram_init() {"""),
        ('    g_sram[0x13] = 0x2C;', """    saved_stereo = save_card::load_stereo();
    g_sram[0x13] = saved_stereo ? 0x2C : 0x28;
    audio_set_mono(!saved_stereo);"""),
        # EXI encodes the first byte's index in units of 64. Support both
        # the SDK's full SRAM transaction and transfers starting at a flag.
        ('(addr & 0x7FFFFF00u) == 0x20000100u',
         'addr >= 0x20000100u && addr < 0x20000100u + (64u << 6)'),
        ('            if (write) g_sram[o] = in; else out = g_sram[o];', """            if (write) {
                g_sram[o] = in;
                if (o == 0x13) {
                    const bool stereo = (in & stereo_bit) != 0;
                    audio_set_mono(!stereo);
                    if (stereo != saved_stereo && save_card::store_stereo(stereo))
                        saved_stereo = stereo;
                }
            } else out = g_sram[o];"""),
    ]:
        require(code.count(before) == 1, 'Unexpected EXI implementation in pinned runtime')
        code = code.replace(before, after)
    path = out/'exi.cpp'
    write(path, code)
    return path
