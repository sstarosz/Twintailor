#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/Body.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

std::shared_ptr<const sim::ClothMesh> aSheet(Document& doc,
                                             double width = 30,
                                             double particleDistance = 3) {
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    doc.add(panel, Rect{.width = Expr(width), .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    return std::make_shared<const sim::ClothMesh>(sim::meshOf(doc, evaluate(doc), {.particleDistance = particleDistance}));
}

double lowest(const sim::Placement& positions) {
    double low = 1e9;
    for (const auto& panel : positions) {
        for (const Vec3& p : panel) {
            low = std::min(low, p.y);
        }
    }
    return low;
}

}  // namespace

TEST_CASE("stepped on request, the cloth moves one step at a time") {
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OneStepPerAdvance);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    ClothNews news;
    EXPECT(simulation.fetch(news), "starting is news");
    EXPECT((news.mesh == mesh && news.time == 0.0), "of the mesh it was given, at time zero");
    simulation.advance();
    EXPECT(!simulation.fetch(news), "not running, it does not step");
    simulation.play();
    for (int i = 0; i < 30; ++i) {
        simulation.advance();
    }
    EXPECT(simulation.fetch(news), "running, it does");
    EXPECT_NEAR(news.time, 0.5, "thirty steps are half a second");
    EXPECT(lowest(news.positions) < 85.0 - 1.0, "and the sheet has fallen");
}

TEST_CASE("the news counts the steps and says how long the latest took, part by part") {
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OneStepPerAdvance);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    ClothNews news;
    simulation.fetch(news);
    const std::uint64_t before = news.steps;
    EXPECT((news.step.whole() == 0.0), "a cloth not stepped yet has no times");
    simulation.play();
    for (int i = 0; i < 3; ++i) {
        simulation.advance();
    }
    simulation.fetch(news);
    EXPECT((news.steps == before + 3), "three steps are counted");
    EXPECT((news.step.whole() > 0.0 && news.step.particles == mesh->panels[0].points.size()),
           "and the latest is timed, with its particles");
    simulation.clear();
    simulation.fetch(news);
    EXPECT((news.step.whole() == 0.0 && news.steps == before + 3), "with no cloth there are no times; the count stays");
}

TEST_CASE(
    "told to watch the particles, the news tells what the latest step saw of them, also while paused; told to stop, it tells nothing") {
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OneStepPerAdvance);
    simulation.setWatched(sim::Watched::Stretch);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    simulation.play();
    simulation.advance();
    ClothNews news;
    simulation.fetch(news);
    EXPECT((news.watching == sim::Watched::Stretch), "it says what was watched");
    EXPECT((news.watched.size() == 1 && news.watched[0].size() == mesh->panels[0].points.size()),
           "of every particle of a cloth started after it was asked");

    simulation.pause();
    const std::uint64_t steps = news.steps;
    simulation.setWatched(sim::Watched::PairsLookedAt);
    simulation.advance();
    simulation.fetch(news);
    EXPECT((news.watching == sim::Watched::PairsLookedAt && news.watched.size() == 1 && news.steps == steps),
           "paused, another choice is told of the same step");
    simulation.setWatched(sim::Watched::Nothing);
    simulation.advance();
    simulation.fetch(news);
    EXPECT((news.watching == sim::Watched::Nothing && news.watched.empty()), "nothing once it is told to watch nothing");
}

TEST_CASE("a changed mesh is followed and the cloth carries on") {
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OneStepPerAdvance);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    simulation.play();
    for (int i = 0; i < 20; ++i) {
        simulation.advance();
    }
    ClothNews before;
    simulation.fetch(before);

    Document wider;
    const auto widerMesh = aSheet(wider, 36);
    simulation.follow(widerMesh, sim::arranged(wider, *widerMesh), {});
    ClothNews after;
    simulation.fetch(after);
    EXPECT(after.mesh == widerMesh, "the news is of the new mesh");
    EXPECT(after.time == before.time, "time carries on");
    EXPECT(std::abs(lowest(after.positions) - lowest(before.positions)) < 3.0, "the cloth is still where it had fallen to");
}

TEST_CASE("stopped, there is no cloth") {
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OneStepPerAdvance);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    simulation.clear();
    ClothNews news;
    simulation.fetch(news);
    EXPECT((!simulation.exists() && news.mesh == nullptr && news.positions.empty()), "nothing is left");
}

