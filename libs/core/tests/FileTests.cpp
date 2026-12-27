#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <numbers>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Damaged.h"
#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/File.h"
#include "twintailor/core/Text.h"

using namespace twintailor;

TEST_CASE("documents round-trip through text") {
    Document doc;
    Param waist = doc.add(Parameter{.name = "waist \"low\"", .value = 80});
    Param ease = doc.add(Parameter{.name = "ease", .value = max(waist / 20, 2) - abs(-waist) * 0});
    PanelId half = doc.add(Panel{.name = "half", .at = {12.5, -3}, .angle = 30});
    OpRef<Rect> rect = doc.add(half, Rect{.width = waist / 4 + ease, .height = 60_cm});
    OpRef<Bezier> curve = doc.add(half, Bezier{.edge = rect.top(), .startHandle = {5, -7.5}, .endHandle = {-5, 3}});
    doc.add(half, AdjustPoint{.corner = rect.bottomRight(), .dx = 4_cm, .dy = 0_cm});
    const OpRef<AddPoint> point = doc.add(half, AddPoint{.at = {rect.bottom(), waist / 200}});
    const OpRef<Dart> dart = doc.add(half, Dart{.at = {rect.right(), waist / 8},
                                                .measured = AddPoint::Measured::FromEnd,
                                                .width = 1.5_cm,
                                                .height = ease,
                                                .legs = Dart::Legs::Convex,
                                                .bow = 0.4_cm});
    const OpRef<Dart> inside = doc.add(half, Dart{.at = {rect.left(), 0.5},
                                                  .measured = AddPoint::Measured::Share,
                                                  .width = 2_cm,
                                                  .height = 14_cm,
                                                  .depth = 2_cm,
                                                  .fromEdge = ease * 3,
                                                  .tail = -2_cm,
                                                  .lean = 12.0});
    OpRef<LineBetween> line = lineOnEdges(doc, half, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.25});
    OpRef<Cut> cut = doc.add(half, Cut{.along = line.line(), .keep = Cut::Side::Right});
    OpRef<Mirror> fold = doc.add(half, Mirror{.across = cut.farPart(rect.left())});
    const OpRef<Scale> scale = doc.add(half, Scale{.x = waist / 80, .y = 0.9});
    doc.setEnabled(curve, false);
    doc.setParticleDistance(half, 1.5);
    doc.arrange(
        half,
        Arrangement{.placed = true, .at = {1, 100, 25.5}, .turn = 90, .tilt = -5, .roll = 180, .wrap = 60, .anchor = Vec2{7.5, 58.25}});
    PanelId rest = doc.add(Panel{.name = "rest", .construction = true});
    doc.add(rest, Offcut{.of = cut});
    PanelId twin = doc.add(Panel{.name = "twin"});
    const OpRef<Instance> twinOf = doc.add(twin, Instance{.source = half, .mirrored = true, .exact = true});
    PanelId ring = doc.add(Panel{.name = "ring"});
    OpRef<RingSector> sector = doc.add(ring, RingSector{.innerLength = waist, .sweep = 180_deg, .depth = 50_cm});
    doc.add(Seam{.a = {SeamStretch::whole({half, fold.image(rect.top())})}, .b = {SeamStretch::whole({ring, sector.inner()})}});

    const std::string text = toText(doc);
    std::variant<SavedScene, FileError> read = fromText(text);
    EXPECT((std::holds_alternative<SavedScene>(read)), "the text reads back");
    if (!std::holds_alternative<SavedScene>(read)) {
        return;
    }
    Document& again = std::get<SavedScene>(read).document;
    EXPECT((toText(again) == text), "and writes the same text again");
    const Result before = evaluate(doc), after = evaluate(again);
    EXPECT((before.errors.size() == after.errors.size() && before.seams.size() == after.seams.size()), "same problems, same seams");
    EXPECT_NEAR((after[half].length(rect.bottom())), (before[half].length(rect.bottom())), "same shapes");
    EXPECT((again.get(point).at.edge == rect.bottom() && toText(again).find("AddPoint") != std::string::npos), "an added point survives");
    EXPECT((again.get(dart).measured == AddPoint::Measured::FromEnd && again.get(dart).legs == Dart::Legs::Convex &&
            asNumber(again.get(dart).bow) == 0.4 && !asNumber(again.get(dart).height) && text.find(" Dart ") != std::string::npos),
           "a dart survives: where it is measured from, its kind of legs, its numbers and its formulas");
    EXPECT((!asNumber(again.get(inside).fromEdge) && asNumber(again.get(inside).tail) == -2.0 && asNumber(again.get(inside).lean) == 12.0),
           "a dart inside the panel too: how far in from its edge, its tail and its lean");
    EXPECT((asNumber(again.get(scale).y) == 0.9 && !asNumber(again.get(scale).x) && toText(again).find(" Scale ") != std::string::npos),
           "a scale survives, its formula too");
    EXPECT((again.get(twinOf).mirrored && again.get(twinOf).exact), "an instance is still mirrored, and still an exact copy");
    EXPECT((again.get(waist).name == "waist \"low\"" && again.get(half).angle == 30.0 && !again.enabled(curve)),
           "names, placement and switched-off steps survive");
    EXPECT((again.get(half).particleDistance == 1.5 && !again.get(rest).particleDistance),
           "a panel's own particle distance survives, and none stays none");
    EXPECT((again.get(half).arrangement == doc.get(half).arrangement && !again.get(rest).arrangement.placed),
           "arrangement in space survives, with its anchor");
    {
        // An arrangement may say no anchor.
        std::string unanchored = text;
        const std::size_t at = unanchored.find(" 7.5 58.25\n");
        REQUIRE(at != std::string::npos);
        unanchored.erase(at, std::string(" 7.5 58.25").size());
        const std::variant<SavedScene, FileError> readBack = fromText(unanchored);
        REQUIRE(std::holds_alternative<SavedScene>(readBack));
        const Arrangement placed = std::get<SavedScene>(readBack).document.get(half).arrangement;
        EXPECT((placed.placed && placed.wrap == 60.0 && !placed.anchor), "it reads, anchored in the middle");
    }
    // New things made after reading do not collide with what was read.
    const PanelId added = again.add(Panel{.name = "new"});
    EXPECT((!doc.contains(added)), "ids continue after the highest one read");

    const auto bad = [](const char* file) { return std::holds_alternative<FileError>(fromText(file)); };
    EXPECT((bad("")), "an empty file is refused");
    EXPECT((bad("hello")), "so is another kind of file");
    EXPECT((bad("clothcad 1\n")), "and one of the name the program had before");
    EXPECT((bad("twintailor 6\n")), "and a newer version");
    std::variant<SavedScene, FileError> broken = fromText("twintailor 1\npanel 1 \"a\" 0 0 0 0\nop 2 Rect 1 2 n 5 oops 0 0\n");
    EXPECT((std::holds_alternative<FileError>(broken) && std::get<FileError>(broken).line == 3), "a bad line is reported by number");
    EXPECT((bad("twintailor 1\npanel 1 \"a\" 0 0 0 0\npanel 1 \"b\" 0 0 0 0\n")), "an id used twice is refused");
}

// #340
TEST_CASE("a layer's own name is saved and read back; a layer with none says nothing of it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = rect.top(), .bulge = 1_cm});
    doc.rename(OpId(curve), "neck \"low\" curve");
    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    EXPECT((again.name(curve) == "neck \"low\" curve"), "the name reads back, quotes and all");
    EXPECT((again.name(rect).empty()), "a layer with no name has none");
}

TEST_CASE("the avatar is saved in the file: one file holds the whole scene") {
    Document doc;
    doc.add(doc.add(Panel{.name = "band"}), Rect{.width = 30_cm, .height = 4_cm});
    EXPECT((!doc.avatar() && toText(doc).find("avatar") == std::string::npos), "a document without one says nothing of it");

    // A tetrahedron, with numbers that need all their digits.
    const Avatar made{.name = "my \"own\" body.obj",
                      .surface = {.points = {{-6.312365, 0.0, 1.0 / 3.0}, {10, 0, 0}, {0, 158.25, 0}, {0, 0, -1e-7}},
                                  .triangles = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}}}};
    doc.setAvatar(std::make_shared<const Avatar>(made));
    const Document copy = doc;
    EXPECT((copy.avatar() == doc.avatar()), "a copy of the document shares it: no triangle is copied");

    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    REQUIRE(again.avatar());
    EXPECT((*again.avatar() == made), "the same name, points and triangles, to the last digit");
    EXPECT((toText(again) == text), "and it writes the same text again");

    Document without = doc;
    without.setAvatar(nullptr);
    const std::variant<SavedScene, FileError> none = fromText(toText(without));
    EXPECT((std::holds_alternative<SavedScene>(none) && !std::get<SavedScene>(none).document.avatar()),
           "a file without an avatar opens with none");

    const std::string start = "twintailor 1\n";
    const auto problem = [&](const std::string& lines) {
        const std::variant<SavedScene, FileError> broken = fromText(start + lines);
        return std::holds_alternative<FileError>(broken) ? std::get<FileError>(broken) : FileError{};
    };
    const std::string three = "avatar \"a\" 3 1\nv 0 0 0\nv 1 0 0\nv 0 1 0\n";
    EXPECT((std::holds_alternative<SavedScene>(fromText(start + three + "t 0 1 2\n"))), "a whole one reads");
    EXPECT((problem(three).line == 2 && problem(three).message.find("cut short") != std::string::npos), "one that is cut short is refused");
    EXPECT((problem(three + "t 0 1 3\n").line == 6), "so is a triangle naming a point that is not there");
    EXPECT((problem(three + "t 0 1 -1\n").line == 6), "or one before the first");
    EXPECT((problem(three + "v 2 2 2\n").line == 6), "a point too many");
    EXPECT((problem(three + "t 0 1 2\nt 2 1 0\n").line == 7), "and a triangle too many");
    EXPECT((problem("v 0 0 0\n").line == 2), "a point with no avatar before it");
    EXPECT((problem("avatar \"a\" 1 0\nv 0 inf 0\n").line == 3), "a point that is not a number");
    EXPECT((problem("avatar \"a\" 999999999999 0\n").line == 2), "an absurd count is refused before anything is made for it");
    EXPECT((problem("avatar \"a\" 0 0\navatar \"b\" 0 0\n").line == 3), "there is only one avatar");
}

