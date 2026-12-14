// Read-only ground experiment. The stock, statically compiled Reborn routine
// runs against temporary data. No Dreamcast instructions or disk writes.
// Format sources and scope are in README.md.
#include "runtime/m2_tgp_board.h"
#include "runtime/rom_import.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
using Bytes = std::vector<uint8_t>;
using Word = uint32_t;
static_assert(std::endian::native == std::endian::little && sizeof(float) == 4);

void require(bool ok, const char *msg) {
    if (!ok) throw std::runtime_error(msg);
}

Word get(const Bytes &data, size_t pos) {
    require(pos <= data.size() && data.size() - pos >= 4, "word outside input");
    Word word;
    std::memcpy(&word, data.data() + pos, 4);
    return word;
}

void put(Bytes &data, size_t pos, Word word) {
    require(pos <= data.size() && data.size() - pos >= 4, "word outside work buffer");
    std::memcpy(data.data() + pos, &word, 4);
}

float coord(const Bytes &data, size_t pos) {
    float f = std::bit_cast<float>(get(data, pos));
    require(std::isfinite(f) && std::abs(f) < 4096, "invalid coordinate");
    return f;
}

unsigned square(float x) {
    // Match round-to-nearest-even before quantizing to 16 world units.
    const int v = int(std::nearbyint(x)) + 1024;
    require(v >= 0 && v < 2048, "coordinate wraps around ground grid");
    return unsigned(v) / 16;
}

struct Ground {
    // Keep each temporary array bank-aligned, in data memory only.
    static constexpr Word lists = 0x10000, pool = 0x20000;
    std::vector<Word> grid = std::vector<Word>(128 * 128);
    Word count = 0;

    Ground(const Bytes &dc, Bytes &data, int slot, float lift) {
        const size_t header = get(dc, 4), attr = get(dc, 12);
        const size_t start = get(dc, 24), refs = get(dc, 28);
        const size_t end = start < refs ? refs : dc.size();
        require(start < end && end <= dc.size() && (end-start)%64 == 0, "invalid ground bounds");
        count = Word((end-start)/64);
        const Word road = get(dc, header+4);
        require(count <= 8192 && road && road <= count && attr+count <= dc.size()
                && get(dc, header+8) == attr + count + (count%2), "invalid road metadata");
        const Word original = slot < 0 ? 0 : get(data, 4*(0x20u+unsigned(slot)));
        if (slot >= 0) require(get(data, 4*(0x21u+unsigned(slot))) == original+count*16, "wrong stock course");

        std::vector<std::vector<Word>> buckets(grid.size());
        Bytes converted(64*count);
        Word mismatch = 0, outside = 0;
        int winding = 0;
        size_t entries = 0;
        for (Word i = 0; i < count; ++i) {
            if (i < road) require((dc[attr+i]&15) == 1, "non-road step");
            const size_t base = start+64*i;
            float x[5], y[5], z[5];
            unsigned left = 127, right = 0, low = 127, high = 0;
            for (int j = 0; j < 5; ++j) {
                x[j] = coord(dc, base+12*j);
                y[j] = coord(dc, base+12*j+4) + lift;
                z[j] = 0.f - coord(dc, base+12*j+8);
                if (j == 4) break;
                const auto u = square(x[j]), v = square(z[j]);
                left = std::min(left,u); right = std::max(right,u);
                low = std::min(low,v); high = std::max(high,v);
            }
            double area = 0;
            for (int j = 0; j < 4; ++j)
                area += double(x[j])*z[(j+1)%4] - double(z[j])*x[(j+1)%4];
            require(std::abs(area) > 1e-6, "zero area");
            const int sign = area < 0 ? -1 : 1;
            require(!winding || sign == winding, "mixed surface winding");
            winding = sign;
            for (int j = 0; j < 5; ++j) {
                // Keep the original 0-2 diagonal for height interpolation.
                int src = sign > 0 && j < 4 ? (4-j)%4 : j;
                size_t dest = i*64+j*12;
                put(converted, dest, std::bit_cast<Word>(x[src]));
                put(converted, dest+4, std::bit_cast<Word>(y[src]));
                put(converted, dest+8, std::bit_cast<Word>(z[src]));
            }
            const auto heading = get(dc, base+60);
            require(heading <= 65535, "invalid direction");
            put(converted, i*64+60, heading-32768u);
            if (slot >= 0) {
                bool same = get(data, 4*original+i*64+60) == heading-32768u;
                for (Word j = 0; j < 60; j += 4)
                    same &= coord(data, 4*original+i*64+j) == coord(converted, i*64+j);
                if (!same) ++(i < road ? mismatch : outside);
            }
            entries += (high-low+1)*(right-left+1);
            require(entries < 65536, "too many ground references");
            for (unsigned v = low; v <= high; ++v)
                for (unsigned u = left; u <= right; ++u)
                    buckets[v*128+u].push_back(i);
        }

        Word length = 1;
        put(data, 4*lists, 0);
        for (size_t j = 0; j < grid.size(); ++j) {
            const auto &ids = buckets[j];
            if (ids.empty()) continue;
            require(length + 1 + ids.size() <= 65536, "list block overflows");
            grid[j] = length;
            put(data, 4*(lists+length++), Word(ids.size()));
            for (Word id : ids) put(data, 4*(lists+length++), id);
        }
        require(4*pool+converted.size() <= data.size(), "polygon pool overflows");
        std::copy(converted.begin(), converted.end(), data.begin()+4*pool);
        put(data, 4*0x10, lists);
        put(data, 4*0x20, pool);
        std::printf("%u %u %u %u %u\n", road, count, mismatch, outside, length);
        require(!mismatch, "stock road mismatch");
    }
};

