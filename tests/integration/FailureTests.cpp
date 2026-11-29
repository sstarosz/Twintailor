// What happens when work on another thread fails: the program is told, and
// carries on or hands the error to whoever asked, instead of ending. The
// failure is running out of memory, made on purpose: this program has its own
// operator new, so these tests are a program of their own.

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <new>
#include <string>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Autosave.h"
#include "twintailor/session/Session.h"
#include "twintailor/sim/ObjRead.h"

namespace {

std::atomic<bool> outOfMemory{false};
std::atomic<std::size_t> tooLarge{4096};  // from this size on nothing can be had
std::atomic<bool> wordy{false};           // the error has many words, which take memory to keep
thread_local bool spared = false;         // the thread the test runs on
thread_local long left = -1;              // how many more allocations this thread gets; negative: any number
thread_local long asked = 0;              // how many this thread has asked for

struct LongWinded : std::bad_alloc {
    const char* what() const noexcept override { return "a long way of saying that there is no memory left to be had at all"; }
};

// While there is one, nothing large can be had on any thread but this one.
// Small things still can: the library's own bookkeeping for its threads.
struct NoMemoryElsewhere {
    explicit NoMemoryElsewhere(std::size_t from = 4096, bool longWinded = false) {
        spared = true;
        tooLarge = from;
        wordy = longWinded;
        outOfMemory = true;
    }
    ~NoMemoryElsewhere() { outOfMemory = false; }
    NoMemoryElsewhere(const NoMemoryElsewhere&) = delete;
    NoMemoryElsewhere& operator=(const NoMemoryElsewhere&) = delete;
};

// While there is one, this thread gets so many allocations and then none.
struct MemoryFor {
    explicit MemoryFor(long allocations) { left = allocations; }
    ~MemoryFor() { left = -1; }
    MemoryFor(const MemoryFor&) = delete;
    MemoryFor& operator=(const MemoryFor&) = delete;
};

}  // namespace

void* operator new(std::size_t size) {
    ++asked;
    if (left == 0) throw std::bad_alloc();
    if (left > 0) --left;
    if (outOfMemory && !spared && size >= tooLarge) {
        if (wordy) throw LongWinded();
        throw std::bad_alloc();
    }
    if (void* made = std::malloc(size ? size : 1)) return made;
    throw std::bad_alloc();
}
void operator delete(void* made) noexcept { std::free(made); }
void operator delete(void* made, std::size_t) noexcept { std::free(made); }

using namespace twintailor;
using namespace twintailor::session;

namespace {

// A metre square: its mesh, and its cloth, are large things.
struct Square {
    Document doc;
    Param width;
    PanelId panel;
    Square() {
        width = doc.add(Parameter{.name = "width", .value = 100});
        panel = doc.add(Panel{.name = "square"});
        doc.add(panel, Rect{.width = width, .height = 100_cm});
    }
};

// A tetrahedron to wear: working out how to collide with it takes a large grid.
std::shared_ptr<const Avatar> body() {
    return std::make_shared<const Avatar>(
        Avatar{.name = "body.obj",
               .surface = {.points = {{-20, 0, -20}, {20, 0, -20}, {0, 150, 0}, {0, 0, 20}}, .triangles = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}}}});
}

// Frames until update() has something to tell, or a few seconds have passed.
std::optional<std::string> told(Session& session) {
    for (int frame = 0; frame < 1000; ++frame) {
        if (std::optional<std::string> news = session.update()) return news;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return std::nullopt;
}

bool says(const std::optional<std::string>& news, const char* words) { return news && news->find(words) != std::string::npos; }

}  // namespace

TEST_CASE("a body that cannot be worked out is said once; the cloth waits, and the rest goes on")
{
    Square start;
    start.doc.setAvatar(body());
    const NoMemoryElsewhere failing;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    const std::optional<std::string> news = told(session);
    EXPECT((says(news, "avatar could not be made ready") && says(news, "bad allocation")), "told, and why");
    EXPECT((!session.update() && !session.update()), "once");
    EXPECT((!session.bodyReady() && session.bodyProblem() == news && !session.bodyProgress()), "no body to collide with, and none being made");
    EXPECT((!session.clothShown() && session.simulating()), "so the cloth waits instead of falling through it");
    EXPECT((tests::change(session, [&](Document& doc) { doc.set(start.width, Expr(90)); })), "and the pattern can still be changed");
    EXPECT((!session.update() && !session.mesh()->panels.empty()), "and meshed");

    // Another avatar is another try.
    REQUIRE(tests::change(session, [](Document& doc) { doc.setAvatar(nullptr); }));
    session.update();
    EXPECT((session.bodyReady() && !session.bodyProblem()), "without the one that failed there is nothing in the way");
}

TEST_CASE("a mesh that cannot be made is said once; the one before stays, and the next change is tried again")
{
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
        for (int frame = 0; frame < 20; ++frame) EXPECT((!session.update()), "once, and not tried again for the same outlines");
        EXPECT((session.mesh() == before && session.meshesMade() == 1), "the one before stays");
        const std::expected<sim::Obj, std::string> obj = session.obj();
        EXPECT((!obj && says(obj.error(), "mesh could not be made")), "an export does not pass it off as the pattern as it is");
    }
    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.width, Expr(80)); }));
    frames([&] { return session.meshesMade() == 2; });
    EXPECT((session.obj().has_value()), "and all is well again");
}