TEST_CASE("how the avatar's file was read is saved with it; one read as it is says nothing of it") {
    Document doc;
    Avatar made{.name = "me.obj", .surface = {.points = {{0, 0, 0}, {10, 0, 0}, {0, 170, 0}}, .triangles = {{0, 1, 2}}}};
    doc.setAvatar(std::make_shared<const Avatar>(made));
    EXPECT((toText(doc).find("import") == std::string::npos), "no line for the plain one");

    made.readAs = {.unit = 100.0, .rescale = 170.0 / 100.4, .up = Axis::Z, .facing = Axis::MinusY, .moved = {-0.03, 85.0 / 3.0, 1e-7}};
    doc.setAvatar(std::make_shared<const Avatar>(made));
    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    REQUIRE(std::get<SavedScene>(read).document.avatar());
    EXPECT((*std::get<SavedScene>(read).document.avatar() == made), "the unit, the scale, the axes and the shift, to the last digit");
    EXPECT((toText(std::get<SavedScene>(read).document) == text), "and it writes the same text again");

    const std::string start = "twintailor 1\n";
    const std::string avatar = "avatar \"a\" 3 1\n";
    const std::string rest = "v 0 0 0\nv 1 0 0\nv 0 1 0\nt 0 1 2\n";
    // As written, and so as every later version has to read it.
    const std::variant<SavedScene, FileError> kept = fromText(start + avatar + "import 100 1.7 -z x 1.5 -2 0\n" + rest);
    REQUIRE((std::holds_alternative<SavedScene>(kept) && std::get<SavedScene>(kept).document.avatar()));
    EXPECT((std::get<SavedScene>(kept).document.avatar()->readAs ==
            AvatarImport{.unit = 100.0, .rescale = 1.7, .up = Axis::MinusZ, .facing = Axis::X, .moved = {1.5, -2.0, 0.0}}),
           "each word where it is");
    for (const char* axis : {"x", "y", "z", "-x", "-y", "-z"}) {
        const char* across = std::string(axis).ends_with('x') ? "y" : "x";
        EXPECT((std::holds_alternative<SavedScene>(fromText(start + avatar + "import 1 1 " + axis + " " + across + " 0 0 0\n" + rest))),
               axis);
    }

    const auto problem = [&](const std::string& line) {
        const std::variant<SavedScene, FileError> broken = fromText(start + avatar + line + "\n" + rest);
        return std::holds_alternative<FileError>(broken) ? std::get<FileError>(broken) : FileError{};
    };
    EXPECT((problem("import 0 1 y z 0 0 0").line == 3), "a unit of nothing");
    EXPECT((problem("import -1 1 y z 0 0 0").line == 3), "or less");
    EXPECT((problem("import 1 0 y z 0 0 0").line == 3), "a scale of nothing");
    EXPECT((problem("import 1 -2 y z 0 0 0").line == 3), "or less");
    EXPECT((problem("import inf 1 y z 0 0 0").line == 3), "or no number");
    EXPECT((problem("import 1 nan y z 0 0 0").line == 3), "at all");
    EXPECT((problem("import 1 1 w z 0 0 0").line == 3 && problem("import 1 1 w z 0 0 0").message.find("not an axis") != std::string::npos),
           "an unknown axis");
    EXPECT((problem("import 1 1 y up 0 0 0").line == 3), "either of them");
    EXPECT((problem("import 1 1 y y 0 0 0").line == 3), "facing the way up");
    EXPECT((problem("import 1 1 -z z 0 0 0").line == 3), "or the way down");
    EXPECT((problem("import 1 1 y z 0 inf 0").line == 3), "a shift that is no number");
    EXPECT((problem("import 1 1 y z 0 0").line == 3), "a number too few");
    EXPECT((problem("import 1 1 y z 0 0 0 0").line == 3), "or too many");
    EXPECT((problem("import 1 1 y z 0 0 0\nimport 1 1 y z 0 0 0").line == 4), "there is only one");
    const std::variant<SavedScene, FileError> alone = fromText(start + "import 1 1 y z 0 0 0\n");
    EXPECT((std::holds_alternative<FileError>(alone) && std::get<FileError>(alone).line == 2), "and it comes after its avatar");
}

TEST_CASE("how the scene was left is saved beside the pattern") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"}), back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> a = doc.add(front, Rect{.width = 30_cm, .height = 40_cm}), b = doc.add(back, Rect{.width = 30_cm, .height = 40_cm});
    const SeamId seam = doc.add(Seam::between({front, a.right()}, {back, b.left()}));
    const MeasurementId waist = doc.add(Measurement{.name = "waist", .spots = {SurfaceSpot{4, 0.25, 0.5}}, .length = 68.0});
    const SceneState left{.inactive = {back},
                          .frozen = {front},
                          .hidden = {front, back},
                          .hiddenSeams = {seam},
                          .hiddenMeasurements = {waist},
                          .bodyHidden = true,
                          .bodySeeThrough = true,
                          .drape = SavedDrape{.time = 2.0 / 3.0,
                                              .sewing = true,
                                              .panels = {{.panel = back,
                                                          .anchor = {15, 1.0 / 3.0},
                                                          .flat = {{0, 0}, {30, 0}, {0, 40}},
                                                          .at = {{-1.0 / 7.0, 100, 2}, {29, 99.5, 2}, {0, 140, -1e-9}},
                                                          .triangles = {{0, 1, 2}}},
                                                         {.panel = front, .anchor = {}, .flat = {}, .at = {}, .triangles = {}}}}};
    const std::string text = toText(doc, left);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const SavedScene& again = std::get<SavedScene>(read);
    EXPECT((again.state == left), "all of it, every number to the last digit");
    EXPECT((toText(again.document, again.state) == text), "and written the same again");
    SceneState moving = left;
    moving.drape->panels[0].speed = {{1.0 / 3.0, 0, -981}, {}, {0, 1e-9, 2}};
    moving.drape->panels[0].searchedAt = {{.at = {1.0 / 3.0, 0, 1}, .further = 1.0 / 9.0}, {}, {.at = {0, 1e-9, 2}}};
    moving.drape->eagerness = 1.0 / 7.0;
    moving.drape->pushedOut = {.between = 1.0 / 3.0, .fewest = {PushedOut::notYet, 4}, .inVain = {0, 7}, .leftSome = 9};
    moving.drape->panels[0].eagernessOfParts = 1.0 / 9.0;
    moving.drape->panels[0].stopped = {{.particle = 2, .asked = {1.0 / 3.0, 0, -1e-9}}};
    moving.drape->panels[0].goesWith = front;
    moving.drape->panels[0].skinFoundAt = {{1.23, 0, -4.5}, {}, {0, 1.0 / 3.0, 2}};
    moving.drape->panels[0].leastOfParts = 100.0 / 3.0;
    moving.drape->lookedForParts = {66, 639, 10};
    moving.drape->searchedWithin = 1.3;
    const std::variant<SavedScene, FileError> movingRead = fromText(toText(doc, moving));
    EXPECT((std::holds_alternative<SavedScene>(movingRead) && std::get<SavedScene>(movingRead).state == moving),
           "how fast the cloth goes, how hard it is still pushed out and where near cloth was searched for, too");
    const std::variant<SavedScene, FileError> plain = fromText(toText(doc));
    EXPECT((std::holds_alternative<SavedScene>(plain) && std::get<SavedScene>(plain).state == SceneState{}),
           "a file that says nothing of it has none");

    const std::string start = "twintailor 1\npanel 1 \"a\" 0 0 0 0\n";
    const auto problem = [&](const std::string& lines) {
        const std::variant<SavedScene, FileError> broken = fromText(start + lines);
        return std::holds_alternative<FileError>(broken) ? std::get<FileError>(broken) : FileError{};
    };
    const std::string cloth = "drape 1 0 1\ncloth 1 0 0 3 1\nd 0 0 0 0 0\nd 1 0 1 0 0\nd 0 1 0 1 0\n";
    EXPECT((std::holds_alternative<SavedScene>(fromText(start + cloth + "f 0 1 2\n"))), "a whole drape reads");
    EXPECT((std::holds_alternative<SavedScene>(fromText(start + cloth + "f 0 1 2\ns 0 0 1\ns 0 0 1\ns 0 0 1\n"))),
           "and one with a speed for each particle");
    EXPECT((problem(cloth + "f 0 1 2\ns 0 0 1\n").line == 3), "with too few it is refused,");
    EXPECT((problem(cloth + "f 0 1 2\ns 0 0 1\ns 0 0 1\ns 0 0 1\ns 0 0 1\n").line == 12), "and with too many");
    EXPECT((std::holds_alternative<SavedScene>(fromText(start + "drape 1 0 1 searched 1.3\n" + cloth.substr(cloth.find("cloth")) +
                                                        "f 0 1 2\nn 0 0 1\nn 0 0 1\nn 0 0 1\n"))),
           "so does one with where near cloth was searched for,");
    EXPECT((problem(cloth + "f 0 1 2\nn 0 0 1\n").line == 3 && problem("drape 1 0 0 searched 0\n").line == 3),
           "but not for a part of it, or within nothing");
    EXPECT((problem(cloth + "f 0 1 2\nr 3 0 0 1\n").line == 9), "nor with a particle stopped that is not there");
    EXPECT((problem(cloth + "f 0 1 2\nk 0 0 1\n").line == 3 && problem(cloth + "f 0 1 2\nk 0 0 1\nk 0 0 1\nk 0 0 1\nk 0 0 1\n").line == 12),
           "or with the skin looked for under a part of it, or under more than it");
    EXPECT((problem("drape 1 0 0 eager 2\n").line == 3 && problem("drape 1 0 0 eager\n").line == 3 &&
            problem("drape 1 0 0 slow 1\n").line == 3),
           "or pushed out harder than can be, or in a way not known");
    EXPECT((problem("drape 1 0 0 pushed 2 0 0 0 0 0\n").line == 3 && problem("drape 1 0 0 pushed 1 0 0 -1 0 0\n").line == 3 &&
            problem("drape 1 0 0 pushed 1 0 0\n").line == 3),
           "nor one panel out of another, or so many times as cannot be");
    EXPECT((problem("drape 1 0 1\ncloth 1 0 0 0 0 eager 2\n").line == 4), "nor can a part of a panel's cloth be");
    EXPECT((problem("drape 1 0 1\ncloth 1 0 0 0 0 least -1\n").line == 4 && problem("drape 1 0 0 parts 1 -1 0\n").line == 3 &&
            problem("drape 1 0 0 parts 1\n").line == 3),
           "or be less than nothing, or have been looked for so many times");
    EXPECT((problem(cloth).line == 3 && problem(cloth).message.find("cut short") != std::string::npos), "one cut short is refused");
    EXPECT((problem("drape 1 0 2\ncloth 1 0 0 0 0\n").line == 3), "so is a panel's cloth missing");
    EXPECT((problem("drape 1 0 2\ncloth 1 0 0 1 0\ncloth 1 0 0 0 0\n").line == 5), "or a particle, before the next panel's");
    EXPECT((problem(cloth + "f 0 1 3\n").line == 8), "a triangle naming a particle that is not there");
    EXPECT((problem(cloth + "d 0 0 0 0 0\n").line == 8), "a particle too many");
    EXPECT((problem("drape 1 0 1\ncloth 1 0 0 1 0\nd 0 0 nan 0 0\n").line == 5), "a place that is not a number");
    EXPECT((problem("cloth 1 0 0 0 0\n").line == 3), "cloth with no drape before it");
    EXPECT((problem("d 0 0 0 0 0\n").line == 3 && problem("f 0 0 0\n").line == 3), "or particles and triangles with no cloth");
    EXPECT((problem("frozen 9\n").line == 3 && problem("still 9\n").line == 3 && problem("hidden 9\n").line == 3 &&
            problem("hiddenseam 9\n").line == 3 && problem("hiddenmeasure 9\n").line == 3),
           "a panel, a seam or a measurement that is not in the file");
    EXPECT((problem("body upsidedown\n").line == 3), "a way of showing the body that is not known");
}

