// A frame started as late as it can be and still be swapped in at the retrace it would have been.
//
// The games pace their frames by the retraces: a frame is swapped in once the one on the screen has been there the
// frame's count of retraces, and the game starts the next frame as soon as it has sent the last one, right after a
// swap. On the console a frame took most of that count to build. Recompiled, it takes a millisecond or two, then waits
// for its swap with the pad it read and the world it moved already old: at 30 frames a second, a retrace (17 ms) more
// from a press to the picture than the frame needs. turok_start_frame_late holds the frame's start until one retrace
// is left before its swap, so it reads the pad and moves the world that much later and is swapped in at the same
// retrace as before (docs/input_lag.md).
//
// The wait blocks the game's thread on a message queue, as libultra would, so the game's other threads run meanwhile;
// the game's retrace handler posts it (turok_retrace). A frame that took long to build from its start to its end
// (kSlowFrameUs) in the last second or so turns the wait off until they're quick again: a frame built in a retrace's
// time from a late start would miss its swap.
//
// It waits only while the game shows a frame for two retraces (30 frames a second), the count RT64 presents early at
// (below): a frame started late and presented with Skip Buffering loses frames between.
//
// It also picks how RT64 presents. A frame started late has its task done just before the retrace it is swapped in at,
// and RT64 presents it early, as soon as its task is done, while the game runs a frame per two retraces: with Skip
// Buffering, at that retrace, RT64 dropped the frame it interpolates after it for about one frame in three. At any other
// count (the cutscenes' four) it presents with Skip Buffering, which spaces the interpolated frames evenly where
// presenting early shows a frame for a few retraces and then the ones between it and the next in a burst.
//
// A frame can be sent as more than one task (Turok 2's with its map open: the world, then the map's lines in a task of
// their own). RT64 presents early at the end of each task that drew to a framebuffer the screen shows, so such a frame
// went out twice, the first time without the map, and at a display rate over the game's both were shown, a millisecond
// apart and then nothing between them and the next frame: the map flickered and the picture stuttered. So the game marks
// each task but the last (turok_frame_goes_on), and RT64 presents the frame at its last one's end. A game that gives
// only the count of tasks (turok_frame_tasks) has such a frame presented with Skip Buffering instead and started at
// once, which shows fewer of the frames between: 236 a second in place of 360 on Turok 2's page, uncapped.
#include <atomic>
#include <chrono>

#include "ultramodern/ultramodern.hpp"
#include "librecomp/helpers.hpp"
#include "recompui/renderer.h"
#include "turok_engine.h"

namespace {
    using Clock = std::chrono::steady_clock;
    constexpr int64_t kSlowFrameUs = 8000;
    constexpr int kWindowFrames = 30;

    std::atomic<int32_t> waiter{ 0 };
    Clock::time_point frame_start{};
    int64_t slowest_us = 0;        // the slowest frame of the last whole window
    int64_t window_slowest_us = 0; // of the window so far
    int window_frames = 0;
    int presenting_early = -1;     // 1 early, 0 Skip Buffering, -1 not picked yet
    bool last_tasks_many = false;  // the last frame was sent as more than one task

    void present(bool early) {
        if ((int)early != presenting_early) {
            recompui::renderer::set_presentation_mode(early ? ultramodern::renderer::PresentationMode::PresentEarly
                                                            : ultramodern::renderer::PresentationMode::SkipBuffering);
            presenting_early = early;
        }
    }

    // Blocks the calling game thread until the next turok_retrace.
    void wait_retrace(uint8_t* rdram, recomp_context* ctx) {
        // The queue and its one message are below the waiting function's stack frame, which nothing uses while it waits.
        int32_t sp = (int32_t)ctx->r29;
        int32_t mq = (sp - 0x80) & ~7;
        int32_t buf = (sp - 0x40) & ~7;
        osCreateMesgQueue(rdram, mq, buf, 1);
        waiter = mq;
        osRecvMesg(rdram, mq, NULLPTR, OS_MESG_BLOCK);
    }
}

extern "C" void turok_retrace(uint8_t* rdram) {
    int32_t mq = waiter.exchange(0);
    if (mq != 0) {
        osSendMesg(rdram, mq, 0, OS_MESG_NOBLOCK);
    }
}

extern "C" void turok_start_frame_late(uint8_t* rdram, recomp_context* ctx, uint32_t per_frame, uint32_t since_swap) {
    int32_t per = MEM_W(0, (gpr)(int32_t)per_frame);
    bool early = per == 2 && !last_tasks_many;
    present(early);
    if (early && slowest_us < kSlowFrameUs) {
        // A retrace or two at most: the count since the swap reaches 1 at the next one.
        for (int i = 0; i < 4 && MEM_W(0, (gpr)(int32_t)since_swap) < 1; i++) {
            wait_retrace(rdram, ctx);
        }
    }
    frame_start = Clock::now();
}

extern "C" void turok_frame_goes_on(uint8_t* rdram, uint32_t task) {
    // The mark is in the task (OSTask_t::flags, its second word), so it reaches RT64 with the task whatever else is queued.
    gpr flags = (gpr)(int32_t)(task + 4);
    MEM_W(0, flags) = MEM_W(0, flags) | recompui::renderer::TASK_FRAME_GOES_ON;
}

extern "C" void turok_frame_tasks(uint8_t*, uint32_t tasks) {
    last_tasks_many = tasks > 1;
    if (last_tasks_many) {
        // At once, for this frame's first task: the render context takes the mode at its next display list.
        present(false);
    }
}

extern "C" void turok_frame_sent(uint8_t*) {
    if (frame_start == Clock::time_point{}) {
        return;
    }
    int64_t us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - frame_start).count();
    if (us > window_slowest_us) {
        window_slowest_us = us;
    }
    if (us > slowest_us) {
        slowest_us = us;
    }
    if (++window_frames >= kWindowFrames) {
        slowest_us = window_slowest_us;
        window_slowest_us = 0;
        window_frames = 0;
    }
}
