# Changelog

Notable changes to DrzEngine. Format loosely follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

Releases are git tags named after `project(... VERSION x.y.z)` in `CMakeLists.txt`; work in
progress lands under *Unreleased* until the next one is cut.

## [Unreleased]

Everything below the plan entry is the first batch of that plan (`checkpoint-beforefbplan`
tags the state before it, in both repos). **None of it is measured on the Pi yet**: the
2D work is proven bit-identical on x86, the framebuffer work is proven on x86 for the
conversion only — its device side is untested until the Pi is back on the network.

### Added
- **Keyboard input on the framebuffer backend** (`include/FramebufferPlatform.h`,
  `EvdevKeyboard`). `LinuxFBGPlatform::HandleSystemEvent()` was a no-op: no key ever
  reached PGE on `PI_FB` / `BUILDROOT`, so an app was stuck on its start page on the Pi.
  It now reads evdev: every `/dev/input/event*` that reports keyboard keys (a USB keyboard,
  or the `gpio-keys` device a board's buttons can be declared as) is opened non-blocking,
  grabbed (`EVIOCGRAB`, so the virtual console does not see the keys too), drained once per
  frame right before PGE diffs its key states, and its `KEY_*` codes are forwarded as
  `olc::Key` following the X11 platform's table (every key but `OEM_8`, which X11 does not
  map either; both Enter keys → `ENTER` as on every PGE platform; US-layout punctuation →
  `OEM_*`; autorepeat events ignored). `/dev/input` is rescanned
  once a second — a USB keyboard enumerates after the app has started on a Buildroot boot,
  and a device can go away (its keys are released then). Each device found or lost is
  logged as `PGE Framebuffer: keyboard "<name>" on /dev/input/eventN`. Validated under
  QEMU `raspi0` with an emulated USB keyboard (vanassistant `va_qemu.sh headless 40 2 1`
  → menu page); not on the Pi yet.
- `IDrzSam::IsSpeaking()` and `IDrzSam::GetLevel()` (0..1 level of the voice being
  played, for lip-sync), both virtual with a silent default so existing implementations
  keep compiling; `IDrzSam` also gets a virtual destructor. `Say()` is documented as
  queueing without blocking.
- `IDrzSam::GetCurrentText()`, `GetUtteranceId()` and `Hold(bool)`: a subtitle can
  display the sentence the voice is playing straight from the voice's queue, and hold
  the voice on that sentence until the text has been typed out and read. Virtual with
  idle defaults.
- `docs/plan-optimisation-pi-fb.md` — the optimisation plan for the framebuffer backend
  on the Pi Zero W (measurement tooling first, then `DisplayFrame()`, the 2D primitives,
  the 3D pipeline on VFPv2, and the system side: CPU governor, framebuffer depth, vsync).
  Nothing is measured on target yet; the plan starts there. (`e55ff0c`)
- **`DRZENGINE_FRAME_STATS` CMake option** (default OFF) and `include/DrzFrameStats.h`:
  the framebuffer backend prints to stderr every 5 s the per-frame averages of the
  application's `Update`, the wait for vsync and the copy to the device, plus the CPU
  time per frame those add up to. With vsync on, the FPS is the display's refresh rate
  whatever the rendering costs, so this is the number to optimise on the Pi. The define
  is `PUBLIC` on `drzenginepgefb` because the timed code is inline in `DrzEngine_PGE.h`.
- `DRZENGINE_FB_NO_VSYNC=1` in the environment makes the framebuffer backend present
  without waiting for vsync — for measuring the CPU cost of a frame without the
  quantisation to the refresh period, and for devices whose `FBIO_WAITFORVSYNC` misbehaves.
