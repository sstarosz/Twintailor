// Performance of the core and the simulation: evaluating, meshing and
// stepping the cloth, judged against tests/benchmarks/baselines/CoreAndSim.txt.
// See tests/benchmarks/Perf.h for how times are judged. The trousers are the
// sample (session::samples), stepped on the project's avatar (Avatar.h).

#include <cmath>
#include <cstdio>
#include <format>
#include <iterator>
#include <string>
#include <vector>

#include "Avatar.h"
#include "Lines.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/ObjRead.h"
#include "Perf.h"

using namespace twintailor;
using namespace twintailor::sim;

namespace {

// A garment the size of a skirt: front and back, sewn down both sides.
Document skirt() {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 120});
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = waist / 2, .height = 80_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = waist / 2, .height = 80_cm});
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.add(Seam::between({front, frontRect.left()}, {back, backRect.right()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 90, 26}, .wrap = 100});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 90, -26}, .turn = 180, .wrap = 100});
    return doc;
}

// Many panels with many kinds of operation, to time evaluation.
Document manyPanels() {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 30});
    const Param ease = doc.add(Parameter{.name = "ease", .value = width / 10 + 1});
    for (int i = 0; i < 40; ++i) {
        const PanelId panel = doc.add(Panel{.name = "panel"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = width + ease, .height = 50_cm});
        doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {8, 6}, .endHandle = {-8, 6}});
        doc.add(panel, AdjustPoint{.corner = rect.bottomRight(), .dx = ease, .dy = 0_cm});
        const OpRef<LineBetween> line = lineOnEdges(doc, panel, EdgePoint{rect.left(), 0.3}, EdgePoint{rect.right(), 0.4});
        const OpRef<Cut> cut = doc.add(panel, Cut{.along = line.line(), .keep = Cut::Side::Right});
        doc.add(panel, Mirror{.across = cut.farPart(rect.left())});
    }
    return doc;
}

// A closed, smooth surface with about as many triangles as an avatar: an
// egg 30 cm wide and 60 cm tall, standing at chest height.
BodySurface egg(int around = 140,
                int rings = 70) {
    BodySurface surface;
    for (int r = 0; r <= rings; ++r) {
        for (int a = 0; a < around; ++a) {
            const double up = pi * r / rings;
            const double turn = 2.0 * pi * a / around;
            surface.points.push_back(
                {15.0 * std::sin(up) * std::cos(turn), 100.0 - 30.0 * std::cos(up), 12.0 * std::sin(up) * std::sin(turn)});
        }
    }
    const auto at = [&](int r, int a) { return static_cast<uint32_t>(r * around + a % around); };
    for (int r = 0; r < rings; ++r) {
        for (int a = 0; a < around; ++a) {
            surface.triangles.push_back({at(r, a), at(r + 1, a + 1), at(r + 1, a)});
            surface.triangles.push_back({at(r, a), at(r, a + 1), at(r + 1, a + 1)});
        }
    }
    return surface;
}

// A surface as the text of an OBJ file, with a UV and a normal for every
// point, as modelling programs write one.
std::string objText(const BodySurface& surface) {
    std::string text;
    auto out = std::back_inserter(text);
    for (const Vec3& p : surface.points) {
        std::format_to(out, "v {:.6f} {:.6f} {:.6f}\n", p.x, p.y, p.z);
    }
    for (const Vec3& p : surface.points) {
        std::format_to(out, "vt {:.6f} {:.6f}\n", p.x / 100.0, p.y / 100.0);
    }
    for (const Vec3& p : surface.points) {
        std::format_to(out, "vn {:.6f} {:.6f} {:.6f}\n", p.x / 100.0, 0.0, p.z / 100.0);
    }
    for (const auto& t : surface.triangles) {
        std::format_to(out, "f {0}/{0}/{0} {1}/{1}/{1} {2}/{2}/{2}\n", t[0] + 1, t[1] + 1, t[2] + 1);
    }
    return text;
}

}  // namespace

