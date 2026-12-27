// Unit tests of Touching.cpp: which parts of a cloth are near each other, against every pair tried in turn.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <random>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "xpbd/Touching.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

// A square of cloth of so many particles a side, 1 cm apart in its pattern, crumpled at random in space.
struct Crumpled {
    std::vector<Vec2> flat;
    std::vector<uint32_t> sheet;
    std::vector<Vec3> at;
    std::vector<std::array<uint32_t, 3>> faces;
    std::vector<std::array<uint32_t, 2>> sides;
    std::vector<char> leftOut;
    std::vector<uint32_t> layer;  // of each triangle, if the pattern has a crease

    explicit Crumpled(uint32_t across, double flatness = 1.0)
    {
        std::mt19937 random(7);
        const auto upTo = [&](double most) { return most * static_cast<double>(random() % 10000) / 10000.0; };
        for (uint32_t y = 0; y < across; ++y)
            for (uint32_t x = 0; x < across; ++x) {
                flat.push_back({static_cast<double>(x), static_cast<double>(y)});
                // Rolled up, so that layers lie on layers.
                const double round = 0.5 * x, out = 2.0 + 0.05 * x;
                at.push_back(Vec3{out * std::cos(round) + upTo(0.6), flatness * y + upTo(0.6), out * std::sin(round) + upTo(0.6)});
                const uint32_t here = y * across + x;
                if (x + 1 < across) sides.push_back({here, here + 1});
                if (y + 1 < across) sides.push_back({here, here + across});
                if (x + 1 == across || y + 1 == across) continue;
                sides.push_back({here, here + across + 1});
                faces.push_back({here, here + 1, here + across + 1});
                faces.push_back({here, here + across + 1, here + across});
            }
        sheet.assign(at.size(), 0);
        leftOut.assign(at.size(), 0);
    }
    // A crease up the pattern at `x`.
    void creaseAt(double x)
    {
        crease = x;
        for (const std::array<uint32_t, 3>& f : faces) layer.push_back((flat[f[0]].x + flat[f[1]].x + flat[f[2]].x) / 3.0 < x ? 0 : 1);
    }
    double crease = std::numeric_limits<double>::infinity();
    [[nodiscard]] std::vector<Touch> found(double reach) const 
    {
        Nearby nearby(faces, sides, {flat, sheet, 1.5, {}, {}, false, {}, layer}, leftOut);
        const std::span<const Touch> near = nearby.within(at, reach);
        return {near.begin(), near.end()};
    }
    [[nodiscard]] std::vector<Touch> foundInTurn(double reach) const
    {
        const auto apart = [&](std::initializer_list<uint32_t> ones, std::initializer_list<uint32_t> others) {
            // Beside a crease two that lie on either side of it are no neighbours, though near in the pattern.
            const auto on = [&](double side) {
                const auto in = [&](uint32_t i) { return side * (flat[i].x - crease) >= 0.0; };
                return std::ranges::all_of(ones, in) && std::ranges::all_of(others, in);
            };
            const bool oneLayer = on(-1.0) || on(1.0);
            for (const uint32_t a : ones)
                for (const uint32_t b : others) {
                    const Vec2 way = flat[a] - flat[b];
                    if (leftOut[a] != 0 || leftOut[b] != 0 || a == b || (oneLayer && dot(way, way) < 1.5 * 1.5)) return false;
                }
            return true;
        };
        std::vector<Touch> all;
        const auto tryPair = [&](const Touch& touch) {
            if (nearestOf(touch, at).apart < reach) all.push_back(touch);
        };
        for (uint32_t p = 0; p < at.size(); ++p)
            for (const std::array<uint32_t, 3>& f : faces)
                if (apart({p}, {f[0], f[1], f[2]})) tryPair({{p, f[0], f[1], f[2]}, false});
        for (std::size_t s = 0; s < sides.size(); ++s)
            for (std::size_t o = s + 1; o < sides.size(); ++o)
                if (apart({sides[s][0], sides[s][1]}, {sides[o][0], sides[o][1]})) tryPair({{sides[s][0], sides[s][1], sides[o][0], sides[o][1]}, true});
        return all;
    }
};

std::vector<Touch> sorted(std::vector<Touch> touches)
{
    std::ranges::sort(touches, {}, [](const Touch& touch) { return std::tuple(touch.sides, touch.who); });
    return touches;
}