- **`DRZENGINE_FB_ROTATE` (0, 90, 180, 270, degrees clockwise) and `DRZENGINE_FB_SCALE`
  (integer) in the environment** turn and enlarge the image on the framebuffer backend,
  for a panel mounted sideways or larger than the app (a uConsole: 720x1280 portrait,
  `90` and `3` give 720x960). With either one active the image is centred, and a scale that
  does not fit comes down to the largest that does; an invalid value is reported and
  ignored. Off by default: without them the image stays unscaled at the top-left and the
  presentation loop is the previous one. Checked on x86 against a file standing in for
  `/dev/fb0`: default output byte-identical to the previous commit, 60 rotation / scale /
  geometry combinations identical to an independent reference; not on a real screen yet.
  Conversion cost on x86 `-O2` for 320x240 RGB565, into cached memory: 0.066 ms by default,
  0.127 ms rotated, 0.27 ms rotated at scale 3. (`e094c4e`)
- **`DRZENGINE_FB_MAX_FPS` in the environment** (1 to 1000) limits the frame rate of the
  framebuffer backend. It keeps its own time instead of relying on `FBIO_WAITFORVSYNC`,
  which succeeds without blocking on some drivers: a uConsole on a text console ran at
  593 to 911 frames per second with "vsync on". Off by default. Checked on x86 only: 30.3,
  60.3 and 144.2 fps for 30, 60 and 144. `DRZENGINE_FRAME_STATS` counts the pause in its
  `vsync wait`. (`dd4dbfe`)

### Changed
- **`IDrzGraphics::GetPixelBuffer()` on `DrzEngine_PGE` returns `nullptr` outside the
  `NORMAL` paint mode.** The direct path cannot honour `MASK`/`ALPHA`, and until now the
  3D rasteriser's flat spans silently ignored `SetPaintMode`; they now fall back to
  `DrawPixel`, which honours it. That makes the pointer safe for any caller, and the
  glyph rasteriser now uses it (see *Performance*). No page in vanassistant renders 3D
  outside `NORMAL`, so nothing changes on screen.
- The framebuffer backend (`include/FramebufferPlatform.h`) no longer presents through
  fbgraphics: fbg still opens `/dev/fb0`, reads its geometry and maps it, but its
  back/display buffers, `fbg_draw` and `fbg_flip` are unused. Decals never reached the
  screen on this backend — they were plotted into fbg's buffer after the frame had been
  copied out of it; see *Fixed* for the software `DrawDecal` that replaces that.
- The framebuffer backend waits for vsync itself (`FBIO_WAITFORVSYNC` on the device fd),
  once per frame before writing, and stops trying after the first failing ioctl
  (a DRM framebuffer, for instance) instead of failing silently every frame.

### Fixed
- **The PGE console (F1) was invisible on the framebuffer backend.** PGE draws its
  console with decals only (`GradientFillRectDecal` backdrop, `DrawStringDecal` lines and
  prompt, `FillRectDecal` cursor) and `LinuxFBGRenderer::DrawDecal` dropped every decal
  instance: F1 opened the console blind — the app's keys went dead (they are hidden while
  `IsConsoleShowing()`), typed commands still reached `OnConsoleCommand`, and nothing
  was drawn. `DrawDecal` now rasterises four-point axis-aligned `FAN` quads in software
  into the draw target (layer 0, the sprite `DisplayFrame()` presents right after):
  pixel-centre coverage as on a GPU so PGE's quantised 8×8 glyph quads cover exactly
  8×8 pixels (the console draws them at y scale 2, 8×16), texel × tint with a null decal
  as a white texel, bilinear tint for gradients, `NORMAL` alpha blending whatever the
  instance's mode. Rotated and polygon decals are still dropped; nothing in the consumer
  draws any. Validated under QEMU `raspi0` (vanassistant `va_qemu.sh headless 45 2
  "f1 h i ret esc"`): backdrop, `>hi` prompt and cursor drawn over the road page,
  `Command: hi` on the serial console, page intact after ESC. (`261c36f`)
