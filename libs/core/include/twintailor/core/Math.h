#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <span>

namespace twintailor {

// ---- Angles ----

inline constexpr double pi = std::numbers::pi;

constexpr double radians(double degrees) { return degrees * (pi / 180.0); }
constexpr double degrees(double radians) { return radians * (180.0 / pi); }

// ---- In the plane ----

// A point or direction in a plane, in cm: on a panel or on the table.
struct Vec2 {
    double x = 0.0;
    double y = 0.0;
    friend bool operator==(const Vec2&,
                           const Vec2&) = default;
};

constexpr Vec2 operator+(Vec2 a,
                         Vec2 b) {
    return {a.x + b.x, a.y + b.y};
}
constexpr Vec2 operator-(Vec2 a,
                         Vec2 b) {
    return {a.x - b.x, a.y - b.y};
}
constexpr Vec2 operator*(Vec2 a,
                         double s) {
    return {a.x * s, a.y * s};
}
constexpr double dot(Vec2 a,
                     Vec2 b) {
    return a.x * b.x + a.y * b.y;
}
// Above 0 when b points counter-clockwise of a, below 0 when clockwise.
constexpr double cross(Vec2 a,
                       Vec2 b) {
    return a.x * b.y - a.y * b.x;
}
inline double length(Vec2 a) { return std::hypot(a.x, a.y); }
// The direction of `a`, one long; `a` itself when it has no length.
inline Vec2 normalized(Vec2 a) {
    const double l = length(a);
    return l > 0.0 ? a * (1.0 / l) : a;
}
// `a` turned a quarter turn counter-clockwise.
constexpr Vec2 leftOf(Vec2 a) { return {-a.y, a.x}; }
// The direction at an angle from the x axis, one long; and the angle of a
// direction, from -pi to pi. Angles in radians, counter-clockwise.
inline Vec2 unitAt(double angle) { return {std::cos(angle), std::sin(angle)}; }
inline double angleOf(Vec2 a) { return std::atan2(a.y, a.x); }

// A point turned `degrees` counter-clockwise about the origin.
inline Vec2 turned(Vec2 point,
                   double degrees) {
    const double a = radians(degrees);
    const double c = std::cos(a);
    const double s = std::sin(a);
    return {point.x * c - point.y * s, point.x * s + point.y * c};
}

// How far a point is from the straight line between a and b, ends included.
inline double distanceToSegment(Vec2 point,
                                Vec2 a,
                                Vec2 b) {
    const Vec2 along = b - a;
    const double squared = dot(along, along);
    const double t = squared > 0.0 ? std::clamp(dot(point - a, along) / squared, 0.0, 1.0) : 0.0;
    return length(point - (a + along * t));
}

// An axis-aligned box, from its lowest x and y to its highest.
struct Bounds {
    Vec2 min;
    Vec2 max;
    constexpr Vec2 middle() const { return (min + max) * 0.5; }
    // Grows the box to hold a point too.
    constexpr void include(Vec2 point) {
        min = {std::min(min.x, point.x), std::min(min.y, point.y)};
        max = {std::max(max.x, point.x), std::max(max.y, point.y)};
    }
};

// The smallest box that holds all the points; empty if there are none.
constexpr std::optional<Bounds> bounds(std::span<const Vec2> points) {
    if (points.empty()) {
        return std::nullopt;
    }
    Bounds box{points.front(), points.front()};
    for (const Vec2& point : points) {
        box.include(point);
    }
    return box;
}

// ---- In space ----

// A point or direction in space, in cm. The floor is y = 0 and y points up.
struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
    friend bool operator==(const Vec3&,
                           const Vec3&) = default;
};

constexpr Vec3 operator+(Vec3 a,
                         Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
constexpr Vec3 operator-(Vec3 a,
                         Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
constexpr Vec3 operator*(Vec3 a,
                         double s) {
    return {a.x * s, a.y * s, a.z * s};
}
constexpr double dot(Vec3 a,
                     Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
constexpr Vec3 cross(Vec3 a,
                     Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length(Vec3 a) { return std::sqrt(dot(a, a)); }
// The direction of `a`, one long; `a` itself when it has no length.
inline Vec3 normalized(Vec3 a) {
    const double l = length(a);
    return l > 0.0 ? a * (1.0 / l) : a;
}

// An axis-aligned box in space, as Bounds is in the plane.
struct Bounds3 {
    Vec3 min;
    Vec3 max;
    constexpr Vec3 middle() const { return (min + max) * 0.5; }
    // Grows the box to hold a point too.
    constexpr void include(Vec3 point) {
        min = {std::min(min.x, point.x), std::min(min.y, point.y), std::min(min.z, point.z)};
        max = {std::max(max.x, point.x), std::max(max.y, point.y), std::max(max.z, point.z)};
    }
};

// The smallest box that holds all the points; empty if there are none.
constexpr std::optional<Bounds3> bounds(std::span<const Vec3> points) {
    if (points.empty()) {
        return std::nullopt;
    }
    Bounds3 box{points.front(), points.front()};
    for (const Vec3& point : points) {
        box.include(point);
    }
    return box;
}

}  // namespace twintailor
