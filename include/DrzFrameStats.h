#pragma once

// Per-frame timing for the framebuffer build, compiled in only with the
// DRZENGINE_FRAME_STATS CMake option (the define is PUBLIC on the library
// target so the app's copy of the inline engine code sees it too). It splits
// a frame into the application's Update, the wait for vsync (and for
// DRZENGINE_FB_MAX_FPS when it is set) and the copy to the framebuffer, and
// prints the averages to stderr every few seconds. The wait is the part that
// is not CPU time: with vsync on, the FPS is the display's refresh rate
// whatever the rendering costs, so this is the only number that says how much
// of the frame budget the Pi actually spends.
#ifdef DRZENGINE_FRAME_STATS

#include <chrono>
#include <cstdio>

namespace drz {

struct FrameStats {
  using clock = std::chrono::steady_clock;

  struct Bucket {
    double sum = 0, max = 0;
    void Add(double ms) {
      sum += ms;
      if (ms > max) max = ms;
    }
  };

  Bucket app, vsync, present;
  int frames = 0;
  clock::time_point since = clock::now();
  double reportEverySec = 5.0;

  static FrameStats &Get() {
    static FrameStats s;
    return s;
  }

  static double Ms(clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(clock::now() - t0).count();
  }

  // Called once per presented frame.
  void EndFrame() {
    frames++;
    const double elapsed = std::chrono::duration<double>(clock::now() - since).count();
    if (elapsed < reportEverySec) return;
    const double n = frames > 0 ? frames : 1;
    std::fprintf(stderr,
                 "drzengine frame stats: %d frames in %.1f s (%.1f fps) | app %.2f ms (max %.2f) | "
                 "vsync wait %.2f | present %.2f (max %.2f) | cpu %.2f ms/frame\n",
                 frames, elapsed, frames / elapsed, app.sum / n, app.max, vsync.sum / n,
                 present.sum / n, present.max, (app.sum + present.sum) / n);
    app = Bucket();
    vsync = Bucket();
    present = Bucket();
    frames = 0;
    since = clock::now();
  }
};

} // namespace drz

#endif // DRZENGINE_FRAME_STATS