- `DrzEngine_PGE::GetKey()` reported keystrokes typed into the PGE console (F1) as app
  inputs — the page under the console reacted to every letter. It now returns an idle
  button while `IsConsoleShowing()`; the hard-coded `Q` (quit) and `F1` keys of the
  engine loop are ignored in the same state, so typing a "q" in the console no longer
  exits the app.
- **Framebuffer output was darkened by one LSB on every non-zero channel**: the old
  `DisplayFrame()` blended each pixel through `fbg_pixela` with `a = 255`, i.e.
  `255 * c >> 8 = c - 1`. The direct conversion writes the exact colour.
- **The framebuffer showed the previous frame.** `fbg_draw` copies fbg's *display* buffer
  and `fbg_flip` swaps afterwards, so every frame reached the screen one `DisplayFrame()`
  late — two frames of latency with vsync. The frame just rendered is presented now.
- A 32 bpp device that reports an alpha channel (`transp.length > 0`) gets it written
  opaque; the old path left it at whatever `fbg_pixela` blended, which a Pi without
  `framebuffer_ignore_alpha=1` composites away.

### Performance

**Rotated and enlarged framebuffer output 43% cheaper** on x86: 0.283 -> 0.161 ms per
frame for 320x240 turned by 90 at scale 3 (RGB565, into cached memory, median of 5
alternated runs). Each pixel is converted once and then repeated in device format, and a
sideways image is read 16 columns at a time instead of one. Same bytes on the 60
combinations of the original check; the default path is untouched. Prompted by the
uConsole (CM4), where the previous version took 5 to 11 ms per frame; not measured there
yet.

All of this is lot 1 and lot 2 of `docs/plan-optimisation-pi-fb.md`. x86 figures are
sanity checks only — the target is an ARM1176 where per-pixel virtual calls and extra
memory passes weigh far more — and every 2D change is proven bit-identical:
`widgetbench --verify` on `menu | road | park` against recordings taken before the
change, plus a 4000-case randomised comparison of the new paths against PGE's own
`FillRect`/`DrawSprite`/`DrawPartialSprite`/`DrawLine`/`DrawRect` in all three paint
modes with primitives straddling every edge of the target (0 mismatches).

- **`LinuxFBGRenderer::DisplayFrame()` converts the draw target straight into the mapped
  framebuffer, in one pass.** It used to make three per pixel: `GetPixel` with its bounds
  checks, a non-inlinable `fbg_pixela` call doing a read-modify-write blend, then fbg's
  own 24→16 bpp conversion byte by byte into write-combined memory. Now: one 32-bit read,
  a shift/or pack, one 16-bit (paired into 32-bit) or 32-bit write, no read of the
  device, no intermediate buffer, no `gettimeofday` per frame. The converter is chosen
  once from the device's reported depth and channel offsets (RGB565 and XRGB/ARGB8888
  fast paths, generic shifts otherwise) and is verified on x86 against a per-channel
  reference for seven layouts, aligned and unaligned rows, odd and even widths.
  **Unmeasured on the Pi**; the plan's estimate is 5–7 ms → under 1 ms per frame at
  320×240.
- **`DrzEngine_PGE::FillRect`, `DrawSprite`, `DrawPartialSprite`, `DrawLine` (axis-aligned)
  and `DrawRect` no longer go through one virtual `Draw()` per pixel, column by column.**
  PGE iterates `x` outside and `y` inside — every pixel 1280 bytes from the previous one
  at 320 wide — and tests the paint mode and the bounds per pixel. The new paths clip
  once, then work row by row: `std::fill`/`std::copy` in `NORMAL`, a per-pixel `a == 255`
  test in `MASK`, and PGE's own float blend, copied verbatim, in `ALPHA`. `CUSTOM` mode
  and non-`NORMAL` sprite sampling stay with PGE. x86 sanity figure: the `road` page
  (sprites in `MASK`, one-pixel `FillRect` spans in `ALPHA`) 0.197 → 0.063 ms.
