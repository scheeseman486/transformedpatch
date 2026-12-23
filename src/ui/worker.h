#pragma once
// One background thread for slow start-up work (docs/PLAN.md §6, Speed): D3D9 and
// controller enumeration, WMI, art decoding. Results come back to the main thread as
// callbacks, delivered through an SDL event so the idle loop wakes up for them.

#include <functional>

struct SDL_Thread;
struct SDL_Mutex;
struct SDL_Condition;

namespace tl::ui {

class Worker {
public:
    using Job = std::function<void()>;

    bool start();
    void stop();  // waits for the current job; drops the rest

    void post(Job job);      // runs on the worker
    void toMain(Job done);   // from any thread: runs on the main thread
    void runMainJobs();      // main thread: on the wake event
    bool busy();

    static unsigned wakeEventType();

private:
    static int threadMain(void* self);
    SDL_Thread* thread_ = nullptr;
    SDL_Mutex* mutex_ = nullptr;
    SDL_Condition* cond_ = nullptr;
    struct Queue;
    Queue* q_ = nullptr;
};

} // namespace tl::ui
