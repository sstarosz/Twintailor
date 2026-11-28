#include "twintailor/sim/Body.h"

#include "Faces.h"
#include "twintailor/core/File.h"
#include "twintailor/sim/AvatarImport.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <exception>
#include <format>
#include <fstream>
#include <limits>
#include <mutex>
#include <string_view>
#include <thread>

namespace twintailor::sim {

double distanceTo(const Body& body, Vec3 point) { return body.field ? body.field->contact(point).distance : Contact{}.distance; }

// ---- Work spread over the cores --------------------------------------------

namespace {

// All the cores but one, which is left for the window.
std::size_t threadsToUse() {
    const unsigned cores = std::thread::hardware_concurrency();
    return cores > 2 ? cores - 1 : 1;
}

// Calls work(0) ... work(count - 1), each once, on threads that take the next
// as they finish one, and returns when all are done. If one throws (out of
// memory), no more are begun, and the first error comes out here, on the
// caller's thread: one that left another thread would end the program.
template <class Work>
void spread(std::size_t count, const Work& work) {
    std::atomic<std::size_t> next{0};
    std::once_flag once;
    std::exception_ptr failed;
    const auto take = [&] {
        try {
            for (std::size_t i = next++; i < count; i = next++) work(i);
        } catch (...) {
            std::call_once(once, [&] { failed = std::current_exception(); });
            next = count;
        }
    };
    {
        std::vector<std::jthread> others;
        for (std::size_t k = 1; k < std::min(threadsToUse(), count); ++k) others.emplace_back(take);
        take();
    }  // the others are waited for as they go
    if (failed) std::rethrow_exception(failed);
}

} // namespace

// ---- A body from a file ----------------------------------------------------

namespace {

// The words of one line of an OBJ file, read in place: a scanned body has
// millions of lines, so nothing is copied for any of them.
class ObjLine {
public:
    explicit ObjLine(std::string_view line) : at_(line.data()), end_(at_ + line.size()) {}

    // The next word; empty at the end of the line.
    std::string_view word() {
        while (at_ != end_ && blank(*at_)) ++at_;
        const char* const from = at_;
        while (at_ != end_ && !blank(*at_)) ++at_;
        return {from, at_};
    }

private:
    static constexpr bool blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }

    const char* at_;
    const char* end_;
};

// The number a word begins with, a "+" before it or not; false if there is none.
template <class Number>
bool startsWith(std::string_view word, Number& value) {
    if (word.starts_with('+')) word.remove_prefix(1);
    return std::from_chars(word.data(), word.data() + word.size(), value).ec == std::errc{};
}

// Calls each(line) for the lines of a text, one by one, until it says false.
template <class Each>
void forLines(std::string_view text, const Each& each) {
    while (!text.empty()) {
        const std::size_t newline = text.find('\n');
        if (!each(text.substr(0, newline))) return;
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
        if (ObjLine(line).word() == "v") ++piece.points;
        return true;
    });
}

// Reads a piece: its vertices into their places in `points`, which has room for
// the whole file's, and its faces into its own triangles.
void read(ObjPiece& piece, std::vector<Vec3>& points) {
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
            for (double* coordinate : {&p.x, &p.y, &p.z})
                if (!startsWith(line.word(), *coordinate) || !std::isfinite(*coordinate)) return refuse("a vertex needs three numbers");
            ++known;
        } else if (kind == "f") {
            // Each corner is "vertex", "vertex/texture" or "vertex/texture/normal"; only the vertex is used.
            corners.clear();
            for (std::string_view corner = line.word(); !corner.empty(); corner = line.word()) {
                long long index = 0;
                if (!startsWith(corner, index)) index = 0;
                const auto before = static_cast<long long>(known);
                if (index < 0) index = before + index + 1;  // counted back from the latest vertex
                if (index < 1 || index > before) return refuse("a face names a vertex that is not there");
                corners.push_back(static_cast<uint32_t>(index - 1));
            }
            for (std::size_t i = 2; i < corners.size(); ++i) piece.triangles.push_back({corners[0], corners[i - 1], corners[i]});
        }
        return true;
    });
}

} // namespace

std::expected<BodySurface, std::string> readObj(std::string_view text) {
    constexpr std::string_view byteOrderMark = "\xEF\xBB\xBF";  // some editors begin a UTF-8 file with it
    if (text.starts_with(byteOrderMark)) text.remove_prefix(byteOrderMark.size());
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
        if (!piece.problem.empty()) return std::unexpected(piece.problem);  // the first in the file
        triangles += piece.triangles.size();
    }
    surface.triangles.reserve(triangles);
    for (const ObjPiece& piece : pieces) surface.triangles.insert(surface.triangles.end(), piece.triangles.begin(), piece.triangles.end());
    if (surface.triangles.empty()) return std::unexpected("it has no faces");
    return surface;
}

