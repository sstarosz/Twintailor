#include "Sheet.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string_view>

#include "twintailor/core/Math.h"

namespace twintailor::probes {

namespace {

// The palette: what is behind, lines, the 10 cm bar, then the cloth's front and its back from dark to lit.
constexpr int shades = 32;
constexpr uint8_t behind = 0, lineColour = 1, barColour = 2, frontFrom = 8, backFrom = frontFrom + shades;
constexpr std::array<uint8_t, 3> behindRgb{40, 42, 48}, lineRgb{255, 255, 255}, barRgb{120, 200, 190}, frontRgb{245, 185, 60},
    backRgb{70, 110, 200};

constexpr int viewSize = 450;    // the front and the back view, each this wide and high
constexpr int least = 90;        // a cut is at least this high
constexpr double around = 1.25;  // what is shown is this much larger than the cloth

struct Box {
    Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
    void take(Vec3 p) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    Vec3 middle() const { return (low + high) * 0.5; }
    Vec3 size() const { return high - low; }
};

Box boxOf(const sim::Placement& at) {
    Box box;
    for (const auto& panel : at) {
        for (const Vec3& p : panel) {
            box.take(p);
        }
    }
    return box;
}

void set(Picture& picture,
         int x,
         int y,
         uint8_t colour) {
    if (x >= 0 && y >= 0 && x < picture.width && y < picture.height) {
        picture.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x)] = colour;
    }
}

void line(Picture& picture,
          double x0,
          double y0,
          double x1,
          double y1,
          uint8_t colour) {
    const int steps = static_cast<int>(std::max(std::abs(x1 - x0), std::abs(y1 - y0))) + 1;
    for (int k = 0; k <= steps; ++k) {
        set(picture, static_cast<int>(std::lround(x0 + (x1 - x0) * k / steps)), static_cast<int>(std::lround(y0 + (y1 - y0) * k / steps)),
            colour);
    }
}

// A bar 10 cm long at the lower left of a part of the picture.
void bar(Picture& picture,
         int left,
         int bottom,
         double pixelsACm) {
    for (int thick = 0; thick < 3; ++thick) {
        line(picture, left + 8, bottom - 8 - thick, left + 8 + 10.0 * pixelsACm, bottom - 8 - thick, barColour);
    }
}

