#include "Spread.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <vector>

namespace twintailor::sim {
namespace {

// One call of spread(): its pieces are taken one after another by whoever works on it.
struct Job {
    std::size_t count;
    void (*call)(const void*, std::size_t);
    const void* work;
    std::atomic<std::size_t> next{0};
    std::once_flag once;
    std::exception_ptr failed;

    void take() {
        try {
            for (std::size_t i = next++; i < count; i = next++) call(work, i);
        } catch (...) {
            std::call_once(once, [&] { failed = std::current_exception(); });
            next = count;
        }
    }
};

// The program's workers: threads that wait for a job, work on it beside the caller, and wait again. They
// are the library's one piece of state that outlives a call; it is kept for speed (see Spread.h).
class Workers {
public:
    // Out of memory while the threads are started, those started are told to go before they are waited for:
    // else waiting for them would never end.
    Workers() {
        try {
            for (std::size_t k = 1; k < threadsToUse(); ++k) threads_.emplace_back([this] { serve(); });
        } catch (...) {
            {
                const std::scoped_lock hold(lock_);
                quit_ = true;
            }
            wake_.notify_all();
            throw;
        }
    }
    ~Workers() {
        {
            const std::scoped_lock hold(lock_);
            quit_ = true;
        }
        wake_.notify_all();
    }  // the threads are waited for as they go
    Workers(const Workers&) = delete;
    Workers& operator=(const Workers&) = delete;

    // False, with nothing done, while the workers are busy with another job.
    bool work(Job& job) {
        const std::unique_lock oneAtATime(busy_, std::try_to_lock);
        if (!oneAtATime) return false;
        {
            const std::scoped_lock hold(lock_);
            job_ = &job;
            ++round_;
        }
        wake_.notify_all();
        job.take();
        // A worker that has not woken yet finds no job; one that is at work is waited for.
        std::unique_lock hold(lock_);
        job_ = nullptr;
        done_.wait(hold, [&] { return atWork_ == 0; });
        return true;
    }

private:
    void serve() {
        std::size_t seen = 0;
        std::unique_lock hold(lock_);
        while (true) {
            wake_.wait(hold, [&] { return quit_ || round_ != seen; });
            if (quit_) return;
            seen = round_;
            Job* const job = job_;
            if (!job) continue;
            ++atWork_;
            hold.unlock();
            job->take();
            hold.lock();
            if (--atWork_ == 0) done_.notify_all();
        }
    }

    std::mutex busy_;  // held by the call the workers are on
    std::mutex lock_;  // guards what follows
    std::condition_variable wake_, done_;
    Job* job_ = nullptr;
    std::size_t round_ = 0;  // counts the jobs, so that a worker takes each once
    std::size_t atWork_ = 0;
    bool quit_ = false;
    std::vector<std::jthread> threads_;
};

} // namespace

void spreadOverWorkers(std::size_t count, void (*call)(const void*, std::size_t), const void* work) {
    Job job{count, call, work};
    if (count <= 1 || threadsToUse() <= 1) {
        job.take();
    } else {
        static Workers workers;
        if (!workers.work(job)) {
            std::vector<std::jthread> others;
            for (std::size_t k = 1; k < std::min(threadsToUse(), count); ++k) others.emplace_back([&] { job.take(); });
            job.take();
        }  // the others are waited for as they go
    }
    if (job.failed) std::rethrow_exception(job.failed);
}

} // namespace twintailor::sim
