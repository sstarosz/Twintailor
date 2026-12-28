// That no work is lost: files that cannot be written or read, copies of unsaved work, crashes, and running out of memory.

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Avatar.h"
#include "Change.h"
#include "Damaged.h"
#include "EmptyFolder.h"
#include "Expect.h"
#include "Limb.h"
#include "Memory.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/session/Autosave.h"
#include "twintailor/session/ChangeRules.h"
#include "twintailor/session/ClothCommands.h"
#include "twintailor/session/CrashDump.h"
#include "twintailor/session/CrashReport.h"
#include "twintailor/session/PlacingCommands.h"
#include "twintailor/session/Samples.h"
#include "twintailor/session/Session.h"
#include "twintailor/session/SettingCommands.h"
#include "twintailor/session/SimulationController.h"
#include "twintailor/session/Threading.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/Export.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

using namespace twintailor::session;
using namespace twintailor;
using tests::emptyFolder;

// ---- Running out of memory ----
// Work on another thread fails, and the program is told and carries on.

namespace {

std::atomic<bool> outOfMemory{false};
std::atomic<std::size_t> tooLarge{4096};  // from this size on nothing can be had
std::atomic<bool> wordy{false};           // the error has many words, which take memory to keep
thread_local bool spared = false;         // the thread the test runs on
thread_local long left = -1;              // how many more allocations this thread gets; negative: any number
thread_local long asked = 0;              // how many this thread has asked for
std::atomic<long> askedByAll{0};          // and all threads together
thread_local long failsAfter = -1;        // after this many more, one allocation of this thread fails; negative: none

struct LongWinded : std::bad_alloc {
    const char* what() const noexcept override { return "a long way of saying that there is no memory left to be had at all"; }
};

// While there is one, nothing large can be had on any thread but this one.
// Small things still can: the library's own bookkeeping for its threads.
struct NoMemoryElsewhere {
    explicit NoMemoryElsewhere(std::size_t from = 4096,
                               bool longWinded = false) {
        spared = true;
        tooLarge = from;
        wordy = longWinded;
        outOfMemory = true;
    }
    ~NoMemoryElsewhere() { outOfMemory = false; }
    NoMemoryElsewhere(const NoMemoryElsewhere&) = delete;
    NoMemoryElsewhere& operator=(const NoMemoryElsewhere&) = delete;
};

// While there is one, nothing large can be had on this thread either.
struct NoMemoryHere {
    explicit NoMemoryHere(std::size_t from) {
        spared = false;
        tooLarge = from;
        wordy = false;
        outOfMemory = true;
    }
    ~NoMemoryHere() { outOfMemory = false; }
    NoMemoryHere(const NoMemoryHere&) = delete;
    NoMemoryHere& operator=(const NoMemoryHere&) = delete;
};

// While there is one, this thread gets so many allocations and then none.
struct MemoryFor {
    explicit MemoryFor(long allocations) { left = allocations; }
    ~MemoryFor() { left = -1; }
    MemoryFor(const MemoryFor&) = delete;
    MemoryFor& operator=(const MemoryFor&) = delete;
};

// While there is one, this thread's allocation after so many fails, and no other: a single
// large piece that cannot be had, with the small ones after it still there.
struct MemoryFailsAt {
    explicit MemoryFailsAt(long after) { failsAfter = after; }
    ~MemoryFailsAt() { failsAfter = -1; }
    MemoryFailsAt(const MemoryFailsAt&) = delete;
    MemoryFailsAt& operator=(const MemoryFailsAt&) = delete;
    static bool failed() { return failsAfter < 0; }  // whether it came to that allocation
};

}  // namespace

void* operator new(std::size_t size) {
    ++asked, ++askedByAll;
    if (left == 0) {
        throw std::bad_alloc();
    }
    if (failsAfter >= 0) {
        --failsAfter;
        if (failsAfter < 0) {
            throw std::bad_alloc();
        }
    }
    if (left > 0) {
        --left;
    }
    if (outOfMemory && !spared && size >= tooLarge) {
        if (wordy) {
            throw LongWinded();
        }
        throw std::bad_alloc();
    }
    if (void* made = std::malloc(size ? size : 1)) {
        return made;
    }
    throw std::bad_alloc();
}
// NOLINTBEGIN(readability-inconsistent-declaration-parameter-name): what is freed is named _Block by Windows
void operator delete(void* made) noexcept { giveBack(made); }
void operator delete(void* made,
                     std::size_t) noexcept {
    giveBack(made);
}
// NOLINTEND(readability-inconsistent-declaration-parameter-name)

namespace {

// A metre square: its mesh, and its cloth, are large things.
struct Square {
    Document doc;
    Param width;
    PanelId panel;
    explicit Square(double side = 100) {
        width = doc.add(Parameter{.name = "width", .value = side});
        panel = doc.add(Panel{.name = "square"});
        doc.add(panel, Rect{.width = width, .height = Expr(side)});
    }
};

// A tetrahedron to wear: working out how to collide with it takes a large grid.
std::shared_ptr<const Avatar> body() {
    return std::make_shared<const Avatar>(Avatar{.name = "body.obj",
                                                 .surface = {.points = {{-20, 0, -20}, {20, 0, -20}, {0, 150, 0}, {0, 0, 20}},
                                                             .triangles = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}}}});
}