TEST_CASE("a number that is no number is refused wherever it stands, with its line") {
    struct Place {
        const char* what;
        std::string lines;  // "?" stands where the number goes, on the last line
    };
    const std::string panel = "panel 1 \"a\" 0 0 0 0\n";
    std::vector<Place> places = {
        {"a panel's x", "panel 1 \"a\" 0 ? 0 0\n"},
        {"its y", "panel 1 \"a\" 0 0 ? 0\n"},
        {"its angle", "panel 1 \"a\" 0 0 0 ?\n"},
        {"its particle distance", "panel 1 \"a\" 0 0 0 0 ?\n"},
        {"a parameter", "parameter 1 \"p\" n ?\n"},
        {"deep in a formula", "parameter 1 \"p\" + n 1 neg n ?\n"},
        {"an operation's value", panel + "op 2 Rect 1 2 n ? n 1 0 0\n"},
    };
    const std::vector<std::string> arrangement = {"x", "y", "z", "turn", "tilt", "roll", "wrap", "anchor x", "anchor y"};
    for (std::size_t bad = 0; bad < arrangement.size(); ++bad) {
        std::string line = panel + "arrange";
        for (std::size_t i = 0; i < arrangement.size(); ++i) {
            line += i == bad ? " ?" : " 1";
        }
        places.push_back({arrangement[bad].c_str(), line + "\n"});
    }
    for (const Place& place : places) {
        const auto with = [&](const char* number) {
            std::string text = "twintailor 1\n" + place.lines;
            text.replace(text.find('?'), 1, number);
            return fromText(text);
        };
        INFO(place.what);
        EXPECT((std::holds_alternative<SavedScene>(with("1.5"))), "a number is read there");
        const std::size_t line = 1 + static_cast<std::size_t>(std::count(place.lines.begin(), place.lines.end(), '\n'));
        for (const char* number : {"nan", "-nan", "inf", "-inf", "infinity", "1e999", "twelve"}) {
            INFO(number);
            const std::variant<SavedScene, FileError> read = with(number);
            REQUIRE(std::holds_alternative<FileError>(read));
            EXPECT((std::get<FileError>(read).line == line && !std::get<FileError>(read).message.empty()), "said with its line");
        }
    }
}

TEST_CASE("a particle distance outside its limits is refused: the window never writes one") {
    const auto read = [](const char* distance) { return fromText(std::string("twintailor 1\npanel 1 \"a\" 0 0 0 0 ") + distance + "\n"); };
    for (const char* distance : {"0.5", "2", "5"}) {
        EXPECT((std::holds_alternative<SavedScene>(read(distance))), distance);
    }
    for (const char* distance : {"0.01", "0.499", "5.001", "500", "0", "-2"}) {
        INFO(distance);
        const std::variant<SavedScene, FileError> refused = read(distance);
        REQUIRE(std::holds_alternative<FileError>(refused));
        const FileError& problem = std::get<FileError>(refused);
        EXPECT((problem.line == 2 && problem.message == "the particle distance must be between 0.5 and 5 cm"), "with the limits");
    }
}

TEST_CASE("a panel's wear order is saved and read back; one next to the body says nothing") {
    Document doc;
    const PanelId shirt = doc.add(Panel{.name = "shirt"});
    const PanelId jacket = doc.add(Panel{.name = "jacket"});
    doc.setWearOrder(jacket, 2);
    const std::string text = toText(doc);
    EXPECT((text.find("worn 2") != std::string::npos && text.find("worn 0") == std::string::npos), "only the jacket's is written");
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    EXPECT((again.get(jacket).wearOrder == 2 && again.get(shirt).wearOrder == 0), "the jacket is worn over, the shirt next to the body");

    const auto opened = [](const char* order) {
        return fromText(std::string("twintailor 1\npanel 1 \"a\" 0 0 0 0\nworn ") + order + "\n");
    };
    for (const char* order : {"-1", "10"}) {
        INFO(order);
        const std::variant<SavedScene, FileError> refused = opened(order);
        REQUIRE(std::holds_alternative<FileError>(refused));
        EXPECT((std::get<FileError>(refused).message == "a panel's wear order must be from 0 to 9"), "one outside its limits is refused");
    }
    const std::variant<SavedScene, FileError> before = fromText("twintailor 1\nworn 1\n");
    EXPECT((std::holds_alternative<FileError>(before) && std::get<FileError>(before).message == "a wear order comes before any panel"),
           "a wear order before any panel is refused");
}

TEST_CASE("a parameter's unit is saved, and a length needs none") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param angle = doc.add(Parameter{.name = "hem_angle", .value = 25_deg, .unit = Unit::Angle});
    const Param fullness = doc.add(Parameter{.name = "fullness", .value = 0.5, .unit = Unit::None});
    const Param share = doc.add(Parameter{.name = "share", .value = 0.3, .unit = Unit::Fraction});
    const std::string text = toText(doc);
    EXPECT((text.find("unit length") == std::string::npos && text.find("unit angle") != std::string::npos),
           "only a unit that is not a length is written");
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    EXPECT((again.get(waist).unit == Unit::Length && again.get(angle).unit == Unit::Angle && again.get(fullness).unit == Unit::None &&
            again.get(share).unit == Unit::Fraction),
           "every unit reads back, a share too");
    std::string wrong = text;
    wrong.replace(wrong.find("unit angle"), 10, "unit furlong");
    EXPECT((std::holds_alternative<FileError>(fromText(wrong))), "an unknown unit is a problem in words, not a guess");
}

TEST_CASE("a seam of stretches survives saving and opening: several on a side, parts of edges, either way") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 30_cm, .height = 60_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 60_cm, .height = 4_cm});
    const Seam seam{
        .a = {SeamStretch::whole({band, bandRect.bottom()})},
        .b = {{front, {frontRect.top(), 0.2}, {frontRect.left(), 0.5}, true}, SeamStretch::whole({front, frontRect.right()}, false)},
        .on = false};
    const SeamId id = doc.add(seam);
    const std::string text = toText(doc);
    std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    EXPECT((again.get(id) == seam), "the same stretches, places and ways");
    EXPECT((toText(again) == text), "and the same text again");
}

TEST_CASE("a seam of version 2 opens as one whole edge to another") {
    const std::string kept = "twintailor 2\nnext 6\npanel 1 \"a\" 0 0 0 0\nop 2 Rect 1 2 n 20 n 30 0 0\npanel 3 \"b\" 0 40 0 0\n"
                             "op 4 Rect 1 2 n 20 n 30 0 0\nseam 5 1 e 2 1 0 3 e 4 3 0 0\nend\n";
    const PanelEdge a{PanelId{1}, OpRef<Rect>(OpId{2}).right()}, b{PanelId{3}, OpRef<Rect>(OpId{4}).left()};
    const auto seamIn = [](const std::string& text) {
        const std::variant<SavedScene, FileError> read = fromText(text);
        return std::holds_alternative<SavedScene>(read) ? std::get<SavedScene>(read).document.get(SeamId{5}) : Seam{};
    };
    EXPECT((seamIn(kept) == Seam::between(a, b)), "the start of one to the end of the other");
    std::string twisted = kept;
    twisted.replace(twisted.find(" 0 0\nend"), 4, " 0 1");
    EXPECT((seamIn(twisted) == Seam{.a = {SeamStretch::whole(a)}, .b = {SeamStretch::whole(b)}}), "or, twisted, start to start");
}

TEST_CASE("the seams an instance got from its source survive saving and opening") {
    Document doc;
    const PanelId tube = doc.add(Panel{.name = "tube"});
    const OpRef<Rect> rect = doc.add(tube, Rect{.width = 30_cm, .height = 60_cm});
    doc.add(Seam{.a = {SeamStretch::whole({tube, rect.left()})}, .b = {SeamStretch::whole({tube, rect.right()})}});
    const PanelId other = doc.add(Panel{.name = "other"});
    doc.add(other, Instance{.source = tube, .mirrored = true});
    const std::vector<SeamId> added = doc.sewAsSource(other).added;
    REQUIRE(added.size() == 1);

    const std::string text = toText(doc);
    std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    Document& again = std::get<SavedScene>(read).document;
    EXPECT((toText(again) == text), "it writes the same text again");
    REQUIRE(again.contains(added.front()));
    const Seam& copy = again.get(added.front());
    EXPECT((copy == Seam{.a = {SeamStretch::whole({other, rect.left()})}, .b = {SeamStretch::whole({other, rect.right()})}}),
           "the copy is an ordinary seam");
    EXPECT((evaluate(again)[added.front()].sewn() && again.sewAsSource(other).added.empty()), "sewn, and known to be there");
}

TEST_CASE("a measurement's ease survives saving and opening, and one with none writes nothing more") {
    Document doc;
    const MeasurementId calf = doc.add(Measurement{.name = "calf", .length = 36.0, .ease = -3.0, .easeInPercent = true});
    const MeasurementId knee = doc.add(Measurement{.name = "knee", .length = 35.0, .ease = 1.5});
    const MeasurementId bare = doc.add(Measurement{.name = "thigh", .length = 47.0});
    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    EXPECT((toText(again) == text), "it writes the same text again");
    EXPECT((again.get(calf).ease == -3.0 && again.get(calf).easeInPercent && again.get(knee).ease == 1.5 &&
            !again.get(knee).easeInPercent && again.get(bare).ease == 0.0),
           "each has the ease it had, in cm or as a share");
    EXPECT((std::count(text.begin(), text.end(), 'e') > 0 && text.find("ease ") != std::string::npos),
           "it is written as a line of its own");

    // A line is a line: take the ease lines out, and the file opens as one with none.
    std::string without;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = text.find('\n', at);
        const std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at + 1);
        if (!line.starts_with("ease ")) {
            without += line;
        }
        at = end == std::string::npos ? text.size() : end + 1;
    }
    const std::variant<SavedScene, FileError> opened = fromText(without);
    REQUIRE(std::holds_alternative<SavedScene>(opened));
    EXPECT((std::get<SavedScene>(opened).document.get(calf).ease == 0.0), "a file with no ease line opens as before");
    std::string wrong = text;
    wrong.insert(wrong.rfind("end"), "ease 99 1 0" + std::string(1, '\n'));
    EXPECT((std::holds_alternative<FileError>(fromText(wrong))), "an ease for a measurement that is not there says so");
}