void expectAll(const Crumpled& cloth, double reach, const std::string& which)
{
    const std::vector<Touch> inTurn = cloth.foundInTurn(reach);
    EXPECT((!inTurn.empty()), which + ": some of it is near");
    EXPECT((sorted(cloth.found(reach)) == sorted(inTurn)), which + ": each pair that is near is found, once");
}

// Of `stretches` that work at once, one finds as many as `most` and the others next to nothing.
void find(Finds<uint32_t>& finds, std::size_t stretches, uint32_t most)
{
    std::vector<std::jthread> threads;
    for (std::size_t stretch = 0; stretch < stretches; ++stretch)
        threads.emplace_back([&finds, stretch, most] {
            Finds<uint32_t>::Into found(finds, stretch);
            for (uint32_t n = 0; stretch == 0 && n < most; ++n) found.push_back(n);
            if (stretch != 0) found.push_back(most + static_cast<uint32_t>(stretch));
        });
}

std::vector<uint32_t> allOf(const Finds<uint32_t>& finds)
{
    std::vector<uint32_t> all;
    for (std::size_t run = 0; run < finds.size(); ++run) all.insert(all.end(), finds[run].begin(), finds[run].end());
    std::ranges::sort(all);
    return all;
}

} // namespace

TEST_CASE("what stretches find in the memory they share is all there, once, also where there is more than room for")
{
    constexpr std::size_t stretches = 8;
    for (const uint32_t most : {0U, 1U, 256U, 257U, 5000U, 100000U}) {
        Finds<uint32_t> finds;
        std::vector<uint32_t> expected;
        for (uint32_t n = 0; n < most; ++n) expected.push_back(n);
        for (uint32_t stretch = 1; stretch < stretches; ++stretch) expected.push_back(most + stretch);
        // The first time there is room for 5000 only; the next time there is for all.
        for (int time = 0; time < 2; ++time) {
            finds.ready(stretches, 5000);
            find(finds, stretches, most);
            EXPECT((allOf(finds) == expected), std::to_string(most) + " found by one stretch are kept");
            const Finds<uint32_t> copied = finds;
            EXPECT((allOf(copied) == expected), "and a copy has them too");
        }
        finds.ready(stretches, 5000);
        EXPECT((allOf(finds).empty()), "and made ready again it is empty");
    }
}

TEST_CASE("the search finds just the pairs that trying every pair finds")
{
    const Crumpled cloth(22);
    for (const double reach : {0.1, 0.7, 2.5}) expectAll(cloth, reach, "crumpled cloth");
    expectAll(Crumpled(16), 0.7, "a smaller piece after a larger one");

    Crumpled stretched = cloth;
    for (std::size_t i = 0; i < stretched.at.size(); i += 37) stretched.at[i].y += 15.0;
    expectAll(stretched, 0.7, "cloth with sides many times longer than the rest");

    Crumpled apart = cloth;
    for (std::size_t i = apart.at.size() / 2; i < apart.at.size(); ++i) apart.at[i] = apart.at[i] + Vec3{-4000.0, 2000.0, 9000.0};
    expectAll(apart, 0.7, "cloth that is half here and half far away");

    Crumpled partly = cloth;
    for (std::size_t i = 0; i < partly.at.size(); i += 5) partly.leftOut[i] = 1;
    expectAll(partly, 0.7, "cloth with particles left out");

    expectAll(Crumpled(16, 0.0), 0.7, "cloth pressed into a thin ring");

    Crumpled creased = cloth;
    creased.creaseAt(9.0);
    expectAll(creased, 0.7, "cloth with a crease");
    EXPECT((creased.found(0.7).size() > cloth.found(0.7).size()), "beside its crease more may touch than in cloth without one");
}