// Frames until update() has something to tell, or a few seconds have passed.
std::optional<std::string> told(Session& session) {
    for (int frame = 0; frame < 1000; ++frame) {
        if (std::optional<std::string> news = session.update()) {
            return news;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return std::nullopt;
}

bool says(const std::optional<std::string>& news,
          const char* words) {
    return news && news->contains(words);
}

}  // namespace

TEST_CASE("a body that cannot be worked out is said once; the cloth waits, and the rest goes on") {
    Square start;
    start.doc.setAvatar(body());
    // Nothing of a megabyte or more: the body's grid is far larger, while the threads that mesh the panels
    // side by side need less.
    const NoMemoryElsewhere failing(std::size_t{1} << 20U);
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    const std::optional<std::string> news = told(session);
    EXPECT((says(news, "avatar could not be made ready") && says(news, std::bad_alloc().what())), "told, and why");
    EXPECT((!session.update() && !session.update()), "once");
    EXPECT((!session.bodyReady() && session.bodyProblem() == news && !session.bodyProgress()),
           "no body to collide with, and none being made");
    EXPECT((!session.clothShown() && session.simulating()), "so the cloth waits instead of falling through it");
    EXPECT((tests::change(session, [&](Document& doc) { doc.set(start.width, Expr(90)); })), "and the pattern can still be changed");
    EXPECT((!session.update() && !session.mesh()->panels.empty()), "and meshed");

    // Another avatar is another try.
    REQUIRE(tests::change(session, [](Document& doc) { doc.setAvatar(nullptr); }));
    session.update();
    EXPECT((session.bodyReady() && !session.bodyProblem()), "without the one that failed there is nothing in the way");
}

TEST_CASE("a mesh that cannot be made is said once; the one before stays, and the next change is tried again") {
    Square start;
    Session session(start.doc, Threading::OwnThread);
    const auto frames = [&](auto done) {
        for (int frame = 0; frame < 1000 && !done(); ++frame) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        REQUIRE(done());
    };
    frames([&] { return session.meshesMade() == 1; });
    const std::shared_ptr<const sim::ClothMesh> before = session.mesh();
    {
        const NoMemoryElsewhere failing;
        REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.width, Expr(90)); }));
        const std::optional<std::string> news = told(session);
        EXPECT((says(news, "mesh could not be made") && says(news, "Undo")), "told, with what to do");
        for (int frame = 0; frame < 20; ++frame) {
            EXPECT((!session.update()), "once, and not tried again for the same outlines");
        }
        EXPECT((session.mesh() == before && session.meshesMade() == 1), "the one before stays");
        const std::expected<sim::Obj, std::string> obj = session.obj();
        EXPECT((!obj && says(obj.error(), "mesh could not be made")), "an export does not pass it off as the pattern as it is");
    }
    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.width, Expr(80)); }));
    frames([&] { return session.meshesMade() == 2; });
    EXPECT((session.obj().has_value()), "and all is well again");
}