TEST_CASE("a line length survives saving and opening, with what it keeps") {
    Document doc;
    const Param knee = doc.add(Parameter{.name = "knee", .value = 30_cm});
    const PanelId panel = doc.add(Panel{.name = "leg"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 60_cm});
    const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
    const OpRef<SetLineLength> width =
        doc.add(panel, SetLineLength{.line = across.line.line(), .length = knee, .keeping = SetLength::Keeping::End});
    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    EXPECT((toText(again) == text), "it writes the same text again");
    EXPECT((again.get(width).line == across.line.line() && again.get(width).keeping == SetLength::Keeping::End),
           "the line and what it keeps are back");
    EXPECT((!asNumber(again.get(width).length)), "and the formula");
    const Result opened = evaluate(again);
    const Pattern& leg = opened[panel];
    EXPECT_NEAR((length(leg.position(across.second.corner()) - leg.position(across.first.corner()))), (30.0),
                "which still sets the distance");
}

TEST_CASE("a crease survives saving and opening, with its angle, its hold and its line") {
    Document doc;
    const Param turn = doc.add(Parameter{.name = "turn", .value = 160_deg});
    const PanelId panel = doc.add(Panel{.name = "lapel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
    const OpRef<Crease> crease = doc.add(panel, Crease{.line = across.line.line(), .angle = turn, .hold = 0.25, .opens = 40_deg});
    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    EXPECT((toText(again) == text), "it writes the same text again");
    EXPECT((again.get(crease).line == across.line.line()), "the line is back");
    EXPECT((!asNumber(again.get(crease).angle)), "and the formula of its angle");
    const Result opened = evaluate(again);
    REQUIRE(opened.ok());
    const std::optional<Fold> fold = opened[panel].line(across.line.line()).fold;
    REQUIRE(fold.has_value());
    EXPECT_NEAR((fold->angle), (160.0), "which still turns the cloth as far");
    EXPECT_NEAR((fold->hold), (0.25), "and holds it as firmly");
    EXPECT_NEAR((fold->opens), (40.0), "and opens as much");

    // A crease saved without its opening opens by nothing.
    const std::string::size_type creaseLine = text.find(" Crease ");
    const std::string::size_type lineEnd = text.find('\n', creaseLine);
    std::string without = text.substr(creaseLine, lineEnd - creaseLine);
    without.replace(without.find(" 3 "), 3, " 2 ");
    without.erase(without.find(" n 40"), 5);
    std::string older = text;
    older.replace(creaseLine, lineEnd - creaseLine, without);
    const std::variant<SavedScene, FileError> back = fromText(older);
    REQUIRE(std::holds_alternative<SavedScene>(back));
    EXPECT_NEAR((evaluate(std::get<SavedScene>(back).document)[panel].line(across.line.line()).fold->opens), (0.0),
                "a crease saved without its opening opens by nothing");
}

TEST_CASE("a set length survives saving and opening, with what it keeps") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<SetLength> top = doc.add(panel, SetLength{.edge = rect.top(), .length = waist / 2, .keeping = SetLength::Keeping::End});

    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& again = std::get<SavedScene>(read).document;
    EXPECT((toText(again) == text), "it writes the same text again");
    EXPECT((again.get(top).edge == rect.top() && again.get(top).keeping == SetLength::Keeping::End), "the edge and what it keeps are back");
    EXPECT((!asNumber(again.get(top).length) && formatExpr(again.get(top).length, again) == formatExpr(doc.get(top).length, doc)),
           "and so is the formula");
    EXPECT_NEAR((evaluate(again)[panel].length(rect.top())), (35.0), "which still sets the length");

    // What a file can say about "keeping" is only what the program knows.
    std::string wrong = text;
    const std::size_t line = wrong.find("SetLength");
    REQUIRE(line != std::string::npos);
    std::size_t last = wrong.find('\n', line);
    REQUIRE(last != std::string::npos);
    if (last > 0 && wrong[last - 1] == '\r') {
        --last;
    }
    wrong[last - 1] = '7';
    EXPECT((std::holds_alternative<FileError>(fromText(wrong))), "a way of keeping the program does not know is refused");
}

// ---- Kept texts ----
//
// Whole files, holding everything a file can: each is read and comes to the same
// shapes. Those of version 1 are as 0.1 saved them and never change (decision
// 0012); they are written back as a file of today. A new kind of line has a
// kept text of its own.

namespace {

// The trousers sample, on a made-up avatar of four points.
constexpr const char* trousersText = R"file(twintailor 1
next 37
parameter 1 "waist" n 76
parameter 2 "hips" n 94
parameter 3 "ease" n 6
parameter 4 "length" n 92
parameter 5 "rise" n 28
parameter 6 "ankle" n 40
parameter 7 "front_crotch" n 5
parameter 8 "back_crotch" n 12
panel 9 "right front" 0 0 -0 0
arrange -11.5 52 22 0 0 0 180
op 10 Rect 1 2 / + p 2 p 3 n 4 p 4 0 0
op 11 AddPoint 1 1 / - p 4 p 5 p 4 1 e 10 1 0 0
op 12 AddPoint 1 1 / n 18 p 4 1 e 10 3 0 0
op 13 AdjustPoint 1 2 p 7 n 0 1 c 11 0 0 0
op 14 Curve 1 1 n -2 1 e 10 1 1 11 0
op 15 SetLength 1 1 / p 1 n 4 1 e 10 2 0 1 1
op 16 SetLength 1 1 / p 6 n 2 1 e 10 0 0 1 0
panel 17 "right back" 0 54 -0 0
arrange -11.5 52 -23 180 0 0 180
op 18 Rect 1 2 / + p 2 p 3 n 4 p 4 0 0
op 19 AddPoint 1 1 / p 5 p 4 1 e 18 3 0 0
op 20 AddPoint 1 1 / - p 4 n 18 p 4 1 e 18 1 0 0
op 21 AdjustPoint 1 2 neg p 8 n -1.2 1 c 19 0 0 0
op 22 Curve 1 1 n -2 1 e 18 3 0 0
op 23 SetLength 1 1 / p 1 n 4 1 e 18 2 0 1 2
op 24 SetLength 1 1 / p 6 n 2 1 e 18 0 0 1 0
panel 28 "left front" 0 121 -0 0
arrange 11.5 52 22 0 0 0 180
op 29 Instance 1 0 1 P 9 2 1 0
panel 30 "left back" 0 158 -0 0
arrange 11.5 52 -23 180 0 0 180
op 31 Instance 1 0 1 P 17 2 1 0
seam 25 9 e 10 3 0 17 e 18 1 1 20 0
seam 26 9 e 10 3 1 12 17 e 18 1 0 0
seam 27 9 e 10 1 0 17 e 18 3 1 19 0
seam 32 28 e 10 3 0 30 e 18 1 1 20 0
seam 33 28 e 10 3 1 12 30 e 18 1 0 0
seam 34 28 e 10 1 0 30 e 18 3 1 19 0
seam 35 9 e 10 1 1 11 28 e 10 1 1 11 0
seam 36 17 e 18 3 0 30 e 18 3 0 0
avatar "avatar.obj" 4 4
v -6.312365 0 7.981731
v 10 0 0
v 0 158.25 0
v 0 0 -9.5
t 0 2 1
t 0 1 3
t 0 3 2
t 1 2 3
)file";

// A document of made-up pieces with the operations the trousers lack, and the
// rest of what a file can say.
constexpr const char* piecesText = R"file(twintailor 1
next 45
parameter 1 "waist \"low\"" n 80
parameter 2 "sweep" n 180 unit angle
parameter 3 "fullness" n 0.5 unit none
parameter 4 "ease" - + - max / p 1 n 20 n 2 * abs neg p 1 n 0 min p 3 n 1 n 0.5
panel 5 "half" 0 12.5 -3 30 1.5
arrange 1 100 25.5 90 -5 180 60 7.5 58.25
op 6 Rect 1 2 + / p 1 n 4 p 4 n 60 0 0
op 7 Bezier 0 4 n 5 n -7.5 n -5 n 3 1 e 6 2 0 0
op 8 AdjustPoint 1 2 n 4 n 0 1 c 6 1 0 0
op 9 AddPoint 1 1 / p 1 n 200 1 e 6 0 0 0
op 32 AddPoint 1 1 n 0.5 1 e 6 3 0 0
op 33 AddPoint 1 1 n 0.25 1 e 6 1 0 0
op 10 LineBetween 1 5 n 0 n 0 n 0 n 0 n 0 2 c 32 0 0 c 33 0 0 0
op 11 Cut 1 0 1 l 10 1 0
op 12 Mirror 1 0 1 e 11 0 0 1 1
op 13 Scale 1 2 / p 1 n 80 n 0.9 0 0
panel 14 "rest" 1 0 0 0
op 15 Offcut 1 0 0 1 11
panel 16 "twin" 0 80 0 0
arrange 82.7 26.55 45 0 0 0 0 2.700000000000001 26.55
op 17 Instance 1 0 1 P 5 2 0 0
panel 18 "ring" 0 160 0 0
arrange -40 162.27255188602635 75 0 0 0 0 0 -37.72744811397366
op 19 RingSector 1 3 p 1 p 2 n 50 0 0
panel 20 "disc" 0 260 0 0
arrange 60 0 60 0 0 0 0 0 0
op 21 Circle 1 2 n 20 n 360 0 0
panel 22 "slice" 0 320 0 0
arrange -80 190.0049343963427 90 0 0 0 0 8.881784197001252e-16 -9.995065603657316
op 23 Circle 1 2 n 20 * n 180 p 3 0 0
panel 24 "hem" 0 380 0 0
arrange -0.6854162835360285 30.000000000000007 75 0 0 0 0 19.314583716463996 30.000000000000007
op 25 Rect 1 2 n 40 n 60 0 0
op 26 SetLength 1 1 / p 1 n 2.5 1 e 25 2 0 1 0
op 27 Line 1 1 n 25 1 c 25 0 0 0
op 28 Cut 1 0 1 l 27 1 0
op 29 Curve 1 1 n 1.5 1 e 25 3 0 0
op 31 LineBetween 1 5 n 4 n 5 n 0 n 0 n 0 2 c 25 0 0 c 25 2 0 0
panel 34 "knee" 0 440 0 0
op 35 Rect 1 2 n 20 n 60 0 0
op 36 AddPoint 1 1 n 0.5 1 e 35 3 0 0
op 37 AddPoint 1 1 n 0.5 1 e 35 1 0 0
op 38 LineBetween 1 5 n 0 n 0 n 0 n 0 n 0 2 c 36 0 0 c 37 0 0 0
op 39 SetLineLength 1 1 n 30 1 l 38 1 2
op 43 Crease 1 3 n 180 n 1 n 0 1 l 38 0
op 44 Dart 1 4 n 10 n 2 n 8 n 0.3 1 e 35 0 0 2 1 0
panel 40 "pleated" 0 500 0 0
op 41 Rect 1 2 n 24 n 20 0 0
op 42 Pleats 1 5 n 2 n 3 n 8 n 30 n 8 1 e 41 2 0 1 2
seam 30 5 e 6 2 1 12 18 e 19 0 0 1
frozen 16
hidden 18
hiddenseam 30
body hidden
body seethrough
drape 1.5 1 2
cloth 5 7.5 58.25 3 1
d 0 0 1.5 100 -2.25
d 10 0 11.5 100 -2.25
d 0 10 1.5 110.125 -2.25
f 0 1 2
cloth 16 2.7 26.55 4 2
d 0 0 80 30 45
d 5 0 85 30 45
d 5 5 85 35 45.5
d 0 5 80 35 45.5
f 0 1 2
f 0 2 3
avatar "avatar.obj" 4 4
v -6.312365 0 7.981731
v 10 0 0
v 0 158.25 0
v 0 0 -9.5
t 0 2 1
t 0 1 3
t 0 3 2
t 1 2 3
)file";