void run(const Bytes &dc, rt::M2Board::Images &img, int slot, float lift) {
    Ground ground(dc, img.copro_data, slot, lift);
    rt::TgpBoard board(img.copro_tables, img.copro_data);
    const auto program = rt::tgp_program(img);
    board.coproctl_w(0x80000000, ~0u);
    for (size_t p = 0; p < program.size(); p += 4) board.fifo_w(get(program, p));
    board.coproctl_w(0, ~0u);
    // The compiled boot sequence waits for function 0x08 before serving queries.
    board.function_port_w(0x80/4, 0x0808);
    require(board.fifo_out_empty(), "unexpected initialization output");
    const size_t directory = get(dc, 16);
    for (int line = 0; line < 8; ++line) {
        const size_t at = get(dc, directory+8*line);
        const Word n = get(dc, directory+8*line+4);
        require(n >= 30 && n <= 2000 && at+28*(n+8) <= directory, "invalid line bounds");
        for (size_t p = at; p < at+28*n; p += 28) {
            const float x = coord(dc, p), y = coord(dc, p+4)+lift, z = 0.f-coord(dc, p+8);
            const Word cell = ground.grid[square(z)*128+square(x)];
            // Poison all outputs. A missed hit can have the same height word as flat ground.
            constexpr Word dest = 0x1fff0;
            for (Word off : {0u,4u,8u}) board.buffer_w(dest+off, ~0u, ~0u);
            board.function_port_w(0x360/4, 0x3636);
            for (Word w : {0x17ffcu, std::bit_cast<Word>(y), cell, std::bit_cast<Word>(x),
                           std::bit_cast<Word>(z)}) board.fifo_w(w);
            require(board.fifo_out_empty() && board.buffer_r(dest) == 0, "ground query did not complete");
            const Word id = board.buffer_r(dest+8);
            const float answer = std::bit_cast<float>(board.buffer_r(dest+4));
            require(std::isfinite(answer) && (id == ~0u || id < ground.count), "bad native result");
            std::printf("%u %.9g\n", id, double(answer)-lift);
        }
    }
}
} // namespace

int main(int argc, char **argv) try {
    require(argc == 4, "usage: dcgroundcheck daytona.zip [0|1|2|-] [0|48] < course.bin");
    const std::string arg = argv[2], height = argv[3];
    require(arg == "-" || arg == "0" || arg == "1" || arg == "2", "invalid stock slot");
    require(height == "0" || height == "48", "invalid lift");
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    Bytes input(2*1024*1024+1);
    const auto n = std::fread(input.data(), 1, input.size(), stdin);
    require(n >= 32 && n < input.size() && !std::ferror(stdin), "invalid course length");
    input.resize(n);
    auto img = rt::import_rom_set(argv[1]);
    run(input, img, arg == "-" ? -1 : arg[0]-'0', height == "0" ? 0.f : 48.f);
    return 0;
} catch (const std::exception &e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