TEST_CASE("an error on the cloth's thread drops the cloth and is said; the cloth can be started again") {
    const Square start;
    Session session(start.doc, Threading::OwnThread);
    for (int frame = 0; frame < 1000 && session.meshesMade() == 0; ++frame) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(session.meshesMade() == 1);
    {
        const NoMemoryElsewhere failing;
        session.play();
        const std::optional<std::string> news = told(session);
        EXPECT((says(news, "simulation stopped") && says(news, std::bad_alloc().what())), "told, and why");
        EXPECT((!session.clothShown() && !session.simulating()), "the cloth is gone");
        for (int frame = 0; frame < 20; ++frame) {
            EXPECT((!session.update()), "said once");
        }
    }
    session.play();
    for (int frame = 0; frame < 1000 && (!session.clothShown() || session.cloth().state->time <= 0.0); ++frame) {
        EXPECT((!session.update()), "nothing more to tell");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT((session.clothShown() && session.cloth().state->time > 0.0), "and runs again");
}

TEST_CASE("a recovery copy that runs out of memory is a copy that could not be written") {
    const std::string folder = tests::emptyFolder("copy without memory");
    Square start;
    for (int i = 0; i < 200; ++i) {
        start.doc.add(Parameter{.name = "parameter " + std::to_string(i), .value = i});  // a large file
    }
    const Session session(start.doc, Threading::OneStepPerAdvance);
    Autosave autosave(folder, 0.0);
    {
        const NoMemoryElsewhere failing;
        autosave.write(session, "square", "");
        const std::optional<std::string> problem = autosave.wait();
        EXPECT((says(problem, "recovery copy could not be written") && says(problem, std::bad_alloc().what())), "told, and why");
        autosave.write(session, "square", "");
        autosave.forget();  // waits for it, and must not fail with it
    }
    const std::expected<void, std::string> written = autosave.writeNow(session, "square", "");
    EXPECT((written.has_value() && hasRecovery(folder)), "with memory again, it is written at once");
}

TEST_CASE("an avatar file that runs out of memory on one of the cores gives the error to whoever read it") {
    if (std::thread::hardware_concurrency() <= 2) {
        SKIP("with so few cores a file is read on this thread alone");
    }
    // Large enough to be read in many pieces, side by side.
    std::string text = "v 0 0 0\nv 1 0 0\nv 0 1 0\n";
    while (text.size() < 40U << 20) {
        text += "f 1 2 3\n";
    }
    const NoMemoryElsewhere failing;
    CHECK_THROWS_AS(sim::readObj(text), std::bad_alloc);
}

TEST_CASE("an undo or a redo that runs out of memory changes nothing") {
    const Square start;
    Document one = start.doc;
    const long askedFirst = asked;
    const Document moved = std::move(one);
    // A Debug build's containers take memory even to be moved, which they promise cannot fail.
    if (asked != askedFirst) {
        SKIP("in this build running out of memory in a move ends the program, whatever it does");
    }
    for (const bool redoing : {false, true}) {
        for (long allocations = 0;; ++allocations) {
            Editor editor(start.doc);
            REQUIRE(editor.run(SetField{start.width, Expr(90)}));
            if (redoing) {
                REQUIRE(editor.undo());
            }
            const auto width = [&] { return *asNumber(editor.document().get(start.width).value); };
            const double before = redoing ? 100.0 : 90.0;
            const double after = redoing ? 90.0 : 100.0;
            const std::uint64_t step = editor.step();
            bool failed = false;
            try {
                const MemoryFor memory(allocations);
                static_cast<void>(redoing ? editor.redo() : editor.undo());
            } catch (const std::bad_alloc&) {
                failed = true;
            }
            if (!failed) {
                break;
            }
            INFO((redoing ? "redo" : "undo") << " with memory for " << allocations);
            REQUIRE(editor.document().panels().size() == 1);
            EXPECT((width() == before && editor.step() == step && (redoing ? editor.canRedo() : editor.canUndo())),
                   "the document and the history are as they were");
            REQUIRE((redoing ? editor.redo() : editor.undo()));
            EXPECT((width() == after), "and with memory again it is done");
        }
    }
}

TEST_CASE("an error on the cloth's thread whose words cannot be kept is still said, and the program goes on") {
    const Square start;
    Session session(start.doc, Threading::OwnThread);
    for (int frame = 0; frame < 1000 && session.meshesMade() == 0; ++frame) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(session.meshesMade() == 1);
    const NoMemoryElsewhere failing(32, true);
    session.play();
    const std::optional<std::string> news = told(session);
    EXPECT((says(news, "simulation stopped") && says(news, "out of memory")), "told, in words that take no memory");
    EXPECT((!session.clothShown() && !session.simulating()), "the cloth is gone");
}

TEST_CASE("a cloth that failed before a restore reached it is still told of") {
    const Square start;
    const auto mesh = std::make_shared<const sim::ClothMesh>(sim::meshOf(start.doc, evaluate(start.doc)));
    const sim::Placement at = sim::arranged(start.doc, *mesh);
    SimulationController simulation(Threading::OwnThread);
    ClothNews news;
    {
        const NoMemoryElsewhere failing;
        simulation.start(mesh, at, {});
        simulation.waitForChanges();
    }
    // Not heard of yet, and an undo hands a drape back.
    simulation.restore(mesh, at, 0.0, false);
    simulation.waitForChanges();
    EXPECT((simulation.fetch(news) && news.failed && news.problem == std::bad_alloc().what()), "told, and why");
}

namespace {

// Whether this build's containers take memory even to be moved, which they promise cannot fail:
// running out of it there ends the program, whatever it does.
bool movingTakesMemory(const Document& doc) {
    Document one = doc;
    const long askedFirst = asked;
    const Document moved = std::move(one);
    return asked != askedFirst;
}

}  // namespace

// #194
TEST_CASE("a change that runs out of memory while the outlines are worked out changes nothing, and says so") {
    const Square start;
    if (movingTakesMemory(start.doc)) {
        SKIP("in this build running out of memory in a move ends the program");
    }
    std::size_t refused = 0;
    for (long after = 0;; ++after) {
        Editor editor(start.doc);
        const std::uint64_t step = editor.step();
        // A change that may break things: it would be taken with whatever the outlines came to.
        std::optional<std::expected<void, std::string>> done;
        bool reached = false;
        {
            const MemoryFailsAt memory(after);
            done = editor.change([&](Document& doc) { doc.set(start.width, Expr(90)); }, {.ifItBreaks = IfItBreaks::Allow});
            reached = MemoryFailsAt::failed();
        }
        if (!reached) {
            break;
        }
        INFO("the allocation after " << after);
        REQUIRE((editor.shapes().panels.size() == 1 && editor.shapes().ok()));
        if (*done) {
            continue;  // what failed was not needed
        }
        ++refused;
        EXPECT((done->error().contains("not enough memory")), done->error());
        EXPECT((*asNumber(editor.document().get(start.width).value) == 100.0 && editor.step() == step && !editor.canUndo()),
               "the document and the history are as they were");
    }
    EXPECT((refused > 0), "some of them could not be done");
}

// #194
TEST_CASE("an undo, a redo or an opening that runs out of memory keeps the outlines as they were") {
    const Square start;
    if (movingTakesMemory(start.doc)) {
        SKIP("in this build running out of memory in a move ends the program");
    }
    for (const int what : {0, 1, 2}) {  // undo, redo, another document
        for (long after = 0;; ++after) {
            Editor editor(start.doc);
            REQUIRE(editor.run(SetField{start.width, Expr(90)}));
            if (what == 1) {
                REQUIRE(editor.undo());
            }
            Document other = start.doc;
            other.set(start.width, Expr(70));
            const double before = *asNumber(editor.document().get(start.width).value);
            const std::uint64_t version = editor.version();
            bool failed = false;
            bool reached = false;
            {
                const MemoryFailsAt memory(after);
                try {
                    if (what == 0) {
                        static_cast<void>(editor.undo());
                    } else if (what == 1) {
                        static_cast<void>(editor.redo());
                    } else {
                        editor.replace(std::move(other));
                    }
                } catch (const std::bad_alloc&) {
                    failed = true;
                }
                reached = MemoryFailsAt::failed();
            }
            if (!reached) {
                break;
            }
            INFO("case " << what << ", the allocation after " << after);
            REQUIRE((editor.shapes().panels.size() == 1 && editor.shapes().ok()));
            if (failed) {
                EXPECT((*asNumber(editor.document().get(start.width).value) == before && editor.version() == version),
                       "nothing is changed");
            }
        }
    }
}

// #157
TEST_CASE("a pattern that runs out of memory while it is opened keeps the one that is open, and its cloth") {
    const Square start;
    if (movingTakesMemory(start.doc)) {
        SKIP("in this build running out of memory in a move ends the program");
    }
    Square other;
    other.doc.set(other.width, Expr(70));
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    for (int frame = 0; frame < 5; ++frame) {
        session.update();
    }
    REQUIRE(session.clothShown());
    const double time = session.cloth().state->time;
    Document next = other.doc;  // copied while there is memory
    bool opened = true;
    {
        const MemoryFailsAt memory(0);  // the first the opening asks for
        opened = session.open(std::move(next));
        REQUIRE(memory.failed());
    }
    EXPECT((!opened), "it says that it was not opened");
    EXPECT((*asNumber(session.document().get(start.width).value) == 100.0), "the pattern is the one that was open");
    EXPECT((session.clothShown() && session.cloth().state->time == time), "and its cloth hangs as it did");
}

// #193
TEST_CASE("a mesh that cannot be made as a panel is removed is said; the rest of the cloth stays, and the program goes on",
          "[slow]") {
    Square start;
    const PanelId second = start.doc.add(Panel{.name = "second", .at = {150, 0}});
    start.doc.add(second, Rect{.width = 50_cm, .height = 50_cm});
    if (movingTakesMemory(start.doc)) {
        SKIP("in this build running out of memory in a move ends the program");
    }
    std::size_t told = 0;
    for (long after = 0; after < 40; ++after) {
        Session session(start.doc, Threading::OneStepPerAdvance);
        session.update();
        REQUIRE(session.mesh()->panels.size() == 2);
        REQUIRE((tests::change(session, [&](Document& doc) { doc.remove(second); })));
        std::optional<std::string> news;
        {
            const MemoryFailsAt memory(after);
            try {
                news = session.update();
            } catch (const std::bad_alloc&) {
                continue;  // outside the mesher: not what this is about
            }
        }
        if (!says(news, "mesh could not be made")) {
            continue;
        }
        ++told;
        INFO("the allocation after " << after);
        EXPECT((session.mesh()->panels.size() == 1 && session.mesh()->panels[0].panel == start.panel &&
                !session.mesh()->panels[0].triangles.empty()),
               "the mesh holds the panel that is left, as it was");
        EXPECT((!session.obj().has_value()), "an export does not pass it off as the pattern as it is");
        REQUIRE((tests::change(session, [&](Document& doc) { doc.set(start.width, Expr(90)); })));
        EXPECT((!session.update() && session.obj().has_value()), "and the next change is meshed");
    }
    EXPECT((told > 0), "the mesher ran out of memory and said so");
}

TEST_CASE("running out of memory while a panel is meshed is told as that, not as an outline that crosses itself") {
    const Square start(20);  // small: the mesh is made once for every allocation it takes
    if (movingTakesMemory(start.doc)) {
        SKIP("in this build running out of memory in a move ends the program");
    }
    const Result shapes = evaluate(start.doc);
    for (long after = 0;; ++after) {
        bool failed = false;
        bool reached = false;
        std::string problem;
        {
            const MemoryFailsAt memory(after);
            try {
                const sim::ClothMesh mesh = sim::meshOf(start.doc, shapes);
                reached = MemoryFailsAt::failed();
                if (reached && !mesh.panels.empty()) {
                    problem.swap(const_cast<std::string&>(mesh.panels[0].problem));  // NOLINT: takes no memory
                }
            } catch (const std::bad_alloc&) {
                failed = reached = true;
            }
        }
        if (!reached) {
            break;
        }
        INFO("the allocation after " << after);
        REQUIRE((failed || problem.empty()));
    }
}

// #157
TEST_CASE("a pattern file that runs out of memory while it is read is never opened in part") {
    Square start;
    for (int i = 0; i < 2000; ++i) {
        start.doc.add(Parameter{.name = "parameter " + std::to_string(i), .value = i});  // a large file
    }
    const std::string path = tests::emptyFolder("large file") + "/large.twintail";
    REQUIRE(save(start.doc, path).empty());
    const std::string whole = toText(start.doc);
    for (const std::size_t from : {std::size_t{512}, std::size_t{4096}, std::size_t{32768}}) {
        INFO("nothing of " << from << " bytes or more");
        std::optional<std::variant<SavedScene, FileError>> opened;
        try {
            const NoMemoryHere failing(from);
            opened = open(path);
        } catch (const std::bad_alloc&) {  // NOLINT(bugprone-empty-catch): as a whole: nothing was opened
        }
        if (!opened) {
            continue;
        }
        const SavedScene* scene = std::get_if<SavedScene>(&*opened);
        EXPECT((scene && toText(scene->document) == whole), "what is opened is the whole file, and the file is not blamed for the memory");
    }
}

TEST_CASE("cloth that falls over a body asks for no more memory each time more of it comes near the skin") {
    const Square square(60);
    const std::shared_ptr<const Avatar> worn = body();
    const sim::Body on = sim::bodyFrom(worn->surface);
    const sim::ClothMesh mesh = sim::meshOf(square.doc, evaluate(square.doc));
    sim::Placement start(1);
    for (const Vec2 at : mesh.panels[0].points) {
        start[0].push_back({at.x - 30.0, 152.0, at.y - 30.0});
    }
    sim::Simulator cloth(mesh, start, {.collidesWithItself = false});  // the lists of cloth near cloth grow too, as it folds
    for (int step = 0; step < 10; ++step) {
        cloth.step(on);
    }
    const long before = askedByAll;
    for (int step = 0; step < 60; ++step) {
        cloth.step(on);
    }
    const long asks = askedByAll - before;
    std::printf("      in 60 steps the cloth asked for memory %ld times\n", asks);
    EXPECT((asks < 6), "less than once in ten steps");
}

TEST_CASE("cloth that falls into a heap asks for no memory after its first step, though it folds more and more") {
    const Square square(60);
    const sim::ClothMesh mesh = sim::meshOf(square.doc, evaluate(square.doc));
    sim::Placement start(1);
    for (const Vec2 at : mesh.panels[0].points) {
        start[0].push_back({at.x - 30.0, at.y + 1.0, 0.01 * at.x});  // upright
    }
    sim::Simulator cloth(mesh, start);
    cloth.step(sim::Body{});
    const long before = askedByAll;
    for (int step = 0; step < 120; ++step) {
        cloth.step(sim::Body{});
    }
    const long asks = askedByAll - before;
    std::printf("      falling into a heap for 120 steps the cloth asked for memory %ld times\n", asks);
    EXPECT((asks == 0), "not once");
}

TEST_CASE(
    "two cloths worked on at once, so that the workers are busy with the other's, start no threads of their own: they ask for no memory in a step") {
    const Square square(60);
    const sim::ClothMesh mesh = sim::meshOf(square.doc, evaluate(square.doc));
    sim::Placement start(1);
    for (const Vec2 at : mesh.panels[0].points) {
        start[0].push_back({at.x - 30.0, 152.0, at.y - 30.0});
    }
    std::array<sim::Simulator, 2> cloths{sim::Simulator(mesh, start), sim::Simulator(mesh, start)};
    const auto bothGo = [&](int steps) {
        const auto go = [&, steps](sim::Simulator& cloth) {
            const sim::Body nothing;
            for (int step = 0; step < steps; ++step) {
                cloth.step(nothing);
            }
        };
        const std::jthread other([&] { go(cloths[1]); });
        go(cloths[0]);
    };
    bothGo(10);
    const long before = askedByAll;
    bothGo(30);
    const long asks = askedByAll - before;
    std::printf("      in 30 steps two cloths side by side asked for memory %ld times\n", asks);
    EXPECT((asks < 30), "less than once in a step, the start of this test's own thread with them");
}

TEST_CASE("cloth finer than the search for cloth nearby looks far soon asks for no memory again once a panel was left out and taken back") {
    Document doc;
    for (const double at : {3.0, -3.0}) {
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        doc.add(panel, Rect{.width = 20_cm, .height = 25_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {at, 20.0 + at, at}, .tilt = 80.0 + at});
    }
    const sim::ClothMesh mesh = sim::meshOf(doc, evaluate(doc), {.particleDistance = 0.9_cm});
    sim::Simulator cloth(mesh, sim::arranged(doc, mesh));
    const auto asksIn = [&](int steps) {
        const long before = askedByAll;
        for (int step = 0; step < steps; ++step) {
            cloth.step(sim::Body{});
        }
        return askedByAll - before;
    };
    asksIn(60);
    cloth.leaveOut({1});
    asksIn(5);
    cloth.leaveOut({});
    const long first = asksIn(20);
    const long later = asksIn(40);
    std::printf("      taken back, the cloth asked for memory %ld times in 20 steps and %ld times in the next 40\n", first, later);
    EXPECT((later < 6), "less than once in ten steps");
}

// ---- The copy of unsaved work ----

namespace {

struct Band {
    Document doc;
    Param waist;
    PanelId panel;
    Band() {
        waist = doc.add(Parameter{.name = "waist", .value = 80});
        panel = doc.add(Panel{.name = "band"});
        doc.add(panel, Rect{.width = waist, .height = 4_cm});
    }
};

// An avatar made in memory, as one read from a file is: a ball at chest height.
std::shared_ptr<const Avatar> ball(double radius) {
    return std::make_shared<const Avatar>(sim::avatarOf(tests::limb({0, 100, 0}, {0, 100, 0}, radius, radius), "ball.obj"));
}

// A band being worked on, and the copy of it in a folder of its own.
struct Copied {
    std::string folder;
    Band start;
    Session session;
    Autosave autosave{folder};
    explicit Copied(const char* name,
                    Band band = {})
        : folder(emptyFolder(name)), start(std::move(band)), session(start.doc, Threading::OneStepPerAdvance) {}
    // A frame of the program, and the copy it began written.
    void frame(double now = 0.0) {
        session.update();
        const std::optional<std::string> problem = autosave.update(session, now, "band", "C:/patterns/band.twintail");
        EXPECT((!problem && !autosave.wait()), "no problem");
    }
    void waist(int to) { REQUIRE(session.run(SetField{start.waist, Expr(to)})); }
    std::optional<double> copiedWaist() const {
        const std::expected<Recovery, std::string> copy = readRecovery(folder);
        REQUIRE(copy);
        return asNumber(copy->scene.document.get(start.waist).value);
    }
    SceneState copiedState() const {
        const std::expected<Recovery, std::string> copy = readRecovery(folder);
        REQUIRE(copy);
        return copy->scene.state;
    }
    void removeFiles() const {
        for (const auto& file : std::filesystem::directory_iterator(filePath(folder))) {
            std::filesystem::remove(file.path());
        }
    }
};

}  // namespace

TEST_CASE("a copy is written after each change, with whose it is, and goes when the work is saved") {
    Copied band("change");
    Session& session = band.session;
    band.frame();
    EXPECT((!hasRecovery(band.folder)), "saved work needs no copy");

    band.waist(90);
    band.frame();
    REQUIRE(hasRecovery(band.folder));
    const std::expected<Recovery, std::string> copy = readRecovery(band.folder);
    REQUIRE(copy);
    EXPECT((copy->title == "band" && copy->path == "C:/patterns/band.twintail"), "whose it is");
    EXPECT((band.copiedWaist() == 90.0), "the change, at once");
    band.waist(100);
    band.frame();
    EXPECT((band.copiedWaist() == 100.0), "and the next one");
    REQUIRE(session.undo());
    band.frame();
    EXPECT((band.copiedWaist() == 90.0), "an undo is a change too");

    band.removeFiles();
    band.frame();
    EXPECT((!hasRecovery(band.folder)), "work that has not changed since is not written again");

    session.setPanelShown(band.start.panel, false);
    band.frame();
    EXPECT((hasRecovery(band.folder) && band.copiedState().hidden.size() == 1), "what is hidden is part of the work");

    session.markSaved();
    band.frame();
    EXPECT((!hasRecovery(band.folder) && std::filesystem::is_empty(filePath(band.folder))), "saved, the copy goes");
}

TEST_CASE("what an unfinished edit changes is copied when it is finished, or after the wait") {
    Copied band("edit");
    Session& session = band.session;
    const Edit drag = session.begin();
    REQUIRE(session.preview(drag, SetField{band.start.waist, Expr(90)}));
    band.frame(0.0);
    band.frame(29.0);
    EXPECT((!hasRecovery(band.folder)), "a drag that goes on is not copied");
    session.commit(drag);
    band.frame(29.0);
    EXPECT((band.copiedWaist() == 90.0), "finished, it is copied at once");

    const Edit longer = session.begin();
    REQUIRE(session.preview(longer, SetField{band.start.waist, Expr(100)}));
    band.frame(40.0);
    EXPECT((band.copiedWaist() == 90.0), "not yet");
    band.frame(70.0);
    EXPECT((band.copiedWaist() == 100.0), "going on for the wait, it is copied all the same");
    REQUIRE(session.cancel(longer));
    band.frame(70.0);
    EXPECT((band.copiedWaist() == 90.0), "and taken back, so is the copy");
}

TEST_CASE("the cloth is copied as it comes to rest, not as it moves") {
    Copied band("cloth");
    Session& session = band.session;
    band.waist(90);
    band.frame();
    session.play();
    for (int i = 0; i < 20; ++i) {
        band.frame();
    }
    EXPECT((!band.copiedState().drape), "the cloth in motion writes nothing: the copy from before Play stays");

    band.waist(100);  // the change pauses the cloth
    band.frame();
    REQUIRE(band.copiedState().drape);
    const double atChange = band.copiedState().drape->time;
    session.play();
    for (int i = 0; i < 10; ++i) {
        band.frame();
    }
    EXPECT((band.copiedState().drape->time == atChange),
           "a change while it plays is copied, with the cloth of that moment; played on, the copy waits");

    session.pause();
    band.frame();
    band.frame();
    const double paused = session.cloth().state->time;
    EXPECT((paused > atChange && band.copiedState().drape->time == paused), "paused, the cloth is copied");

    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{band.start.panel, 0, session.cloth().state->positions.front()[0] + Vec3{0, 0, 10}}));
    for (int i = 0; i < 10; ++i) {
        band.frame();
    }
    EXPECT((band.copiedState().drape->time == paused), "not while it is pulled");
    session.commit(pull);
    band.frame();
    band.frame();
    EXPECT((session.cloth().state->time > paused && band.copiedState().drape->time == session.cloth().state->time), "let go, it is");

    REQUIRE(session.run(ResetCloth{}));
    band.frame();
    EXPECT((!band.copiedState().drape), "a Reset is copied");
    REQUIRE(session.undo());
    band.frame();
    band.frame();
    EXPECT((band.copiedState().drape.has_value()), "and its undo");
}