std::expected<BodySurface, std::string> loadObj(const std::string& path) {
    // All of it at once, straight into the string it is read from.
    std::ifstream file(filePath(path), std::ios::binary | std::ios::ate);
    const std::streamoff size = file ? static_cast<std::streamoff>(file.tellg()) : -1;
    if (size < 0) return std::unexpected(std::format("could not open \"{}\"", path));
    std::string text(static_cast<std::size_t>(size), '\0');
    file.seekg(0);
    if (!file.read(text.data(), size)) return std::unexpected(std::format("could not read \"{}\"", path));
    std::expected<BodySurface, std::string> surface = readObj(text);
    if (!surface) return std::unexpected(std::format("\"{}\": {}", path, surface.error()));
    return surface;
}

// ---- The avatar of a document ----------------------------------------------

Avatar avatarOf(const BodySurface& file, std::string name, const AvatarImport& readAs) {
    return {.name = std::move(name), .surface = imported(file, readAs), .readAs = readAs};
}

namespace {

constexpr double finestCell = 1.0_cm;  // between the points of a distance field's grid
constexpr double usualBand = 4.0_cm;   // how far from the surface its distances are exact
constexpr double mostGridPoints = 6.0e7;
constexpr double largestBody = 1.0e7;  // cm: 100 km. No grid is laid round anything larger.

// The point of triangle abc nearest to p.
constexpr Vec3 nearestOn(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) return a;
    const Vec3 bp = p - b;
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) return b;
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) return a + ab * (d1 / (d1 - d3));
    const Vec3 cp = p - c;
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) return c;
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) return a + ac * (d2 / (d2 - d6));
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const double scale = 1.0 / (va + vb + vc);
    return a + ab * (vb * scale) + ac * (vc * scale);
}

} // namespace

DistanceField::DistanceField(const BodySurface& surface, Progress* progress) : cell_(finestCell), band_(usualBand) {
    if (surface.points.empty() || surface.triangles.empty()) return;
    const Bounds3 box = boxOfFaces(surface);
    const Vec3 size = box.max - box.min;
    if (std::max({size.x, size.y, size.z}) > largestBody) return;
    while (true) {
        const double margin = band_ + 2.0 * cell_;
        origin_ = box.min - Vec3{margin, margin, margin};
        nx_ = static_cast<int>(std::ceil((size.x + 2.0 * margin) / cell_)) + 1;
        ny_ = static_cast<int>(std::ceil((size.y + 2.0 * margin) / cell_)) + 1;
        nz_ = static_cast<int>(std::ceil((size.z + 2.0 * margin) / cell_)) + 1;
        const double points = static_cast<double>(nx_) * ny_ * nz_;
        if (points <= mostGridPoints) break;
        // Too fine for a body this large: coarsen.
        cell_ = cell_ * std::cbrt(points / mostGridPoints) * 1.01;
        band_ = std::max(band_, 2.0 * cell_);
    }
    constexpr float unknown = std::numeric_limits<float>::quiet_NaN();
    distance_.assign(static_cast<std::size_t>(nx_) * ny_ * nz_, unknown);
    if (!measure(surface, progress)) {  // called off: nothing of it is kept
        distance_.clear();
        return;
    }

    // Everything further than the band from the surface: outside if it can be
    // reached from a corner of the grid through points that are outside,
    // inside otherwise.
    const auto calledOff = [&] { return progress && progress->stop; };
    std::size_t walked = 0;
    std::vector<char> seen(distance_.size(), 0);
    std::vector<uint32_t> reached{0};
    seen[0] = 1;
    distance_[0] = static_cast<float>(band_);
    while (!reached.empty()) {
        if (++walked % 4096 == 0 && calledOff()) {
            distance_.clear();
            return;
        }
        const uint32_t from = reached.back();
        reached.pop_back();
        const int x = static_cast<int>(from % nx_), y = static_cast<int>((from / nx_) % ny_), z = static_cast<int>(from / (static_cast<std::size_t>(nx_) * ny_));
        const std::array<std::array<int, 3>, 6> next{{{x - 1, y, z}, {x + 1, y, z}, {x, y - 1, z}, {x, y + 1, z}, {x, y, z - 1}, {x, y, z + 1}}};
        for (const auto& n : next) {
            if (n[0] < 0 || n[1] < 0 || n[2] < 0 || n[0] >= nx_ || n[1] >= ny_ || n[2] >= nz_) continue;
            const std::size_t i = indexOf(n[0], n[1], n[2]);
            if (seen[i]) continue;
            if (std::isnan(distance_[i])) distance_[i] = static_cast<float>(band_);
            else if (distance_[i] <= 0.0F) continue;  // the surface: no way through
            seen[i] = 1;
            reached.push_back(static_cast<uint32_t>(i));
        }
    }
    for (float& d : distance_)
        if (std::isnan(d)) d = static_cast<float>(-band_);

    // How much the distance changes from one grid point to the next, at most.
    double most = 0.0;
    for (int z = 0; z < nz_; ++z)
        for (int y = 0; y < ny_; ++y)
            for (int x = 0; x < nx_; ++x) {
                const double here = at(x, y, z);
                if (x + 1 < nx_) most = std::max(most, std::abs(at(x + 1, y, z) - here));
                if (y + 1 < ny_) most = std::max(most, std::abs(at(x, y + 1, z) - here));
                if (z + 1 < nz_) most = std::max(most, std::abs(at(x, y, z + 1) - here));
            }
    steepest_ = most / cell_;
    if (progress) progress->done = 1.0F;
}