// The cloth seen along z into a square of the picture, the nearest cloth in front. `fromBehind` looks from the
// back: left and right change places.
void view(Picture& picture,
          const sim::ClothMesh& mesh,
          const sim::Placement& at,
          const Box& shown,
          double pixelsACm,
          int left,
          bool fromBehind) {
    const Vec3 middle = shown.middle();
    const double way = fromBehind ? -1.0 : 1.0;
    std::vector<double> nearest(static_cast<std::size_t>(viewSize) * viewSize, -1e18);
    const Vec3 light = normalized(Vec3{0.35, 0.45, 0.82});
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        for (const auto& t : mesh.panels[p].triangles) {
            std::array<Vec3, 3> seen;  // x and y in pixels of the square, z towards the eye
            for (std::size_t k = 0; k < 3; ++k) {
                const Vec3 from = at[p][t[k]] - middle;
                seen[k] = {viewSize / 2.0 + way * from.x * pixelsACm, viewSize / 2.0 - from.y * pixelsACm, way * from.z};
            }
            const Vec3 across = cross(at[p][t[1]] - at[p][t[0]], at[p][t[2]] - at[p][t[0]]);
            if (length(across) < 1e-12) {
                continue;
            }
            Vec3 facing = normalized(across);
            facing = {way * facing.x, facing.y, way * facing.z};  // as the eye has it
            const bool front = facing.z > 0.0;
            if (!front) {
                facing = facing * -1.0;
            }
            const double lit = 0.25 + 0.75 * std::max(0.0, dot(facing, light));
            const auto colour =
                static_cast<uint8_t>((front ? frontFrom : backFrom) + std::clamp(static_cast<int>(lit * shades), 0, shades - 1));
            const double area = (seen[1].x - seen[0].x) * (seen[2].y - seen[0].y) - (seen[2].x - seen[0].x) * (seen[1].y - seen[0].y);
            if (std::abs(area) < 1e-9) {
                continue;
            }
            const auto [lowX, highX] = std::minmax({seen[0].x, seen[1].x, seen[2].x});
            const auto [lowY, highY] = std::minmax({seen[0].y, seen[1].y, seen[2].y});
            for (int y = std::max(0, static_cast<int>(lowY)); y <= std::min(viewSize - 1, static_cast<int>(highY) + 1); ++y) {
                for (int x = std::max(0, static_cast<int>(lowX)); x <= std::min(viewSize - 1, static_cast<int>(highX) + 1); ++x) {
                    const double px = x + 0.5;
                    const double py = y + 0.5;
                    const double second = ((px - seen[0].x) * (seen[2].y - seen[0].y) - (seen[2].x - seen[0].x) * (py - seen[0].y)) / area;
                    const double third = ((seen[1].x - seen[0].x) * (py - seen[0].y) - (px - seen[0].x) * (seen[1].y - seen[0].y)) / area;
                    if (second < 0.0 || third < 0.0 || second + third > 1.0) {
                        continue;
                    }
                    const double z = seen[0].z + second * (seen[1].z - seen[0].z) + third * (seen[2].z - seen[0].z);
                    double& sofar = nearest[static_cast<std::size_t>(y) * viewSize + static_cast<std::size_t>(x)];
                    if (z <= sofar) {
                        continue;
                    }
                    sofar = z;
                    set(picture, left + x, y, colour);
                }
            }
        }
    }
    bar(picture, left, viewSize, pixelsACm);
}

// Where the cloth crosses a level, seen from above with its front downwards, into a band of the picture.
void cut(Picture& picture,
         const sim::ClothMesh& mesh,
         const sim::Placement& at,
         const Box& shown,
         double level,
         double pixelsACm,
         int top,
         int height) {
    const Vec3 middle = shown.middle();
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        for (const auto& t : mesh.panels[p].triangles) {
            std::array<Vec3, 2> ends;
            std::size_t found = 0;
            for (std::size_t k = 0; k < 3 && found < 2; ++k) {
                const Vec3 a = at[p][t[k]];
                const Vec3 b = at[p][t[(k + 1) % 3]];
                if ((a.y > level) != (b.y > level)) {
                    ends[found++] = a + (b - a) * ((level - a.y) / (b.y - a.y));
                }
            }
            if (found < 2) {
                continue;
            }
            line(picture, picture.width / 2.0 + (ends[0].x - middle.x) * pixelsACm, top + height / 2.0 + (ends[0].z - middle.z) * pixelsACm,
                 picture.width / 2.0 + (ends[1].x - middle.x) * pixelsACm, top + height / 2.0 + (ends[1].z - middle.z) * pixelsACm,
                 lineColour);
        }
    }
    for (int x = 0; x < picture.width; ++x) {
        set(picture, x, top, barColour);
    }
    bar(picture, 0, top + height, pixelsACm);
}

uint32_t crcOf(const std::string& bytes) {
    uint32_t crc = 0xFFFFFFFFU;
    for (const char c : bytes) {
        crc ^= static_cast<uint8_t>(c);
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320U : 0U);
        }
    }
    return ~crc;
}

void fourBytes(std::string& to,
               uint32_t value) {
    for (const int shift : {24, 16, 8, 0}) {
        to.push_back(static_cast<char>((value >> shift) & 0xFFU));
    }
}

void chunk(std::string& file,
           const char* kind,
           const std::string& data) {
    fourBytes(file, static_cast<uint32_t>(data.size()));
    const std::string checked = kind + data;
    file += checked;
    fourBytes(file, crcOf(checked));
}

