// Two master updates already waiting for the same local player. With frame
// locking, the driver must get a turn between the two replies. No ROM needed.
#include "runtime/comm_board.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <vector>

namespace {
struct Cable final : rt::LinkTransport {
    explicit Cable(bool is_local) : local(is_local) {}
    bool local, open = true;
    std::vector<uint8_t> queue, replies;
    size_t head = 0;
    bool local_multiplayer() const override { return local; }
    void poll() override {}
    bool rx_open() const override { return open; }
    bool tx_open() const override { return true; }
    int read(uint8_t *data, int size) override {
        const int n = std::min({size, 127, int(queue.size() - head)});
        if (n) std::copy_n(queue.data() + head, n, data);
        head += n;
        return n;
    }
    bool write(const uint8_t *data, int size) override {
        if (size != 0xe01) return false;
        if (data[0] == 2) replies.push_back(data[1]);
        return true;
    }
    void push(uint8_t type, uint8_t value) {
        const auto start = queue.size();
        queue.resize(start + 0xe01);
        queue[start] = type;
        queue[start + 1] = value;
        queue[start + 2] = 2;
    }
};

bool check(bool local, bool lock, bool poll_fg) {
    std::array<uint8_t, 0x4000> ram{};
    Cable wire(local);
    rt::CommBoard board(ram.data());
    board.set_transport(&wire);
    board.set_framesync(lock);
    board.cn_w(1);
    wire.push(0xfe, 2); // second cabinet of two
    board.vblank();
    if (board.link() != rt::CommBoard::Link::Up || board.id() != 2) return false;

    for (uint8_t value : {93, 94}) {
        wire.push(1, value);
        wire.push(0xfc, 1);
    }
    auto step = [&](uint8_t state) {
        ram[0x2000] = state;
        if (poll_fg) for (int i = 0; i < 3; ++i) board.fg_r();
        board.vblank();
    };
    step(51);
    if (local && lock) {
        if (ram[0x21c0] != 93 || wire.replies != std::vector<uint8_t>{51}) return false;
        step(52);
    }
    const uint8_t second = local && lock ? 52 : 51;
    if (ram[0x21c0] != 94 || wire.replies != std::vector<uint8_t>{51, second}) return false;
    wire.open = false;
    board.vblank();
    if (board.link() != rt::CommBoard::Link::Lost) return false;
    board.cn_w(0);
    return board.link() == rt::CommBoard::Link::Off;
}
} // namespace

int main() {
    int failures = 0;
    for (bool local : {false, true})
        for (bool lock : {false, true})
            for (bool poll_fg : {false, true})
                if (!check(local, lock, poll_fg)) {
                    std::fprintf(stderr, "FAIL local=%d locked=%d poll_fg=%d\n", local, lock, poll_fg);
                    ++failures;
                }
    return failures;
}
