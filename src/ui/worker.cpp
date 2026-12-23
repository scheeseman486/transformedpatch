#include "ui/worker.h"

#include <SDL3/SDL.h>

#include <deque>
#include <vector>

namespace tl::ui {

struct Worker::Queue {
    std::deque<Job> jobs;
    std::vector<Job> mainJobs;
    bool running = false;
    bool quit = false;
};

unsigned Worker::wakeEventType() {
    static Uint32 type = SDL_RegisterEvents(1);
    return type;
}

bool Worker::start() {
    wakeEventType();
    q_ = new Queue;
    mutex_ = SDL_CreateMutex();
    cond_ = SDL_CreateCondition();
    thread_ = SDL_CreateThread(threadMain, "tl-worker", this);
    return thread_ != nullptr;
}

void Worker::stop() {
    if (!thread_)
        return;
    SDL_LockMutex(mutex_);
    q_->quit = true;
    q_->jobs.clear();
    SDL_SignalCondition(cond_);
    SDL_UnlockMutex(mutex_);
    SDL_WaitThread(thread_, nullptr);
    thread_ = nullptr;
    SDL_DestroyCondition(cond_);
    SDL_DestroyMutex(mutex_);
    delete q_;
    q_ = nullptr;
}

void Worker::post(Job job) {
    SDL_LockMutex(mutex_);
    q_->jobs.push_back(std::move(job));
    SDL_SignalCondition(cond_);
    SDL_UnlockMutex(mutex_);
}

void Worker::toMain(Job done) {
    SDL_LockMutex(mutex_);
    q_->mainJobs.push_back(std::move(done));
    SDL_UnlockMutex(mutex_);
    SDL_Event e{};
    e.type = wakeEventType();
    SDL_PushEvent(&e);
}

void Worker::runMainJobs() {
    std::vector<Job> jobs;
    SDL_LockMutex(mutex_);
    jobs.swap(q_->mainJobs);
    SDL_UnlockMutex(mutex_);
    for (Job& j : jobs)
        j();
}

bool Worker::busy() {
    SDL_LockMutex(mutex_);
    const bool b = q_->running || !q_->jobs.empty() || !q_->mainJobs.empty();
    SDL_UnlockMutex(mutex_);
    return b;
}

int Worker::threadMain(void* self) {
    Worker* w = static_cast<Worker*>(self);
    for (;;) {
        SDL_LockMutex(w->mutex_);
        while (!w->q_->quit && w->q_->jobs.empty())
            SDL_WaitCondition(w->cond_, w->mutex_);
        if (w->q_->quit) {
            SDL_UnlockMutex(w->mutex_);
            return 0;
        }
        Job job = std::move(w->q_->jobs.front());
        w->q_->jobs.pop_front();
        w->q_->running = true;
        SDL_UnlockMutex(w->mutex_);
        job();
        SDL_LockMutex(w->mutex_);
        w->q_->running = false;
        SDL_UnlockMutex(w->mutex_);
    }
}

} // namespace tl::ui
