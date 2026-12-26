// SPDX-License-Identifier: GPL-3.0-or-later
// Link against the actual storage and EXI implementations in the host guest.a.
#include "save_card.h"
#include "hw/memcard.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
constexpr size_t block = 8192;
constexpr int alice = 0x123, bob = 0x1abc;

static void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

static std::string read_file(const fs::path &path) {
    std::ifstream f(path, std::ios::binary);
    f.exceptions(std::ios::badbit | std::ios::failbit);
    std::string data(fs::file_size(path), '\0');
    f.read(data.data(), data.size());
    return data;
}

static void write_file(const fs::path &path, const std::string &data) {
    std::ofstream f(path, std::ios::binary);
    f.exceptions(std::ios::badbit | std::ios::failbit);
    f.write(data.data(), data.size());
    f.close();
}

static std::string select_user(const fs::path &root, int user) {
    const char *path = save_card::select_profile(root.c_str(), user);
    check(path && !save_card::ready(), "profile selection did not reset mount state");
    return path;
}

// Program/read a marker in block 5, after the two copies of each metadata table.
static void command(MemCard &card, uint8_t opcode) {
    card.select();
    card.transfer(opcode, false);
    for (uint8_t byte : {0, 0x50, 0, 0}) card.transfer(byte, false);
}

static void program(MemCard &card, uint8_t marker) {
    command(card, 0xf2);
    card.transfer(marker, false);
    check(card.deselect(), "missing EXI program interrupt");
}

static void expect_marker(MemCard &card, uint8_t expected) {
    command(card, 0x52);
    auto marker = card.transfer(0, true);
    card.deselect();
    check(marker == expected, "unexpected card contents");
}

static void exercise(const fs::path &root) {
    for (int invalid : {-1, 0xff})
        check(!save_card::select_profile(root.c_str(), invalid), "accepted unknown user");

    const std::string path = select_user(root, alice);
    const std::string backup = path + ".bak";
    check(path == root / "profiles/00000123/memcard_a.raw", "unexpected slot A path");
    {
        MemCard card(path, 4);
        check(save_card::ready(), "could not format first card");
        expect_marker(card, 0xff);
        program(card, 0x42);
    }
    const auto good = read_file(path);
    check(good.size() == 64 * block && good[5 * block] == 0x42, "failed to persist marker");
    {
        const std::string other = select_user(root, bob);
        check(other == root / "profiles/00001abc/memcard_a.raw", "unexpected second slot A path");
        MemCard card(other, 4);
        check(save_card::ready(), "could not format second card");
        expect_marker(card, 0xff);
        program(card, 0x17);
    }
    {
        MemCard card(select_user(root, alice), 4);
        check(save_card::ready() && read_file(backup) == good, "reopen did not snapshot primary");
        expect_marker(card, 0x42);
    }

    // An invalid primary must block mounting, without overwriting either file.
    auto reject = [&](const std::string &broken) {
        write_file(path, broken);
        MemCard card(select_user(root, alice), 4);
        check(!save_card::ready(), "mounted damaged card");
        check(read_file(path) == broken && read_file(backup) == good, "modified damaged card or backup");
    };
    reject(good.substr(0, good.size() - 1));
    reject(good + 'x');
    auto bad = good;
    bad[1] ^= 1;
    reject(bad);
    for (auto first : {block, 3 * block}) {
        auto corrupt = good;
        corrupt[first] ^= 1;
        corrupt[first + block] ^= 1;
        reject(corrupt);
    }

    fs::remove(path);
    {
        MemCard card(select_user(root, alice), 4);
        check(save_card::ready() && read_file(path) == good, "missing primary was not recovered");
        expect_marker(card, 0x42);
    }
    fs::remove(path);
    write_file(backup, bad);
    {
        MemCard card(select_user(root, alice), 4);
        check(!save_card::ready() && !fs::exists(path) && read_file(backup) == bad,
              "invalid backup was treated as a new player");
    }
    // One intact directory and allocation table remain sufficient after interruption.
    auto interrupted = good;
    interrupted[block] ^= 1;
    interrupted[4 * block] ^= 1;
    write_file(path, interrupted);
    {
        MemCard card(select_user(root, alice), 4);
        check(save_card::ready() && read_file(backup) == interrupted, "failed redundant metadata recovery");
        expect_marker(card, 0x42);
    }
    {
        MemCard card(select_user(root, bob), 4);
        check(save_card::ready(), "second card no longer usable");
        expect_marker(card, 0x17);
    }
}

int main() {
    char folder[] = "build/save-test-XXXXXX";
    if (!mkdtemp(folder)) {
        std::perror("mkdtemp");
        return 1;
    }
    try {
        exercise(folder);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "save test failed: %s\n", e.what());
        fs::remove_all(folder);
        return 1;
    }
    fs::remove_all(folder);
    std::puts("Save isolation, EXI persistence and backup recovery passed");
}