TEST_CASE("a cloth made ready is no cloth until it starts, and then starts where it is arranged now") {
    Document doc;
    const auto mesh = aSheet(doc);
    const sim::Placement arranged = sim::arranged(doc, *mesh);
    sim::Placement higher = arranged;
    for (auto& panel : higher) {
        for (Vec3& point : panel) {
            point.y += 10.0;
        }
    }
    const auto startedAt = [&](const sim::Placement* ready) {
        SimulationController simulation;
        if (ready) {
            simulation.prepare(mesh, *ready, sim::Body{});
        }
        ClothNews news;
        simulation.waitForChanges();
        EXPECT((!simulation.exists() && !simulation.fetch(news)), "made ready, there is no cloth yet and no news of one");
        simulation.start(mesh, arranged, sim::Body{});
        simulation.waitForChanges();
        EXPECT(simulation.fetch(news), "started, there is");
        return news.positions;
    };
    EXPECT((startedAt(nullptr) == arranged), "not made ready, it starts where it is arranged");
    EXPECT((startedAt(&arranged) == arranged), "made ready, too");
    EXPECT((startedAt(&higher) == arranged), "and where it is arranged now, not where it was made ready for");
}

namespace {

// Runs until there has been a step; how many milliseconds that took.
double untilItMoves(SimulationController& simulation,
                    ClothNews& news) {
    const auto began = std::chrono::steady_clock::now();
    simulation.play();
    while (news.time == 0.0 && std::chrono::steady_clock::now() - began < std::chrono::seconds(60)) {
        simulation.fetch(news);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
}

}  // namespace

TEST_CASE("a cloth made ready goes the same way as one that was not, whatever happened to it in between") {
    Document doc;
    const auto mesh = aSheet(doc);
    const sim::Placement arranged = sim::arranged(doc, *mesh);
    const PanelId sheet = mesh->panels[0].panel;
    const sim::Body floorAbove{.floor = 105.0};
    struct Between {
        const char* what{};
        sim::Body body{};
        bool leftOut = false, held = false;
        bool afterStart = false;
    };
    for (const Between& between :
         {Between{"nothing"}, Between{"another floor", floorAbove}, Between{"its panel left out", {}, true},
          Between{"a hand", {}, false, true}, Between{"another floor just after the start", floorAbove, false, false, true},
          Between{"its panel left out just after the start", {}, true, false, true}}) {
        INFO(between.what);
        const auto handOver = [&](SimulationController& simulation) {
            if (between.leftOut && !between.afterStart) {
                simulation.leaveOut({sheet});
            }
            simulation.start(mesh, arranged, between.afterStart ? sim::Body{} : between.body);
            if (between.afterStart) {
                simulation.setBody(between.body);
            }
            if (between.leftOut && between.afterStart) {
                simulation.leaveOut({sheet});
            }
            if (between.held) {
                simulation.hold(0, 0, {0, 150, 0});
            }
        };
        SimulationController onRequest(Threading::OneStepPerAdvance);
        handOver(onRequest);
        onRequest.play();
        std::vector<sim::Placement> right;
        ClothNews news;
        for (int step = 0; step < 20; ++step) {
            onRequest.advance();
            onRequest.fetch(news);
            right.push_back(news.positions);
        }

        SimulationController simulation;
        simulation.prepare(mesh, arranged, sim::Body{});
        simulation.waitForChanges();
        handOver(simulation);
        ClothNews ready;
        simulation.waitForChanges();
        REQUIRE(simulation.fetch(ready));
        // Held, it runs without being told to.
        EXPECT((between.held || (ready.time == 0.0 && ready.positions == arranged)), "it starts where it is arranged, not a step on");
        simulation.play();
        int seen = 0;
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (ready.time < 19.5 / 60.0 && std::chrono::steady_clock::now() < until) {
            if (simulation.fetch(ready) && ready.time > 0.0) {
                const auto step = static_cast<std::size_t>(std::lround(ready.time * 60.0)) - 1;
                if (step >= right.size()) {
                    break;
                }
                EXPECT((ready.positions == right[step]), "every step is the same to the last digit");
                ++seen;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        EXPECT((seen > 3), "and steps were looked at");
    }
}

TEST_CASE("made ready, a fine cloth moves at once; called off, nothing waits for it") {
    Document doc;
    const auto mesh = aSheet(doc, 60, 0.4);
    const sim::Placement arranged = sim::arranged(doc, *mesh);
    ClothNews news;
    {
        SimulationController simulation;
        simulation.prepare(mesh, arranged, sim::Body{});
        simulation.waitForChanges();
        simulation.start(mesh, arranged, sim::Body{});
        const double waited = untilItMoves(simulation, news);
        std::printf("      %.0f ms from Play to the first step, which takes %.0f ms to work out\n", waited, news.step.whole());
        EXPECT((waited < news.step.whole() / 2.0), "the first step was there already");
    }
    const double step = news.step.whole();
    const auto began = std::chrono::steady_clock::now();
    SimulationController simulation;
    simulation.prepare(mesh, arranged, sim::Body{});
    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(step / 4.0));  // it is at it
    simulation.callOff();
    simulation.waitForChanges();
    const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    std::printf("      called off, it was left after %.0f ms\n", took);
    EXPECT((took < step), "it does not go on to the end");
    news = {};
    simulation.start(mesh, arranged, sim::Body{});
    untilItMoves(simulation, news);
    EXPECT((news.time > 0.0 && !news.failed), "and the cloth still starts");
}

TEST_CASE("on its own thread, the cloth moves without being asked") {
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OwnThread);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    simulation.play();
    ClothNews news;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < until && news.time < 0.25) {
        simulation.fetch(news);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT(news.time >= 0.25, "a quarter of a second of cloth time comes on its own");
    EXPECT((news.time < 2.0), "at about the speed of the clock, not as fast as it can");
    simulation.pause();
}

TEST_CASE("pulled by a hand that moves every 2 ms, the cloth keeps the clock's pace, and carries on at once when let go") {
    // #107: every move of the hand woke the cloth's thread, which then
    // stepped at once and put its next step a sixtieth of a second further
    // off each time. The cloth ran ahead of the clock while pulled, and when
    // let go stood still until the clock caught up with it.
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OwnThread);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    simulation.play();
    ClothNews news;
    const auto clock = [] { return std::chrono::steady_clock::now(); };
    const auto until = [&](double seconds, const auto& done) {
        const auto limit = clock() + std::chrono::duration<double>(seconds);
        while (clock() < limit && !done()) {
            simulation.fetch(news);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        simulation.fetch(news);
    };
    until(5.0, [&] { return news.time >= 0.1; });
    REQUIRE(news.time >= 0.1);

    const Vec3 corner = news.positions.front()[0];
    const double startTime = news.time;
    const auto began = clock();
    for (int i = 0; i < 250; ++i) {  // half a second of a hand moving every 2 ms
        simulation.hold(0, 0, corner + Vec3{0.0, 0.0, 0.04 * i});
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    simulation.fetch(news);
    const double pulledFor = std::chrono::duration<double>(clock() - began).count();
    std::printf("      pulled for %.2f s of the clock: %.2f s of cloth time\n", pulledFor, news.time - startTime);
    EXPECT((news.time - startTime <= pulledFor + 0.1), "while pulled, the cloth's time moves on no faster than the clock's");

    // A busy machine (a build server running many tests at once) may step the cloth slower than the clock:
    // what is checked is that it moves on soon, not that it keeps the clock's whole pace.
    simulation.letGo();
    const double letGoAt = news.time;
    until(0.15, [&] { return news.time > letGoAt; });
    EXPECT((news.time > letGoAt), "let go, it carries on at once instead of standing still until the clock catches up");
    until(0.5, [] { return false; });
    std::printf("      in the 0.5 to 0.65 s after letting go: %.2f s of cloth time\n", news.time - letGoAt);
    EXPECT((news.time >= letGoAt + 0.15), "and keeps going");
    simulation.pause();
}

TEST_CASE("a cloth that hangs still rests: no step is worked out for it until it is held, or told to run again") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 2, 0}, .tilt = 90});
    const auto mesh = std::make_shared<const sim::ClothMesh>(sim::meshOf(doc, evaluate(doc), {.particleDistance = 3_cm}));
    SimulationController simulation(Threading::OneStepPerAdvance);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    simulation.play();
    ClothNews news;
    const auto stepUntilItRests = [&] {
        int steps = 0;
        for (; steps < 1200; ++steps) {
            simulation.advance();
            simulation.fetch(news);
            if (news.resting) {
                break;
            }
        }
        return steps;
    };
    const int steps = stepUntilItRests();
    std::printf("      the sheet dropped on the floor rests after %d steps, at %.2f s\n", steps, news.time);
    REQUIRE(news.resting);
    EXPECT(news.time >= 1.0, "it rests once a second has ended where it began");
    const double rested = news.time;
    for (int i = 0; i < 30; ++i) {
        simulation.advance();
    }
    EXPECT((!simulation.fetch(news) && news.time == rested), "resting, it is not stepped and there is no news of it");

    simulation.hold(0, 0, news.positions.front()[0] + Vec3{0.0, 5.0, 0.0});
    simulation.advance();
    EXPECT((simulation.fetch(news) && !news.resting && news.time > rested), "held, it is stepped again");
    simulation.letGo();
    stepUntilItRests();
    EXPECT(news.resting, "let go, it comes to rest again");

    const double again = news.time;
    simulation.pause();
    simulation.play();
    simulation.advance();
    EXPECT((simulation.fetch(news) && news.time > again), "told to run again, it is stepped again");
}