// A band: the least a file with a shape holds.
constexpr const char* bandText = R"file(twintailor 1
next 4
parameter 1 "waist" n 76
panel 2 "band" 0 0 0 0
op 3 Rect 1 2 / p 1 n 2 n 4 0 0
)file";

// The band as version 2 has it: whole files end with a line that says so.
constexpr const char* endedBandText = R"file(twintailor 2
next 4
parameter 1 "waist" n 76
panel 2 "band" 0 0 0 0
op 3 Rect 1 2 / p 1 n 2 n 4 0 0
end
)file";

// The first fabric of an earlier file as it is written today: no cloth stretched then, or slowed itself down.
constexpr std::string_view fabricThen = "\nfabric 0 \"Cotton Poplin\" 0.1 209 212 219 physics 200 5 0.35 stretch 0 0 0 damping 0";

// A text of an earlier version as it is written today, but for its seams, whose lines are written anew (see
// "a seam of version 2 opens as one whole edge to another").
// A point of an earlier version is at a share of its edge with no offset: two more values, and how it is measured.
// A dart written without how far in it is from its edge is on the edge, with the tail a new dart has: two more values.
std::string today(std::string_view text) {
    std::string now = "twintailor 5";
    for (std::size_t at = text.find('\n'); at < text.size();) {
        const std::size_t end = std::min(text.find('\n', at + 1), text.size());
        std::string line(text.substr(at, end - at));  // from its line break on
        if (const std::size_t point = line.find(" AddPoint 1 1 "); point != std::string::npos) {
            line.replace(point, 14, " AddPoint 1 3 ");
            line.insert(line.rfind(" 1 e "), " n 0 n 0");
            line.replace(line.size() - 2, 2, " 1 0");
        }
        // A dart written with its depth and no height: its depth is its height now, and it has nothing more of
        // its own; on its edge, it has no tail and no lean.
        if (const std::size_t dart = line.find(" Dart 1 4 "); dart != std::string::npos) {
            line.replace(dart, 10, " Dart 1 8 ");
            const std::size_t bow = line.rfind(" n ", line.rfind(" 1 e ") - 1);
            line.insert(bow, " n 0");
            line.insert(line.rfind(" 1 e "), " n 0 n 0 n 0");
        }
        // A line written without where its bulge is highest is highest in its middle: one more value.
        if (const std::size_t between = line.find(" LineBetween 1 5 "); between != std::string::npos) {
            line.replace(between, 17, " LineBetween 1 6 ");
            line.insert(line.rfind(" 2 c "), " n 0.5");
        }
        // Pleats written without how their folds are pressed are folded flat and held: three more values.
        if (const std::size_t pleats = line.find(" Pleats 1 5 "); pleats != std::string::npos) {
            line.replace(pleats, 12, " Pleats 1 8 ");
            line.insert(line.rfind(" 1 e "), " n 180 n 1 n 0");
        }
        now += line;
        at = end;
    }
    if (const std::size_t panel = now.find("\npanel "); panel != std::string::npos) {
        now.insert(panel, fabricThen);
    }
    return now + "end\n";
}
// The text without its seam lines.
std::string withoutSeams(const std::string& text) {
    std::string kept;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size() - 1);
        if (!std::string_view(text).substr(at).starts_with("seam ")) {
            kept += text.substr(at, end + 1 - at);
        }
        at = end + 1;
    }
    return kept;
}

SavedScene scene(const char* text) {
    std::variant<SavedScene, FileError> read = fromText(text);
    if (const FileError* problem = std::get_if<FileError>(&read)) {
        FAIL("line " << problem->line << ": " << problem->message);
    }
    return std::get<SavedScene>(std::move(read));
}
Document opened(const char* text) { return scene(text).document; }

}  // namespace

TEST_CASE("a file says that Twintailor wrote it, and one that does opens") {
    const Document doc = opened(bandText);
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.errors.empty());
    EXPECT_NEAR((shapes[PanelId{2}].length(OpRef<Rect>(OpId{3}).top())), (38.0), "half the waist");
    EXPECT((toText(doc).starts_with("twintailor 5\n")), "a file is written under the program's name");
}

TEST_CASE("the kept trousers open, with their lengths, seams and avatar") {
    Document doc = opened(trousersText);
    const PanelId front{9}, back{17}, leftFront{28};
    const OpRef<Rect> frontBody(OpId{10}), backBody(OpId{18});
    const EdgeRef frontInseam = frontBody.right(), backInseam = OpRef<AddPoint>(OpId{19}).after(backBody.left());
    Result shapes = evaluate(doc);
    REQUIRE((shapes.errors.empty() && shapes.seams.size() == 8));
    bool sewn = true;
    for (SeamId seam : doc.seams()) {
        sewn = sewn && shapes[seam].sewn();
    }
    EXPECT(sewn, "every seam is sewn");
    EXPECT_NEAR(shapes[front].length(frontBody.top()), (19.0), "front waist, a quarter");
    EXPECT_NEAR(shapes[back].length(backBody.top()), (19.0), "back waist, a quarter");
    EXPECT_NEAR(shapes[front].length(frontBody.bottom()), (20.0), "front hem, half the ankle");
    EXPECT_NEAR(shapes[back].length(backBody.bottom()), (20.0), "back hem, half the ankle");
    EXPECT_NEAR(shapes[front].length(frontInseam), (std::hypot(7.5, 64.0)), "front inseam");
    EXPECT_NEAR(shapes[back].length(backInseam), (std::hypot(14.5, 62.8)), "back inseam");
    EXPECT_NEAR(shapes[leftFront].length(frontBody.top()), (19.0), "the left leg, a mirrored instance");
    EXPECT((doc.get(front).name == "right front" && doc.get(front).arrangement.at.x == -11.5 && doc.get(front).arrangement.wrap == 180.0),
           "where it stands in space");
    REQUIRE(doc.avatar());
    EXPECT((doc.avatar()->name == "avatar.obj" && doc.avatar()->surface.points.size() == 4 && doc.avatar()->surface.triangles.size() == 4 &&
            doc.avatar()->surface.points[0] == Vec3{-6.312365, 0.0, 7.981731}),
           "its avatar, out of the file");

    // And its formulas are formulas still: a wider waist.
    doc.set(Param{1}, Expr(80));
    shapes = evaluate(doc);
    EXPECT((shapes.errors.empty()), "no problem");
    EXPECT_NEAR(shapes[front].length(frontBody.top()), (20.0), "the waist follows");
    EXPECT_NEAR(shapes[leftFront].length(frontBody.top()), (20.0), "on both legs");
}

TEST_CASE("a saved file cut short or with a word changed opens or says on which line it is wrong") {
    std::size_t opened = 0, refused = 0;
    for (const char* text : {trousersText, piecesText}) {
        testing::forEachDamaged(text, [&](const std::string& damaged) {
            INFO(damaged);
            const std::variant<SavedScene, FileError> read = fromText(damaged);
            if (const FileError* problem = std::get_if<FileError>(&read)) {
                ++refused;
                const auto lines = static_cast<std::size_t>(std::count(damaged.begin(), damaged.end(), '\n')) + 1;
                // Line 0 is for a file with nothing in it at all.
                CHECK((problem->line <= lines && (problem->line > 0) == (damaged.find_first_not_of(" \n") != std::string::npos)));
                CHECK(!problem->message.empty());
                return;
            }
            ++opened;
            const Document& doc = std::get<SavedScene>(read).document;
            const Result shapes = evaluate(doc);
            // evaluate() never throws: what it could not foresee it reports as this.
            for (const Error& error : shapes.errors) {
                CHECK(!error.message.starts_with("internal error"));
            }
        });
    }
    EXPECT((opened > 100 && refused > 1000), "both happen: the damage is of both kinds");
}

TEST_CASE("the kept pieces hold every operation, and open with their lengths") {
    const Document doc = opened(piecesText);
    std::vector<std::size_t> kinds;
    for (const char* text : {trousersText, piecesText}) {
        const Document each = opened(text);
        for (PanelId panel : each.panels()) {
            for (OpId op : each.operations(panel)) {
                if (const std::size_t kind = each.get(op).index(); std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) {
                    kinds.push_back(kind);
                }
            }
        }
    }
    EXPECT((kinds.size() == std::variant_size_v<OpData>), "the two files hold every operation there is");
    EXPECT((asNumber(doc.get(OpRef<Dart>(OpId{44})).fromEdge) == 0.0),
           "a dart saved without how far in it is from its edge is on the edge");

    const PanelId half{5}, rest{14}, twin{16}, ring{18}, disc{20}, slice{22}, hem{24};
    const OpRef<Rect> body(OpId{6}), skirt(OpId{25});
    const OpRef<Mirror> fold(OpId{12});
    const Result shapes = evaluate(doc);
    REQUIRE((shapes.errors.empty() && shapes.seams.size() == 1));
    EXPECT((shapes[SeamId{30}].sewn() && doc.get(SeamId{30}).a.front().forwards && doc.get(SeamId{30}).b.front().forwards),
           "the seam, start to start");
    EXPECT_NEAR(shapes[half].length(body.top()), (24.0), "the drawn half");
    EXPECT_NEAR(shapes[half].length(fold.image(body.top())), (24.0), "and its mirror image");
    EXPECT_NEAR(shapes[twin].length(body.top()), (24.0), "an instance");
    EXPECT_NEAR(shapes[rest].length(body.bottom()), (11.2), "the piece the cut takes off");
    EXPECT_NEAR(shapes[ring].length(OpRef<RingSector>(OpId{19}).inner()), (80.0), "a ring");
    EXPECT_NEAR(shapes[disc].length(OpRef<Circle>(OpId{21}).arc()), (40.0 * std::numbers::pi), "a circle");
    EXPECT_NEAR(shapes[slice].length(OpRef<Circle>(OpId{23}).arc()), (10.0 * std::numbers::pi), "a quarter of one");
    EXPECT_NEAR(shapes[hem].length(skirt.top()), (32.0), "a set length");
    const OpRef<LineBetween> across(OpId{31});
    EXPECT((shapes[hem].position(across.start()) == shapes[hem].position(skirt.bottomLeft()) + Vec2{4, 5}), "a line starts off its corner");
    EXPECT((shapes[hem].line(across.line()).end == shapes[hem].position(skirt.topRight())), "and ends on another");
    EXPECT((std::abs(shapes[hem].length(skirt.left()) - 60.2329144137) < 1e-8), "a curved side");
    EXPECT((std::abs(shapes[hem].length(skirt.right()) - 42.0030890910) < 1e-8), "a side cut slanting");
    const PanelId pleated{40};
    EXPECT_NEAR((shapes[pleated].length(OpRef<Rect>(OpId{41}).top())), (48.0), "two box pleats 3 cm deep widen 24 cm by 24 cm");
    EXPECT((shapes[pleated].pleats.size() == 4), "each box is two knife pleats");

    EXPECT((doc.get(Param{1}).name == "waist \"low\"" && doc.get(Param{2}).unit == Unit::Angle && doc.get(Param{3}).unit == Unit::None),
           "names and units");
    EXPECT_NEAR((valueOf(doc.get(Param{4}).value, shapes).value()), (4.0), "a formula with every kind of step");
    EXPECT((doc.get(half).angle == 30.0 && doc.get(half).particleDistance == 1.5 && doc.get(rest).construction && !doc.enabled(OpId{7})),
           "a turned panel, its particle distance, a base piece and a step switched off");
    EXPECT((doc.get(half).arrangement ==
            Arrangement{.placed = true, .at = {1, 100, 25.5}, .turn = 90, .tilt = -5, .roll = 180, .wrap = 60, .anchor = Vec2{7.5, 58.25}}),
           "an arrangement in space, with its anchor");
    EXPECT((doc.avatar() != nullptr), "and the avatar");

    const SceneState left = scene(piecesText).state;
    EXPECT((left.inactive == std::vector<PanelId>{twin} && left.hidden == std::vector<PanelId>{ring} &&
            left.hiddenSeams == std::vector<SeamId>{SeamId{30}}),
           "what was deactivated and hidden");
    EXPECT((left.bodyHidden && left.bodySeeThrough), "the body's looks");
    REQUIRE((left.drape && left.drape->panels.size() == 2));
    EXPECT((left.drape->time == 1.5 && left.drape->sewing), "the drape's time, still sewing");
    const DrapedPanel& draped = left.drape->panels.front();
    EXPECT((draped.panel == half && draped.anchor == Vec2{7.5, 58.25} && draped.flat.size() == 3 && draped.flat[1] == Vec2{10, 0} &&
            draped.at[2] == Vec3{1.5, 110.125, -2.25} && draped.triangles.size() == 1),
           "a panel's cloth, particle by particle");
    EXPECT((left.drape->panels.back().panel == twin && left.drape->panels.back().at.size() == 4 &&
            left.drape->panels.back().triangles.size() == 2),
           "and the next one's");
}

