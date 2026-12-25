#include "twintailor/session/Simulation.h"
#include "twintailor/sim/Body.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <future>
#include <utility>

namespace twintailor::session {

Simulation::Simulation(Threading threading) : threading_(threading) {
    if (threading_ == Threading::OwnThread) thread_ = std::thread([this] { work(); });
}

Simulation::~Simulation() {
    if (threading_ != Threading::OwnThread) return;
    if (calledOff_) *calledOff_ = true;  // not callOff(), which may ask for memory
    {
        const std::scoped_lock hold(lock_);
        quit_ = true;
    }
    news_.notify_all();
    thread_.join();
}

template <class Work>
void Simulation::carryOut(const Work& work) {
    try {
        work();
    } catch (const std::exception& problem) {
        drop(problem.what());
    }
}

void Simulation::take(sim::Cloth cloth, std::shared_ptr<const sim::ClothMesh> mesh, std::optional<Held> held, std::optional<Ahead> ahead) {
    ready_.reset();
    ahead_ = std::move(ahead);
    cloth_.emplace(std::move(cloth));
    mesh_ = std::move(mesh);
    held_ = held;
    if (held_) cloth_->hold(held_->panel, held_->point, held_->to);
    leaveThemOut(*cloth_, *mesh_);
    failed_ = false;
    problem_.clear();
    publish();
}

void Simulation::forget() {
    cloth_.reset();
    ahead_.reset();
    mesh_.reset();
    held_.reset();
}

// It must not fail: it is how a failure on the cloth's thread is told.
void Simulation::drop(const char* why) {
    forget();
    failed_ = true;
    try {
        problem_ = why;
        publish();  // with no cloth, nothing large is copied
    } catch (const std::exception&) {
        problem_ = "out of memory";  // short enough for a string to hold without asking for any
        publish();
    }
}

// Whatever is handed to the cloth may set it moving: it is stepped again.
void Simulation::hand(std::function<void()> work, Kind kind) {
    if (threading_ == Threading::OneStepPerAdvance) {
        wake();
        carryOut(work);
        return;
    }
    {
        const std::scoped_lock hold(lock_);
        changes_.push_back({[this, work = std::move(work)] {
                                wake();
                                work();
                            },
                            kind});
    }
    news_.notify_all();
}

void Simulation::prepare(std::shared_ptr<const sim::ClothMesh> mesh, sim::Placement arranged, sim::Body body) {
    if (threading_ == Threading::OneStepPerAdvance) return;
    callOff();
    calledOff_ = std::make_shared<std::atomic<bool>>(false);
    hand([this, off = calledOff_, mesh = std::move(mesh), arranged = std::move(arranged), body = std::move(body)]() mutable {
        if (cloth_ || *off) return;
        try {
            sim::Cloth cloth(*mesh, arranged, {}, off.get());
            if (*off) return;
            leaveThemOut(cloth, *mesh, off.get());
            if (*off) return;
            Ahead ahead{std::move(arranged), {}};
            tell(ahead.told, cloth);
            ahead.told.mesh = mesh;
            cloth.step(body, off.get());
            if (!*off) ready_.emplace(std::move(mesh), std::move(body), std::move(cloth), std::move(ahead));
        } catch (const std::exception&) {
            return;  // start() or the first step tells of it, if it comes to that
        }
    });
}

void Simulation::callOff() {
    if (!calledOff_) return;
    *calledOff_ = true;
    calledOff_.reset();
    hand([this] { ready_.reset(); });
}

void Simulation::start(std::shared_ptr<const sim::ClothMesh> mesh, sim::Placement arranged, sim::Body body) {
    exists_ = true;
    hand([this, asked = ++asked_, mesh = std::move(mesh), arranged = std::move(arranged), body = std::move(body)]() mutable {
        made_ = asked;
        body_ = std::move(body);
        std::optional<Ready> ready = std::exchange(ready_, std::nullopt);
        if (ready && ready->mesh == mesh && ready->ahead.arranged == arranged && ready->body == body_) {
            take(std::move(ready->cloth), std::move(mesh), std::nullopt, std::move(ready->ahead));
            return;
        }
        ready.reset();
        sim::Cloth cloth(*mesh, arranged);
        take(std::move(cloth), std::move(mesh));
    });
}

void Simulation::resume(std::shared_ptr<const sim::ClothMesh> mesh, sim::Placement positions, double time, bool sewing, sim::Body body,
                        std::optional<std::vector<std::uint32_t>> draped, sim::Going going) {
    exists_ = true;
    callOff();
    hand([this, asked = ++asked_, mesh = std::move(mesh), positions = std::move(positions), time, sewing, body = std::move(body),
          draped = std::move(draped), going = std::move(going)]() mutable {
        made_ = asked;
        body_ = std::move(body);
        sim::Cloth cloth = draped ? sim::Cloth::resumed(*mesh, positions, time, !sewing, *draped, going) : sim::Cloth::resumed(*mesh, positions, time, !sewing, going);
        take(std::move(cloth), std::move(mesh));
    });
}

void Simulation::follow(std::shared_ptr<const sim::ClothMesh> mesh, sim::Placement arranged, std::vector<sim::Moved> moved) {
    const Kind kind = moved.empty() ? Kind::Follow : Kind::FollowMoving;
    hand([this, mesh = std::move(mesh), arranged = std::move(arranged), moved = std::move(moved)]() mutable {
        if (!cloth_ || !mesh_) return;
        stepBack();
        // The same mesh, its panels only carried: the same particle can be held still.
        const std::optional<Held> held = mesh == mesh_ ? held_ : std::nullopt;
        sim::Cloth cloth = sim::Cloth::continued(*mesh, arranged, *cloth_, *mesh_, moved);
        take(std::move(cloth), std::move(mesh), held);
    }, kind);
}

void Simulation::hold(std::uint32_t panel, std::uint32_t point, Vec3 to) {
    hand([this, panel, point, to] {
        if (!cloth_) return;
        stepBack();
        held_ = Held{panel, point, to};
        cloth_->hold(panel, point, to);
    });
}

void Simulation::letGo() {
    hand([this] {
        held_.reset();
        if (cloth_) cloth_->letGo();
    });
}

void Simulation::restore(std::shared_ptr<const sim::ClothMesh> mesh, sim::Placement positions, double time, bool sewing,
                         std::optional<std::vector<std::uint32_t>> draped, sim::Going going) {
    hand([this, asked = ++asked_, mesh = std::move(mesh), positions = std::move(positions), time, sewing, draped = std::move(draped), going = std::move(going)]() mutable {
        made_ = asked;
        if (!cloth_) {
            publish();  // it failed before this was taken: told of under the new number, or never heard
            return;
        }
        sim::Cloth cloth = draped ? sim::Cloth::resumed(*mesh, positions, time, !sewing, *draped, going) : sim::Cloth::resumed(*mesh, positions, time, !sewing, going);
        take(std::move(cloth), std::move(mesh));
    });
}

void Simulation::setBody(sim::Body body) {
    hand([this, body = std::move(body)]() mutable {
        stepBack();
        body_ = std::move(body);
    });
}

void Simulation::setWatched(sim::Watched watched) {
    hand([this, watched] {
        stepBack();
        ready_.reset();
        watched_ = watched;
        publish();  // of the latest step: the cloth may be paused
    });
}

void Simulation::leaveOut(std::vector<PanelId> panels, std::vector<PanelId> frozen) {
    hand([this, panels = std::move(panels), frozen = std::move(frozen)]() mutable {
        if (panels != leftOut_ || frozen != frozen_) {
            stepBack();
            ready_.reset();
        }
        leftOut_ = std::move(panels);
        frozen_ = std::move(frozen);
        if (!cloth_ || !mesh_) return;
        leaveThemOut(*cloth_, *mesh_);
        if (!cloth_->holding()) held_.reset();
        publish();
    });
}

// The cloth as it started, before the step it took ahead.
void Simulation::stepBack() {
    if (!ahead_) return;
    cloth_.reset();  // its memory first
    cloth_.emplace(*mesh_, ahead_->arranged);
    leaveThemOut(*cloth_, *mesh_);
    ahead_.reset();
}

// Tells a cloth which of its mesh's panels take no part, and which are frozen.
void Simulation::leaveThemOut(sim::Cloth& cloth, const sim::ClothMesh& mesh, const std::atomic<bool>* stop) const {
    const auto inMesh = [&mesh](const std::vector<PanelId>& panels) {
        std::vector<std::uint32_t> found;
        for (std::size_t i = 0; i < mesh.panels.size(); ++i)
            if (std::ranges::contains(panels, mesh.panels[i].panel)) found.push_back(static_cast<std::uint32_t>(i));
        return found;
    };
    cloth.leaveOut(inMesh(leftOut_), inMesh(frozen_), stop);
}

void Simulation::run(bool on) {
    {
        const std::scoped_lock hold(lock_);
        if (running_ == on) return;
        running_ = on;
    }
    if (on) hand([] {});
    news_.notify_all();
}

void Simulation::stop() {
    exists_ = false;
    hand([this, asked = ++asked_] {
        made_ = asked;
        forget();
        failed_ = false;  // said, if it had: this is news of there being no cloth
        problem_.clear();
        publish();
    });
}

void Simulation::tell(ClothNews& into, const sim::Cloth& cloth) const {
    into.positions = cloth.positions();
    cloth.going(into.going);
    into.time = cloth.time();
    into.sewing = cloth.sewing();
    into.draped.clear();
    for (uint32_t panel = 0; panel < into.positions.size(); ++panel)
        if (cloth.isDraped(panel)) into.draped.push_back(panel);
    into.step = cloth.lastStep();
    into.watching = watched_;
    into.watched = cloth.watched(watched_);
    into.open = cloth.openSeams();
}

// Tells the interface where everything is now.
void Simulation::publish() {
    const std::scoped_lock hold(lock_);
    const std::uint64_t version = latest_.version + 1;
    latest_.cloth = 0;  // of no cloth, so not handed out, until all of it is here: copying may fail
    if (cloth_ && ahead_) {
        ClothNews told = ahead_->told;
        latest_ = std::move(told);
    } else if (cloth_) {
        latest_.mesh = mesh_;
        tell(latest_, *cloth_);
    } else {
        latest_ = {};
    }
    latest_.failed = failed_;
    latest_.problem = problem_;
    latest_.steps = steps_;
    latest_.resting = resting_ && cloth_.has_value();
    latest_.cloth = made_;
    latest_.version = version;
}

void Simulation::wake() {
    resting_ = false;
    knowsSecondAgo_ = false;
    stepsOfSecond_ = 0;
}

// After a step: the cloth rests when a second of steps ends with none of it further than stillWithin from
// where it began. Where it is in between does not count: a hem that twitches and comes back is still.
void Simulation::restIfStill() {
    if (!cloth_) return;
    if (cloth_->sewing() || held_) {
        wake();
        return;
    }
    if (++stepsOfSecond_ < 60 && knowsSecondAgo_) return;
    const sim::Placement& now = cloth_->positions();
    bool still = knowsSecondAgo_ && stepsOfSecond_ >= 60 && secondAgo_.size() == now.size();
    for (std::size_t panel = 0; still && panel < now.size(); ++panel) {
        still = secondAgo_[panel].size() == now[panel].size();
        for (std::size_t i = 0; still && i < now[panel].size(); ++i) still = length(now[panel][i] - secondAgo_[panel][i]) <= stillWithin;
    }
    resting_ = still;
    secondAgo_ = now;
    knowsSecondAgo_ = true;
    stepsOfSecond_ = 0;
}

// A cloth that rests is not stepped: nothing is worked out and nothing told until it is woken.
bool Simulation::stepOnce() {
    if (!cloth_) return false;
    if (resting_) return true;
    carryOut([this] {
        if (ahead_) ahead_.reset();  // it has taken it already
        else cloth_->step(body_);
        ++steps_;
        if (!cloth_->sound()) {
            drop("");  // failed, with no error's words
            return;
        }
        restIfStill();
        publish();
    });
    return true;
}

void Simulation::advance() {
    if (threading_ == Threading::OwnThread) return;
    bool running = false;
    {
        const std::scoped_lock hold(lock_);
        running = running_;
    }
    if (running || held_) stepOnce();  // a held cloth runs, told to or not
}

void Simulation::waitForChanges() {
    if (threading_ == Threading::OneStepPerAdvance) return;  // taken as they were handed over
    // Changes are taken in the order they came: when this one runs, so has all before it.
    const auto taken = std::make_shared<std::promise<void>>();
    const std::future<void> done = taken->get_future();
    hand([taken] { taken->set_value(); });
    done.wait();
}

bool Simulation::fetch(ClothNews& into) {
    const std::scoped_lock hold(lock_);
    if (latest_.version == into.version || latest_.cloth != asked_) return false;
    into = latest_;
    return true;
}

// The cloth's thread: take what the interface handed over, then a step, at
// most sixty of them a second so that the cloth's time keeps pace with the
// clock. A held cloth runs, told to or not, so that a paused cloth moves as
// soon as it is taken hold of. What is handed over between two steps is taken
// at once, but the next step still waits its turn: a hand that moves every
// few milliseconds must not make the cloth run ahead of the clock (#107).
void Simulation::work() {
    auto next = std::chrono::steady_clock::now();
    while (true) {
        std::vector<Change> changes;
        bool running = false;
        {
            std::unique_lock<std::mutex> hold(lock_);
            news_.wait(hold, [&] { return quit_ || !changes_.empty() || running_ || held_; });
            if (quit_) return;
            changes.swap(changes_);
            running = running_;
        }
        for (std::size_t i = 0; i < changes.size(); ++i) {
            const Kind after = i + 1 < changes.size() ? changes[i + 1].kind : Kind::Other;
            if (changes[i].kind == Kind::Follow && (after == Kind::Follow || after == Kind::FollowMoving)) continue;  // it carries the cloth on from here
            carryOut(changes[i].work);
        }
        running = running || held_;
        if (!running) {
            next = std::chrono::steady_clock::now();  // started again, the first step comes at once
            continue;
        }
        if (std::chrono::steady_clock::now() < next) {
            std::unique_lock<std::mutex> hold(lock_);
            // Something handed over first: it is taken, and the step waits on.
            // Otherwise the step is due (or as near as the clock's waits get).
            if (news_.wait_until(hold, next, [&] { return quit_ || !changes_.empty(); })) continue;
        }
        if (!stepOnce()) {
            // Nothing to step yet: wait for a change instead of spinning.
            std::unique_lock<std::mutex> hold(lock_);
            news_.wait_for(hold, std::chrono::milliseconds(5), [&] { return quit_ || !changes_.empty(); });
            next = std::chrono::steady_clock::now();
            continue;
        }
        next += std::chrono::microseconds(16667);
        const auto now = std::chrono::steady_clock::now();
        if (next < now) next = now;  // running behind: no catching up, just carry on
    }
}

} // namespace twintailor::session
