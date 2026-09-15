---
description: Test the framebuffer backend without the Pi — build vanassistant for BUILDROOT, check the binary is current, boot the Buildroot image under QEMU raspi0 with a window (play | headless | stop)
argument-hint: "[play|play --stats|headless|headless 40 2 1|bench|stop]  (default: play)"
allowed-tools: Bash(/home/drzoid/dev/vanassistant/.claude/scripts/va_qemu.sh:*), Bash(cat:*), Bash(grep:*), Read
---

The framebuffer backend (`include/FramebufferPlatform.h`, `drzenginepgefb`) can only be
seen running on a real `/dev/fb0`. Without the Pi, vanassistant's QEMU harness boots the
production Buildroot image (kernel, DTB, copy of `rootfs.ext2` with today's binary
injected) under `qemu-system-arm -M raspi0`, where the real `bcm2708_fb` driver exposes a
320x240 16 bpp RGB565 framebuffer exactly like the Pi's. The harness and its `raspi0`
quirks are documented in `vanassistant/.claude/skills/vanassistant-qemu/SKILL.md`; this
command only drives it from here. Mode: `$1` (default `play`).

| `$1` | does |
| --- | --- |
| `play` | cross-compile vanassistant for `BUILDROOT` (production flags, no stats, no copy into the Buildroot overlay), check the binary is newer than every source of **both** repos and print the git state of both, build the image, open the QEMU window in the background, wait for the `PGE Framebuffer:` line |
| `play --stats` | same with `DRZENGINE_FRAME_STATS=ON` (a `drzengine frame stats` line every 5 s in the serial log) |
| `headless` | 60 s boot without a window, two PNG screenshots of the emulated screen in `vanassistant/build.qemu/`, console summary — for checking a change yourself |
| `headless 40 2 1` | same, but presses `1` on the emulated USB keyboard (QEMU monitor `sendkey` names, space-separated) before the screenshots: the menu page must show — this is how the evdev input of `FramebufferPlatform.h` is checked |
| `stop` | stop the QEMU started by `play` |
| `bench` | cross-compile `widgetbench`, `gfx3dbench` (`BENCH_FB=ON`) and `fbpresentbench`, run them in the guest instead of the app with `--verify` against x86 recordings, capture the test card — proves the lot-0 benches run on ARM and render bit-identically to x86; no timing value (`docs/plan-optimisation-pi-fb.md` §0.2, §0.3) |

Run:

```
/home/drzoid/dev/vanassistant/.claude/scripts/va_qemu.sh $1
```

For `play`: relay the output as is — binary/source dates, git state of both repos, the
`PGE Framebuffer: ... bpp, ... layout, vsync ...` line — then hand over: the user tests
in the window; stop with `stop` or by closing it. The window's keyboard is an emulated
USB keyboard the app reads through evdev (`1`..`4` are K1..K4, `F1` the PGE console,
`Q` quits). Do not run `headless` or take screenshots on top of a `play`. If the binary
check fails, the incremental build failed: show the compiler error.

For `headless`: Read the two PNGs (`vanassistant/build.qemu/shot0.png`, `shot1.png`)
and report what is on screen and whether the app stayed alive (FPS lines until the end,
no `exited with status`), and whether the keyboard was found (`PGE Framebuffer:
keyboard "QEMU QEMU USB Keyboard" on /dev/input/event0`; it enumerates about a second
after the app starts, which the periodic rescan covers).

What it proves: the device opens, which converter the backend picked, the image is right,
the app lives. What it cannot give: any timing — TCG emulation with an `-icount` clock.
Measurements are the Pi's job (`docs/plan-optimisation-pi-fb.md`, lot 0).
