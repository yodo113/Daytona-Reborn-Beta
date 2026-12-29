#include "fake_cars.h"
#include "app/billboard_eyes.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
static void check(bool ok, const char *what) { if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); } }
int main() {
    using app::CarModel;
    FakeCars fake;
    const auto m = app::read_car_model(fake.source(), fake.mem());
    check(bool(m), "the invented cars are read");
    check(m.parts[CarModel::BodyAutomatic].count == 359 && m.parts[CarModel::Windows].count == 13, "every face");
    const auto &f = m.faces[size_t(m.parts[CarModel::BodyManual].first)];
    check(f.p[0][0] == -.86f && f.p[2][1] == .8f && f.p[1][1] == .8f && f.shown && !f.both_sides && f.sorted == 2, "a face as laid out");
    check(!m.faces[size_t(m.parts[CarModel::BodyManual].first) + 1].shown, "the links are not shown");
    const auto &t = m.tiles[f.tile];
    check(t.w == 66 && t.h == 66 && f.uv[0][0] == 1 && f.uv[2][0] == 65, "its texture with a margin");
    check(t.pixels[1 * 66 + 1] != t.pixels[1 * 66 + 9] && t.pixels[1 * 66 + 1] == t.pixels[9 * 66 + 9], "squares");
    check(t.pixels[1 * 66] == t.pixels[1 * 66 + 64], "a texture that repeats goes on in its margin");
    check(t.ramp[0][0] < t.ramp[8][0] && t.ramp[8][0] < t.ramp[16][0], "lighter with more light");

    const auto path = (std::filesystem::temp_directory_path() / "daytona-test-cars.bin").string();
    check(app::save_car_model(path, m), "kept");
    const auto again = app::load_car_model(path);
    check(again.faces.size() == m.faces.size() && !std::memcmp(again.faces.data(), m.faces.data(), m.faces.size() * sizeof(CarModel::Face)), "the same faces");
    check(again.tiles.size() == m.tiles.size() && again.tiles[f.tile].pixels == t.pixels, "the same textures");
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 5);
    check(!app::load_car_model(path), "a file cut short");
    std::filesystem::remove(path);
    check(!app::load_car_model(path), "no file");
    check(!app::read_car_model({std::vector<uint8_t>(0x800000), fake.textures, fake.main_data}, fake.mem()), "another ROM");
    check(!app::read_car_model({}, fake.mem()), "no ROM");

    // The billboard's three pictures, laid on their side in the sheet.
    check(!app::read_beginner_eyes(fake.mem()), "no picture on an empty sheet");
    fake.tex0[(256 / 2 * 512 + 768 / 2) >> 1] = 0xffffffff; // the first four texels of the first two rows
    fake.tex0[(256 / 2 * 512 + 896 / 2) >> 1] = 0xffffffff;
    fake.tex0[(384 / 2 * 512 + 768 / 2) >> 1] = 0xffffffff;
    for (uint32_t l = 0; l < 128; ++l) fake.luma[l * 4] = uint8_t(l / 2);
    FakeCars::put(fake.palette, ((0x0b00 >> 6) + 0x1000) * 2, uint16_t(0x7fff));
    const auto eyes = app::read_beginner_eyes(fake.mem());
    check(bool(eyes), "the three pictures");
    const auto &eye = eyes.pictures[0];
    check(eye[0] == eye[3 * 128 + 1] && eye[0] != eye[4 * 128] && eye[0] != eye[2], "upright");
    check(app::save_beginner_eyes(path, eyes) && app::load_beginner_eyes(path).pictures == eyes.pictures, "the pictures kept");
    std::filesystem::resize_file(path, 1000);
    check(!app::load_beginner_eyes(path), "pictures cut short");
    std::filesystem::remove(path);
}