// #248
TEST_CASE("the search finds neighbours too where the cloth is folded between them, if it is asked to")
{
    const Crumpled cloth(22);
    constexpr double reach = 0.7;
    Nearby nearby(cloth.faces, cloth.sides, {cloth.flat, cloth.sheet, 1.5, {}, {}, true}, cloth.leftOut);
    const std::span<const Touch> found = nearby.within(cloth.at, reach);

    std::vector<Touch> expected = cloth.foundInTurn(reach);
    const std::size_t others = expected.size();
    const auto tryPair = [&](const Touch& touch) {
        const std::size_t ones = touch.sides ? 2 : 1;
        double nearest = 100.0;
        for (std::size_t k = 0; k < ones; ++k)
            for (std::size_t m = ones; m < 4; ++m) nearest = std::min(nearest, length(cloth.flat[touch.who[k]] - cloth.flat[touch.who[m]]));
        if (nearest == 0.0 || nearest >= 1.5 || nearestOf(touch, cloth.at).apart >= reach) return;
        const auto between = [&](const auto& places) { return length((touch.sides ? places[touch.who[0]] + places[touch.who[1]] : places[touch.who[0]] * 3.0) - places[touch.who[2]] - places[touch.who[3]] - (touch.sides ? decltype(places[0] - places[0]){} : places[touch.who[1]])); };
        if (between(cloth.at) < 0.8 * between(cloth.flat)) expected.push_back(touch);
    };
    for (uint32_t p = 0; p < cloth.at.size(); ++p)
        for (const std::array<uint32_t, 3>& f : cloth.faces) tryPair({{p, f[0], f[1], f[2]}, false});
    for (std::size_t s = 0; s < cloth.sides.size(); ++s)
        for (std::size_t o = s + 1; o < cloth.sides.size(); ++o) tryPair({{cloth.sides[s][0], cloth.sides[s][1], cloth.sides[o][0], cloth.sides[o][1]}, true});
    EXPECT((others > 0 && expected.size() > others), "some of what is near are neighbours, some are not");
    EXPECT((sorted({found.begin(), found.end()}) == sorted(expected)), "each pair is found, once");
    EXPECT((static_cast<std::size_t>(std::ranges::count(found, true, &Touch::neighbours)) == expected.size() - others), "and the neighbours are said to be ones");
}

TEST_CASE("neighbours on either side of a pressed crease are passed by, those on one side of it are not")
{
    const Crumpled cloth(22);
    // A crease along a line of particles across the sheet: every side whose two ends lie on it.
    const double line = cloth.flat[cloth.flat.size() / 2].x;
    std::vector<std::array<uint32_t, 2>> creased;
    for (const std::array<uint32_t, 2>& side : cloth.sides)
        if (std::abs(cloth.flat[side[0]].x - line) < 1e-9 && std::abs(cloth.flat[side[1]].x - line) < 1e-9) creased.push_back(side);
    REQUIRE(creased.size() > 5);
    const auto neighbours = [&](const std::vector<std::array<uint32_t, 2>>& creases) {
        Nearby nearby(cloth.faces, cloth.sides, {cloth.flat, cloth.sheet, 1.5, {}, {}, true, creases}, cloth.leftOut);
        const std::span<const Touch> found = nearby.within(cloth.at, 1.5);
        std::vector<Touch> only{found.begin(), found.end()};
        std::erase_if(only, [](const Touch& touch) { return !touch.neighbours; });
        return sorted(only);
    };
    // Between their middles lies the line.
    const auto across = [&](const Touch& touch) {
        const std::size_t firsts = touch.sides ? 2 : 1;
        double one = 0.0, other = 0.0;
        for (std::size_t k = 0; k < 4; ++k) (k < firsts ? one : other) += (cloth.flat[touch.who[k]].x - line) / static_cast<double>(k < firsts ? firsts : 4 - firsts);
        return one * other <= 0.0;
    };
    const std::vector<Touch> all = neighbours({});
    std::vector<Touch> expected = all;
    std::erase_if(expected, across);
    EXPECT((!expected.empty() && expected.size() < all.size()), "some neighbours lie across the crease, some do not");
    EXPECT((neighbours(creased) == expected), "those across it are passed by, and no others");
}

