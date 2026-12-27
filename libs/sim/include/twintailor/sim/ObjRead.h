#pragma once
// A body's surface read from a Wavefront OBJ file.
//
//   auto avatar = sim::loadObj("assets/avatarV1.obj");
//   if (avatar) body = sim::bodyFrom(*avatar);
//   else say(avatar.error());
//
// The numbers are read as the file has them; AvatarImport.h makes them cm, y
// up and facing +z.

#include <expected>
#include <string>
#include <string_view>

namespace twintailor {
struct BodySurface;
}  // namespace twintailor

namespace twintailor::sim {

// The vertices and faces of a Wavefront OBJ file's text, or why it cannot be
// used. Faces with more than three corners are split into triangles.
std::expected<BodySurface, std::string> readObj(std::string_view text);
// The same, read from a file; the path is UTF-8.
std::expected<BodySurface, std::string> loadObj(const std::string& path);

}  // namespace twintailor::sim
