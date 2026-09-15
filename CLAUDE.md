# DrzEngine

Static C++20 library providing a portable engine layer — graphics, inputs, serial, widgets,
display pages — on top of a swappable platform backend. The only backend today is
[olcPixelGameEngine](https://github.com/OneLoneCoder/olcPixelGameEngine) (`DrzEngine_PGE`),
built either against X11/OpenGL or against the Linux framebuffer via a custom PGE
platform + renderer.

Target hardware is small and slow (Raspberry Pi Zero, 320x240-ish screens, buildroot
rootfs). The real consumer is `/home/drzoid/dev/vanassistant`, which pulls this repo in
with `add_subdirectory()` — see *Consumer* below. This repo is the reusable part extracted
from vanassistant; `0.1.0` (2026-09-12) is the first tagged state. `README.md` is the
user-facing build/integration guide, this file holds what an agent needs beyond it.

## Build

Out-of-tree, one configure per backend (see the `USE_FBGPLATFORM` gotcha — do **not**
enable both libs in a single configure):

```bash
# X11 / OpenGL library + test app
cmake -S . -B build -DBUILD_DOC=OFF -DBUILD_PGEFBLIB=OFF
cmake --build build -j$(nproc)          # -> build/libdrzenginepge.a, build/test_drzengine_pge

# Linux framebuffer library (fbgraphics), no X11 needed
cmake -S . -B build.fb -DBUILD_DOC=OFF -DBUILD_PGELIB=OFF -DBUILD_TEST_APPS=OFF
cmake --build build.fb -j$(nproc)       # -> build.fb/libdrzenginepgefb.a
```

`cmake --preset default` also works (Unix Makefiles, Debug, `binaryDir = build/`) but keeps
every option at its default (everything ON).

Options: `BUILD_PGELIB`, `BUILD_PGEFBLIB`, `BUILD_DOC`, `BUILD_TEST_APPS` — all default ON.
`DRZENGINE_OPTIMIZE` (default ON) keeps the hot paths at `-O2` even when the build type is
Debug or unset, because a consumer's Debug build would otherwise compile the whole
rasteriser at `-O0`; turn it off to step through the rasteriser.
`BUILD_DOC` only warns when Doxygen is missing. Test apps additionally need
OpenGL (GLVND), X11 and pthread.

`BUILD_PGEFBLIB` requires libpng at configure time: PGE auto-selects its libpng image
loader on Linux and compiles it into `src/DrzEngine_PGE.cpp`, so `drzenginepgefb` links
`PNG::PNG`. A cross-compile sysroot without libpng now fails at configure instead of at the
consumer's link step. If a build genuinely needs no image loading, defining
`OLC_IMAGE_HEADLESS` drops the loader and the dependency with it.

There is no test suite. `test_drzengine_pge` is a manual smoke app (opens a 320x240 window
at pixel size 2, `Q` quits, `F1` opens the PGE console). It calls `serial->Setup()` on
`/dev/pts/1` and will fail there unless a pty exists — that is expected when you only want
to check that things link.

`build/` and `.cache/` are gitignored; prefer building into the scratchpad or `build.*/`
when you just need a compile check, so the user's `build/` and `compile_commands.json`
(used by clangd, see `.vscode/settings.json`) stay intact.

## Architecture

Everything is wired through the same pattern: a pure interface `IDrzX`, plus a static
facade `DrzX` holding a single `IDrzX*` set at startup.

| Facade | Interface | Implementation |
| --- | --- | --- |
| `DrzEngine` | `IDrzEngine` | `DrzEngine_PGE` |
| `DrzGraphics` | `IDrzGraphics` | `DrzEngine_PGE` |
| `DrzInputs` | `IDrzInputs` | `DrzEngine_PGE` |
| `DrzSerial` | `IDrzSerial` | `DrzSerial_Linux` (header-only) |
| `DrzSam` | `IDrzSam` | provided by the app (speech synthesis) |

`DrzEngine_PGE` implements three of those interfaces at once and **registers itself from
its own constructor** (`DrzEngine::Set(this); DrzGraphics::Set(this); DrzInputs::Set(this);`).
`DrzSerial_Linux` does the same (`DrzSerial::Set(this)`), which is why
`new DrzSerial_Linux();` appears with its result discarded — the object is reachable through
the facade, intentionally leaked.

Consequence: **construction order matters**. Anything calling `DrzGraphics::Get()` in its
constructor (e.g. `Widget`, `TestApp`) must be created *after* the backend object.

`DrzGraphics` is not a pure passthrough: it owns the font map, text cursor, text colours and
the whole Adafruit-GFX-style glyph rasteriser (`_drawChar`/`_writeChar`/`_getTextBounds` in
`src/DrzGraphics.cpp`), and draws text by calling back into `instance->DrawPixel()`. So
`DrzEngine_PGE::DrawText` deliberately delegates to `DrzGraphics::DrawText` rather than to
`olc::PixelGameEngine::DrawString`. Text does nothing until the app has called `LoadFont`
+ `SetFont`.

`IDrzGraphics::GetPixelBuffer()` is the one deliberate hole in the abstraction: an optional
flat `Color*` to the backend's draw target (default `nullptr`), which `GFX3D`'s flat-span
rasteriser and `DrzGraphics::_drawChar` write through directly to skip the per-pixel
virtual `DrawPixel`. `DrzEngine_PGE` hands it out only while the draw target is exactly
screen-sized **and the paint mode is `NORMAL`** — a direct write cannot honour
`MASK`/`ALPHA`, so callers must keep a `DrawPixel` fallback for the `nullptr` case, and
may then use the pointer for opaque writes without further ceremony.

`DrzEngine_PGE::FillRect`, `DrawSprite`, `DrawPartialSprite`, `DrawLine` (axis-aligned) and
`DrawRect` do **not** delegate to PGE: PGE draws them column by column through one virtual
`Draw()` per pixel, so `src/DrzEngine_PGE.cpp` reimplements them row by row, copying PGE's
clipping and its `ALPHA` float blend verbatim (`BlendAlpha`, `BlitRow`) so the bytes are
identical. `CUSTOM` mode and non-`NORMAL` sprite sampling fall back to PGE. If you change
what `Draw()` means (blend factor, default alpha), change these too, and re-run the
equivalence check described in the changelog (`widgetbench --verify` + a randomised
comparison against `pge->FillRect`/`DrawPartialSprite`).

**`DrawText(text, x, y)` takes the top-left of the line box, not the baseline** (since
2026-09-12; the private `_drawChar`/`_getTextBounds` helpers still speak Adafruit baseline,
`DrawText`/`GetTextBounds` shift by `GetFontAscent()` before calling them). `docs/text-rendering.md`
is the contract — point callers there instead of letting them add glyph heights to `y`.

### Frame lifecycle

```
main()
  new DrzEngine_PGE(w, h, pixelSize)   // registers itself into the facades
  new App()                            // implements IDrzEngineApp
  DrzEngine::UseApp(app)
  DrzEngine::Setup()   -> engine->Setup() (pge->Construct) then app->Setup()
  DrzEngine::Start()   -> engine->Start() -> pge->Start()   // blocks
                            PixelGameEngineApp::OnUserUpdate(dt)
                              -> DrzEngine::Loop(dt) -> app->Update(dt)
                            OnConsoleCommand -> DrzEngine::AppCommand -> app->Command
```

An app implements `IDrzEngineApp` (`Setup` / `Update` / `Command` / `Data`). Rendering is
the app's job inside `Update`; there is no separate render callback at engine level.

`DisplayPageManager` is the optional UI layer above that: static list of `DisplayPage*`,
each owning `Widget*`s. The app calls `DisplayPageManager::ReadInputs/Update/Render` from
its `Update`, and pages navigate with `GoToPage(name)` / `Back()`. `Widget` draws in
widget-local coordinates and offsets by `screenX/screenY`.

## Layout

```
include/            public headers (all consumers add this to their include path)
  IDrz*.h           interfaces
  Drz*.h            static facades
  DrzEngine_PGE.h   PGE backend (also declares the private PixelGameEngineApp wrapper)
  FramebufferPlatform.h  olc::Platform + olc::Renderer over lib/fb (Linux framebuffer)
  DrzGraphics.h     Color/Sprite/font/rect/vec + IDrzGraphics + DrzGraphics
  gfx3d.h           GFX3D: the active 3D pipeline
  olcPixelGameEngine.h   vendored third party — do not edit or reformat
src/                implementations of the above
lib/fb/             vendored fbgraphics (C) — do not edit
examples/project_template/   skeleton for a downstream project
docs/Doxyfile.in    used when BUILD_DOC=ON
TestApp.{h,cpp}, test_drzengine_pge.cpp   manual smoke app at repo root
```

## The two 3D stacks

There are two, and they overlap. Know which one you are touching:

- **`gfx3d.h` / `src/gfx3d.cpp` — `drz::GFX3D`.** The active one, and since 2026-09-10 the
  only one that actually rasterises: vanassistant's `SceneWidget` used to be a second,
  self-contained renderer (painter's algorithm, no depth buffer) and now delegates here.
  A port of `olcPGEX_Graphics3D`: `GFX3D::Math` (`mat4x4`, `vec3d` with
  `w = 1`), `PipeLine` (projection / camera / transform / textures / 4 light slots /
  clipping), triangle rasterisers with a `float* m_DepthBuffer`. It renders through
  `IDrzGraphics` only, via the static `_gfx` set by `GFX3D::ConfigureDisplay(gfx)` — call
  that once, after the backend exists and before `ClearDepth()`/`Render()`.
- **`DrzGraphics.h` — `drz::graphics::Vector` / `Matrix4x4` / `Model`.** Older, thinner,
  row-vs-column conventions differ from `GFX3D::Math`, `Model` builds `triangleref`s that
  point into the caller's vertex vector. `TODO.md` still lists it as unfinished. Prefer
  `GFX3D` for new code; do not mix `graphics::vec3d` (`w` uninitialised by
  `Vector::Add`/`Sub`) with `GFX3D::vec3d` (`w = 1`) without converting explicitly.
  `Matrix4x4` also disagrees with itself: `CreateTranslationMatrix` writes the offset to
  column 3 while `MultiplyVector` reads it from row 3, so a translation built that way is
  silently ignored. Callers work around it by adding the offset by hand.

## Conventions

- `#pragma once`, never include guards. `#pragma region` / `#pragma endregion` to group
  members — keep them balanced and named the same on both ends.
- Namespaces: `drz` for everything; `drz::graphics` and `drz::inputs` for the value types,
  re-exported into `drz` with `using namespace ...` at the bottom of the header.
- Public headers are included angle-style (`#include <DrzGraphics.h>`) because `include/`
  is on the include path of every target; `src/*.cpp` sometimes uses `"..."` for its own
  header. Both work — match the file you are editing.
- Doxygen `/** @brief ... */` on classes; plain `//` comments elsewhere. Comment density is
  low; do not add narration.
- Formatting is LLVM clang-format (2-space indent, 80 columns). There is no
  `.clang-format` file, so `clang-format -i` uses LLVM defaults, which matches. **Only
  format files you actually changed**, and never `include/olcPixelGameEngine.h` or
  `lib/fb/**`.
- Interface changes are breaking changes for vanassistant (recent examples:
  `IDrzSam::Setup()` → `IDrzSam::Say(std::string)`, `DrawText` taking the top of the line
  box). When you touch an `IDrz*.h`, say so explicitly and check the consumer
  (`/check-consumer`). vanassistant's `CLAUDE.md` asks for a `checkpoint` tag in **both**
  repos before a batch of changes the user will validate visually — do that here too.

## Changelog

`CHANGELOG.md` is kept up to date as part of the work, not afterwards. Before committing,
add an entry under `## [Unreleased]` for anything an outside reader would notice:

- public API changes (mark breaking ones **Breaking:**), new or renamed CMake options,
  changed build/link requirements, behaviour changes, fixed defects, performance work
- append the short commit SHA once committed, e.g. `` (`48ae37e`) ``
- move an item out of *Known issues* in the same commit that fixes it

Skip it for: formatting-only changes, comments, internal refactors with no observable
effect, and edits to `CLAUDE.md` or `.claude/` themselves. When in doubt, one line is
cheaper than a missing entry — but do not invent a category, reuse the sections already
there (Added / Changed / Fixed / Performance / Known issues).

## Gotchas

- **`USE_FBGPLATFORM` leaks across targets.** `add_compile_definitions(USE_FBGPLATFORM)`
  sits inside the `BUILD_PGEFBLIB` block but is directory-scoped, so with both options ON
  (the default) `drzenginepge` is *also* compiled with the framebuffer platform — you get a
  library named "pge" that is really an FB build, silently. Always configure one backend
  per build directory. If you fix this, `target_compile_definitions(drzenginepgefb PRIVATE ...)`
  is the fix, and it must stay in sync with vanassistant's own
  `add_compile_definitions(USE_FBGPLATFORM)` for its FB platforms.
- **`OLC_PGE_APPLICATION` is defined exactly once**, in `src/DrzEngine_PGE.cpp`. Never
  define it elsewhere or the link breaks with duplicate symbols.
- **The custom platform macros must be set before `olcPixelGameEngine.h` is included**,
  which is why the `#undef OLC_PLATFORM_CUSTOM_EX` / `#define ... LinuxFBGPlatform` block is
  duplicated in both `DrzEngine_PGE.h` and `DrzEngine_PGE.cpp`. Keep the two copies identical.
- **`DrzEngine_PGE::DrawPartialSprite` casts `drz::graphics::Sprite*` to `olc::Sprite*`**
  and reads its `width`, `height`, pixel vector and `modeSample` through that cast. It only
  works because the two classes happen to share a layout (`int32_t width, height`, a
  `std::vector<Pixel|Color>`, then `Mode modeSample`). Reordering or inserting members in
  `Sprite` — or adding a vtable to it — corrupts sprite drawing at runtime with no
  compiler error.
- **PGE never calls `Renderer::PrepareDevice()` on a custom platform** (only its GLUT
  platform does), so anything the framebuffer renderer must do once at start-up belongs in
  `CreateDevice()`. The old "clear both pages in `PrepareDevice()`" code never ran.
- **The framebuffer backend ignores the draw target's alpha.** `DisplayFrame()` converts RGB
  only; the GL backends composite the layer over black (`GL_BLEND`), so an alpha-0 pixel is
  invisible under X11 and shows its RGB on the Pi. A sprite with transparent pixels drawn
  in `NORMAL` mode (which copies RGBA as is) therefore looks fine on the desktop and wrong
  on the device — draw it in `MASK` (alpha 0/255) or `ALPHA` mode. vanassistant's
  `widgetbench` reports non-opaque pixels per page for exactly this reason. Not fixed in
  the converter on purpose: compositing there would cost every pixel on the Pi and hide an
  app bug that also erases whatever lies under the "transparent" pixels.
- **`olcPixelGameEngine.h` exists twice**: here and in `vanassistant/include/`. vanassistant's
  include path lists its own directory first, so *its* copy wins for its own translation
  units while this repo's copy is used for the library. If PGE behaviour differs between the
  two, that divergence is why.
- **`DisplayPageManager.h` has `using namespace drz;` at global scope in a header**, and
  `DisplayPage`/`DisplayPageManager` are themselves outside `namespace drz`. Anything
  including it inherits that. Don't copy the pattern; moving them into `drz` is a breaking
  change for vanassistant.
- **`TestApp.h` re-declares its own `IDrzEngineApp`** at global scope. It is dead code —
  inside `namespace drz`, lookup resolves to `drz::IDrzEngineApp` from the already-included
  `DrzEngine.h`, which is why it compiles. Delete the duplicate rather than following it.
- **`gfx3d.h` has a stray `}` inside `#ifdef EXPORT_TRIANGLES`** in `Model::_loadTris`
  (~line 157): the file only compiles while `EXPORT_TRIANGLES` is undefined. Fix the brace
  before using that debug path.
- `examples/project_template/CMakelists.txt` (lowercase `l`, and it is truncated — no
  targets) references a stale option name `BUILD_FBLIB`; the real one is `BUILD_PGEFBLIB`.
  Same stale name in vanassistant's CMakeLists, where it is harmless.
- `DrzEngine_PGE::Now()` reads `start`, which is only assigned in `Start()`; calling `Now()`
  before the main loop returns garbage.
- **The value structs have no member initialisers**, and that has produced four separate
  runtime bugs so far. `graphics::vec3d` is a bare `{float x, y, z, w;}`, and `PipeLine`'s
  `sLight` was the same until it was value-initialised. Declaring one as a class member
  without an explicit initialiser gives you indeterminate data that the renderer then reads
  every frame — a camera position, or a light `type` that `Render()` switches on. Always
  initialise them at the declaration; adding defaults to the structs themselves would close
  the category outright and is worth doing.

## Performance

Measure with **`vanassistant/tools/gfx3d-bench`**, a headless benchmark that drives this
pipeline against a recording `IDrzGraphics`. It exists because `obj-viewer` cannot measure
anything: it is an interactive X11 app that never exits, times nothing, and advances its
rotation from the wall clock, so no two runs render the same frames.

```bash
cmake -S tools/gfx3d-bench -B tools/build.gfx3dbench    # from the vanassistant repo
cmake --build tools/build.gfx3dbench -j$(nproc)
./tools/gfx3dbench models/J7_body.obj --json /tmp/base.json     # before
./tools/gfx3dbench models/J7_body.obj --compare /tmp/base.json  # after
```

The workload is deterministic (a full turn split across `--frames`), so two runs with the
same arguments submit identical geometry and are directly comparable.

**Run-to-run spread of the frame median is ~3% at the default 1000 frames (~8% at 240).
A delta under 3% is not a result.** `--compare` labels those `(noise)`.

Reference numbers on x86_64 at `-O2`, J7 body (1456 triangles submitted, ~522 rasterised
after culling), 320x240 — the app's real resolution. **Take a fresh baseline before
measuring**; these are here to know the order of magnitude, not to compare against:

| Date | State | Frame mean | Split |
| --- | --- | --- | --- |
| 2026-09-10 | first measurement | 0.318 ms (~3150 FPS, 9578 px/frame) | 0.159 ms geometry + ~13.7 ns/px |
| 2026-09-11 | `a85e0ef` (clipper, culling, no-alloc viewport clip, flat spans), −28.6% | 0.227 ms (~4400 FPS) | 0.097 ms + ~12.2 ns/px |
| 2026-09-12 | `GetPixelBuffer()` in `DrzEngine_PGE` (`5d25b9b`), `--direct` | 0.211 ms | — |

- Geometry (transform, cull, clip) and fill weigh about the same at 320x240 — optimising
  the rasteriser alone cannot win more than half the frame.
- Lighting is free (0.293 vs 0.297 ms without it, inside the noise). Do not spend effort
  there.
- Dropping `RENDER_CULL_CW` takes the frame from 0.293 to 0.703 ms for only 37% more pixels:
  the cost is the extra triangles going through transform and clipping, not fill.
- Every optimisation so far was proven pixel-identical with `gfx3d-bench --verify` (and on
  the app's pages with vanassistant's `widgetbench --verify`). Keep doing that.

These numbers are x86_64. The real target is a Pi Zero W; the bench is single-platform for
now, so do not extrapolate a desktop win to the embedded build without measuring there.
vanassistant carries a `vanassistant-gfx3d-bench` skill with the same protocol.

The framebuffer/Pi work is planned in `docs/plan-optimisation-pi-fb.md` (progression
table, batches, pending decisions, measurement table). Read it before touching
`FramebufferPlatform.h`, the 2D primitives in `DrzEngine_PGE`, or `GetPixelBuffer()`, and
update its table and journal as items land.

## Consumer: vanassistant

`/home/drzoid/dev/vanassistant` does `add_subdirectory(/home/drzoid/dev/drzengine ...)`,
turns all four options OFF, then re-enables exactly one of `BUILD_PGELIB` / `BUILD_PGEFBLIB`
from its `-DPLATFORM=` (`LINUX_X11`, `PI_X11`, `WASM`, `WIN` -> PGE;
`LINUX_FB`, `PI_FB`, `BUILDROOT` -> PGEFB). It builds at C++17 while this library builds at
C++20 — keep the public headers C++17-clean.

Its `LINUX_FB` block does not link libpng itself, unlike `PI_FB` and `LINUX_X11`. That used
to fail at link with ~22 undefined `png_*` symbols; `drzenginepgefb` now declares the
dependency itself, so consumers get it transitively and the duplicate `find_package(PNG)`
calls in vanassistant's platform blocks are redundant (harmless, they can go whenever).

Before finishing an API change here, compile the consumer:

```bash
cmake -S /home/drzoid/dev/vanassistant -B <scratch>/va -DPLATFORM=LINUX_X11
cmake --build <scratch>/va -j$(nproc)
```

## Where things stand

`CHANGELOG.md` is the current record — read it rather than trusting a summary here. The
short version as of `0.1.0` (2026-09-12): the `GFX3D` pipeline landed and vanassistant
renders through it, `DrawText` takes the top of the line box (`docs/text-rendering.md`),
`GetFontAscent()`, `Model::color` and `GetPixelBuffer()` exist, `IDrzSam::Setup()` became
`Say(std::string)`, and the framebuffer backend got a first pass of optimisation.

Since 2026-09-15 (first batch of `docs/plan-optimisation-pi-fb.md`, state before it tagged
`checkpoint-beforefbplan` in both repos): `DisplayFrame()` converts the draw target
straight into the framebuffer in one pass (fbgraphics only opens/maps the device now),
the 2D primitives in `DrzEngine_PGE` are row-major, the glyph rasteriser uses the direct
buffer, and `DRZENGINE_FRAME_STATS` prints app / vsync / present timings. **All of it is
unmeasured on the Pi** (proven bit-identical on x86, and the framebuffer path functionally
under QEMU `raspi0` — vanassistant's `va_qemu.sh` / skill `vanassistant-qemu` boots the
Buildroot image with the real `bcm2708_fb` driver and screenshots it; no timings from it);
the plan's lot 0 says how to measure when the Pi is back, and its *Progression* table is
the state to update.

A CAN-bus transport (`IDrzCan`, SLCAN binding) is being planned in
`vanassistant/docs/plan-migration-canbus.md`; no code lands in this repo for it until that
spec is frozen.