TEST_CASE("an error on the cloth's thread drops the cloth and is said; the cloth can be started again")
{
    Square start;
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
        EXPECT((says(news, "simulation stopped") && says(news, "bad allocation")), "told, and why");
        EXPECT((!session.clothShown() && !session.simulating()), "the cloth is gone");
        for (int frame = 0; frame < 20; ++frame) EXPECT((!session.update()), "said once");
    }
    session.simulate(true);
    for (int frame = 0; frame < 1000 && !(session.clothShown() && session.cloth().time > 0.0); ++frame) {
        EXPECT((!session.update()), "nothing more to tell");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT((session.clothShown() && session.cloth().time > 0.0), "and runs again");
}

TEST_CASE("a recovery copy that runs out of memory is a copy that could not be written")
{
    const std::filesystem::path folder = filePath(TWINTAILOR_TEST_FOLDER);
    std::filesystem::create_directories(folder);
    const std::u8string utf8 = folder.generic_u8string();
    Square start;
    for (int i = 0; i < 200; ++i) start.doc.add(Parameter{.name = "parameter " + std::to_string(i), .value = i});  // a large file
    Session session(start.doc, Threading::OneStepPerAdvance);
    Autosave autosave(std::string(utf8.begin(), utf8.end()), 0.0);
    {
        const NoMemoryElsewhere failing;
        autosave.write(session, "square", "");
        const std::optional<std::string> problem = autosave.wait();
        EXPECT((says(problem, "recovery copy could not be written") && says(problem, "bad allocation")), "told, and why");
        autosave.write(session, "square", "");
        autosave.forget();  // waits for it, and must not fail with it
    }
    const std::expected<void, std::string> written = autosave.writeNow(session, "square", "");
    EXPECT((written.has_value() && hasRecovery(std::string(utf8.begin(), utf8.end()))), "with memory again, it is written at once");
}

TEST_CASE("an avatar file that runs out of memory on one of the cores gives the error to whoever read it")
{
    if (std::thread::hardware_concurrency() <= 2) SKIP("with so few cores a file is read on this thread alone");
    // Large enough to be read in many pieces, side by side.
    std::string text = "v 0 0 0\nv 1 0 0\nv 0 1 0\n";
    while (text.size() < 40u << 20) text += "f 1 2 3\n";
    const NoMemoryElsewhere failing;
    CHECK_THROWS_AS(sim::readObj(text), std::bad_alloc);
}

TEST_CASE("an undo or a redo that runs out of memory changes nothing")
{
    const Square start;
    Document one = start.doc;
    const long askedFirst = asked;
    const Document moved = std::move(one);
    // A Debug build's containers take memory even to be moved, which they promise cannot fail.
    if (asked != askedFirst) SKIP("in this build running out of memory in a move ends the program, whatever it does");
    for (const bool redoing : {false, true})
        for (long allocations = 0;; ++allocations) {
            Editor editor(start.doc);
            REQUIRE(editor.run(SetField{start.width, Expr(90)}));
            if (redoing) REQUIRE(editor.undo());
            const auto width = [&] { return *asNumber(editor.document().get(start.width).value); };
            const double before = redoing ? 100.0 : 90.0, after = redoing ? 90.0 : 100.0;
            const std::uint64_t step = editor.step();
            bool failed = false;
            try {
                const MemoryFor memory(allocations);
                static_cast<void>(redoing ? editor.redo() : editor.undo());
            } catch (const std::bad_alloc&) {
                failed = true;
            }
            if (!failed) break;
            INFO((redoing ? "redo" : "undo") << " with memory for " << allocations);
            REQUIRE(editor.document().panels().size() == 1);
            EXPECT((width() == before && editor.step() == step && (redoing ? editor.canRedo() : editor.canUndo())), "the document and the history are as they were");
            REQUIRE((redoing ? editor.redo() : editor.undo()));
            EXPECT((width() == after), "and with memory again it is done");
        }
}

TEST_CASE("an error on the cloth's thread whose words cannot be kept is still said, and the program goes on")
{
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

TEST_CASE("a cloth that failed before a restore reached it is still told of")
{
    const Square start;
    const auto mesh = std::make_shared<const sim::ClothMesh>(sim::meshOf(start.doc, evaluate(start.doc)));
    const sim::Placement at = sim::arranged(start.doc, *mesh);
    Simulation simulation(Threading::OwnThread);
    Simulation::News news;
    {
        const NoMemoryElsewhere failing;
        simulation.start(mesh, at, {});
        simulation.waitForChanges();
    }
    // Not heard of yet, and an undo hands a drape back.
    simulation.restore(mesh, at, 0.0, false);
    simulation.waitForChanges();
    EXPECT((simulation.fetch(news) && news.failed && news.problem == "bad allocation"), "told, and why");
}