// Every grid point within the band of a triangle gets its distance to the
// nearest one. The grid is cut into slabs along y, which threads take one at a
// time: each point is worked out by one thread, from the triangles in the
// order the surface has them, so the field is the same however many there are.
bool DistanceField::measure(const BodySurface& surface, Progress* progress) {
    // How squarely each grid point faces its nearest triangle so far: between
    // two triangles equally near (across their shared edge), the one faced
    // more squarely tells the side correctly.
    std::vector<float> facing(distance_.size(), 0.0F);

    const int height = std::max(1, ny_ / static_cast<int>(threadsToUse() * 4));  // of a slab, in grid points; several per thread, as some take longer
    const int slabs = (ny_ + height - 1) / height;
    const auto index = [&](double v, double from, int most) { return std::clamp(static_cast<int>(std::floor((v - from) / cell_)), 0, most - 1); };
    // Which triangles reach into each slab.
    std::vector<std::vector<uint32_t>> inSlab(static_cast<std::size_t>(slabs));
    std::size_t listed = 0;
    for (std::size_t n = 0; n < surface.triangles.size(); ++n) {
        const std::array<uint32_t, 3>& t = surface.triangles[n];
        const double a = surface.points[t[0]].y, b = surface.points[t[1]].y, c = surface.points[t[2]].y;
        const int y0 = index(std::min({a, b, c}) - band_, origin_.y, ny_), y1 = std::min(index(std::max({a, b, c}) + band_, origin_.y, ny_) + 1, ny_ - 1);
        for (int slab = y0 / height; slab <= y1 / height; ++slab, ++listed) inSlab[static_cast<std::size_t>(slab)].push_back(static_cast<uint32_t>(n));
    }

    std::atomic<std::size_t> finished{0};
    spread(static_cast<std::size_t>(slabs), [&](std::size_t slab) {
        const int first = static_cast<int>(slab) * height, last = std::min(first + height, ny_) - 1;
        std::size_t counted = 0;
        // The last twentieth of the whole is what follows the triangles.
        const auto report = [&] {
            const float now = 0.95F * static_cast<float>(finished += counted) / static_cast<float>(listed);
            counted = 0;
            // Threads report side by side: only ever forwards.
            for (float was = progress->done; was < now && !progress->done.compare_exchange_weak(was, now);) {}
        };
        for (const uint32_t n : inSlab[slab]) {
            if (progress) {
                if (progress->stop) return;
                if (++counted == 512) report();
            }
            const std::array<uint32_t, 3>& t = surface.triangles[n];
            const Vec3 a = surface.points[t[0]], b = surface.points[t[1]], c = surface.points[t[2]];
            const Vec3 normal = normalized(cross(b - a, c - a));
            if (length(normal) < 0.5) continue;  // a triangle with no area
            // A ball round the triangle: no point of it is nearer to a grid
            // point than the ball is, which is quick to ask.
            const Vec3 middle = (a + b + c) * (1.0 / 3.0);
            const double radius = std::max({length(a - middle), length(b - middle), length(c - middle)});
            constexpr double slack = 1e-5;  // more than the stored distances' rounding and the tie's 1e-6
            const double farthest = band_ + radius + slack;
            const int x0 = index(std::min({a.x, b.x, c.x}) - band_, origin_.x, nx_), x1 = index(std::max({a.x, b.x, c.x}) + band_, origin_.x, nx_) + 1;
            const int y0 = index(std::min({a.y, b.y, c.y}) - band_, origin_.y, ny_), y1 = index(std::max({a.y, b.y, c.y}) + band_, origin_.y, ny_) + 1;
            const int z0 = index(std::min({a.z, b.z, c.z}) - band_, origin_.z, nz_), z1 = index(std::max({a.z, b.z, c.z}) + band_, origin_.z, nz_) + 1;
            for (int z = z0; z <= std::min(z1, nz_ - 1); ++z)
                for (int y = std::max(y0, first); y <= std::min(y1, last); ++y) {
                    const double dy = origin_.y + y * cell_ - middle.y, dz = origin_.z + z * cell_ - middle.z;
                    const double across = dy * dy + dz * dz;
                    const double room = farthest * farthest - across;
                    if (room < 0.0) continue;
                    // Only the stretch of the row that the band round the ball reaches.
                    const double half = std::sqrt(room);
                    const int from = std::max(x0, static_cast<int>(std::ceil((middle.x - half - origin_.x) / cell_)));
                    const int to = std::min({x1, nx_ - 1, static_cast<int>(std::floor((middle.x + half - origin_.x) / cell_))});
                    for (int x = from; x <= to; ++x) {
                        const std::size_t i = indexOf(x, y, z);
                        const bool unset = std::isnan(distance_[i]);
                        const double sofar = std::abs(distance_[i]);
                        // The ball is farther than the distance found already: nothing here can change it.
                        const double reach = (unset ? band_ : std::min(band_, sofar)) + radius + slack;
                        const double dx = origin_.x + x * cell_ - middle.x;
                        if (dx * dx + across > reach * reach) continue;
                        const Vec3 p = origin_ + Vec3{x * cell_, y * cell_, z * cell_};
                        const Vec3 apart = p - nearestOn(p, a, b, c);
                        const double away = length(apart);
                        if (away > band_) continue;
                        const double squarely = std::abs(dot(apart, normal));
                        const bool nearer = unset || away < sofar - 1e-6;
                        const bool asNear = !nearer && away < sofar + 1e-6;
                        if (nearer || (asNear && squarely > facing[i])) {
                            distance_[i] = static_cast<float>(dot(apart, normal) >= 0.0 ? away : -away);
                            facing[i] = static_cast<float>(squarely);
                        }
                    }
                }
        }
        if (progress) report();
    });
    return !progress || !progress->stop;
}

