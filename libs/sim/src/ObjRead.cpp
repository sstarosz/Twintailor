#include "twintailor/sim/ObjRead.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <fstream>
#include <string_view>
#include <vector>

#include "Spread.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/File.h"

namespace twintailor::sim {

namespace {

// The words of one line of an OBJ file, read in place: a scanned body has
// millions of lines, so nothing is copied for any of them.
class ObjLine {
public:
    explicit ObjLine(std::string_view line)
        : m_at(line.data()),
          m_end(m_at + line.size()) {}

    // The next word; empty at the end of the line.
    std::string_view word() {
        while (m_at != m_end && blank(*m_at)) {
            ++m_at;
        }
        const char* const from = m_at;
        while (m_at != m_end && !blank(*m_at)) {
            ++m_at;
        }
        return {from, m_at};
    }

private:
    static constexpr bool blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }

    const char* m_at;
    const char* m_end;
};

// The number a word begins with, a "+" before it or not; false if there is none.
template <class Number>
bool startsWith(std::string_view word,
                Number& value) {
    if (word.starts_with('+')) {
        word.remove_prefix(1);
    }
    return std::from_chars(word.data(), word.data() + word.size(), value).ec == std::errc{};
}

// Calls each(line) for the lines of a text, one by one, until it says false.
template <class Each>
void forLines(std::string_view text,
              const Each& each) {
    while (!text.empty()) {
        const std::size_t newline = text.find('\n');
        if (!each(text.substr(0, newline))) {
            return;
        }
        text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
    }
}

// A stretch of whole lines of an OBJ file, read by itself, and what it holds.
struct ObjPiece {
    std::string_view text;
    std::size_t lines = 0, points = 0;              // counted before any is read
    std::size_t linesBefore = 0, pointsBefore = 0;  // in the pieces before it
    std::vector<std::array<uint32_t, 3>> triangles;
    std::string problem;
};

void count(ObjPiece& piece) {
    forLines(piece.text, [&](std::string_view line) {
        ++piece.lines;
        if (ObjLine(line).word() == "v") {
            ++piece.points;
        }
        return true;
    });
}

// Reads a piece: its vertices into their places in `points`, which has room for
// the whole file's, and its faces into its own triangles.
void read(ObjPiece& piece,
          std::vector<Vec3>& points) {
    std::vector<uint32_t> corners;  // of the face being read
    std::size_t lineNumber = piece.linesBefore;
    std::size_t known = piece.pointsBefore;  // vertices up to this line
    const auto refuse = [&](const char* why) {
        piece.problem = std::format("line {}: {}", lineNumber, why);
        return false;
    };
    forLines(piece.text, [&](std::string_view text) {
        ++lineNumber;
        ObjLine line(text);
        const std::string_view kind = line.word();
        if (kind == "v") {
            Vec3& p = points[known];
            for (double* coordinate : {&p.x, &p.y, &p.z}) {
                if (!startsWith(line.word(), *coordinate) || !std::isfinite(*coordinate)) {
                    return refuse("a vertex needs three numbers");
                }
            }
            ++known;
        } else if (kind == "f") {
            // Each corner is "vertex", "vertex/texture" or "vertex/texture/normal"; only the vertex is used.
            corners.clear();
            for (std::string_view corner = line.word(); !corner.empty(); corner = line.word()) {
                long long index = 0;
                if (!startsWith(corner, index)) {
                    index = 0;
                }
                const auto before = static_cast<long long>(known);
                if (index < 0) {
                    index = before + index + 1;  // counted back from the latest vertex
                }
                if (index < 1 || index > before) {
                    return refuse("a face names a vertex that is not there");
                }
                corners.push_back(static_cast<uint32_t>(index - 1));
            }
            for (std::size_t i = 2; i < corners.size(); ++i) {
                piece.triangles.push_back({corners[0], corners[i - 1], corners[i]});
            }
        }
        return true;
    });
}

}  // namespace

std::expected<BodySurface, std::string> readObj(std::string_view text) {
    constexpr std::string_view byteOrderMark = "\xEF\xBB\xBF";  // some editors begin a UTF-8 file with it
    if (text.starts_with(byteOrderMark)) {
        text.remove_prefix(byteOrderMark.size());
    }
    // Cut at line ends into pieces of about a megabyte or more, for the cores to read side by side.
    const std::size_t aim = std::max<std::size_t>(text.size() / (4 * threadsToUse()), 1 << 20);
    std::vector<ObjPiece> pieces;
    for (std::string_view rest = text; !rest.empty();) {
        const std::size_t newline = rest.size() > aim ? rest.find('\n', aim) : std::string_view::npos;
        const std::size_t length = newline == std::string_view::npos ? rest.size() : newline + 1;
        pieces.push_back({.text = rest.substr(0, length), .triangles = {}, .problem = {}});
        rest.remove_prefix(length);
    }
    spread(pieces.size(), [&](std::size_t i) { count(pieces[i]); });
    std::size_t lines = 0, points = 0;
    for (ObjPiece& piece : pieces) {
        piece.linesBefore = lines;
        piece.pointsBefore = points;
        lines += piece.lines;
        points += piece.points;
    }

    BodySurface surface;
    surface.points.resize(points);
    spread(pieces.size(), [&](std::size_t i) { read(pieces[i], surface.points); });
    std::size_t triangles = 0;
    for (const ObjPiece& piece : pieces) {
        if (!piece.problem.empty()) {
            return std::unexpected(piece.problem);  // the first in the file
        }
        triangles += piece.triangles.size();
    }
    surface.triangles.reserve(triangles);
    for (const ObjPiece& piece : pieces) {
        surface.triangles.insert(surface.triangles.end(), piece.triangles.begin(), piece.triangles.end());
    }
    if (surface.triangles.empty()) {
        return std::unexpected("it has no faces");
    }
    return surface;
}

std::expected<BodySurface, std::string> loadObj(const std::string& path) {
    // All of it at once, straight into the string it is read from.
    std::ifstream file(filePath(path), std::ios::binary | std::ios::ate);
    const std::streamoff size = file ? static_cast<std::streamoff>(file.tellg()) : -1;
    if (size < 0) {
        return std::unexpected(std::format("could not open \"{}\"", path));
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    file.seekg(0);
    if (!file.read(text.data(), size)) {
        return std::unexpected(std::format("could not read \"{}\"", path));
    }
    std::expected<BodySurface, std::string> surface = readObj(text);
    if (!surface) {
        return std::unexpected(std::format("\"{}\": {}", path, surface.error()));
    }
    return surface;
}

}  // namespace twintailor::sim