TEST_CASE("the cloth is copied when it rests while it plays") {
    Copied band("resting");
    Session& session = band.session;
    band.waist(90);
    band.frame();
    session.play();
    for (int i = 0; i < 1200 && !session.cloth().resting; ++i) {
        band.frame();
    }
    REQUIRE(session.cloth().resting);
    band.frame();
    band.frame();
    EXPECT((session.simulating() && band.copiedState().drape && band.copiedState().drape->time == session.cloth().state->time),
           "still playing, the cloth at rest is copied");
}

TEST_CASE("the avatar of a copy is in a file of its own, written only when it is another one") {
    const std::shared_ptr<const Avatar> small = ball(15);
    const std::shared_ptr<const Avatar> large = ball(25);
    Band start;
    start.doc.setAvatar(small);
    Copied band("avatar", start);
    Session& session = band.session;
    const auto in = [&](const char* name) { return filePath(band.folder + "/" + name); };
    const auto there = [&](const char* name) { return std::filesystem::exists(in(name)); };
    const auto copied = [&] {
        const std::expected<Recovery, std::string> copy = readRecovery(band.folder);
        REQUIRE(copy);
        return copy->scene.document.avatar();
    };

    band.waist(90);
    band.frame();
    REQUIRE((there("pattern-1.twintail") && there("avatar-1.twintail")));
    EXPECT((copied() && *copied() == *small), "put together again, the avatar is the one of the pattern");
    EXPECT((std::filesystem::file_size(in("pattern-1.twintail")) < std::filesystem::file_size(in("avatar-1.twintail")) / 4),
           "and is not in the pattern's file");

    const auto longAgo = std::filesystem::last_write_time(in("avatar-1.twintail")) - std::chrono::hours(24);
    std::filesystem::last_write_time(in("avatar-1.twintail"), longAgo);
    band.waist(100);
    band.frame();
    EXPECT((band.copiedWaist() == 100.0 && std::filesystem::last_write_time(in("avatar-1.twintail")) == longAgo),
           "a change of the pattern leaves the avatar's file");

    REQUIRE(session.run(SetAvatar{large}));
    band.frame();
    EXPECT((there("pattern-2.twintail") && there("avatar-2.twintail") && !there("pattern-1.twintail") && !there("avatar-1.twintail")),
           "another avatar is another pair of files, and the old pair goes");
    EXPECT((*copied() == *large), "with the other avatar");
    REQUIRE(session.run(SetAvatar{}));
    band.frame();
    EXPECT((!copied()), "or with none");
    REQUIRE(session.undo());
    band.frame();
    EXPECT((copied() && *copied() == *large), "and undone, with it again");
}