TEST_CASE(
    "a point's place in cm from an end and its offset are saved and read; a point saved before it had them is at its share, on its edge") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 21_cm, .height = 44.8_cm});
    const OpRef<AddPoint> neck =
        doc.add(panel, AddPoint{.at = {rect.top(), 8.3_cm}, .measured = AddPoint::Measured::FromEnd, .offset = {0_cm, -1.5_cm}});
    const std::string text = toText(doc);
    const Document again = opened(text.c_str());
    EXPECT((again.get(neck).measured == AddPoint::Measured::FromEnd), "how its place is measured");
    EXPECT((asNumber(again.get(neck).at.along) == 8.3 && asNumber(again.get(neck).offset.y) == -1.5), "its place and its offset");
    EXPECT((toText(again) == text), "and it is written the same again");

    const Document old =
        opened("twintailor 3\nnext 4\npanel 1 \"a\" 0 0 0 0\nop 2 Rect 1 2 n 20 n 30 0 0\nop 3 AddPoint 1 1 n 0.25 1 e 2 3 0 0\nend\n");
    const OpRef<AddPoint> point(OpId{3});
    EXPECT((old.get(point).measured == AddPoint::Measured::Share && asNumber(old.get(point).at.along) == 0.25),
           "a point of version 3 is at its share");
    EXPECT((asNumber(old.get(point).offset.x) == 0.0 && asNumber(old.get(point).offset.y) == 0.0), "with no offset");
    EXPECT((evaluate(old).ok()), "and its panel has its shape");
    const std::variant<SavedScene, FileError> unknown = fromText(
        "twintailor 4\nnext 4\npanel 1 \"a\" 0 0 0 0\nop 2 Rect 1 2 n 20 n 30 0 0\nop 3 AddPoint 1 3 n 5 n 0 n 0 1 e 2 3 0 1 7\nend\n");
    EXPECT((std::holds_alternative<FileError>(unknown)), "a way of measuring this version does not know is refused");
}

TEST_CASE("a dart saved with its depth and its tail as distances from its widest place opens with its tip and its tail where they were") {
    // The dart as it was written before it had a height: 10 cm along, 2 cm wide, 12 cm to the tip, bow 0.3, 14 cm in,
    // 8 cm to the tail, no lean.
    const std::variant<SavedScene, FileError> read = fromText(
        "twintailor 4\nnext 4\npanel 1 \"a\" 0 0 0 0\nop 2 Rect 1 2 n 20 n 30 0 0\nop 3 Dart 1 7 n 10 n 2 n 12 n 0.3 n 14 n 8 n 0 1 e 2 0 0 2 1 0\nend\n");
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& doc = std::get<SavedScene>(read).document;
    const OpRef<Dart> dart(OpId{3});
    EXPECT((asNumber(doc.get(dart).height) == 20.0 && asNumber(doc.get(dart).depth) == 2.0 && asNumber(doc.get(dart).tail) == -2.0),
           "its height is both distances; the tip has 2 cm more of its own");
    const Result result = evaluate(doc);
    INFO((result.errors.empty() ? std::string() : result.errors.front().message));
    REQUIRE(result.ok());
    EXPECT((length(result[PanelId{1}].position(dart.tip()) - Vec2{10.0, 26.0}) < 1e-9), "the tip 12 cm past the widest place");
    EXPECT((length(result[PanelId{1}].position(dart.tail()) - Vec2{10.0, 6.0}) < 1e-9), "and the tail 8 cm before it");
}

TEST_CASE("the kept texts are written back to the letter") {
    for (const char* text : {trousersText, piecesText, bandText}) {
        const SavedScene read = scene(text);
        CHECK(withoutSeams(toText(read.document, read.state)) == withoutSeams(today(text)));
    }
    std::string ended = endedBandText;
    ended.replace(0, 12, "twintailor 5");
    ended.insert(ended.find("\npanel "), fabricThen);
    const SavedScene read = scene(endedBandText);
    CHECK(toText(read.document, read.state) == ended);
}

// #155
TEST_CASE("a saved file cut short between two lines is not opened, and says that its end is missing") {
    for (const char* text : {trousersText, piecesText, bandText}) {
        const SavedScene read = scene(text);
        const std::string whole = toText(read.document, read.state);
        for (std::size_t cut = whole.find('\n'); cut + 1 < whole.size(); cut = whole.find('\n', cut + 1)) {
            const std::variant<SavedScene, FileError> opened = fromText(std::string_view(whole).substr(0, cut + 1));
            INFO(whole.substr(0, cut + 1));
            const FileError* problem = std::get_if<FileError>(&opened);
            REQUIRE(problem != nullptr);
            CHECK(problem->line > 0);
        }
    }
    const auto said = [](const std::string& text) {
        const std::variant<SavedScene, FileError> opened = fromText(text);
        const FileError* problem = std::get_if<FileError>(&opened);
        return problem ? problem->message : std::string();
    };
    const std::string whole = endedBandText;
    EXPECT((said(whole.substr(0, whole.size() - 4)).find("incomplete") != std::string::npos), "the end alone is missed");
    EXPECT((said(whole).empty() && said(whole.substr(0, whole.size() - 1)).empty() && said(whole + "\n\n").empty()),
           "a whole file opens, with or without the last line's end, and with empty lines after it");
    EXPECT((said(whole + "panel 5 \"more\" 0 0 0 0\n").find("after the end") != std::string::npos), "nothing comes after the end");
}

TEST_CASE("a file whose lines were given the ends of Windows opens as it was") {
    for (const char* kept : {trousersText, piecesText, bandText, endedBandText}) {
        std::string windows;
        for (const char* c = kept; *c; ++c) {
            windows += *c == '\n' ? std::string("\r\n") : std::string(1, *c);
        }
        const std::variant<SavedScene, FileError> opened = fromText(windows);
        if (const FileError* problem = std::get_if<FileError>(&opened)) {
            FAIL("line " << problem->line << ": " << problem->message);
        }
        const SavedScene& read = std::get<SavedScene>(opened);
        const SavedScene asKept = scene(kept);
        CHECK(toText(read.document, read.state) == toText(asKept.document, asKept.state));
    }
}

TEST_CASE("a file of a version this program does not know says that it is newer") {
    const std::variant<SavedScene, FileError> opened = fromText("twintailor 6\nend\n");
    REQUIRE(std::holds_alternative<FileError>(opened));
    EXPECT((std::get<FileError>(opened).message.find("newer") != std::string::npos), "and nothing is read of it");
}

TEST_CASE("cloth that was draped before its seams began to close again says so, and is written back to the letter") {
    const std::string text = "twintailor 1\nnext 3\npanel 1 \"a\" 0 0 0 0\npanel 2 \"b\" 0 0 0 0\n"
                             "drape 2 1 2\ncloth 1 0 0 1 0 draped\nd 0 0 0 90 0\ncloth 2 0 0 1 0\nd 0 0 5 90 0\n";
    const SavedScene read = scene(text.c_str());
    REQUIRE((read.state.drape && read.state.drape->panels.size() == 2));
    EXPECT((read.state.drape->panels[0].draped && !read.state.drape->panels[1].draped),
           "the first keeps its weight, the second is being sewn");
    EXPECT(toText(read.document, read.state) == today(text), "written back");
    const std::variant<SavedScene, FileError> other =
        fromText("twintailor 1\npanel 1 \"a\" 0 0 0 0\ndrape 1 1 1\ncloth 1 0 0 0 0 pinned\n");
    EXPECT((std::holds_alternative<FileError>(other) && std::get<FileError>(other).line == 4), "a word that is not known is refused");
}

// A kept text (decision 0012): never changed.
TEST_CASE("how far a seam folds the cloth is saved and read back, also for a seam that is off; one without the word folds nothing") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {40, 0}});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 20_cm, .height = 30_cm});
    Seam sewn = Seam::between({a, first.right()}, {b, second.left()});
    const SeamId plain = doc.add(sewn);
    EXPECT(toText(doc).find("fold") == std::string::npos, "a seam that folds nothing writes no word for it");
    sewn.fold = -135.0, sewn.on = false;
    doc.set(plain, sewn);
    const std::string text = toText(doc);
    const SavedScene read = scene(text.c_str());
    EXPECT((read.document.get(plain).fold == -135.0 && !read.document.get(plain).on && toText(read.document) == text),
           "-135 degrees and off are read back, and written the same again");
    std::string tooFar = text;
    tooFar.replace(tooFar.find("fold -135"), 9, "fold 270");
    EXPECT(std::holds_alternative<FileError>(fromText(tooFar)), "further than right back is refused");
    EXPECT((text.find("opens") == std::string::npos && text.find("hold") == std::string::npos),
           "a fold that opens nothing and holds firmly writes no word for either");
    sewn.opens = 120.0, sewn.hold = 0.25;
    doc.set(plain, sewn);
    const std::string opening = toText(doc);
    const SavedScene again = scene(opening.c_str());
    EXPECT((again.document.get(plain).opens == 120.0 && again.document.get(plain).hold == 0.25 && toText(again.document) == opening),
           "how far the fold opens and how firmly it holds are read back, and written the same again");
    std::string tooFirm = opening;
    tooFirm.replace(tooFirm.find("hold 0.25"), 9, "hold 3");
    EXPECT(std::holds_alternative<FileError>(fromText(tooFirm)), "a hold past 1 is refused");
}