// #248
TEST_CASE("neighbours across a seam that asks for no fold are found where the cloth is folded, and measured as if it were one piece")
{
    // One piece, and the same cut in two along a line of its particles. The second half is cut turned and from the cloth's other face.
    const Crumpled whole(22);
    constexpr double line = 10.0;
    Crumpled cut = whole;
    std::vector<uint32_t> was(whole.at.size()), beyond(whole.at.size());
    for (uint32_t i = 0; i < was.size(); ++i) was[i] = beyond[i] = i;
    for (uint32_t i = 0; i < whole.at.size(); ++i) {
        if (whole.flat[i].x < line) continue;
        if (whole.flat[i].x == line) beyond[i] = static_cast<uint32_t>(was.size()), was.push_back(i), cut.at.push_back(whole.at[i]), cut.flat.push_back({}), cut.sheet.push_back(1), cut.leftOut.push_back(0);
        cut.sheet[beyond[i]] = 1;
        cut.flat[beyond[i]] = {40.0 + whole.flat[i].y * 0.6 + whole.flat[i].x * 0.8, 7.0 - whole.flat[i].y * 0.8 + whole.flat[i].x * 0.6};
    }
    for (std::array<uint32_t, 3>& face : cut.faces)
        if (std::ranges::any_of(face, [&](uint32_t i) { return whole.flat[i].x > line; }))
            for (uint32_t& i : face) i = beyond[i];
    for (std::array<uint32_t, 2>& side : cut.sides)
        if (std::ranges::any_of(side, [&](uint32_t i) { return whole.flat[i].x > line; }))
            for (uint32_t& i : side) i = beyond[i];
    std::vector<uint32_t> sewnFirst{0}, sewnTo;
    for (uint32_t i = 0; i < cut.at.size(); ++i) {
        if (whole.flat[was[i]].x == line) sewnTo.push_back(i == was[i] ? beyond[i] : was[i]);
        sewnFirst.push_back(static_cast<uint32_t>(sewnTo.size()));
    }
    const auto atLine = [&](uint32_t i) { return whole.flat[i].x == line; };
    std::vector<SewnSides> seams;
    for (const std::array<uint32_t, 2>& side : whole.sides) {
        if (!atLine(side[0]) || !atLine(side[1])) continue;
        SewnSides seam{.ends = side, .otherEnds = {beyond[side[0]], beyond[side[1]]}};
        cut.sides.push_back(seam.otherEnds);
        for (const std::array<uint32_t, 3>& face : whole.faces) {
            if (!std::ranges::contains(face, side[0]) || !std::ranges::contains(face, side[1])) continue;
            const uint32_t far = *std::ranges::find_if_not(face, atLine);
            (whole.flat[far].x < line ? seam.far : seam.otherFar) = far;
        }
        seams.push_back(seam);
    }
    REQUIRE(seams.size() == 21);
    constexpr double reach = 0.7;
    const auto across = [&](std::span<const SewnSides> known) {
        Nearby nearby(cut.faces, cut.sides, {.flat = cut.flat, .sheet = cut.sheet, .neighbours = 1.5, .sewnFirst = sewnFirst, .sewnTo = sewnTo, .foldedNeighbours = true, .seams = known}, cut.leftOut);
        std::vector<Vec3> flat;
        for (const Vec2 at : cut.flat) flat.push_back({at.x, at.y, 0.0});
        std::vector<Vec3> inOnePiece;
        for (const uint32_t i : was) inOnePiece.push_back({whole.flat[i].x, whole.flat[i].y, 0.0});
        std::size_t found = 0;
        double wrong = 0.0;
        for (const Touch& touch : nearby.within(cut.at, reach)) {
            if (touch.seam == Touch::noSeam) continue;
            ++found;
            const Touch laid{.who = {0, 1, 2, 3}, .sides = touch.sides};
            wrong = std::max(wrong, std::abs(nearestOf(laid, nearby.laidFlat(touch, flat)).apart - nearestOf(touch, inOnePiece).apart));
        }
        return std::pair(found, wrong);
    };
    const auto [found, wrong] = across(seams);
    EXPECT((found > 4), "where it is folded at the seam, neighbours on either side of it are found");
    EXPECT((wrong < 1e-9), "and are as far apart, laid flat, as in the cloth of one piece");
    EXPECT((across({}).first == 0), "across a seam that is not said to go on so they are passed by");
}

TEST_CASE("the search passes by a pair that is frozen on both sides, and no other")
{
    const Crumpled cloth(22);
    std::vector<char> frozen(cloth.at.size(), 0);
    std::fill_n(frozen.begin(), frozen.size() / 2, char{1});
    Nearby nearby(cloth.faces, cloth.sides, {cloth.flat, cloth.sheet, 1.5, {}, {}, {}}, cloth.leftOut, frozen);
    const std::span<const Touch> found = nearby.within(cloth.at, 1.5);
    const std::vector<Touch> all = cloth.foundInTurn(1.5);
    std::vector<Touch> expected = all;
    std::erase_if(expected, [&](const Touch& touch) { return std::ranges::all_of(touch.who, [&](uint32_t i) { return frozen[i] != 0; }); });
    EXPECT((!expected.empty() && expected.size() < all.size()), "some pairs are frozen on both sides, some are not");
    EXPECT((sorted({found.begin(), found.end()}) == sorted(expected)), "those that are, and no others");
}

