#pragma once
// The cloth probe's sheet: a picture of every draped case and one page that shows them with their numbers,
// beside those of another run if one is named, so that two builds can be compared by eye.
//
//   Sheet sheet{.name = "main", .columns = {"ms/step", "crossings"}, .cases = {}};
//   writePng(folder / "skirt.png", pictureOf(mesh, start, cloth.positions()));
//   sheet.cases.push_back({.label = "skirt", .picture = "skirt.png", .views = {}, .numbers = {"14.0", "179"}});
//   write(sheet, folder, otherRunsFolder);   // folder/sheet.html, and folder/sheet.txt for a later run to read

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::probes {

// A picture as rows of colours, each a number of the palette writePng writes.
struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;
};

// The draped cloth seen from the front and from the back, the cloth's front yellow and its back blue, and
// under them three level cuts through it seen from above, its front downwards: near the top, in the middle and
// near the bottom. A bar in each part is 10 cm long. `start` is the cloth as it was arranged: with the drape
// it says how much is shown, so that two builds draw the same case nearly as large.
Picture pictureOf(const sim::ClothMesh& mesh, const sim::Placement& start, const sim::Placement& draped);

// False if the file cannot be written.
bool writePng(const std::filesystem::path& file, const Picture& picture);

// A picture of any colours: rows from the top, four bytes a pixel (red, green, blue, alpha). What is seen
// through is written as it is: the file has no alpha. False if the file cannot be written.
bool writePng(const std::filesystem::path& file, int width, int height, std::span<const uint8_t> pixels);

// A picture of a case drawn as the program's 3D view draws it (Views.h): what it shows and its file in the run's folder.
struct SheetView {
    std::string name;
    std::string file;
};

// One case of a run: its name, its picture's file in the run's folder, the 3D view's pictures of it, if any,
// and its numbers, one a column.
struct SheetCase {
    std::string label;
    std::string picture;
    std::vector<SheetView> views;
    std::vector<std::string> numbers;
};

// A run of the probe: what it is called, what its numbers are, and its cases.
struct Sheet {
    std::string name;
    std::vector<std::string> columns;
    std::vector<SheetCase> cases;
};

// Writes the run to `folder`: sheet.txt, which a later run reads, and sheet.html, the page. With `beside`,
// the folder of another run, the page has that run's picture and numbers next to each case of this one that
// it has too. An error says what could not be written or read.
std::optional<std::string> write(const Sheet& sheet, const std::filesystem::path& folder, const std::optional<std::filesystem::path>& beside);

} // namespace twintailor::probes