TEST_CASE("the newest whole copy is read") {
    Band start;
    start.doc.setAvatar(ball(15));
    Copied band("newest", start);
    band.waist(90);
    band.frame();
    REQUIRE(band.copiedWaist() == 90.0);

    // Another Autosave in the folder counts on from what is there.
    Autosave next(band.folder);
    band.waist(100);
    next.write(band.session, "band", "");
    REQUIRE(!next.wait());
    EXPECT((band.copiedWaist() == 100.0), "so that its copy is the newest");

    std::ofstream(filePath(band.folder + "/avatar-9.twintail")) << "half";
    EXPECT((band.copiedWaist() == 100.0), "an avatar's file with no pattern, as a stop between the two leaves, is passed over");
    std::filesystem::remove(filePath(band.folder + "/avatar-2.twintail"));
    const std::expected<Recovery, std::string> without = readRecovery(band.folder);
    EXPECT((!without && without.error().contains("avatar")), "a copy without its avatar says so");
    next.write(band.session, "band", "");
    REQUIRE(!next.wait());
    EXPECT((readRecovery(band.folder).has_value()), "and the next copy writes the avatar again");
}

TEST_CASE("a copy that could not be written is tried again after the wait") {
    const std::string folder = emptyFolder("later") + "/not there yet";
    Band start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    REQUIRE(session.run(SetField{start.waist, Expr(90)}));
    Autosave autosave(folder, 30.0);
    const auto update = [&](double now) {
        (void)autosave.update(session, now, "band", "");
        (void)autosave.wait();
    };
    update(0.0);
    std::filesystem::create_directories(filePath(folder));
    update(10.0);
    update(39.0);
    EXPECT((!hasRecovery(folder)), "not at once, and not again and again");
    update(40.0);
    EXPECT((hasRecovery(folder)), "after the wait");
}

