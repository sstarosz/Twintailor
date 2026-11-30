#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>

#include "ClothShared.h"

namespace twintailor::sim {

namespace {

// Whether each of a point's numbers is one.
bool somewhere(const Vec3& point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); }

} // namespace

Cloth::Cloth(const ClothMesh& mesh, const Placement& start, Fabric fabric) : fabric_(fabric) {
    firstOf_.assign(mesh.panels.size(), none);
    positions_.resize(mesh.panels.size());
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        if (p >= start.size() || start[p].size() != panel.points.size() || panel.triangles.empty()) continue;
        const auto first = static_cast<uint32_t>(at_.size());
        firstOf_[p] = first;
        at_.insert(at_.end(), start[p].begin(), start[p].end());
        panelOf_.insert(panelOf_.end(), panel.points.size(), static_cast<uint32_t>(p));
        flat_.insert(flat_.end(), panel.points.begin(), panel.points.end());
        positions_[p] = start[p];

        // A particle weighs a third of each triangle it is a corner of.
        std::vector<double> mass(panel.points.size(), 0.0);
        // Each side of a triangle keeps its flat length. A side shared by two
        // triangles also keeps their far corners apart, which resists folding.
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> farCorner;
        for (const std::array<uint32_t, 3>& t : panel.triangles) {
            const Vec2 a = panel.points[t[0]], b = panel.points[t[1]], c = panel.points[t[2]];
            const double area = std::abs(cross(b - a, c - a)) / 2.0;
            for (const uint32_t corner : t) mass[corner] += area * fabric_.weight / 3.0;
            for (int i = 0; i < 3; ++i) {
                const uint32_t from = t[i], to = t[(i + 1) % 3], far = t[(i + 2) % 3];
                const auto side = std::minmax(from, to);
                const auto seen = farCorner.find(side);
                if (seen == farCorner.end()) {
                    farCorner.emplace(side, far);
                    edges_.push_back({first + from, first + to, length(panel.points[to] - panel.points[from])});
                } else {
                    folds_.push_back({first + seen->second, first + far, length(panel.points[far] - panel.points[seen->second])});
                }
            }
        }
        for (const double m : mass) lightness_.push_back(m > 0.0 ? 1.0 / m : 0.0);
    }
    before_ = at_;
    speed_.assign(at_.size(), Vec3{});
    own_ = lightness_;
    out_.assign(mesh.panels.size(), 0);
    draped_.assign(at_.size(), 0);
    put_.assign(mesh.panels.size(), Put::Arranged);
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA >= firstOf_.size() || stitch.panelB >= firstOf_.size()) continue;
        if (firstOf_[stitch.panelA] == none || firstOf_[stitch.panelB] == none) continue;
        const uint32_t a = firstOf_[stitch.panelA] + stitch.pointA, b = firstOf_[stitch.panelB] + stitch.pointB;
        Thread thread{a, b, 0.0, stitch.seam};
        thread.left = gapOf(thread);
        threads_.push_back(thread);
    }

    // Particles are kept six tenths of a typical triangle side apart: close
    // enough that neighbours in the mesh are left alone, far enough that one
    // layer's particles cannot slip between another's.
    checkTheSeams();
    findAlone();
    if (!edges_.empty()) {
        std::vector<double> lengths;
        lengths.reserve(edges_.size());
        for (const Link& edge : edges_) lengths.push_back(edge.rest);
        const auto median = lengths.begin() + std::ssize(lengths) / 2;
        std::ranges::nth_element(lengths, median);
        apart_ = 0.6 * *median;
    }
}

void Cloth::leaveOut(const std::vector<uint32_t>& panels) {
    std::vector<char> out(out_.size(), 0);
    for (const uint32_t panel : panels)
        if (panel < out.size()) out[panel] = 1;
    if (out == out_) return;
    if (held_ && out[panelOf_[held_->particle]]) letGo();
    for (std::size_t i = 0; i < at_.size(); ++i) {
        const uint32_t panel = panelOf_[i];
        if (out[panel] == out_[panel]) continue;
        lightness_[i] = out[panel] ? 0.0 : own_[i];
        speed_[i] = {};
        before_[i] = at_[i];
    }
    out_ = std::move(out);
    bool joined = false;
    for (Thread& thread : threads_) {
        const bool holds = !out_[panelOf_[thread.a]] && !out_[panelOf_[thread.b]];
        if (holds && !thread.holds) {  // taken back: drawn closed again from where its two sides are
            thread.left = gapOf(thread);
            joined = true;
        }
        thread.holds = holds;
    }
    if (joined) sewAgain();
    if (!sewing()) markDraped();
    measureOpenSeams();  // a seam of a panel left out holds nothing: it is not open any more
    findAlone();
}

std::optional<uint32_t> Cloth::particleAt(uint32_t panel, uint32_t point) const {
    if (panel >= firstOf_.size() || firstOf_[panel] == none || point >= positions_[panel].size()) return std::nullopt;
    return firstOf_[panel] + point;
}

void Cloth::hold(uint32_t panel, uint32_t point, Vec3 to) {
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle || out_[panel] || !somewhere(to)) return;
    if (held_ && held_->particle == *particle) {
        held_->to = to;
        return;
    }
    letGo();
    held_ = Held{*particle, lightness_[*particle], to};
    lightness_[*particle] = 0.0;  // the hand moves it; the cloth does not
}

void Cloth::letGo() {
    if (!held_) return;
    lightness_[held_->particle] = held_->lightness;
    held_.reset();
}

void Cloth::pin(uint32_t panel, uint32_t point) {
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle) return;
    if (held_ && held_->particle == *particle) letGo();
    own_[*particle] = lightness_[*particle] = 0.0;
}

std::vector<uint32_t> Cloth::draped() const {
    std::vector<uint32_t> panels;
    for (std::size_t p = 0; p < firstOf_.size(); ++p)
        if (firstOf_[p] != none && draped_[firstOf_[p]] != 0) panels.push_back(static_cast<uint32_t>(p));
    return panels;
}

void Cloth::drape(uint32_t panel) {
    if (panel < firstOf_.size() && firstOf_[panel] != none)
        std::ranges::fill_n(draped_.begin() + firstOf_[panel], std::ssize(positions_[panel]), std::uint8_t{1});
}

double Cloth::fastest() const {
    double squared = 0.0;
    for (const Vec3& v : speed_) squared = std::max(squared, dot(v, v));
    return std::sqrt(squared);
}

bool Cloth::sound() const {
    return std::ranges::all_of(at_, somewhere);
}

} // namespace twintailor::sim