int main(int argc,
         char** argv) {
    perf::Report report(argc, argv);
    if (!report.worthRunning()) {
        return 0;
    }

    // ---- Core ----
    const Document many = manyPanels();
    report.time("evaluate 40 panels of 6 operations", 12.0, [&] { evaluate(many); });
    report.time("copy that document (an undo step)", 0.5, [&] {
        const Document copy = many;
        (void)copy;
    });
    report.time("write it as text", 3.0, [&] { toText(many); });
    const std::string text = toText(many);
    report.time("read it back", 4.0, [&] { fromText(text); });

    // ---- Meshing ----
    const Document doc = skirt();
    const Result shapes = evaluate(doc);
    report.time("mesh the skirt at 2 cm (2,800 particles)", 25.0, [&] { meshOf(doc, shapes, {.particleDistance = 2_cm}); });
    report.time("mesh the skirt at 1 cm (10,600 particles)", 220.0, [&] { meshOf(doc, shapes, {.particleDistance = 1_cm}); }, 3);
    // One large panel, drawn as a quarter and mirrored twice: many spots inside a long outline.
    Document large;
    const PanelId cloak = large.add(Panel{.name = "large"});
    const OpRef<Rect> quarter = large.add(cloak, Rect{.width = 60_cm, .height = 80_cm});
    large.add(cloak, Mirror{.across = quarter.left()});
    large.add(cloak, Mirror{.across = quarter.bottom()});
    const Result outline = evaluate(large);
    report.time(
        "mesh a 120 x 160 cm panel at 1 cm (22,200 particles)", 100.0, [&] { meshOf(large, outline, {.particleDistance = 1_cm}); }, 3);
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    report.time("arrange its particles in space", 0.5, [&] { arranged(doc, mesh); });

    // ---- Bodies ----
    const BodySurface surface = egg();
    report.time("prepare a 19,600-triangle body to collide with", 900.0, [&] { const DistanceField field(surface); }, 3);
    const Body scanned = bodyFrom(surface);
    const Body nobody;

    // Choosing an avatar waits for its file to be read: a detailed body, as modelling
    // programs write it, with a UV and a normal for every point.
    const std::string obj = objText(egg(450, 440));
    report.time("read a body's OBJ text, 396,000 triangles", 250.0, [&] { (void)readObj(obj); }, 5);
    const BodySurface detailed = readObj(obj).value();
    report.time("guess its unit and stand it on the floor", 25.0, [&] { imported(detailed, guessImport(detailed)); });
    // After OK the cloth waits for this, with a bar in the status line.
    report.time("prepare that body to collide with", 1500.0, [&] { const DistanceField field(detailed); }, 3);

    // ---- The cloth ----
    // A step is timed on cloth that has been falling for a second, so that it is in contact and its seams are closing.
    const auto step = [&](const Body& body, Behaviour behaviour) {
        Simulator cloth(mesh, arranged(doc, mesh), behaviour);
        for (int i = 0; i < 60; ++i) {
            cloth.step(body);
        }
        return perf::bestMilliseconds([&] { cloth.step(body); }, 40);
    };
    const Behaviour plain;
    Behaviour through;
    through.collidesWithItself = false;
    report.record("cloth step, 2,800 particles, no body", 16.0, step(nobody, plain));
    report.record("cloth step, 2,800 particles, scanned body", 16.0, step(scanned, plain));
    report.record("cloth step, cloth passing through cloth", 15.0, step(scanned, through));
    {
        Simulator cloth(mesh, arranged(doc, mesh));
        for (int i = 0; i < 60; ++i) {
            cloth.step(scanned);
        }
        report.time("carry the cloth over to the same mesh", 6.0, [&] {
            const Simulator carried = Simulator::continued(mesh, arranged(doc, mesh), cloth, mesh);
            (void)carried;
        });
    }
    // One step of a gizmo drag in 3D: the Pleated skirt sample, draped for a second, its front carried a millimetre.
    {
        const Document pleated = session::samples()[10].build();
        const ClothMesh folds = meshOf(pleated, evaluate(pleated));
        const Placement start = arranged(pleated, folds);
        Simulator cloth(folds, start);
        for (int i = 0; i < 60; ++i) {
            cloth.step(scanned);
        }
        const PanelId front = pleated.panels()[1];
        Arrangement there = pleated.get(front).arrangement;
        there.at.x += 0.1;
        const std::vector<Moved> moved{{front, Motion{.before = pleated.get(front).arrangement, .after = there}}};
        report.time("carry a draped pleated skirt's front through space: a step of a gizmo drag", 8.0, [&] {
            const Simulator carried = Simulator::continued(folds, start, cloth, folds, moved);
            (void)carried;
        });
    }

    // ---- The trousers sample on the project's avatar (#54) ----
    // Four panels with eight seams, at the default 2 cm, on the body the
    // samples are draped on: what the owner works with.
    {
        const Document trousers = session::samples()[6].build();
        const Result outlines = evaluate(trousers);
        report.time("mesh the trousers at 2 cm", 25.0, [&] { meshOf(trousers, outlines, {.particleDistance = 2_cm}); });
        const ClothMesh legs = meshOf(trousers, outlines, {.particleDistance = 2_cm});
        std::size_t particles = 0;
        for (const PanelMesh& panel : legs.panels) {
            particles += panel.points.size();
        }
        std::printf("(the trousers have %zu particles)\n", particles);
        const Body& avatar = project::avatar();
        Simulator cloth(legs, arranged(trousers, legs));
        for (int i = 0; i < 60; ++i) {
            cloth.step(avatar);
        }
        report.record("cloth step, the trousers on the avatar", 16.0, perf::bestMilliseconds([&] { cloth.step(avatar); }, 40));
    }
    // ---- What a step costs in each kind of garment, and in which part ----
    for (const auto& [sample, limit] : {std::pair{7, 20.0}, std::pair{9, 20.0}, std::pair{10, 20.0}, std::pair{15, 150.0}}) {
        const session::Sample& garment = session::samples()[static_cast<std::size_t>(sample - 1)];
        const Document worn = garment.build();
        const ClothMesh cut = meshOf(worn, evaluate(worn));
        Simulator cloth(cut, arranged(worn, cut));
        int steps = 0;
        for (const auto& [moment, until] : {std::pair{"being sewn", 30}, std::pair{"worn", 240}}) {
            for (; steps < until; ++steps) {
                cloth.step(project::avatar());
            }
            StepTimes least;
            const double took = perf::bestMilliseconds(
                [&, now = Simulator(cloth)]() mutable {
                    now.step(project::avatar());
                    if (least.particles == 0 || now.lastStep().whole() < least.whole()) {
                        least = now.lastStep();
                    }
                },
                20);
            report.record(std::format("a step, {} {}", garment.name, moment), limit, took);
            for (const StepGroup& group : stepGroups) {
                std::printf("    %-42s %9.3f\n", std::string(group.name).c_str(), least.of(group));
            }
        }
    }
    return report.finish();
}