TEST_CASE("the search lists what it finds in the same order each time")
{
    const Crumpled cloth(22);
    const std::vector<Touch> first = cloth.found(0.7);
    static_cast<void>(Crumpled(16).found(2.5));
    EXPECT((cloth.found(0.7) == first), "another search between does not change it");
    for (const Touch& touch : first) {
        const bool right = touch.sides ? cloth.sides[touch.which[0]] == std::array{touch.who[0], touch.who[1]} && cloth.sides[touch.which[1]] == std::array{touch.who[2], touch.who[3]}
                                       : touch.which[0] == touch.who[0] && cloth.faces[touch.which[1]] == std::array{touch.who[1], touch.who[2], touch.who[3]};
        REQUIRE(right);
    }
}

TEST_CASE("a search that lists only what is close tells of the rest when asked")
{
    constexpr double reach = 1.6, close = 0.9, near = 0.6, piercing = 0.3;
    const Crumpled cloth(22);
    std::vector<char> frozen(cloth.at.size(), 0);
    std::fill_n(frozen.begin(), frozen.size() / 4, char{1});
    const InPattern pattern{cloth.flat, cloth.sheet, 1.5, {}, {}, {}};
    Nearby whole(cloth.faces, cloth.sides, pattern, cloth.leftOut, frozen), some(cloth.faces, cloth.sides, pattern, cloth.leftOut, frozen);
    const std::span<const Touch> all = whole.within(cloth.at, reach);
    some.enclose(cloth.at);
    some.find(cloth.at, reach, close, piercing);
    some.putInOrder();

    std::vector<Touch> expected;
    std::ranges::copy_if(all, std::back_inserter(expected), [&](const Touch& touch) { return touch.apart < close; });
    EXPECT((!expected.empty() && expected.size() < all.size() / 2), "most of what the search reaches is not close");
    EXPECT((std::ranges::equal(some.all(), expected)), "what is close is listed, in the same order");

    // Most of it moves a little, some of it far.
    std::mt19937 random(3);
    const auto part = [&] { return static_cast<double>(random() % 10000) / 10000.0; };
    std::vector<double> moved(cloth.at.size());
    std::vector<Vec3> now = cloth.at;
    for (std::size_t i = 0; i < moved.size(); ++i) {
        moved[i] = (i % 9 == 0 ? 1.5 : 0.15) * part();
        now[i] = now[i] + normalized(Vec3{part() - 0.5, part() - 0.5, part() - 0.5}) * moved[i];
    }
    expected.clear();
    std::ranges::copy_if(all, std::back_inserter(expected), [&](const Touch& touch) {
        const auto most = [&](std::size_t from, std::size_t to) { return *std::max_element(touch.who.begin() + static_cast<std::ptrdiff_t>(from), touch.who.begin() + static_cast<std::ptrdiff_t>(to), [&](uint32_t a, uint32_t b) { return moved[a] < moved[b]; }); };
        const std::size_t first = touch.sides ? 2 : 1;
        return touch.apart >= close && touch.apart - moved[most(0, first)] - moved[most(first, 4)] < near;
    });
    EXPECT((!expected.empty()), "some of the rest may have come near");
    EXPECT((std::ranges::equal(some.farPairs(cloth.at, moved, std::vector<double>(moved.size(), 0.0), near), expected)), "and is found, in the same order");

    std::vector<double> nearest(cloth.at.size(), std::numeric_limits<double>::infinity());
    for (const Touch& touch : all)
        for (const uint32_t i : touch.who) nearest[i] = std::min(nearest[i], touch.apart);
    for (uint32_t i = 0; i < cloth.at.size(); ++i) REQUIRE((some.nearestTo(i, cloth.at) == nearest[i]));

    const auto goesThrough = [&](uint32_t side, uint32_t face) {
        const Vec3 a = now[cloth.sides[side][0]], b = now[cloth.sides[side][1]], p = now[cloth.faces[face][0]], q = now[cloth.faces[face][1]], r = now[cloth.faces[face][2]];
        const auto turn = [](Vec3 one, Vec3 two, Vec3 three, Vec3 from) { return dot(cross(two - one, three - one), from - one) > 0.0; };
        const bool round = turn(a, b, p, q);
        return turn(p, q, r, a) != turn(p, q, r, b) && turn(a, b, q, r) == round && turn(a, b, r, p) == round;
    };
    std::set<std::pair<uint32_t, uint32_t>> may;
    for (const Finds<Nearby::Pierce>* finds : {&some.mayPierce(), &some.movedMayPierce(moved, piercing / 2.0)})
        for (std::size_t run = 0; run < finds->size(); ++run)
            for (const auto& [side, face] : (*finds)[run]) may.emplace(side, face);
    std::set<std::pair<uint32_t, uint32_t>> pairs;
    for (const Touch& touch : all)
        if (touch.sides) pairs.emplace(touch.which[0], touch.which[1]);
    std::size_t through = 0;
    for (uint32_t side = 0; side < cloth.sides.size(); ++side)
        for (uint32_t face = 0; face < cloth.faces.size(); ++face) {
            const auto isPair = [&](uint32_t other) { return pairs.contains({std::min(side, other), std::max(side, other)}); };
            bool any = false;
            for (const uint32_t other : some.sidesOf(face)) {
                REQUIRE((some.isPair(cloth.at, side, other) == isPair(other)));
                any = any || isPair(other);
            }
            if (!any || !goesThrough(side, face)) continue;
            ++through;
            REQUIRE(may.contains({side, face}));
        }
    EXPECT((through > 0), "cloth goes through cloth after it moved, and each place is among those that may");
}