TEST_CASE("a copy stays when the program stops, goes when forgotten, and one that cannot be written is told once") {
    const std::string folder = emptyFolder("stays");
    Band start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    REQUIRE(session.run(SetField{start.waist, Expr(90)}));
    {
        Autosave autosave(folder, 0.0);
        REQUIRE(!autosave.update(session, 0.0, "band", ""));
    }
    EXPECT((hasRecovery(folder)), "gone without being told to forget, the copy is on disk, whole");
    const std::expected<Recovery, std::string> copy = readRecovery(folder);
    EXPECT((copy && copy->path.empty()), "a pattern that never had a file");
    {
        Autosave autosave(folder, 0.0);
        autosave.forget();
        EXPECT((!hasRecovery(folder) && std::filesystem::is_empty(filePath(folder))), "forgotten, nothing is left");
    }

    std::ofstream(filePath(folder + "/pattern-1.twintail")) << "broken";
    EXPECT((!readRecovery(folder)), "a copy that cannot be read says so");

    Autosave autosave(folder + "/no such folder", 0.0);
    autosave.write(session, "band", "");
    const std::optional<std::string> first = autosave.wait();
    EXPECT((first && first->contains("recovery copy")), "why there is none");
    autosave.write(session, "band", "");
    EXPECT((!autosave.wait()), "said once");
}