TEST_CASE("a seam switched off is saved as off and read back; one without the word is on") {
    const std::string off = "twintailor 2\nnext 6\npanel 1 \"a\" 0 0 0 0\nop 2 Rect 1 2 n 20 n 30 0 0\npanel 3 \"b\" 0 40 0 0\n"
                            "op 4 Rect 1 2 n 20 n 30 0 0\nseam 5 1 e 2 1 0 3 e 4 3 0 0 off\nend\n";
    const SavedScene read = scene(off.c_str());
    REQUIRE(read.document.contains(SeamId{5}));
    EXPECT((!read.document.get(SeamId{5}).on && evaluate(read.document)[SeamId{5}].sewn()), "off, and its edges are there");
    std::string written = off;
    written.replace(0, 12, "twintailor 5");
    written.insert(written.find("\npanel "), fabricThen);
    const std::size_t line = written.find("seam 5");
    written.replace(line, written.find(" off") - line, "seam 5 1 1 e 2 1 0 0 e 2 1 0 1 1 1 3 e 4 3 0 1 e 4 3 0 0 0");
    EXPECT(toText(read.document, read.state) == written, "written back to the letter, as today");

    std::string on = off;
    on.erase(on.find(" off"), 4);
    EXPECT(scene(on.c_str()).document.get(SeamId{5}).on, "without the word it is on, as in every earlier file");

    std::string odd = off;
    odd.replace(odd.find(" off"), 4, " of");
    const std::variant<SavedScene, FileError> refused = fromText(odd);
    EXPECT((std::holds_alternative<FileError>(refused) && std::get<FileError>(refused).line == 7), "a word that is not known is refused");
}

TEST_CASE("a file is written to the letter") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist \"w\"", .value = 70.1});
    const Param share = doc.add(
        Parameter{.name = "share", .value = min(max(-Expr(waist), 1e-7), abs(Expr(waist) / 3)) * 100000.0 - 1e20, .unit = Unit::Fraction});
    const PanelId half = doc.add(Panel{.name = "half", .at = {100000, -1.0 / 3.0}, .angle = -0.0, .particleDistance = 1.5});
    doc.arrange(
        half, Arrangement{
                  .placed = true, .at = {0.1, 100, 1e21}, .turn = 90, .tilt = -5, .roll = 180, .wrap = 60, .anchor = Vec2{7.5, 2.0 / 3.0}});
    const OpRef<Rect> rect = doc.add(half, Rect{.width = waist + share, .height = 60});
    const OpRef<LineBetween> line = lineOnEdges(doc, half, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.25});
    const OpRef<Cut> cut = doc.add(half, Cut{.along = line.line(), .keep = Cut::Side::Right});
    const OpRef<Mirror> mirror = doc.add(half, Mirror{.across = cut.farPart(rect.left()), .appliedLast = false});
    const OpRef<AdjustPoint> adjust = doc.add(half, AdjustPoint{.corner = mirror.image(rect.bottomLeft()), .dx = 1, .dy = 2});
    doc.setEnabled(adjust, false);
    doc.add(half, SetLength{.edge = EdgeRef{}, .length = 5, .keeping = SetLength::Keeping::End});
    const PanelId twin = doc.add(Panel{.name = "twin", .construction = true});
    doc.add(twin, Instance{.source = half, .mirrored = true});
    const PanelId rest = doc.add(Panel{.name = "rest"});
    doc.add(rest, Offcut{.of = cut});
    const SeamId seam =
        doc.add(Seam{.a = {SeamStretch::whole({half, mirror.image(rect.top())})}, .b = {SeamStretch::whole({twin, rect.bottom()})}});
    doc.setAvatar(std::make_shared<const Avatar>(
        Avatar{.name = "me.obj",
               .surface = {.points = {{0, 0, 0}, {100000, 1.0 / 7.0, -1e-9}, {0.1, 1e21, -0.0}}, .triangles = {{0, 1, 2}}},
               .readAs = {.unit = 2.54, .rescale = 1.0 / 3.0, .up = Axis::Z, .facing = Axis::MinusY, .moved = {1, -2.5, 100000}}}));
    const SceneState state{.inactive = {twin},
                           .hidden = {rest},
                           .hiddenSeams = {seam},
                           .bodyHidden = true,
                           .bodySeeThrough = true,
                           .drape = SavedDrape{.time = 2.0 / 3.0,
                                               .sewing = true,
                                               .panels = {{.panel = half,
                                                           .anchor = {15, 1.0 / 3.0},
                                                           .flat = {{0, 0}, {100000, 0}, {0, 40}},
                                                           .at = {{-1.0 / 7.0, 100, 2}, {29, 99.5, 2}, {0, 140, -1e-9}},
                                                           .triangles = {{0, 1, 2}}}}}};

    const std::string written = toText(doc, state);
    const std::string expected = R"(twintailor 5
next 17
parameter 1 "waist \"w\"" n 70.1
parameter 2 "share" - * min max neg p 1 n 1e-07 abs / p 1 n 3 n 1e+05 n 1e+20 unit fraction
panel 3 "half" 0 1e+05 -0.3333333333333333 -0 1.5
arrange 0.1 100 1e+21 90 -5 180 60 7.5 0.6666666666666666
op 4 Rect 1 2 + p 1 p 2 n 60 0 0
op 5 AddPoint 1 3 n 0.5 n 0 n 0 1 e 4 3 0 1 0
op 6 AddPoint 1 3 n 0.25 n 0 n 0 1 e 4 1 0 1 0
op 7 LineBetween 1 6 n 0 n 0 n 0 n 0 n 0 n 0.5 2 c 5 0 0 c 6 0 0 0
op 8 Cut 1 0 1 l 7 1 1
op 9 Mirror 1 0 1 e 4 3 1 8 1 0
op 10 AdjustPoint 0 2 n 1 n 2 1 c 4 0 1 9 0
op 11 SetLength 1 1 n 5 1 e 0 0 0 1 2
panel 12 "twin" 1 0 0 0
op 13 Instance 1 0 1 P 3 2 1 0
panel 14 "rest" 0 0 0 0
op 15 Offcut 1 0 0 1 8
seam 16 1 3 e 4 2 1 9 0 e 4 2 1 9 1 1 1 12 e 4 0 0 0 e 4 0 0 1 1
frozen 12
hidden 14
hiddenseam 16
body hidden
body seethrough
drape 0.6666666666666666 1 1
cloth 3 15 0.3333333333333333 3 1
d 0 0 -0.14285714285714285 100 2
d 1e+05 0 29 99.5 2
d 0 40 0 140 -1e-09
f 0 1 2
avatar "me.obj" 3 1
import 2.54 0.3333333333333333 z -y 1 -2.5 1e+05
v 0 0 0
v 1e+05 0.14285714285714285 -1e-09
v 0.1 1e+21 -0
t 0 1 2
end
)";
    INFO(written);
    CHECK(written == expected);
}

TEST_CASE("a formula deeper than any typed one saves and opens, and a far deeper one is taken as damage") {
    const auto saved = [](int steps) {
        Document doc;
        Expr sum = 1.0;
        for (int i = 0; i < steps; ++i) {
            sum = sum + 1.0;
        }
        doc.add(Parameter{.name = "deep", .value = sum});
        return fromText(toText(doc));
    };
    CHECK(std::holds_alternative<SavedScene>(saved(1000)));
    const std::variant<SavedScene, FileError> damaged = saved(1001);
    REQUIRE(std::holds_alternative<FileError>(damaged));
    CHECK(std::get<FileError>(damaged).message == "a formula is nested too deeply");
}

// #250
TEST_CASE("measurements are saved with their spots; one to be placed again is saved without") {
    const std::string text = "twintailor 5\nnext 3\nmeasure 1 \"waist\" level 68.25 0 0.25 0.5\nmeasure 2 \"upper arm\" across 27\n"
                             "avatar \"a\" 3 1\nv 0 0 0\nv 1 0 0\nv 0 1 0\nt 0 1 2\nend\n";
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& doc = std::get<SavedScene>(read).document;
    REQUIRE(doc.measurements().size() == 2);
    const Measurement waist{.name = "waist", .lie = TapeLie::Level, .spots = {SurfaceSpot{0, 0.25, 0.5}}, .length = 68.25};
    EXPECT((doc.get(MeasurementId{1}) == waist), "the first with its spot, which reading the avatar after it leaves");
    EXPECT((doc.get(MeasurementId{2}) == Measurement{.name = "upper arm", .lie = TapeLie::Across, .spots = {}, .length = 27.0}),
           "the second without");
    EXPECT(toText(doc) == text, "written back to the letter");

    const auto refused = [](const std::string& line) {
        return std::holds_alternative<FileError>(fromText("twintailor 2\n" + line + "\nend\n"));
    };
    EXPECT(refused("measure 1 \"a\" aslant 3"), "a way of lying that is not known");
    EXPECT(refused("measure 1 \"a\" level 3 0 0.5"), "a spot that is cut short");
    EXPECT(refused("measure 1 \"a\" level nan"), "a length that is no number");
}

// #250
TEST_CASE("a parameter that takes its value from a measurement is saved and read back") {
    Document doc;
    const MeasurementId hip =
        doc.add(Measurement{.name = "hip", .lie = TapeLie::Level, .spots = {SurfaceSpot{0, 0.25, 0.5}}, .length = 96.5});
    const Param half = doc.add(Parameter{.name = "half", .value = Expr(hip) / 2 + 1});
    const std::string text = toText(doc);
    EXPECT(text.find(" m 1") != std::string::npos, "the formula names the measurement by its handle");

    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& back = std::get<SavedScene>(read).document;
    EXPECT(formatExpr(back.get(half).value, back) == "hip / 2 + 1", "the same formula");
    EXPECT_NEAR((evaluate(back)[half]), (49.25), "worth the same");
    EXPECT(toText(back) == text, "written back to the letter");
}

// #251
TEST_CASE("the ground switched off is saved with the scene; a file that says nothing has the ground") {
    const std::variant<SavedScene, FileError> off =
        fromText("twintailor 2" + std::string(1, 10) + "ground off" + std::string(1, 10) + "end" + std::string(1, 10));
    REQUIRE(std::holds_alternative<SavedScene>(off));
    EXPECT(std::get<SavedScene>(off).state.groundOff, "read");
    EXPECT(toText(std::get<SavedScene>(off).document, std::get<SavedScene>(off).state).find("ground off") != std::string::npos,
           "and written again");

    const std::variant<SavedScene, FileError> plain = fromText("twintailor 2" + std::string(1, 10) + "end" + std::string(1, 10));
    REQUIRE(std::holds_alternative<SavedScene>(plain));
    EXPECT(!std::get<SavedScene>(plain).state.groundOff, "an earlier file has the ground");
    EXPECT(toText(Document{}, SceneState{}).find("ground") == std::string::npos, "and a scene with it writes nothing");
    EXPECT(std::holds_alternative<FileError>(
               fromText("twintailor 2" + std::string(1, 10) + "ground sideways" + std::string(1, 10) + "end" + std::string(1, 10))),
           "another word is refused");
}