TEST_CASE("a held cloth runs though it was not told to, and stops again when let go") {
    // #106: so that a paused cloth moves as soon as it is taken hold of, not
    // at the next frame of the window.
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OwnThread);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    ClothNews news;
    simulation.fetch(news);
    for (int i = 0; i < 200 && !news.mesh; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        simulation.fetch(news);
    }
    REQUIRE(news.mesh);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    simulation.fetch(news);
    EXPECT((news.time == 0.0), "not told to run, it stands still");

    simulation.hold(0, 0, news.positions.front()[0] + Vec3{0.0, 0.0, 5.0});
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < limit && news.time < 0.05) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        simulation.fetch(news);
    }
    EXPECT((news.time >= 0.05), "held, it runs at once");

    simulation.letGo();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    simulation.fetch(news);
    const double stopped = news.time;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    simulation.fetch(news);
    EXPECT((news.time == stopped), "let go, it stands still again");

    // Stepped frame by frame, the same.
    SimulationController stepped(Threading::OneStepPerAdvance);
    stepped.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    stepped.advance();
    ClothNews steppedNews;
    stepped.fetch(steppedNews);
    EXPECT((steppedNews.time == 0.0), "stepped on request but not running, it does not move");
    stepped.hold(0, 0, steppedNews.positions.front()[0] + Vec3{0.0, 0.0, 5.0});
    stepped.advance();
    stepped.fetch(steppedNews);
    EXPECT((steppedNews.time > 0.0), "held, each request is a step");
}