// ---- Saving over a file another program holds ----
// A file that is being read cannot be replaced, on Windows only.

namespace {

std::string textOf(const std::string& path) {
    const std::ifstream file(filePath(path), std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

Document band(double waist) {
    Document doc;
    const Param width = doc.add(Parameter{.name = "waist", .value = waist});
    const PanelId panel = doc.add(Panel{.name = "band"});
    doc.add(panel, Rect{.width = width, .height = 4_cm});
    return doc;
}

}  // namespace

TEST_CASE("any text is written whole in the place of the old file, with nothing left beside it") {
    const std::string folder = emptyFolder("text");
    const std::string path = folder + "/shirt.obj";
    REQUIRE(writeFile(path, "first").empty());
    EXPECT(writeFile(path, "v 0 0 0\n").empty(), "the old file is replaced");
    EXPECT(textOf(path) == "v 0 0 0\n", "byte for byte");
    EXPECT(std::distance(std::filesystem::directory_iterator(filePath(folder)), std::filesystem::directory_iterator{}) == 1,
           "and nothing beside it");
    EXPECT(!writeFile(folder + "/no such folder/shirt.obj", "x").empty(), "where it cannot be written, why is said");
}

TEST_CASE("a file that another program holds for a moment is saved") {
    const std::string path = emptyFolder("moment") + "/band.twintail";
    REQUIRE(save(band(80), path).empty());

    std::ifstream held(filePath(path), std::ios::binary);
    REQUIRE(held.is_open());
    std::thread other([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        held.close();
    });
    const std::string problem = save(band(90), path);
    other.join();

    EXPECT((problem.empty()), "it is saved once the file is let go: " + problem);
    EXPECT((textOf(path) == toText(band(90))), "the file holds the new work");
    EXPECT((!std::filesystem::exists(filePath(path + ".saving"))), "nothing is left beside it");
}

#ifdef _WIN32
TEST_CASE("a file that stays held is not replaced, and saving says why") {
    const std::string path = emptyFolder("held") + "/band.twintail";
    REQUIRE(save(band(80), path).empty());

    const std::ifstream held(filePath(path), std::ios::binary);
    REQUIRE(held.is_open());
    const std::string problem = save(band(90), path);

    EXPECT((problem == "could not replace \"" + path + "\": it may be read-only or open in another program"), "why: " + problem);
    EXPECT((textOf(path) == toText(band(80))), "the old work is as it was");
    EXPECT((!std::filesystem::exists(filePath(path + ".saving"))), "nothing is left beside it");
}
#endif

// ---- The crash report ----

namespace {

std::vector<std::string> linesOf(const std::string& file) {
    std::ifstream in(filePath(file));
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
    }
    return lines;
}

// What the lines say, without their times.
std::vector<std::string> saidIn(const std::string& file) {
    std::vector<std::string> said = linesOf(file);
    for (std::size_t i = 1; i < said.size(); ++i) {
        said[i] = said[i].substr(said[i].find(" s  ") + 4);
    }
    return said;
}

bool there(const std::string& file) { return std::filesystem::exists(filePath(file)); }

}  // namespace

TEST_CASE("a line of the log is on disk at once, and old lines go while the heading stays") {
    const std::string file = actionLogIn(emptyFolder("log"));
    ActionLog log(file, "Twintailor 1.2.3", 3);
    log.note("first");
    log.note("an error\nin two lines");
    EXPECT((saidIn(file) == std::vector<std::string>{"Twintailor 1.2.3", "first", "an error in two lines"}),
           "written while the log is open");
    EXPECT((linesOf(file)[1].contains("0.0")), "with the time since it began");
    for (int i = 0; i < 20; ++i) {
        log.note("line " + std::to_string(i));
    }
    const std::vector<std::string> said = saidIn(file);
    EXPECT((said.front() == "Twintailor 1.2.3" && said.back() == "line 19" && said.size() >= 4 && said.size() <= 7),
           "the heading and the latest lines, never many more than asked for");
}

TEST_CASE("the session notes what is done before it is done, a drag once, and no names") {
    const std::string file = actionLogIn(emptyFolder("session"));
    Document doc;
    const Param waist = doc.add(Parameter{.name = "secret waist", .value = 80});
    const PanelId panel = doc.add(Panel{.name = "secret jacket"});
    doc.add(panel, Rect{.width = waist, .height = 20_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    session.keepLog(file, "heading");

    REQUIRE(session.run(SetField{waist, Expr(90)}));
    const Edit drag = session.begin();
    REQUIRE(session.preview(drag, MovePanels{{panel}, {1.0, 0.0}}));
    REQUIRE(session.preview(drag, MovePanels{{panel}, {2.0, 0.0}}));
    session.commit(drag);
    const Edit given = session.begin();
    REQUIRE(session.preview(given, MovePanels{{panel}, {3.0, 0.0}}));
    session.cancel(given);
    REQUIRE((session.undo() && session.redo()));
    session.play();
    session.play();
    session.update();
    const Edit pull = session.begin();
    const Vec3 up = session.cloth().state->positions.front()[0] + Vec3{0, 0, 5};
    REQUIRE((session.preview(pull, PullCloth{panel, 0, up}) && session.preview(pull, PullCloth{panel, 0, up})));
    session.commit(pull);
    session.pause();
    session.setPanelShown(panel, false);
    session.setPanelShown(panel, false);
    session.setPanelActive(panel, false);
    session.setBodySeeThrough(true);
    REQUIRE(session.run(ResetCloth{}));
    static_cast<void>(session.obj());  // nothing to export of a hidden panel: noted all the same
    session.note("Save");
    session.open(Document{});

    const std::vector<std::string> expected{"heading",
                                            "SetField",
                                            "MovePanels, previewed",
                                            "Commit",
                                            "MovePanels, previewed",
                                            "Cancel",
                                            "Undo",
                                            "Redo",
                                            "Play",
                                            "PullCloth",
                                            "Commit",
                                            "Pause",
                                            "Hide a panel",
                                            "Deactivate a panel",
                                            "See through the body",
                                            "ResetCloth",
                                            "Export OBJ",
                                            "Save",
                                            "Open a pattern"};
    std::string all = "each thing once, in order:";
    for (const std::string& said : saidIn(file)) {
        all += "\n  " + said;
    }
    EXPECT((saidIn(file) == expected), all);
    for (const std::string& line : linesOf(file)) {
        EXPECT((!line.contains("secret")), "no name of the pattern's");
    }

    session.endLog();
    EXPECT((!there(file)), "the run ends as it should: no log");
    session.note("after");
    EXPECT((!there(file)), "and nothing more is noted");
}

TEST_CASE("a run that left a log gets a report with it and the pattern last copied; the last few stay") {
    const std::string folder = emptyFolder("report");
    const std::string run = folder + "/run";
    const std::string reports = folder + "/crash-reports";
    std::filesystem::create_directories(filePath(run));
    EXPECT((!keepCrashReport(run, reports, "2026-01-01")), "no log, no report");
    EXPECT((!there(reports)), "and nothing made");

    Document doc;
    doc.add(Panel{.name = "band"});
    {
        Session session(doc, Threading::OneStepPerAdvance);
        session.keepLog(actionLogIn(run), "heading");
        session.note("Play");
        Autosave autosave(run);
        session.markUnsaved();
        REQUIRE(autosave.writeNow(session, "band", ""));
    }
    std::ofstream(filePath(crashDumpIn(run))) << "a dump";

    const std::optional<std::string> report = keepCrashReport(run, reports, "2026-01-02");
    REQUIRE(report);
    EXPECT((*report == reports + "/2026-01-02" && saidIn(actionLogIn(*report)).back() == "Play" && !there(actionLogIn(run))),
           "the log is moved into it");
    const std::variant<SavedScene, FileError> kept = twintailor::open(*report + "/pattern.twintail");
    EXPECT((std::holds_alternative<SavedScene>(kept) && std::get<SavedScene>(kept).document.panels().size() == 1),
           "with the pattern, which opens");
    EXPECT((there(crashDumpIn(*report)) && !there(crashDumpIn(run))), "and the crash dump");
    EXPECT((hasRecovery(run)), "and the recovery copy is left to be offered");
    EXPECT((!keepCrashReport(run, reports, "2026-01-02")), "reported once");

    std::ofstream(filePath(crashDumpIn(run))) << "a dump";
    const std::optional<std::string> alone = keepCrashReport(run, reports, "2025-12-31");
    EXPECT((alone && there(crashDumpIn(*alone))), "a dump alone is a report too");

    std::filesystem::create_directories(filePath(reports + "/mine"));
    for (const char* name : {"2026-01-02", "2026-01-03", "2026-01-04", "2026-01-05"}) {
        std::ofstream(filePath(actionLogIn(run))) << "heading\n";
        REQUIRE(keepCrashReport(run, reports, name, 3));
    }
    EXPECT((there(reports + "/2026-01-05") && there(reports + "/2026-01-04") && there(reports + "/2026-01-03")), "the last three stay");
    EXPECT((!there(reports + "/2026-01-02") && !there(reports + "/2026-01-02 (2)") && !there(reports + "/2025-12-31")),
           "older ones go, also the second of one name and one with a dump alone");
    EXPECT((there(reports + "/mine")), "a folder that is no report is left alone");
}

// ---- Damaged files ----
// What opens of one evaluates and meshes without throwing.

TEST_CASE("what opens of the damaged trousers evaluates and meshes",
          "[slow]") {
    const auto trousers = session::samples()[6].build();
    const std::string text = toText(trousers);
    REQUIRE(text.contains("Instance"));  // the trousers, with all they are made of

    std::size_t opened = 0;
    std::size_t meshed = 0;
    testing::forEachDamaged(
        text,
        [&](const std::string& damaged) {
            INFO(damaged);
            const std::variant<SavedScene, FileError> read = fromText(damaged);
            const SavedScene* scene = std::get_if<SavedScene>(&read);
            if (!scene) {
                return;
            }
            ++opened;
            const Result shapes = evaluate(scene->document);
            // Coarse, so that the thousands of them take seconds.
            const sim::ClothMesh cloth = sim::meshOf(scene->document, shapes, {.particleDistance = coarsestParticleDistance});
            for (const sim::PanelMesh& panel : cloth.panels) {
                CHECK((panel.problem.empty() == !panel.triangles.empty()));
                if (!panel.triangles.empty()) {
                    ++meshed;
                }
            }
        },
        5);  // meshing them all takes minutes; 5 goes round all the 22 words a word may turn into
    EXPECT((opened > 100 && meshed > 100), "much of it opens and is cloth still");
}

TEST_CASE("cloth that is worn asks for no memory from step to step",
          "[slow]") {
    for (const int sample : {11, 15}) {  // pleats, and garments over each other
        const Document doc = samples()[static_cast<std::size_t>(sample - 1)].build();
        const sim::ClothMesh mesh = sim::meshOf(doc, evaluate(doc));
        sim::Simulator cloth(mesh, sim::arranged(doc, mesh));
        for (int step = 0; step < 120; ++step) {
            cloth.step(project::avatar());
        }
        const long before = askedByAll;
        for (int step = 0; step < 20; ++step) {
            cloth.step(project::avatar());
        }
        const long asks = askedByAll - before;
        INFO(samples()[static_cast<std::size_t>(sample - 1)].name);
        EXPECT(asks == 0, "twenty steps ask for none");
    }
}
