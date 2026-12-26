// SPDX-License-Identifier: GPL-3.0-or-later
// Run with the actual generated EXI implementation and guest/save_card.cpp.
#include "hw/memcard.h"
#include "save_card.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;
constexpr unsigned block = 8192, first = 5 * block, second = 6 * block;

#ifdef MELEE_COUNT_SYNCS
static int syncs;
extern "C" int __real_fsync(int fd);
extern "C" int __wrap_fsync(int fd) { ++syncs; return __real_fsync(fd); }
#endif

static std::string read_file(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    std::string bytes(64 * block, '\0');
    assert(f.read(bytes.data(), bytes.size()) && f.peek() == EOF);
    return bytes;
}

static void send_address(MemCard &card, unsigned command, unsigned addr) {
    card.select();
    card.transfer(command, false);
    card.transfer(addr >> 17, false);
    card.transfer(addr >> 9, false);
    if (command != 0xf1) {
        card.transfer((addr >> 7) & 3, false);
        card.transfer(addr & 127, false);
    }
}

static unsigned status(MemCard &card) {
    card.select();
    card.transfer(0x83, false);
    unsigned value = card.transfer(0, true);
    assert(!card.deselect());
    card.select();
    card.transfer(0x89, false);
    assert(!card.deselect());
    return value;
}

static void erase(MemCard &card, unsigned addr) {
    send_address(card, 0xf1, addr);
    assert(card.deselect());
    assert(status(card) == 0x41);
}

static unsigned program(MemCard &card, unsigned addr, unsigned value, unsigned count = 128) {
    send_address(card, 0xf2, addr);
    for (unsigned i = 0; i < count; ++i) card.transfer(value, false);
    assert(card.deselect());
    return status(card);
}

static void check_byte(MemCard &card, unsigned addr, unsigned value) {
    send_address(card, 0x52, addr);
    assert(card.transfer(0, true) == value);
    assert(!card.deselect());
}

int main() {
    fs::create_directories("build/card");
    char root[] = "build/card/test-XXXXXX";
    assert(mkdtemp(root));
    const std::string path = save_card::select_profile(root, 1);
    std::string expected;
    {
        MemCard card(path, 4);
        assert(save_card::ready());
        expected = read_file(path);
#ifdef MELEE_COUNT_SYNCS
        syncs = 0;
#endif
        erase(card, first);
        for (unsigned i = 0; i < 64; ++i) {
            assert(program(card, first + 128 * i, i) == 0x41);
            check_byte(card, first + 128 * i + 127, i);
            if (i == 62) {
                card.flush();
                assert(read_file(path) == expected);
            }
        }
#ifdef MELEE_COUNT_SYNCS
        assert(syncs == 1);
#endif
        for (unsigned i = 0; i < 64; ++i) expected.replace(first + 128*i, 128, 128, char(i));
        assert(read_file(path) == expected);

        // An early last page and its retries cannot complete a sector.
        erase(card, first);
        check_byte(card, first, 0xff);
        for (int i = 0; i < 64; ++i) assert(program(card, first + 63*128, 0x66) == 0x41);
        assert(program(card, first, 0x77, 16) == 0x49);
        assert(program(card, first+1, 0x77) == 0x49);
        assert(program(card, second, 0x77) == 0x49);
        card.flush();
        assert(read_file(path) == expected);

        // Starting another erase must roll the abandoned sector back.
        erase(card, second);
        check_byte(card, first, 0);
        check_byte(card, first + 63*128, 63);
        for (unsigned i = 0; i < 64; ++i)
            assert(program(card, second + (63 - i)*128, 0x88) == 0x41);
        expected.replace(second, block, block, char(0x88));
        assert(read_file(path) == expected);

        // Block the writer's temporary path to force a failed atomic commit.
        erase(card, first);
        assert(fs::create_directory(path + ".tmp"));
        for (unsigned i = 0; i < 64; ++i)
            assert(program(card, first + i*128, 0x99) == (i == 63 ? 0x49u : 0x41u));
        assert(fs::remove(path + ".tmp"));
        card.flush();
        assert(read_file(path) == expected);
        // The SDK may retry only the final failed program command. Its
        // success must publish all 64 pages, not just the retried one.
        assert(program(card, first + 63*128, 0x99) == 0x41);
        expected.replace(first, block, block, char(0x99));
        assert(read_file(path) == expected);

        // A shutdown between pages leaves the old on-disk image intact.
        erase(card, first);
        assert(program(card, first, 0x55) == 0x41);
    }
    {
        MemCard card(save_card::select_profile(root, 1), 4);
        assert(save_card::ready() && read_file(path) == expected && read_file(path + ".bak") == expected);
        check_byte(card, first, 0x99);
        check_byte(card, second, 0x88);
        assert(program(card, first, 0x51, 1) == 0x41);
        expected[first] = 0x51;
        assert(read_file(path) == expected);
    }
    fs::remove_all(root);
    std::puts("Melee sector commit, retry, interruption, storage failure and reopen passed");
}
