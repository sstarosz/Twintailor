// What happens when work on another thread fails: the program is told, and
// carries on or hands the error to whoever asked, instead of ending. The
// failure is running out of memory, made on purpose: this program has its own
// operator new, so these tests are a program of their own.

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <new>
#include <string>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "Memory.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/session/Autosave.h"
#include "twintailor/session/Session.h"
#include "twintailor/session/Simulation.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Export.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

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

using namespace twintailor;
using namespace twintailor::session;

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
    session.simulate(true);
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
        session.simulate(true);
        const std::optional<std::string> news = told(session);
        EXPECT((says(news, "simulation stopped") && says(news, std::bad_alloc().what())), "told, and why");
        EXPECT((!session.clothShown() && !session.simulating()), "the cloth is gone");
        for (int frame = 0; frame < 20; ++frame) {
            EXPECT((!session.update()), "said once");
        }
    }
    session.simulate(true);
    for (int frame = 0; frame < 1000 && (!session.clothShown() || session.cloth().time <= 0.0); ++frame) {
        EXPECT((!session.update()), "nothing more to tell");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT((session.clothShown() && session.cloth().time > 0.0), "and runs again");
}

TEST_CASE("a recovery copy that runs out of memory is a copy that could not be written") {
    const std::filesystem::path folder = filePath(TWINTAILOR_TEST_FOLDER);
    std::filesystem::create_directories(folder);
    const std::u8string utf8 = folder.generic_u8string();
    Square start;
    for (int i = 0; i < 200; ++i) {
        start.doc.add(Parameter{.name = "parameter " + std::to_string(i), .value = i});  // a large file
    }
    const Session session(start.doc, Threading::OneStepPerAdvance);
    Autosave autosave(std::string(utf8.begin(), utf8.end()), 0.0);
    {
        const NoMemoryElsewhere failing;
        autosave.write(session, "square", "");
        const std::optional<std::string> problem = autosave.wait();
        EXPECT((says(problem, "recovery copy could not be written") && says(problem, std::bad_alloc().what())), "told, and why");
        autosave.write(session, "square", "");
        autosave.forget();  // waits for it, and must not fail with it
    }
    const std::expected<void, std::string> written = autosave.writeNow(session, "square", "");
    EXPECT((written.has_value() && hasRecovery(std::string(utf8.begin(), utf8.end()))), "with memory again, it is written at once");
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
    session.simulate(true);
    const std::optional<std::string> news = told(session);
    EXPECT((says(news, "simulation stopped") && says(news, "out of memory")), "told, in words that take no memory");
    EXPECT((!session.clothShown() && !session.simulating()), "the cloth is gone");
}

TEST_CASE("a cloth that failed before a restore reached it is still told of") {
    const Square start;
    const auto mesh = std::make_shared<const sim::ClothMesh>(sim::meshOf(start.doc, evaluate(start.doc)));
    const sim::Placement at = sim::arranged(start.doc, *mesh);
    Simulation simulation(Threading::OwnThread);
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
    session.simulate(true);
    for (int frame = 0; frame < 5; ++frame) {
        session.update();
    }
    REQUIRE(session.clothShown());
    const double time = session.cloth().time;
    Document next = other.doc;  // copied while there is memory
    bool opened = true;
    {
        const MemoryFailsAt memory(0);  // the first the opening asks for
        opened = session.open(std::move(next));
        REQUIRE(memory.failed());
    }
    EXPECT((!opened), "it says that it was not opened");
    EXPECT((*asNumber(session.document().get(start.width).value) == 100.0), "the pattern is the one that was open");
    EXPECT((session.clothShown() && session.cloth().time == time), "and its cloth hangs as it did");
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
    const std::filesystem::path folder = filePath(TWINTAILOR_TEST_FOLDER);
    std::filesystem::create_directories(folder);
    Square start;
    for (int i = 0; i < 2000; ++i) {
        start.doc.add(Parameter{.name = "parameter " + std::to_string(i), .value = i});  // a large file
    }
    const std::u8string utf8 = (folder / "large.twintail").generic_u8string();
    const std::string path(utf8.begin(), utf8.end());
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
    sim::Cloth cloth(mesh, start, {.collidesWithItself = false});  // the lists of cloth near cloth grow too, as it folds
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
    sim::Cloth cloth(mesh, start);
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
    std::array<sim::Cloth, 2> cloths{sim::Cloth(mesh, start), sim::Cloth(mesh, start)};
    const auto bothGo = [&](int steps) {
        const auto go = [&, steps](sim::Cloth& cloth) {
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
    sim::Cloth cloth(mesh, sim::arranged(doc, mesh));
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