TEST_CASE("a search that lists only what is close still lists every folded neighbour")
{
    constexpr double reach = 1.6, close = 0.4;
    const Crumpled cloth(22);
    const InPattern pattern{cloth.flat, cloth.sheet, 1.5, {}, {}, true};
    Nearby whole(cloth.faces, cloth.sides, pattern, cloth.leftOut), some(cloth.faces, cloth.sides, pattern, cloth.leftOut);
    const std::span<const Touch> all = whole.within(cloth.at, reach);
    some.enclose(cloth.at);
    some.find(cloth.at, reach, close, 0.3);
    some.putInOrder();
    std::vector<Touch> expected;
    std::ranges::copy_if(all, std::back_inserter(expected), [&](const Touch& touch) { return touch.neighbours || touch.apart < close; });
    EXPECT((std::ranges::any_of(expected, [&](const Touch& touch) { return touch.neighbours && touch.apart >= close; })), "some folded neighbours are further apart than what is close");
    EXPECT((expected.size() < all.size()), "some of the rest is not listed");
    EXPECT((std::ranges::equal(some.all(), expected)), "the neighbours are listed all the same, in the same order");
}

TEST_CASE("what is sewn together passes by each other's neighbours")
{
    const Crumpled cloth(22);
    // The first particle sewn to one a turn of the roll further on, where the cloth lies on it.
    constexpr uint32_t further = 13;
    std::vector<uint32_t> sewnFirst(cloth.at.size() + 1, 2), sewnTo{further, 0};
    sewnFirst.front() = 0;
    std::fill_n(sewnFirst.begin() + 1, further, 1U);
    Nearby nearby(cloth.faces, cloth.sides, {cloth.flat, cloth.sheet, 1.5, sewnFirst, sewnTo, {}}, cloth.leftOut);
    const std::span<const Touch> found = nearby.within(cloth.at, 1.5);
    const auto nextTo = [&](uint32_t i, uint32_t to) { return dot(cloth.flat[i] - cloth.flat[to], cloth.flat[i] - cloth.flat[to]) < 1.5 * 1.5; };
    std::vector<Touch> expected = cloth.foundInTurn(1.5);
    std::erase_if(expected, [&](const Touch& touch) {
        const std::size_t firsts = touch.sides ? 2 : 1;
        for (std::size_t a = 0; a < firsts; ++a)
            for (std::size_t b = firsts; b < 4; ++b)
                for (const auto& [one, other] : {std::pair{0U, further}, std::pair{further, 0U}})
                    if ((touch.who[a] == one && nextTo(touch.who[b], other)) || (touch.who[b] == one && nextTo(touch.who[a], other))) return true;
        return false;
    });
    EXPECT((expected.size() < cloth.foundInTurn(1.5).size()), "some pairs are passed by for the stitch");
    EXPECT((sorted({found.begin(), found.end()}) == sorted(expected)), "those, and no others");
}

TEST_CASE("a place that is no number stops neither the search nor what is near elsewhere")
{
    Crumpled cloth(16);
    cloth.at[5].x = std::numeric_limits<double>::quiet_NaN();
    cloth.at[77].z = std::numeric_limits<double>::infinity();
    Crumpled without(16);
    without.leftOut[5] = without.leftOut[77] = 1;
    std::vector<Touch> found = cloth.found(0.7);
    std::erase_if(found, [](const Touch& touch) { return std::ranges::any_of(touch.who, [](uint32_t i) { return i == 5 || i == 77; }); });
    EXPECT((!found.empty() && sorted(found) == sorted(without.found(0.7))), "the rest is found as if the two were left out");
}