// A PNG of rows of bytes, as many a pixel as its kind of colour has (3: numbers of the palette, 2: red, green and blue).
bool writePngOf(const std::filesystem::path& file,
                int width,
                int height,
                char kind,
                const std::string& palette,
                std::string_view bytes) {
    std::string out("\x89PNG\r\n\x1a\n", 8);
    std::string header;
    fourBytes(header, static_cast<uint32_t>(width));
    fourBytes(header, static_cast<uint32_t>(height));
    header += '\x08', header += kind, header += std::string(3, '\0');
    chunk(out, "IHDR", header);
    if (!palette.empty()) {
        chunk(out, "PLTE", palette);
    }
    // The rows, each after a byte that says it is as it is, kept as they are: zlib's "stored" blocks.
    const std::size_t rowBytes = height > 0 ? bytes.size() / static_cast<std::size_t>(height) : 0;
    std::string rows;
    rows.reserve(bytes.size() + static_cast<std::size_t>(std::max(height, 0)));
    for (int y = 0; y < height; ++y) {
        rows.push_back('\0');
        rows.append(bytes.substr(static_cast<std::size_t>(y) * rowBytes, rowBytes));
    }
    std::string packed("\x78\x01", 2);
    uint32_t a = 1;
    uint32_t b = 0;
    for (const char c : rows) {
        a = (a + static_cast<uint8_t>(c)) % 65521U, b = (b + a) % 65521U;
    }
    for (std::size_t from = 0; from < rows.size() || from == 0; from += 65535) {
        const std::size_t count = std::min<std::size_t>(65535, rows.size() - from);
        packed.push_back(from + count >= rows.size() ? '\x01' : '\x00');
        packed.push_back(static_cast<char>(count & 0xFFU)), packed.push_back(static_cast<char>(count >> 8));
        packed.push_back(static_cast<char>(~count & 0xFFU)), packed.push_back(static_cast<char>((~count >> 8) & 0xFFU));
        packed.append(rows, from, count);
    }
    fourBytes(packed, (b << 16) | a);
    chunk(out, "IDAT", packed);
    chunk(out, "IEND", {});
    std::ofstream to(file, std::ios::binary);
    to.write(out.data(), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(to);
}

// For a page: the text with what HTML reads as its own signs written out.
std::string inHtml(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (c == '<') {
            out += "&lt;";
        } else if (c == '>') {
            out += "&gt;";
        } else if (c == '&') {
            out += "&amp;";
        } else if (c == '"') {
            out += "&quot;";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::vector<std::string> partsOf(const std::string& line) {
    std::vector<std::string> parts;
    std::size_t from = 0;
    for (std::size_t tab = line.find('\t'); tab != std::string::npos; from = tab + 1, tab = line.find('\t', from)) {
        parts.push_back(line.substr(from, tab - from));
    }
    parts.push_back(line.substr(from));
    return parts;
}

std::optional<Sheet> readSheet(const std::filesystem::path& folder) {
    std::ifstream in(folder / "sheet.txt");
    Sheet sheet;
    std::string line;
    if (!in || !std::getline(in, sheet.name) || !std::getline(in, line)) {
        return std::nullopt;
    }
    sheet.columns = partsOf(line);
    while (std::getline(in, line)) {
        std::vector<std::string> parts = partsOf(line);
        if (parts.size() < 2) {
            continue;
        }
        // The picture's part holds the 3D view's pictures after it: skirt.png|front=skirt-front.png|...
        std::vector<std::string> pictures;
        for (std::size_t from = 0, bar = 0; bar != std::string::npos; from = bar + 1) {
            bar = parts[1].find('|', from);
            pictures.push_back(parts[1].substr(from, bar == std::string::npos ? bar : bar - from));
        }
        SheetCase one{.label = parts[0], .picture = pictures[0], .views = {}, .numbers = {}};
        for (std::size_t k = 1; k < pictures.size(); ++k) {
            if (const std::size_t equals = pictures[k].find('='); equals != std::string::npos) {
                one.views.push_back({pictures[k].substr(0, equals), pictures[k].substr(equals + 1)});
            }
        }
        one.numbers.assign(parts.begin() + 2, parts.end());
        sheet.cases.push_back(std::move(one));
    }
    return sheet;
}

// One run's side of a case on the page: its numbers and its picture.
void cell(std::ostream& page,
          const Sheet& sheet,
          const SheetCase& one,
          const std::filesystem::path& picturesAt) {
    const auto at = [&](const std::string& file) { return inHtml((picturesAt / file).generic_string()); };
    page << "<td><div class=\"run\">" << inHtml(sheet.name) << "</div><table class=\"numbers\"><tr>";
    for (const std::string& column : sheet.columns) {
        page << "<th>" << inHtml(column) << "</th>";
    }
    page << "</tr><tr>";
    for (const std::string& number : one.numbers) {
        page << "<td>" << inHtml(number) << "</td>";
    }
    page << "</tr></table><div class=\"parts\"><span>from the front</span><span>from the back</span></div>"
         << "<img src=\"" << at(one.picture) << "\" alt=\"" << inHtml(one.label) << "\">";
    if (!one.views.empty()) {
        page << "<div class=\"views\">";
    }
    for (const SheetView& view : one.views) {
        page << "<a href=\"" << at(view.file) << "\"><img src=\"" << at(view.file) << "\" alt=\"" << inHtml(view.name) << "\"><span>"
             << inHtml(view.name) << "</span></a>";
    }
    if (!one.views.empty()) {
        page << "</div>";
    }
    page << "</td>";
}

}  // namespace

Picture pictureOf(const sim::ClothMesh& mesh,
                  const sim::Placement& start,
                  const sim::Placement& draped) {
    Box shown = boxOf(draped);
    const Box atStart = boxOf(start);
    shown.take(atStart.low), shown.take(atStart.high);
    const Vec3 size = shown.size();
    const double viewScale = viewSize / (around * std::max({size.x, size.y, size.z, 1.0}));
    Picture picture;
    picture.width = 2 * viewSize;
    // The cuts as large as the picture's width lets them be, but no higher than a view each.
    const double cutScale = std::min(picture.width / (around * std::max(size.x, 1.0)), viewSize / (around * std::max(size.z, 1.0)));
    const int cutHeight = std::max(least, static_cast<int>(around * size.z * cutScale));
    picture.height = viewSize + 3 * cutHeight;
    picture.pixels.assign(static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height), behind);
    view(picture, mesh, draped, shown, viewScale, 0, false);
    view(picture, mesh, draped, shown, viewScale, viewSize, true);
    for (int y = 0; y < viewSize; ++y) {
        set(picture, viewSize, y, barColour);
    }
    const Box cloth = boxOf(draped);
    const std::array<double, 3> down{0.15, 0.5, 0.95};
    for (std::size_t k = 0; k < down.size(); ++k) {
        cut(picture, mesh, draped, shown, cloth.high.y - down[k] * (cloth.high.y - cloth.low.y), cutScale,
            viewSize + static_cast<int>(k) * cutHeight, cutHeight);
    }
    return picture;
}

bool writePng(const std::filesystem::path& file,
              const Picture& picture) {
    std::string palette(static_cast<std::size_t>(backFrom + shades) * 3, '\0');
    const auto colour = [&](std::size_t at, std::array<uint8_t, 3> rgb, double lit) {
        for (std::size_t k = 0; k < 3; ++k) {
            palette[at * 3 + k] = static_cast<char>(static_cast<uint8_t>(rgb[k] * lit));
        }
    };
    colour(behind, behindRgb, 1.0), colour(lineColour, lineRgb, 1.0), colour(barColour, barRgb, 1.0);
    for (int k = 0; k < shades; ++k) {
        colour(frontFrom + k, frontRgb, (k + 0.5) / shades), colour(backFrom + k, backRgb, (k + 0.5) / shades);
    }
    // Eight bits a pixel, each a number of the palette.
    return writePngOf(file, picture.width, picture.height, '\x03', palette,
                      {reinterpret_cast<const char*>(picture.pixels.data()), picture.pixels.size()});
}

bool writePng(const std::filesystem::path& file,
              int width,
              int height,
              std::span<const uint8_t> pixels) {
    std::string colours;
    colours.reserve(pixels.size() / 4 * 3);
    for (std::size_t k = 0; k + 3 < pixels.size(); k += 4) {
        colours.append(reinterpret_cast<const char*>(pixels.data()) + k, 3);
    }
    // Eight bits each of red, green and blue.
    return writePngOf(file, width, height, '\x02', {}, colours);
}

std::optional<std::string> write(const Sheet& sheet,
                                 const std::filesystem::path& folder,
                                 const std::optional<std::filesystem::path>& beside) {
    std::optional<Sheet> other;
    if (beside) {
        other = readSheet(*beside);
        if (!other) {
            return beside->string() + " has no sheet.txt to read; name the folder an earlier run wrote its sheet to.";
        }
    }
    std::ofstream text(folder / "sheet.txt");
    text << sheet.name << '\n';
    for (std::size_t k = 0; k < sheet.columns.size(); ++k) {
        text << (k ? "\t" : "") << sheet.columns[k];
    }
    text << '\n';
    for (const SheetCase& one : sheet.cases) {
        text << one.label << '\t' << one.picture;
        for (const SheetView& view : one.views) {
            text << '|' << view.name << '=' << view.file;
        }
        for (const std::string& number : one.numbers) {
            text << '\t' << number;
        }
        text << '\n';
    }
    std::ofstream page(folder / "sheet.html");
    page
        << "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>" << inHtml(sheet.name)
        << (other ? " beside " + inHtml(other->name) : std::string()) << "</title>\n<style>\n"
        << "body{background:#1e2024;color:#ddd;font-family:Segoe UI,Arial,sans-serif;margin:16px}\n"
        << "h2{margin:28px 0 6px;font-size:18px;color:#7fd6cc}\n"
        << "table.case{border-collapse:collapse}table.case>tbody>tr>td{vertical-align:top;padding:0 14px 0 0}\n"
        << ".run{font-weight:bold;margin:2px 0}\n"
        << "table.numbers{border-collapse:collapse;font-size:13px;margin:2px 0 6px}table.numbers th,table.numbers td{border:1px solid #555;padding:2px 7px;text-align:right}\n"
        << ".parts{display:flex;width:" << 2 * viewSize << "px;font-size:12px;color:#aaa}.parts span{flex:1}\n"
        << "img{display:block}\n"
        << ".views{display:flex;flex-wrap:wrap;gap:6px;width:" << 2 * viewSize
        << "px;margin-top:6px}.views a{color:#aaa;font-size:12px;text-decoration:none}.views img{width:" << viewSize - 3 << "px}\n"
        << "</style></head><body>\n"
        << "<p>In each picture: the cloth from the front and from the back, its front yellow and its back blue; under them three cuts across it seen from above, "
        << "the cloth's front downwards: near the top, in the middle, near the bottom. Each green bar is 10 cm long. "
        << "Under them, where the run had a graphics card: the case as the program's 3D view draws it; a click shows a picture in full.</p>\n";
    for (const SheetCase& one : sheet.cases) {
        page << "<h2>" << inHtml(one.label) << "</h2>\n<table class=\"case\"><tr>";
        cell(page, sheet, one, {});
        if (other) {
            const auto same = std::ranges::find(other->cases, one.label, &SheetCase::label);
            if (same != other->cases.end()) {
                cell(page, *other, *same, std::filesystem::relative(*beside, folder));
            } else {
                page << "<td><div class=\"run\">" << inHtml(other->name) << "</div>This run has no such case.</td>";
            }
        }
        page << "</tr></table>\n";
    }
    page << "</body></html>\n";
    if (!text || !page) {
        return folder.string() + " cannot be written to; name a folder you can write to, such as one under out/.";
    }
    return std::nullopt;
}

}  // namespace twintailor::probes