Contact DistanceField::contact(Vec3 point) const {
    Contact contact;
    if (distance_.empty()) return contact;
    const Vec3 local = (point - origin_) * (1.0 / cell_);
    // Outside the grid is far away, and so is a point that is no number, which
    // fails every comparison.
    const bool within = local.x >= 0.0 && local.y >= 0.0 && local.z >= 0.0 && local.x < nx_ - 1 && local.y < ny_ - 1 && local.z < nz_ - 1;
    if (!within) return contact;
    const int x = static_cast<int>(local.x), y = static_cast<int>(local.y), z = static_cast<int>(local.z);
    const double fx = local.x - x, fy = local.y - y, fz = local.z - z;
    const double c000 = at(x, y, z), c100 = at(x + 1, y, z), c010 = at(x, y + 1, z), c110 = at(x + 1, y + 1, z);
    const double c001 = at(x, y, z + 1), c101 = at(x + 1, y, z + 1), c011 = at(x, y + 1, z + 1), c111 = at(x + 1, y + 1, z + 1);
    const auto mix = [](double a, double b, double t) { return a + (b - a) * t; };
    contact.distance = mix(mix(mix(c000, c100, fx), mix(c010, c110, fx), fy), mix(mix(c001, c101, fx), mix(c011, c111, fx), fy), fz);
    // The way out is the way the distance grows.
    const Vec3 grows{mix(mix(c100 - c000, c110 - c010, fy), mix(c101 - c001, c111 - c011, fy), fz),
                     mix(mix(c010 - c000, c110 - c100, fx), mix(c011 - c001, c111 - c101, fx), fz),
                     mix(mix(c001 - c000, c101 - c100, fx), mix(c011 - c010, c111 - c110, fx), fy)};
    const double steep = length(grows);
    if (steep > 1e-6) contact.outward = grows * (1.0 / steep);
    return contact;
}

Body bodyFrom(const BodySurface& surface, Progress* progress) {
    Body body;
    body.field = std::make_shared<const DistanceField>(surface, progress);
    return body;
}

} // namespace twintailor::sim