- **Glyphs are written through `GetPixelBuffer()`** when the backend hands it out: one
  virtual call per glyph instead of two per pixel (`DrawPixel` → `pge->Draw` →
  `SetPixel`). Text-heavy pages (`assistant`) are the ones to watch on the Pi.
- `PixelGameEngineApp` is `final`, so the remaining `pge->Draw()` calls can be
  devirtualised (its definition is in the same translation unit); `DrawPixel` passes the
  32-bit colour through instead of rebuilding it from four components.

## [0.1.0] - 2026-09-12

First tagged state of the extraction: GFX3D pipeline, framebuffer backend, top-of-line-box
text rendering.

### Added

- **`IDrzGraphics::GetFontAscent()`** / `DrzGraphics::GetFontAscent()` — number of
  pixel rows a line box has above its baseline for the current font, the baseline
  being the boundary under the capitals (largest `-yOffset + 1` over its glyphs,
  scanned once per font and cached; 13 for `Solid_Mono8pt7b`, whose capitals occupy
  rows `y + 2 .. y + 12`). Needed to place anything relative to the baseline now that
  `DrawText` takes the top of the line box, e.g. a text cursor whose bottom lines up
  with the capitals: `y + GetFontAscent() - cursorHeight`. Default implementation on
  the interface, so existing `IDrzGraphics` backends keep compiling. (`bc3923f`,
  first shipped as `max(-yOffset)`, one row short, which put such a cursor one row
  above the capitals' bottom — corrected before any release.)
- **`docs/text-rendering.md`** — the contract of `DrawText`, `GetTextBounds` and
  `GetFontAscent` with the alignment recipes (centre, flush top, right-align) and the
  ascent / `yAdvance` of the fonts vanassistant ships.

- **`drz::Model::color`** — base colour of a `drz::Model` (`include/DrzGraphics.h`),
  default `WHITE`. `SetupModel()` stamps it on every `triangleref` it builds, which
  until now left `triangleref::color` at its default black and unused; triangles can be
  recoloured individually afterwards through `tris[i].color`. Set it before calling
  `SetupModel()`. Existing models are unaffected: they never read the field and keep
  rendering white.

- **`IDrzGraphics::GetPixelBuffer()`** — optional direct access to a backend's flat
  32-bit pixel buffer, so `GFX3D`'s rasteriser can fill a flat span without a virtual
  `DrawPixel` call and a redundant bounds check per pixel. Not pure virtual: the default
  returns `nullptr` and every existing backend keeps the per-pixel path unchanged, so
  nothing changes until a backend opts in.

  Measured with `gfx3d-bench --direct` (J7, 320x240, four repeats): frame mean 0.227 ms
  -> 0.211 ms, a further 7% on top of the 28.6% below, image unchanged. A small part of
  that is the benchmark's own per-pixel counter disappearing along the direct path.

  `DrzEngine_PGE` implements it (`include/DrzEngine_PGE.h`): it hands out the PGE draw
  target's data, and only when that target is exactly `GetScreenWidth()` x
  `GetScreenHeight()`, since the caller assumes that row pitch. Measured with
  vanassistant's `widgetbench --frames 1000 --compare` (x86, -O2, 320x240): the
  `assistant` page 0.162 -> 0.110 ms (-32%), `menu` 0.306 -> 0.280 ms (-8.5%), both
  bit-identical under `--verify`. The direct write skips `SetPaintMode` handling, which
  is fine for the opaque flat spans the rasteriser sends through it but not in general
  — do not route anything else through this pointer.

- **`GFX3D` 3D pipeline** — `include/gfx3d.h`, `src/gfx3d.cpp`, a port of
  `olcPGEX_Graphics3D`: `GFX3D::Math` (`mat4x4`/`vec3d`), `PipeLine` (projection, camera,
  transform, texture, 4 light slots, near-plane and viewport clipping), and triangle
  rasterisers backed by a depth buffer. Renders only through `IDrzGraphics`, wired up by
  `GFX3D::ConfigureDisplay()`. Added to `SOURCES`, so both library targets build it.
  (`c579c16`)
- `CLAUDE.md`, plus the `/build` and `/check-consumer` project commands under
  `.claude/commands/`. (`4b4c1d7`)
- **A real `README.md`.** It was a one-line stub (`# tmp-refacto-drzengine`) untouched since
  the first commit. Now covers requirements, the per-backend build commands and the
  one-backend-per-build-directory rule, the CMake options, `add_subdirectory()` integration
  and the link requirements each backend does and does not propagate, a compiled-and-linked
  quick-start app, the facade/interface architecture, the frame lifecycle, and the vendored
  third-party licences.
- `DRZENGINE_OPTIMIZE` CMake option (default ON) — keeps the hot paths at `-O2` even when
  the build type is Debug or unset. Turn it off to step through the rasteriser. (`48ae37e`)

### Changed

- **Breaking: `DrawText(text, x, y, color)` now takes the TOP-LEFT of the text's line
  box; it used to take the baseline** (the Adafruit GFX convention the rasteriser is
  ported from). With the old contract `DrawText("BACK IN 5", 0, 0)` painted rows
  `-10..0` — invisible but for its last row — and every consumer compensated with
  ad-hoc `y + bounds.h`, `y + 60`, `y - 2`. The pen is now placed at
  `y + GetFontAscent() - 1` internally, so text drawn at `y = 0` is fully visible and the
  vertical position depends on the font only, never on the string (a changing value
  no longer jumps). `GetTextBounds(text, x, y)` follows the same convention and keeps
  returning the ink rectangle `DrawText` would paint, so `bounds.y - y >= 0` is the
  leading above the string. **Porting:** delete the compensating offset; to align the
  ink itself with an edge subtract `bounds.y` / `bounds.x`. See `docs/text-rendering.md`.

- **Breaking:** `IDrzSam::Setup()` replaced by `IDrzSam::Say(std::string)`. (`c579c16`)
- `drzenginepgefb` now declares its own libpng dependency (`find_package(PNG REQUIRED)` +
  `target_link_libraries(... PRIVATE PNG::PNG)`). PGE auto-selects its libpng image loader
  on Linux and `src/DrzEngine_PGE.cpp` is the translation unit that compiles it, so the
  dependency belongs to this target. Consumers get it transitively. Side effect: a
  cross-compile sysroot without libpng now fails at configure time rather than at the
  consumer's link step. (`244cb86`)
- `LinuxFBGRenderer::PrepareDevice()` clears both pages of the flip chain once, at start-up,
  now that the per-frame clears are gone. (`48ae37e`)
- `include/DrzGraphics.h` and `src/Widget.cpp` reformatted with clang-format (LLVM style).
  No behaviour change. (`c579c16`)
- `.claude/settings.local.json` is gitignored; `.claude/commands/` stays versioned.
  (`4b4c1d7`)

### Fixed

- **Text at a negative coordinate vanished instead of being clipped.**
  `DrzGraphics::_drawChar` took `uint16_t x, y`; a cursor at `y = -1` became 65535
  and the whole string landed off-screen. Both are `int` now, so text scrolling off
  the top or the left is clipped pixel by pixel like any other primitive.
- **`GetTextBounds("")` returned uninitialised memory.** `_getTextBounds` does not
  touch its outputs for an empty string; the facade now returns `{x, y, 0, 0}` for an
  empty string (and for a missing font, instead of `{0, 0, 0, 0}`). The text
  animators in vanassistant call it with an empty string on the first frame of every
  line, and were placing their cursor from garbage.
- `DrzEngine_PGE::DrawText` no longer sets the cursor and colour itself before
  delegating to `DrzGraphics::DrawText`, which sets both anyway.

- **`GFX3D::ConfigureDisplay()` leaked a full depth buffer per call**
  (`src/gfx3d.cpp`). It allocated `new float[w * h]` every time and dropped the
  previous buffer on the floor, so each additional caller leaked a screen's
  worth of floats. It now reuses the buffer when the screen size is unchanged
  and frees the old one when it is not, which makes it safe for several scene
  widgets to configure the display independently.

- **`GFX3D::PipeLine` rendered with uninitialised light slots** (`include/gfx3d.h`). The
  `lights[4]` member array had no initialiser and `PipeLine::PipeLine()` never touched it,
  so every slot the caller did not explicitly set carried an indeterminate `type`.
  `Render()` switches on that field, so a garbage slot could register itself as an ambient
  or directional light with a garbage colour and direction, and perturb the shading of
  arbitrary faces differently on every run. The array is now value-initialised, which puts
  all four slots at `LIGHT_DISABLED`.

- **`GFX3D` lighting wrapped `uint8_t` on over-lit surfaces** (`src/gfx3d.cpp`). Each
  directional light adds up to `1.0` to `nLightR/G/B`, and the accumulator was only floored
  against the ambient term, never capped. With two or more directional lights the product
  `nLight * col` overflowed 255 and wrapped back down (`1.5 * 200` → `44`), so the brightest
  surfaces rendered *darker* than dimly lit ones. The accumulator is now clamped to `1.0`.
- **`GFX3D` depth buffer was read out of bounds** (`src/gfx3d.cpp`, 4 rasteriser sites). The
  depth *write* was guarded by `DrawPixel()`'s return value, but the *read*
  `m_DepthBuffer[i * _screenW + j]` was not. After the clipped coordinates are truncated to
  int the rasteriser can step one pixel past the viewport, so at the right edge it compared
  against the next row's depth and on the last row it read past the end of the allocation.
  Both are now routed through a bounds-checked `DepthIndex()` helper.
- Dropped a dead `if (light > 0) { int j = 0; }` left over from debugging the directional
  light path.

- **Library was compiled at `-O0` in consumer builds.** A consumer using
  `add_subdirectory()` sets compile options on its own executable only and picks the build
  type for everyone; vanassistant defaults to Debug, so the rasteriser, text rendering and
  widgets were all unoptimised on the Pi. Optimisation flags are now applied per target.
  (`48ae37e`)
- **vanassistant `-DPLATFORM=LINUX_FB` failed to link** with ~22 undefined `png_*` symbols.
  Fixed by the libpng dependency declaration above, with no change to vanassistant.
  (`244cb86`)
- **The emscripten build did not compile.** `DrzEngine_PGE.cpp` included `<DrzSerial_Null.h>`
  under `__EMSCRIPTEN__` but that header had never been written, and the matching branch of
  the constructor created no serial backend at all, leaving `DrzSerial::Get()` null for every
  caller. Added a no-op `IDrzSerial` implementation for platforms with no serial port (reads
  report no byte available, writes are discarded) and instantiated it there. (`6e8949b`)

### Performance

**`GFX3D::PipeLine` frame time cut by 28.6%** on the J7 body (1456 triangles,
320x240, flat + depth + lights + cull_cw): mean 0.318 ms -> 0.227 ms, 3148 ->
4400 FPS. Measured with `gfx3d-bench` over 1000 frames, four repeats, spread
under 2%; x86-64 `-O2`, not yet measured on the Pi. Every change below was
checked with `gfx3d-bench --verify` against a recording of the pre-change
renderer, across six configurations (J7, Scout, 3dface; wire, cull_ccw, no
depth, 640x480). All are faster by 14-32% and none moved a pixel by more than
one least-significant bit.

Splitting the frame by rendering at several resolutions puts the per-triangle
stage at 0.159 ms and the rasteriser at ~13.7 ns/pixel before, 0.097 ms and
~12.2 ns/pixel after: the geometry stage lost 39%, the rasteriser 11%.

- **The clipper no longer normalises what is already normal.**
  `Triangle_ClipAgainstPlane()` normalised its plane normal on entry and
  `Vec_IntersectPlane()` did it again on each of its calls, though every call
  site clips against axis-aligned unit vectors. Its distance lambda also
  opened by normalising the vertex into a variable it never read, and
  recomputed the plane's constant term once per vertex. Five planes per
  triangle made this the single largest waste in the pipeline.
- **Light directions are normalised once in `SetLightSource()`**, not once per
  triangle per light in `Render()`. The direction does not change between
  triangles.
- **Backface culling tests the raw cross product.** Normalising divides by a
  positive length and cannot change the sign of the dot product, so the
  normalise is now done only for the triangles that survive and need shading
  — roughly half of them on a closed mesh.
- **Viewport clipping no longer allocates.** It ran through a `std::list` built
  per triangle: a heap allocation and free for every triangle that survived
  culling, several hundred malloc/free pairs per frame, to hold at most a
  handful of triangles. Two fixed stack buffers hold the same triangles in the
  same order.
- **Triangles wholly inside the viewport skip clipping entirely.** They come
  out of all four plane clips unchanged, which is the normal case for a model
  that fits on screen.
- **Flat spans interpolate no colour.** All three vertices of a flat-shaded
  triangle carry the same colour, so the rasteriser spent four multiply-adds
  and four float-to-byte conversions per pixel arriving back where it started
  — and not even reliably: `(1-t)*c + t*c` can land just under `c` and
  truncate to `c-1`. This is the source of the 1-LSB differences above, and
  the new value is the correct one. The compiler cannot do this: it has no way
  to know the three colours are equal.
- **The rasteriser tests depth before shading.** Occluded pixels no longer pay
  for a colour that is then thrown away.
- **The two halves of `RasterTriangle()` share one span routine.** They ran
  textually identical copies of the inner loop. On x86 `-O2` this was worth
  nothing on its own — the compiler already hoisted the flag tests and dropped
  the unread `u`/`v` interpolation — but it is what makes the flat-colour path
  above expressible once instead of twice.
- Per-triangle setup no longer divides out `u`/`v` steps with no texture bound,
  or colour steps on a flat triangle. Bit-exact, and worth nothing measurable
  on x86 where the divider is cheap and the compiler had already eliminated
  most of it; kept for ARM, where VFP division is slow and unpipelined. Unmeasured
  on target.

Earlier work, not measured on target hardware — these remove work rather than
trade accuracy for speed.

- `LinuxFBGRenderer::PrepareDrawing()`, `ClearBuffer()` and `DrawLayerQuad()` are no-ops.
  PGE calls all three every frame and each wiped the whole screen, while `DisplayFrame()`
  rewrites every pixel it owns immediately afterwards. (`48ae37e`)
- `GFX3D` caches the screen size in `ConfigureDisplay()` instead of calling the virtual
  `GetScreenWidth()` once per pixel (twice when the depth test passes) to index the depth
  buffer — 8 call sites. (`48ae37e`)
- `GFX3D` texture sampling computes one reciprocal instead of two divisions per pixel, and
  only when the depth test passes, so occluded pixels no longer pay for it. Not bit-identical
  in floating point (one extra rounding); irrelevant here, the result indexes integer texels.
  (`48ae37e`)

### Known issues

- Enabling `BUILD_PGELIB` and `BUILD_PGEFBLIB` in a single configure silently builds
  `drzenginepge` as a framebuffer library: `add_compile_definitions(USE_FBGPLATFORM)` is
  directory-scoped. Configure one backend per build directory. See `CLAUDE.md`.
- `include/gfx3d.h` does not compile with `EXPORT_TRIANGLES` defined — stray brace in
  `Model::_loadTris`.
- `PipeLine::Render` no longer allocates per frame (fixed in `a85e0ef`, two stack buffers
  replaced the per-triangle `std::list`); this entry had outlived its fix.
- `LinuxFBGRenderer::DisplayFrame()` — fixed in *Unreleased* above (direct conversion).