// #250
TEST_CASE("a measurement along the skin is saved with all its spots, and a tape that has the wrong number of them is refused") {
    const std::string text = "twintailor 5" + std::string(1, 10) + "next 3" + std::string(1, 10) +
                             "measure 1 \"hip to knee\" along 38.5 0 0.25 0.5 7 0.1 0.2" + std::string(1, 10) +
                             "measure 2 \"leg\" along 80" + std::string(1, 10) + "end" + std::string(1, 10);
    const std::variant<SavedScene, FileError> read = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(read));
    const Document& doc = std::get<SavedScene>(read).document;
    EXPECT((doc.get(MeasurementId{1}) == Measurement{.name = "hip to knee",
                                                     .lie = TapeLie::Along,
                                                     .spots = {SurfaceSpot{0, 0.25, 0.5}, SurfaceSpot{7, 0.1, 0.2}},
                                                     .length = 38.5}),
           "two spots");
    EXPECT((doc.get(MeasurementId{2}).lie == TapeLie::Along && !doc.get(MeasurementId{2}).placed()), "one to be placed again has none");
    EXPECT(toText(doc) == text, "written back to the letter");

    const auto refused = [](const std::string& line) {
        return std::holds_alternative<FileError>(
            fromText("twintailor 2" + std::string(1, 10) + line + std::string(1, 10) + "end" + std::string(1, 10)));
    };
    EXPECT(refused("measure 1 \"a\" along 3 0 0.5 0.5"), "a tape along the skin through one spot");
    EXPECT(refused("measure 1 \"a\" level 3 0 0.5 0.5 1 0.5 0.5"), "a tape round at two");
}

// #307
TEST_CASE("the fabric's thickness is saved with the pattern; a file that says nothing has the thickness a new document has") {
    const auto lines = [](const std::string& middle) { return "twintailor 3" + std::string(1, 10) + middle + "end" + std::string(1, 10); };
    const std::variant<SavedScene, FileError> thick = fromText(lines("fabric 0.4" + std::string(1, 10)));
    REQUIRE(std::holds_alternative<SavedScene>(thick));
    const Document& read = std::get<SavedScene>(thick).document;
    EXPECT(
        (read.fabrics().size() == 1 && read.get(read.fabrics().front()) == Fabric{.thickness = 0.4,
                                                                                  .stiffnessWarp = 80.0,
                                                                                  .stiffnessWeft = 80.0,
                                                                                  .stretchWarp = 0.0,
                                                                                  .stretchWeft = 0.0,
                                                                                  .stretchBias = 0.0,
                                                                                  .damping = 0.0}),
        "read from a file that has one fabric, saved as its thickness: as stiff as it was, by the square of that, and it does not stretch");

    const std::variant<SavedScene, FileError> plain = fromText(lines(""));
    REQUIRE(std::holds_alternative<SavedScene>(plain));
    EXPECT((std::get<SavedScene>(plain).document.get(FabricId{}) ==
            Fabric{.stretchWarp = 0.0, .stretchWeft = 0.0, .stretchBias = 0.0, .damping = 0.0}),
           "an earlier file has the thickness a new document has, and cloth that does not stretch");
    EXPECT(toText(Document{}).find("fabric") == std::string::npos, "and a document with it writes nothing");
    EXPECT(std::holds_alternative<FileError>(fromText(lines("fabric 5" + std::string(1, 10)))), "a thickness past the limits is refused");
}

TEST_CASE("fabrics are saved with their names, physics and colours, and each panel with the one it is cut from") {
    Document doc;
    doc.set(FabricId{}, Fabric{.name = "Navy \"wool\"",
                               .thickness = 0.3,
                               .weight = 320.0,
                               .stiffnessWarp = 12.5,
                               .stiffnessWeft = 7.5,
                               .friction = 0.45,
                               .stretchWarp = 1.5,
                               .stretchWeft = 0.0,
                               .stretchBias = 4.5,
                               .damping = 45.0,
                               .front = {30, 40, 80}});
    const FabricId red = doc.add(Fabric{.name = "Red", .front = {180, 20, 30}, .back = FabricColour{255, 255, 255}});
    const PanelId plain = doc.add(Panel{.name = "plain"});
    const PanelId pleat = doc.add(Panel{.name = "pleat", .fabric = red});
    const PanelId first = doc.add(Panel{.name = "first", .fabric = FabricId{}});
    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> opened = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(opened));
    const Document& read = std::get<SavedScene>(opened).document;
    EXPECT((read.fabrics() == doc.fabrics() && read.get(FabricId{}) == doc.get(FabricId{}) && read.get(red) == doc.get(red)),
           "the fabrics are as they were");
    EXPECT((!read.get(plain).fabric && read.get(pleat).fabric == red && read.get(first).fabric == FabricId{}),
           "and so is what each panel is cut from");
    EXPECT(toText(read) == text, "and it is written the same again");

    doc.remove(FabricId{});
    const std::variant<SavedScene, FileError> without = fromText(toText(doc));
    REQUIRE(std::holds_alternative<SavedScene>(without));
    EXPECT((std::get<SavedScene>(without).document.fabrics() == std::vector{red}), "the fabric a new document has stays removed");

    const auto refused = [](const std::string& lines) {
        return std::holds_alternative<FileError>(fromText("twintailor 5\n" + lines + "end\n"));
    };
    EXPECT(refused("fabric 3 \"a\" 0.1 256 0 0\n"), "a colour past 255 is refused");
    EXPECT(refused("fabric 3 \"a\" 0.1 1 2 3 physics 1 5 0.3\n"), "a weight past its limits is refused");
    EXPECT(refused("fabric 3 \"a\" 0.1 1 2 3 physics 200 5 nan\n"), "and a friction that is no number");
    EXPECT(refused("fabric 3 \"a\" 0.1 1 2 3 physics 200 5 0.3 stretch 1 2 51\n"), "a bias stretch past its limits is refused");
    EXPECT(refused("fabric 3 \"a\" 0.1 1 2 3 physics 200 5 0.3 damping -1\n"), "and a damping that would speed it up");
    EXPECT(refused("fabric 0 \"a\" 0.1 1 2 3\nfabric 0 \"b\" 0.1 1 2 3\n"), "two fabrics with one id are refused");
    EXPECT(refused("panel 4 \"a\" 0 0 0 0\npanelfabric 9\n"), "a panel cut from a fabric that is not there is refused");
}

TEST_CASE("a panel's grain is saved and read back; a panel with none of its own writes nothing") {
    Document doc;
    const PanelId bias = doc.add(Panel{.name = "bias", .grain = -45.0});
    const PanelId plain = doc.add(Panel{.name = "plain"});
    const std::string text = toText(doc);
    const std::variant<SavedScene, FileError> opened = fromText(text);
    REQUIRE(std::holds_alternative<SavedScene>(opened));
    const Document& read = std::get<SavedScene>(opened).document;
    EXPECT((read.get(bias).grain == -45.0 && !read.get(plain).grain && toText(read) == text), "as it was, and written the same again");
    EXPECT(std::holds_alternative<FileError>(fromText("twintailor 5\ngrain 45\nend\n")), "a grain of no panel is refused");
    EXPECT(std::holds_alternative<FileError>(fromText("twintailor 5\npanel 4 \"a\" 0 0 0 0\ngrain inf\nend\n")),
           "and one that is no angle");
}

TEST_CASE(
    "how far down pleats are stitched is saved; pleats written before it was a number are read stitched down to their hip line, as they were") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats =
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1_cm, .hipDown = 8_cm, .hipWidth = 26_cm, .stitchedDown = 5_cm});
    const auto read = [](const std::string& text) {
        std::variant<SavedScene, FileError> scene = fromText(text);
        REQUIRE(std::holds_alternative<SavedScene>(scene));
        return std::get<SavedScene>(std::move(scene)).document;
    };
    const std::string text = toText(doc);
    EXPECT((asNumber(read(text).get(pleats).stitchedDown) == 5.0 && toText(read(text)) == text),
           "5 cm is read as 5 cm, and written the same again");
    // The line as it was written before: four numbers, the last the hip line's width.
    const std::size_t line = text.find(" Pleats 1 8 ");
    const std::size_t last = text.find(" n 5 n 180 n 1 n 0 ", line);
    REQUIRE((line != std::string::npos && last != std::string::npos));
    const std::string before = text.substr(0, line) + " Pleats 1 4 " + text.substr(line + 12, last - line - 12) + text.substr(last + 18);
    EXPECT((asNumber(read(before).get(pleats).stitchedDown) == 8.0),
           "a Pleats line without it was stitched down to the hip line, and still is");
}

TEST_CASE(
    "how a Pleats layer presses its folds is saved, and a crease on one fold with the fold's name; pleats written before are read folded flat and held, as they were") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats =
        doc.add(panel, Pleats{.edge = rect.top(), .count = 4, .depth = 1_cm, .angle = 150_deg, .hold = 0.5, .opens = 40_deg});
    const OpRef<Crease> own = doc.add(panel, Crease{.line = pleats.innerFold(3), .angle = 90_deg});
    const auto read = [](const std::string& text) {
        std::variant<SavedScene, FileError> scene = fromText(text);
        REQUIRE(std::holds_alternative<SavedScene>(scene));
        return std::get<SavedScene>(std::move(scene)).document;
    };
    const std::string text = toText(doc);
    const Document again = read(text);
    EXPECT((toText(again) == text), "it writes the same text again");
    EXPECT((asNumber(again.get(pleats).angle) == 150.0 && asNumber(again.get(pleats).hold) == 0.5 &&
            asNumber(again.get(pleats).opens) == 40.0),
           "the layer's angle, hold and opening are back");
    EXPECT((again.get(own).line == pleats.innerFold(3) && text.find(std::format(" 1 f {} 6", pleats.id.value)) != std::string::npos),
           "and the crease is on the inner fold of the third pleat: fold 6 of the layer");
    // The line as it was written before: five numbers, the last how far down they are stitched.
    const std::size_t line = text.find(" Pleats 1 8 ");
    const std::size_t last = text.find(" n 150 n 0.5 n 40 ", line);
    REQUIRE((line != std::string::npos && last != std::string::npos));
    const Document before = read(text.substr(0, line) + " Pleats 1 5 " + text.substr(line + 12, last - line - 12) + text.substr(last + 17));
    EXPECT((asNumber(before.get(pleats).angle) == 180.0 && asNumber(before.get(pleats).hold) == 1.0 &&
            asNumber(before.get(pleats).opens) == 0.0),
           "a Pleats line without them folds flat, holds, and opens by nothing");
}