TEST_CASE("a panel left out stays put in every cloth until it is taken back") {
    Document doc;
    const auto mesh = aSheet(doc);
    const sim::Placement start = sim::arranged(doc, *mesh);
    SimulationController simulation(Threading::OneStepPerAdvance);
    simulation.leaveOut({mesh->panels[0].panel});
    simulation.start(mesh, start, sim::Body{});
    simulation.play();
    ClothNews news;
    const auto steps = [&](int count) {
        for (int i = 0; i < count; ++i) {
            simulation.advance();
        }
        simulation.fetch(news);
        return news.positions[0][0].y;
    };
    EXPECT(steps(20) == start[0][0].y, "told before there was a cloth, it stands still in it");
    simulation.follow(mesh, start, {});
    EXPECT(steps(20) == start[0][0].y, "and in the cloth carried over");
    simulation.restore(mesh, start, 1.0, false);
    EXPECT(steps(20) == start[0][0].y, "and in a cloth brought back");
    simulation.leaveOut({});
    EXPECT(steps(20) < start[0][0].y, "taken back, it falls");
}

TEST_CASE("on its own thread, waiting for the changes gives news of what was handed over") {
    Document doc;
    const auto mesh = aSheet(doc);
    SimulationController simulation(Threading::OwnThread);
    ClothNews news;
    for (int i = 0; i < 20; ++i) {
        const auto next = std::make_shared<const sim::ClothMesh>(*mesh);
        simulation.start(next, sim::arranged(doc, *next), sim::Body{});
        simulation.waitForChanges();
        REQUIRE(simulation.fetch(news));
        REQUIRE(news.mesh == next);
    }
    simulation.play();  // while it steps, too
    const auto last = std::make_shared<const sim::ClothMesh>(*mesh);
    simulation.follow(last, sim::arranged(doc, *last), {});
    simulation.waitForChanges();
    REQUIRE(simulation.fetch(news));
    EXPECT(news.mesh == last, "the cloth has taken the new mesh");

    SimulationController stepped(Threading::OneStepPerAdvance);
    stepped.waitForChanges();  // nothing to wait for: it returns
}

TEST_CASE(
    "a drag that changes the pattern on every frame leaves the cloth no work behind: a follow the cloth has not taken yet gives way to the next") {
    // A sheet fine enough that carrying the cloth over takes a while: the changes come faster than it can take them.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    doc.add(panel, Rect{.width = 60_cm, .height = 60_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const auto mesh = std::make_shared<const sim::ClothMesh>(sim::meshOf(doc, evaluate(doc), {.particleDistance = 1_cm}));
    SimulationController simulation(Threading::OwnThread);
    simulation.start(mesh, sim::arranged(doc, *mesh), sim::Body{});
    simulation.waitForChanges();
    ClothNews news;
    REQUIRE(simulation.fetch(news));
    const std::uint64_t before = news.version;
    std::shared_ptr<const sim::ClothMesh> last;
    for (int i = 0; i < 40; ++i) {
        last = std::make_shared<const sim::ClothMesh>(*mesh);
        simulation.follow(last, sim::arranged(doc, *last), {});
    }
    simulation.waitForChanges();
    REQUIRE(simulation.fetch(news));
    EXPECT(news.mesh == last, "the cloth has taken the last mesh");
    EXPECT(news.version - before < 20, "without carrying the cloth over to every one before it");
}
