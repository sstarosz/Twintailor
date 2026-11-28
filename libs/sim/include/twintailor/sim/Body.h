#pragma once
// The body the cloth is put on: an avatar's surface read from a file, made
// ready to collide with.
//
//   auto avatar = sim::loadObj("assets/avatarV1.obj");   // the surface, or why not
//   sim::Body body = sim::bodyFrom(*avatar);
//   sim::distanceTo(body, point)    // negative inside the body
//
// The body stands on the floor (y = 0) at x = 0, z = 0, facing +z.

#include <array>
#include <atomic>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor::sim {

class DistanceField;

// What the cloth rests on; with no field, no body.
struct Body {
    std::shared_ptr<const DistanceField> field;  // how far the points around its surface are from it
};

// How far a point is from the body's surface; negative inside. Large and
// positive where there is no body.
double distanceTo(const Body& body, Vec3 point);

// How far a point is from a surface (negative inside) and which way is out.
struct Contact {
    double distance = 1e30;
    Vec3 outward{0.0, 1.0, 0.0};
};

// ---- A body from a file ----------------------------------------------------
//
//   auto avatar = sim::loadObj("assets/avatarV1.obj");
//   if (avatar) body = sim::bodyFrom(*avatar);
//   else say(avatar.error());
//
// The numbers are read as the file has them; AvatarImport.h makes them cm, y
// up and facing +z. The surface should be closed, with its faces
// counter-clockwise seen from outside, as modelling programs export them.

// The vertices and faces of a Wavefront OBJ file's text, or why it cannot be
// used. Faces with more than three corners are split into triangles.
std::expected<BodySurface, std::string> readObj(std::string_view text);
// The same, read from a file; the path is UTF-8.
std::expected<BodySurface, std::string> loadObj(const std::string& path);

// ---- The avatar of a document ----------------------------------------------
// A file's surface as the avatar a document holds (Document::setAvatar), under
// a name for people to read, turned, scaled and moved as `readAs` says
// (sim::imported) and keeping that.
Avatar avatarOf(const BodySurface& file, std::string name, const AvatarImport& readAs = {});

// How far making a body has got, for whoever waits for it, and a way to call
// it off. The one who makes it writes `done`; any thread may set `stop`.
//
//   sim::Progress progress;
//   auto made = std::async(std::launch::async, [&] { return sim::bodyFrom(surface, &progress); });
//   progress.done          // from 0 to 1
//   progress.stop = true;  // soon over, with a body that is nothing
struct Progress {
    std::atomic<float> done{0.0F};
    std::atomic<bool> stop{false};
};

// How far any point near a surface is from it, worked out once on a grid so
// that asking is quick. Exact within 4 cm of the surface (further for a body
// so large that its grid is coarse); further away it only says which side the
// point is on. Working it out uses all the cores but one, and takes seconds for
// a surface of millions of triangles. Called off (Progress::stop), or for a
// surface larger than 100 km, it holds nothing and every point is far from it.
class DistanceField {
public:
    explicit DistanceField(const BodySurface& surface, Progress* progress = nullptr);
    Contact contact(Vec3 point) const;
    // How fast the distance it gives can change, at most, along any of the
    // grid's axes: cm per cm. About 1 for a clean closed surface, more where
    // surfaces cross or overlap and the distance jumps. A point that has
    // moved m cm has come at most m times the root of 3 times this nearer.
    double steepest() const { return steepest_; }

private:
    // The distances near the surface; false if it was called off.
    bool measure(const BodySurface& surface, Progress* progress);
    std::size_t indexOf(int x, int y, int z) const { return (static_cast<std::size_t>(z) * ny_ + y) * nx_ + x; }
    float at(int x, int y, int z) const { return distance_[indexOf(x, y, z)]; }

    Vec3 origin_;
    double cell_ = 0.0, band_ = 0.0;  // between the grid's points; how far from the surface it is exact
    double steepest_ = 0.0;
    int nx_ = 0, ny_ = 0, nz_ = 0;
    std::vector<float> distance_;
};

// A body that is the given surface, ready to collide with (see DistanceField).
Body bodyFrom(const BodySurface& surface, Progress* progress = nullptr);

} // namespace twintailor::sim
