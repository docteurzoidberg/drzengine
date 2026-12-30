#pragma once

#include <fbgraphics.h>
#include <fbg_fbdev.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <DrzFrameStats.h>

#define OLC_GFX_CUSTOM_EX
#define OLC_PLATFORM_CUSTOM_EX

#include "olcPixelGameEngine.h"

// Keyboard input for the framebuffer platform.
//
// Every evdev device under /dev/input that reports keyboard keys -- a USB
// keyboard, or the gpio-keys device the Pi's four buttons are declared as --
// is read non-blocking once per frame from HandleSystemEvent() and its
// KEY_* codes are forwarded to PGE as olc::Key states, so the app sees the
// same K1..K4 it sees from a desktop keyboard. Devices are grabbed
// (EVIOCGRAB): the keystrokes are the app's, not the virtual console's.
// /dev/input is rescanned once a second -- a USB keyboard enumerates after
// the app has started on a Buildroot boot (and under QEMU), and a device
// can go away -- which costs one opendir per second.
class EvdevKeyboard {
public:
    ~EvdevKeyboard() {
        for (const Device& d : devices) close(d.fd);
    }

    // Called once per frame from the engine thread.
    void Poll(olc::PixelGameEngine* pge) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextScan) {
            Scan(pge);
            nextScan = now + std::chrono::seconds(1);
        }
        for (size_t i = 0; i < devices.size();) {
            if (Drain(devices[i].fd, pge)) {
                ++i;
                continue;
            }
            // Unplugged: whatever it held is not coming back up.
            std::cout << "PGE Framebuffer: keyboard gone: " << devices[i].path << std::endl;
            close(devices[i].fd);
            devices.erase(devices.begin() + i);
            for (int k = 0; k < (int)olc::Key::ENUM_END; k++) pge->olc_UpdateKeyState(k, false);
            pge->olc_UpdateKeyFocus(!devices.empty());
        }
    }

    // Linux KEY_* code -> olc::Key, following the X11 platform's mapKeys:
    // both Enter keys are ENTER (no PGE platform ever produces RETURN, and
    // the console listens to ENTER), the OEM keys are the US layout's
    // punctuation, OEM_8 has no X11 equivalent and stays unmapped.
    static olc::Key MapKey(uint16_t code) {
        switch (code) {
            case KEY_A: return olc::Key::A; case KEY_B: return olc::Key::B; case KEY_C: return olc::Key::C;
            case KEY_D: return olc::Key::D; case KEY_E: return olc::Key::E; case KEY_F: return olc::Key::F;
            case KEY_G: return olc::Key::G; case KEY_H: return olc::Key::H; case KEY_I: return olc::Key::I;
            case KEY_J: return olc::Key::J; case KEY_K: return olc::Key::K; case KEY_L: return olc::Key::L;
            case KEY_M: return olc::Key::M; case KEY_N: return olc::Key::N; case KEY_O: return olc::Key::O;
            case KEY_P: return olc::Key::P; case KEY_Q: return olc::Key::Q; case KEY_R: return olc::Key::R;
            case KEY_S: return olc::Key::S; case KEY_T: return olc::Key::T; case KEY_U: return olc::Key::U;
            case KEY_V: return olc::Key::V; case KEY_W: return olc::Key::W; case KEY_X: return olc::Key::X;
            case KEY_Y: return olc::Key::Y; case KEY_Z: return olc::Key::Z;
            case KEY_0: return olc::Key::K0; case KEY_1: return olc::Key::K1; case KEY_2: return olc::Key::K2;
            case KEY_3: return olc::Key::K3; case KEY_4: return olc::Key::K4; case KEY_5: return olc::Key::K5;
            case KEY_6: return olc::Key::K6; case KEY_7: return olc::Key::K7; case KEY_8: return olc::Key::K8;
            case KEY_9: return olc::Key::K9;
            case KEY_F1: return olc::Key::F1;   case KEY_F2: return olc::Key::F2;   case KEY_F3: return olc::Key::F3;
            case KEY_F4: return olc::Key::F4;   case KEY_F5: return olc::Key::F5;   case KEY_F6: return olc::Key::F6;
            case KEY_F7: return olc::Key::F7;   case KEY_F8: return olc::Key::F8;   case KEY_F9: return olc::Key::F9;
            case KEY_F10: return olc::Key::F10; case KEY_F11: return olc::Key::F11; case KEY_F12: return olc::Key::F12;
            case KEY_UP: return olc::Key::UP;     case KEY_DOWN: return olc::Key::DOWN;
            case KEY_LEFT: return olc::Key::LEFT; case KEY_RIGHT: return olc::Key::RIGHT;
            case KEY_SPACE: return olc::Key::SPACE; case KEY_TAB: return olc::Key::TAB;
            case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return olc::Key::SHIFT;
            case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return olc::Key::CTRL;
            case KEY_INSERT: return olc::Key::INS;  case KEY_DELETE: return olc::Key::DEL;
            case KEY_HOME: return olc::Key::HOME;   case KEY_END: return olc::Key::END;
            case KEY_PAGEUP: return olc::Key::PGUP; case KEY_PAGEDOWN: return olc::Key::PGDN;
            case KEY_BACKSPACE: return olc::Key::BACK; case KEY_ESC: return olc::Key::ESCAPE;
            case KEY_ENTER: case KEY_KPENTER: return olc::Key::ENTER;
            case KEY_PAUSE: return olc::Key::PAUSE;    case KEY_SCROLLLOCK: return olc::Key::SCROLL;
            case KEY_KP0: return olc::Key::NP0; case KEY_KP1: return olc::Key::NP1; case KEY_KP2: return olc::Key::NP2;
            case KEY_KP3: return olc::Key::NP3; case KEY_KP4: return olc::Key::NP4; case KEY_KP5: return olc::Key::NP5;
            case KEY_KP6: return olc::Key::NP6; case KEY_KP7: return olc::Key::NP7; case KEY_KP8: return olc::Key::NP8;
            case KEY_KP9: return olc::Key::NP9;
            case KEY_KPASTERISK: return olc::Key::NP_MUL; case KEY_KPSLASH: return olc::Key::NP_DIV;
            case KEY_KPPLUS: return olc::Key::NP_ADD;     case KEY_KPMINUS: return olc::Key::NP_SUB;
            case KEY_KPDOT: return olc::Key::NP_DECIMAL;  case KEY_DOT: return olc::Key::PERIOD;
            case KEY_EQUAL: return olc::Key::EQUALS;      case KEY_COMMA: return olc::Key::COMMA;
            case KEY_MINUS: return olc::Key::MINUS;
            case KEY_SEMICOLON: return olc::Key::OEM_1;  case KEY_SLASH: return olc::Key::OEM_2;
            case KEY_GRAVE: return olc::Key::OEM_3;      case KEY_LEFTBRACE: return olc::Key::OEM_4;
            case KEY_BACKSLASH: return olc::Key::OEM_5;  case KEY_RIGHTBRACE: return olc::Key::OEM_6;
            case KEY_APOSTROPHE: return olc::Key::OEM_7; case KEY_CAPSLOCK: return olc::Key::CAPS_LOCK;
            default: return olc::Key::NONE;
        }
    }

private:
    struct Device { int fd; std::string path; };
    std::vector<Device> devices;
    std::chrono::steady_clock::time_point nextScan{};   // epoch: scan on the first Poll

    static bool TestBit(const unsigned long* bits, unsigned bit) {
        return (bits[bit / (8 * sizeof(unsigned long))] >> (bit % (8 * sizeof(unsigned long)))) & 1UL;
    }

    // A keyboard is any device with EV_KEY and at least one key we map:
    // a gpio-keys device declares only the codes it is wired to.
    static bool IsKeyboard(int fd) {
        unsigned long ev[(EV_MAX + 8 * sizeof(unsigned long)) / (8 * sizeof(unsigned long))] = {};
        unsigned long keys[(KEY_MAX + 8 * sizeof(unsigned long)) / (8 * sizeof(unsigned long))] = {};
        if (ioctl(fd, EVIOCGBIT(0, sizeof(ev)), ev) < 0 || !TestBit(ev, EV_KEY)) return false;
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0) return false;
        for (unsigned code = 0; code <= KEY_MAX; code++)
            if (TestBit(keys, code) && MapKey((uint16_t)code) != olc::Key::NONE) return true;
        return false;
    }

    bool IsOpen(const std::string& path) const {
        for (const Device& d : devices) if (d.path == path) return true;
        return false;
    }

    void Scan(olc::PixelGameEngine* pge) {
        DIR* dir = opendir("/dev/input");
        if (!dir) return;
        while (const struct dirent* e = readdir(dir)) {
            if (std::strncmp(e->d_name, "event", 5) != 0) continue;
            const std::string path = std::string("/dev/input/") + e->d_name;
            if (IsOpen(path)) continue;
            const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) continue;
            if (!IsKeyboard(fd)) { close(fd); continue; }
            char name[64] = "?";
            ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
            const bool grabbed = ioctl(fd, EVIOCGRAB, 1) == 0;
            std::cout << "PGE Framebuffer: keyboard \"" << name << "\" on " << path
                      << (grabbed ? "" : " (not grabbed: the console sees the keys too)") << std::endl;
            devices.push_back({ fd, path });
            pge->olc_UpdateKeyFocus(true);
        }
        closedir(dir);
    }

    // Forward every pending event; false when the device is gone.
    static bool Drain(int fd, olc::PixelGameEngine* pge) {
        struct input_event ev[32];
        for (;;) {
            const ssize_t n = read(fd, ev, sizeof(ev));
            if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
            if (n == 0) return false;
            for (size_t k = 0; k < (size_t)n / sizeof(ev[0]); k++) {
                if (ev[k].type != EV_KEY || ev[k].value == 2) continue;   // 2: autorepeat, still held
                const olc::Key key = MapKey(ev[k].code);
                if (key != olc::Key::NONE) pge->olc_UpdateKeyState(key, ev[k].value != 0);
            }
        }
    }
};

// Custom Platform for Linux Framebuffer using libfbg
class LinuxFBGPlatform : public olc::Platform {
private:
    struct _fbg* fbg_instance = nullptr;
    EvdevKeyboard keyboard;
    int width = 0;
    int height = 0;
    const char* fbdev = "/dev/fb0";

    // Initialize framebuffer
    olc::rcode CreateFrameBuffer() {
        fbg_instance = fbg_fbdevSetup(const_cast<char*>(fbdev), 0);
        if (!fbg_instance) return olc::rcode::FAIL;
        width = fbg_instance->width;
        height = fbg_instance->height;
        return olc::rcode::OK;
    }

public:
    // Called once before the engine thread starts
    olc::rcode ApplicationStartUp() override {
        return CreateFrameBuffer();
    }

    // Called once after the engine thread exits
    olc::rcode ApplicationCleanUp() override {
        if (fbg_instance) {
            fbg_close(fbg_instance);
            fbg_instance = nullptr;
        }
        return olc::rcode::OK;
    }

    // Called inside EngineThread() at start
    olc::rcode ThreadStartUp() override {
        return olc::rcode::OK;
    }

    // Called inside EngineThread() at exit
    olc::rcode ThreadCleanUp() override {
        if (olc::renderer) olc::renderer->DestroyDevice();
        return olc::rcode::OK;
    }

    // Create graphics context; called after ThreadStartUp
    olc::rcode CreateGraphics(bool bFullScreen, bool bEnableVSYNC,
                              const olc::vi2d& vViewPos,
                              const olc::vi2d& vViewSize) override {
        if (olc::renderer) {
            olc::renderer->CreateDevice({ this }, bFullScreen, bEnableVSYNC);
            olc::renderer->UpdateViewport(vViewPos, vViewSize);
        }
        return olc::rcode::OK;
    }

    // Tell PGE the "window" (framebuffer) size
    olc::rcode CreateWindowPane(const olc::vi2d& /*vWindowPos*/,
                                olc::vi2d& vWindowSize,
                                bool /*bFullScreen*/) override {
        vWindowSize = { width, height };
        ptrPGE->olc_UpdateWindowSize(width, height);
        return olc::rcode::OK;
    }

    // Optional: set title
    olc::rcode SetWindowTitle(const std::string& s) override {
        std::cout << "PGE Framebuffer: " << s << std::endl;
        return olc::rcode::OK;
    }

    // Main loop: wait until engine stops
    olc::rcode StartSystemEventLoop() override {
        while (ptrPGE->olc_IsRunning()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return olc::rcode::OK;
    }

    // Keyboard events from evdev (see EvdevKeyboard); PGE calls this once
    // per frame right before it diffs the key states.
    olc::rcode HandleSystemEvent() override {
        keyboard.Poll(ptrPGE);
        return olc::rcode::OK;
    }

    // Accessors
    struct _fbg* GetFrameBufferInstance() const { return fbg_instance; }
    int GetScreenWidth() const { return width; }
    int GetScreenHeight() const { return height; }
};

// Software renderer over the Linux framebuffer.
//
// fbgraphics is only used to open the device, read its geometry and map its
// memory (LinuxFBGPlatform::CreateFrameBuffer). Presenting a frame does not go
// through it any more: it used to cost three passes per pixel -- GetPixel with
// its bounds checks, fbg_pixela (a non-inlinable C call doing an alpha blend
// that darkened every channel by one LSB), then fbg's own 24->16 bpp
// conversion byte by byte into the framebuffer -- and displayed the previous
// frame, since fbg_draw copies disp_buffer and fbg_flip swaps afterwards.
// DisplayFrame() now converts the PGE draw target straight into the mapped
// framebuffer, one pass, one word read and one (half-)word written per pixel,
// and shows the frame that was just rendered.
class LinuxFBGRenderer : public olc::Renderer {
public:
    // How a source pixel becomes framebuffer bytes; chosen once from the
    // device's reported bit depth and channel offsets.
    enum class Layout { RGB565, XRGB8888, Generic };

    struct Format {
        Layout   layout = Layout::Generic;
        int      bytesPerPixel = 4;
        // Generic path only: value = sum(channel >> loss << offset) | fill,
        // fill being the device's alpha bits set to opaque (a 32 bpp Pi
        // framebuffer without framebuffer_ignore_alpha blends alpha 0 away).
        unsigned rOff = 16, gOff = 8, bOff = 0, rLoss = 0, gLoss = 0, bLoss = 0;
        uint32_t fill = 0;
    };

    static Format DescribeFormat(const struct fb_var_screeninfo& v) {
        Format f;
        f.bytesPerPixel = (int)(v.bits_per_pixel + 7) / 8;
        f.rOff = v.red.offset;   f.rLoss = 8 - v.red.length;
        f.gOff = v.green.offset; f.gLoss = 8 - v.green.length;
        f.bOff = v.blue.offset;  f.bLoss = 8 - v.blue.length;
        if (v.transp.length > 0 && v.transp.length < 32)
            f.fill = ((1u << v.transp.length) - 1u) << v.transp.offset;
        if (v.bits_per_pixel == 16 && v.red.offset == 11 && v.red.length == 5 &&
            v.green.offset == 5 && v.green.length == 6 && v.blue.offset == 0 && v.blue.length == 5)
            f.layout = Layout::RGB565;
        else if (v.bits_per_pixel == 32 && v.red.offset == 16 && v.green.offset == 8 && v.blue.offset == 0 &&
                 v.red.length == 8 && v.green.length == 8 && v.blue.length == 8)
            f.layout = Layout::XRGB8888;
        return f;
    }

    static inline uint32_t Pack565(olc::Pixel p) {
        return ((uint32_t)(p.r >> 3) << 11) | ((uint32_t)(p.g >> 2) << 5) | (uint32_t)(p.b >> 3);
    }

    // One row of the draw target into one row of the framebuffer. dst must be
    // 4-byte aligned for RGB565 pairs; the caller guarantees it (the mapping
    // is page-aligned and line_length is a multiple of 4 on every device
    // this runs on; anything else takes the half-word path).
    static void ConvertRow(const olc::Pixel* src, uint8_t* dst, int n, const Format& f, bool dstAligned4) {
        switch (f.layout) {
            case Layout::RGB565: {
                int x = 0;
                if (dstAligned4) {
                    uint32_t* d32 = reinterpret_cast<uint32_t*>(dst);
                    for (; x + 1 < n; x += 2)
                        *d32++ = Pack565(src[x]) | (Pack565(src[x + 1]) << 16);
                    dst = reinterpret_cast<uint8_t*>(d32);
                }
                uint16_t* d16 = reinterpret_cast<uint16_t*>(dst);
                for (; x < n; x++) *d16++ = (uint16_t)Pack565(src[x]);
                break;
            }
            case Layout::XRGB8888: {
                uint32_t* d32 = reinterpret_cast<uint32_t*>(dst);
                for (int x = 0; x < n; x++)
                    d32[x] = 0xFF000000u | ((uint32_t)src[x].r << 16) | ((uint32_t)src[x].g << 8) | src[x].b;
                break;
            }
            case Layout::Generic: {
                for (int x = 0; x < n; x++) {
                    const uint32_t v = f.fill |
                                       ((uint32_t)(src[x].r >> f.rLoss) << f.rOff) |
                                       ((uint32_t)(src[x].g >> f.gLoss) << f.gOff) |
                                       ((uint32_t)(src[x].b >> f.bLoss) << f.bOff);
                    for (int k = 0; k < f.bytesPerPixel; k++) *dst++ = (uint8_t)(v >> (8 * k));
                }
                break;
            }
        }
    }

    // Where the image lands on the device once turned and enlarged, in device
    // pixels. srcW x srcH is the part of the draw target that is shown.
    struct Placement {
        int srcW = 0, srcH = 0;
        int x = 0, y = 0, w = 0, h = 0;
        int scale = 1;
    };

    // Centred on the device. A scale that does not fit comes down to the
    // largest one that does; an image larger than the device even at scale 1
    // keeps its top-left part, as the untransformed path does.
    static Placement Place(int imgW, int imgH, int devW, int devH, int rotate, int scale) {
        const bool sideways = rotate == 90 || rotate == 270;
        const int availW = sideways ? devH : devW;
        const int availH = sideways ? devW : devH;
        Placement p;
        if (imgW <= 0 || imgH <= 0) return p;
        p.scale = std::max(1, std::min(scale, std::min(availW / imgW, availH / imgH)));
        p.srcW = std::min(imgW, availW);
        p.srcH = std::min(imgH, availH);
        p.w = (sideways ? p.srcH : p.srcW) * p.scale;
        p.h = (sideways ? p.srcW : p.srcH) * p.scale;
        p.x = (devW - p.w) / 2;
        p.y = (devH - p.h) / 2;
        return p;
    }

    // PresentTransformed()'s buffers, kept from one frame to the next.
    struct Scratch {
        std::vector<olc::Pixel> block;      // image rows, in device orientation
        std::vector<uint32_t>   converted;  // one of them in device format
        std::vector<uint32_t>   enlarged;   // the same, each pixel repeated
    };

    // Turned (clockwise, in degrees) and enlarged copy of the draw target.
    // dst is the device's visible origin. A pixel is converted once, then
    // repeated in device format. Everything is built in cached memory: the
    // framebuffer is written in address order and never read.
    static void PresentTransformed(const olc::Pixel* src, int srcStride, uint8_t* dst, int pitch,
                                   const Placement& p, int rotate, const Format& f, Scratch& s) {
        if (p.w <= 0 || p.h <= 0) return;

        // Source pixel shown at the device image's top-left, then the source
        // step for one image pixel right and one down.
        const ptrdiff_t stride = srcStride;
        const ptrdiff_t lastCol = p.srcW - 1, lastRow = (p.srcH - 1) * stride;
        ptrdiff_t origin = 0, right = 1, down = stride;
        switch (rotate) {
            case 90:  origin = lastRow;           right = -stride; down = 1;       break;
            case 180: origin = lastRow + lastCol; right = -1;      down = -stride; break;
            case 270: origin = lastCol;           right = stride;  down = -1;      break;
        }

        // Sideways, one device row is one source column. Rows are gathered
        // kBlock at a time so that a source cache line is read once for all of
        // them, not once per row.
        constexpr int kBlock = 16;
        const int cols = p.w / p.scale, rows = p.h / p.scale;
        const size_t rowBytes = (size_t)p.w * f.bytesPerPixel;
        s.block.resize((size_t)kBlock * cols);
        s.converted.resize(((size_t)cols * f.bytesPerPixel + 3) / 4);
        s.enlarged.resize((rowBytes + 3) / 4);
        uint8_t* converted = reinterpret_cast<uint8_t*>(s.converted.data());
        uint8_t* enlarged  = p.scale == 1 ? converted : reinterpret_cast<uint8_t*>(s.enlarged.data());

        dst += (ptrdiff_t)p.y * pitch + (ptrdiff_t)p.x * f.bytesPerPixel;
        for (int y0 = 0; y0 < rows; y0 += kBlock) {
            const int n = std::min(kBlock, rows - y0);
            const olc::Pixel* from = src + origin + y0 * down;
            if (rotate == 90 || rotate == 270) {
                for (int x = 0; x < cols; x++)
                    for (int y = 0; y < n; y++) s.block[(size_t)y * cols + x] = from[x * right + y * down];
            } else {
                for (int y = 0; y < n; y++)
                    for (int x = 0; x < cols; x++) s.block[(size_t)y * cols + x] = from[x * right + y * down];
            }
            for (int y = 0; y < n; y++) {
                ConvertRow(s.block.data() + (size_t)y * cols, converted, cols, f, true);
                if (p.scale > 1) EnlargeRow(converted, enlarged, cols, p.scale, f.bytesPerPixel);
                for (int k = 0; k < p.scale; k++, dst += pitch) std::memcpy(dst, enlarged, rowBytes);
            }
        }
    }

    // Repeat each of the n device-format pixels of src scale times.
    static void EnlargeRow(const uint8_t* src, uint8_t* dst, int n, int scale, int bytesPerPixel) {
        switch (bytesPerPixel) {
            case 2: RepeatPixels(reinterpret_cast<const uint16_t*>(src), reinterpret_cast<uint16_t*>(dst), n, scale); break;
            case 4: RepeatPixels(reinterpret_cast<const uint32_t*>(src), reinterpret_cast<uint32_t*>(dst), n, scale); break;
            default:
                for (int x = 0; x < n; x++, src += bytesPerPixel)
                    for (int k = 0; k < scale; k++, dst += bytesPerPixel) std::memcpy(dst, src, bytesPerPixel);
        }
    }

    template <typename T>
    static void RepeatPixels(const T* src, T* dst, int n, int scale) {
        // The common factors, unrolled.
        if (scale == 2) {
            for (int x = 0; x < n; x++, dst += 2) dst[0] = dst[1] = src[x];
        } else if (scale == 3) {
            for (int x = 0; x < n; x++, dst += 3) dst[0] = dst[1] = dst[2] = src[x];
        } else {
            for (int x = 0; x < n; x++, dst += scale) std::fill_n(dst, scale, src[x]);
        }
    }

    // DRZENGINE_FB_ROTATE / DRZENGINE_FB_SCALE; unset or invalid: 0 and 1.
    static int ReadRotate() {
        const char* text = std::getenv("DRZENGINE_FB_ROTATE");
        if (!text || !*text) return 0;
        char* end = nullptr;
        const long v = std::strtol(text, &end, 10);
        if (*end == '\0' && (v == 0 || v == 90 || v == 180 || v == 270)) return (int)v;
        std::cerr << "PGE Framebuffer: DRZENGINE_FB_ROTATE=" << text
                  << " ignored, expected 0, 90, 180 or 270" << std::endl;
        return 0;
    }

    static int ReadScale() {
        const char* text = std::getenv("DRZENGINE_FB_SCALE");
        if (!text || !*text) return 1;
        char* end = nullptr;
        const long v = std::strtol(text, &end, 10);
        if (*end == '\0' && v >= 1 && v <= 64) return (int)v;
        std::cerr << "PGE Framebuffer: DRZENGINE_FB_SCALE=" << text
                  << " ignored, expected an integer from 1 to 64" << std::endl;
        return 1;
    }

    // DRZENGINE_FB_MAX_FPS; 0, unset or invalid: no limit.
    static int ReadMaxFps() {
        const char* text = std::getenv("DRZENGINE_FB_MAX_FPS");
        if (!text || !*text) return 0;
        char* end = nullptr;
        const long v = std::strtol(text, &end, 10);
        if (*end == '\0' && v >= 0 && v <= 1000) return (int)v;
        std::cerr << "PGE Framebuffer: DRZENGINE_FB_MAX_FPS=" << text
                  << " ignored, expected an integer from 0 to 1000" << std::endl;
        return 0;
    }

private:
    LinuxFBGPlatform*           platform = nullptr;
    struct _fbg*                fbg_instance = nullptr;
    struct _fbg_fbdev_context*  fbdev = nullptr;   // fbg's device context: fd, mmap, vinfo, finfo
    Format                      format;
    bool                        waitVsync = true;  // cleared by DRZENGINE_FB_NO_VSYNC=1 or a failing ioctl
    int                         rotate = 0;        // DRZENGINE_FB_ROTATE, degrees clockwise
    int                         scale = 1;         // DRZENGINE_FB_SCALE
    Scratch                     scratch;
    std::chrono::steady_clock::duration   framePeriod{};   // DRZENGINE_FB_MAX_FPS, zero: no limit
    std::chrono::steady_clock::time_point nextFrame{};

    // Off by default: the image then sits unscaled at the device's top-left.
    bool Transformed() const { return rotate != 0 || scale != 1; }

    uint8_t* FrontBuffer() const {
        return fbdev->buffer + fbdev->vinfo.yoffset * fbdev->finfo.line_length +
               fbdev->vinfo.xoffset * format.bytesPerPixel;
    }

    // Sleep until the next frame is due. Timed here rather than trusted to the
    // vsync ioctl, which succeeds without blocking on some drivers. A frame
    // a little late keeps the schedule, so the average rate holds; one late
    // by a whole period restarts it instead of rushing to catch up.
    void LimitFrameRate() {
        if (framePeriod == framePeriod.zero()) return;
        const auto now = std::chrono::steady_clock::now();
        if (now < nextFrame) std::this_thread::sleep_until(nextFrame);
        nextFrame += framePeriod;
        if (nextFrame <= now) nextFrame = now + framePeriod;
    }

    void WaitForVsync() {
        if (!waitVsync) return;
#ifdef FBIO_WAITFORVSYNC
        uint32_t dummy = 0;
        if (ioctl(fbdev->fd, FBIO_WAITFORVSYNC, &dummy) == -1) {
            std::cerr << "PGE Framebuffer: FBIO_WAITFORVSYNC not supported, presenting without vsync" << std::endl;
            waitVsync = false;
        }
#else
        waitVsync = false;
#endif
    }

public:
    // Called from CreateGraphics
    olc::rcode CreateDevice(std::vector<void*> params, bool, bool) override {
        platform     = static_cast<LinuxFBGPlatform*>(params[0]);
        fbg_instance = platform->GetFrameBufferInstance();
        ptrPGE       = platform->ptrPGE;
        if (!fbg_instance) return olc::rcode::FAIL;
        fbdev  = static_cast<struct _fbg_fbdev_context*>(fbg_instance->user_context);
        format = DescribeFormat(fbdev->vinfo);
        const char* noVsync = std::getenv("DRZENGINE_FB_NO_VSYNC");
        waitVsync = !(noVsync && noVsync[0] == '1');
        std::cout << "PGE Framebuffer: " << fbdev->vinfo.xres << "x" << fbdev->vinfo.yres << " "
                  << fbdev->vinfo.bits_per_pixel << " bpp, "
                  << (format.layout == Layout::RGB565 ? "RGB565" : format.layout == Layout::XRGB8888 ? "XRGB8888" : "generic layout")
                  << ", line " << fbdev->finfo.line_length << " bytes, vsync "
                  << (waitVsync ? "on" : "off") << std::endl;
        if (const int maxFps = ReadMaxFps()) {
            framePeriod = std::chrono::steady_clock::duration(std::chrono::seconds(1)) / maxFps;
            std::cout << "PGE Framebuffer: limited to " << maxFps << " frames per second" << std::endl;
        }
        rotate = ReadRotate();
        scale  = ReadScale();
        if (Transformed()) {
            const olc::vi2d image = ptrPGE->GetScreenSize();
            const Placement p = Place(image.x, image.y, (int)fbdev->vinfo.xres, (int)fbdev->vinfo.yres, rotate, scale);
            std::cout << "PGE Framebuffer: image " << image.x << "x" << image.y << " rotated " << rotate
                      << " clockwise, scale " << p.scale;
            if (p.scale != scale) std::cout << " (" << scale << " does not fit)";
            std::cout << ", " << p.w << "x" << p.h << " at " << p.x << "," << p.y << std::endl;
        }
        // Black out the whole device once: DisplayFrame() only rewrites the
        // region the draw target covers, which can be smaller than the
        // screen. Done here because PGE only calls PrepareDevice() from its
        // GLUT platform, never from a custom one.
        if (fbdev->buffer) std::memset(fbdev->buffer, 0, fbdev->finfo.smem_len);
        return olc::rcode::OK;
    }

    // Teardown
    olc::rcode DestroyDevice() override {
        return olc::rcode::OK;
    }

    // Never called on a custom platform (only PGE's GLUT platform calls it);
    // the one-time clear lives in CreateDevice() above.
    void PrepareDevice() override {}

    // No-op on purpose: DisplayFrame() rewrites every pixel it owns, so
    // clearing here is pure memory traffic on a platform that has none to
    // spare. Same for ClearBuffer/DrawLayerQuad below -- PGE calls all three
    // every frame.
    void PrepareDrawing() override {}

    // Present the frame just rendered. Wait for vsync first, then write: the
    // rows go in from the top faster than the beam scans them out, so a
    // single page shows no tear. Never reads the framebuffer, whose memory
    // is write-combined (uncached reads are very slow on the Pi).
    void DisplayFrame() override {
        olc::Sprite* spr = ptrPGE->GetDrawTarget();
        if (!fbdev || !fbdev->buffer || !spr) return;

#ifdef DRZENGINE_FRAME_STATS
        auto t0 = drz::FrameStats::clock::now();
#endif
        LimitFrameRate();
        WaitForVsync();
#ifdef DRZENGINE_FRAME_STATS
        drz::FrameStats::Get().vsync.Add(drz::FrameStats::Ms(t0));
        t0 = drz::FrameStats::clock::now();
#endif
        const olc::Pixel* src = spr->GetData();
        uint8_t* dst = FrontBuffer();
        const int pitch = (int)fbdev->finfo.line_length;
        if (Transformed()) {
            const Placement p = Place(spr->width, spr->height, (int)fbdev->vinfo.xres,
                                      (int)fbdev->vinfo.yres, rotate, scale);
            PresentTransformed(src, spr->width, dst, pitch, p, rotate, format, scratch);
        } else {
            const int w = std::min(spr->width, (int)fbdev->vinfo.xres);
            const int h = std::min(spr->height, (int)fbdev->vinfo.yres);
            const bool aligned = (reinterpret_cast<uintptr_t>(dst) % 4 == 0) && (pitch % 4 == 0);
            for (int y = 0; y < h; y++)
                ConvertRow(src + y * spr->width, dst + y * pitch, w, format, aligned);
        }
#ifdef DRZENGINE_FRAME_STATS
        drz::FrameStats::Get().present.Add(drz::FrameStats::Ms(t0));
        drz::FrameStats::Get().EndFrame();
#endif
    }

    // No-op decal mode
    void SetDecalMode(const olc::DecalMode&) override {}

    // Software fallback doesn't update viewport
    void UpdateViewport(const olc::vi2d& /*pos*/, const olc::vi2d& /*size*/) override {}

    // No-op: see PrepareDrawing(). This would clear the device, not the PGE
    // draw target, so the app-facing Clear(colour) is unaffected.
    void ClearBuffer(olc::Pixel /*p*/, bool /*bDepth*/) override {}

    // No hardware textures
    uint32_t CreateTexture(uint32_t, uint32_t, bool, bool) override { return 0; }
    void     UpdateTexture(uint32_t, olc::Sprite*) override {}
    void     ReadTexture(uint32_t, olc::Sprite*) override {}
    uint32_t DeleteTexture(uint32_t) override { return 0; }
    void     ApplyTexture(uint32_t) override {}

    // No-op: a hardware renderer blits the layer texture here, but this one has
    // no textures -- DisplayFrame() reads the draw target directly.
    void DrawLayerQuad(const olc::vf2d& /*offset*/,
                       const olc::vf2d& /*scale*/,
                       const olc::Pixel /*tint*/) override {}

    // Software decals. There is no texture unit here, so decal instances are
    // rasterised straight into the current draw target, which DisplayFrame()
    // presents right after. While the console is open that is layer 0 (PGE
    // calls SetDrawTarget(0) before UpdateConsole()); an app drawing its own
    // decals must leave layer 0 as the target. The app draws none, but
    // PGE's console (F1) draws itself with nothing else: GradientFillRectDecal
    // for the backdrop, DrawStringDecal for the lines, FillRectDecal for the
    // cursor -- all four-point, axis-aligned FAN quads, the only shape handled
    // here (a rotated or polygon decal is dropped). Coverage follows the GPU's
    // pixel-centre rule so a quantised 8x8 glyph quad covers exactly 8x8
    // pixels; the colour is texel x tint (a null decal is a white texel),
    // alpha-blended as DecalMode::NORMAL whatever the instance's mode says.
    void DrawDecal(const olc::DecalInstance& di) override {
        if (di.points != 4 || di.structure != olc::DecalStructure::FAN) return;
        if (di.pos[0].x != di.pos[1].x || di.pos[2].x != di.pos[3].x ||
            di.pos[0].y != di.pos[3].y || di.pos[1].y != di.pos[2].y) return;
        olc::Sprite* target = ptrPGE->GetDrawTarget();
        if (!target || target->width <= 0 || target->height <= 0) return;
        olc::Sprite* tex = di.decal ? di.decal->sprite : nullptr;
        if (di.decal && (!tex || tex->width <= 0 || tex->height <= 0)) return;

        // NDC (-1..1, y up) back to pixels of the screen the instance was
        // built against; the quad's corners are TL, BL, BR, TR.
        const olc::vi2d screen = ptrPGE->GetScreenSize();
        float left   = (di.pos[0].x + 1.0f) * 0.5f * (float)screen.x;
        float right  = (di.pos[2].x + 1.0f) * 0.5f * (float)screen.x;
        float top    = (1.0f - di.pos[0].y) * 0.5f * (float)screen.y;
        float bottom = (1.0f - di.pos[2].y) * 0.5f * (float)screen.y;
        float u0 = di.uv[0].x, u1 = di.uv[2].x, v0 = di.uv[0].y, v1 = di.uv[2].y;
        if (right < left) { std::swap(left, right); std::swap(u0, u1); }
        if (bottom < top) { std::swap(top, bottom); std::swap(v0, v1); }
        const float w = right - left, h = bottom - top;
        if (w <= 0.0f || h <= 0.0f) return;

        // A pixel is covered when its centre lies in [left, right) x
        // [top, bottom); the epsilon absorbs the NDC round trip (edges that
        // land on an exact .5 must not flip on a float ulp).
        constexpr float eps = 1e-3f;
        const int x0 = std::max(0, (int)std::ceil(left - 0.5f - eps));
        const int x1 = std::min(target->width, (int)std::ceil(right - 0.5f - eps));
        const int y0 = std::max(0, (int)std::ceil(top - 0.5f - eps));
        const int y1 = std::min(target->height, (int)std::ceil(bottom - 0.5f - eps));
        if (x0 >= x1 || y0 >= y1) return;

        const bool flat = di.tint[0].n == di.tint[1].n && di.tint[0].n == di.tint[2].n &&
                          di.tint[0].n == di.tint[3].n;
        const olc::Pixel* texels = tex ? tex->GetData() : nullptr;
        olc::Pixel* dst = target->GetData();
        for (int y = y0; y < y1; y++) {
            const float ty = ((float)y + 0.5f - top) / h;
            int sy = 0;
            if (tex) sy = std::clamp((int)((v0 + ty * (v1 - v0)) * (float)tex->height), 0, tex->height - 1);
            // Gradient: the row's end colours, then a lerp across it.
            float lr = 0, lg = 0, lb = 0, la = 0, rr = 0, rg = 0, rb = 0, ra = 0;
            if (!flat) {
                lr = di.tint[0].r + ty * (di.tint[1].r - di.tint[0].r); rr = di.tint[3].r + ty * (di.tint[2].r - di.tint[3].r);
                lg = di.tint[0].g + ty * (di.tint[1].g - di.tint[0].g); rg = di.tint[3].g + ty * (di.tint[2].g - di.tint[3].g);
                lb = di.tint[0].b + ty * (di.tint[1].b - di.tint[0].b); rb = di.tint[3].b + ty * (di.tint[2].b - di.tint[3].b);
                la = di.tint[0].a + ty * (di.tint[1].a - di.tint[0].a); ra = di.tint[3].a + ty * (di.tint[2].a - di.tint[3].a);
            }
            olc::Pixel* row = dst + y * target->width;
            for (int x = x0; x < x1; x++) {
                const float tx = ((float)x + 0.5f - left) / w;
                olc::Pixel tint = di.tint[0];
                if (!flat) {
                    tint.r = (uint8_t)(lr + tx * (rr - lr) + 0.5f);
                    tint.g = (uint8_t)(lg + tx * (rg - lg) + 0.5f);
                    tint.b = (uint8_t)(lb + tx * (rb - lb) + 0.5f);
                    tint.a = (uint8_t)(la + tx * (ra - la) + 0.5f);
                }
                olc::Pixel src = tint;
                if (tex) {
                    const int sx = std::clamp((int)((u0 + tx * (u1 - u0)) * (float)tex->width), 0, tex->width - 1);
                    const olc::Pixel t = texels[sy * tex->width + sx];
                    src.r = (uint8_t)((t.r * tint.r + 127) / 255);
                    src.g = (uint8_t)((t.g * tint.g + 127) / 255);
                    src.b = (uint8_t)((t.b * tint.b + 127) / 255);
                    src.a = (uint8_t)((t.a * tint.a + 127) / 255);
                }
                if (src.a == 0) continue;
                if (src.a == 255) { row[x] = olc::Pixel(src.r, src.g, src.b); continue; }
                const olc::Pixel d = row[x];
                const unsigned a = src.a, ia = 255 - a;
                row[x] = olc::Pixel((uint8_t)((src.r * a + d.r * ia + 127) / 255),
                                    (uint8_t)((src.g * a + d.g * ia + 127) / 255),
                                    (uint8_t)((src.b * a + d.b * ia + 127) / 255));
            }
        }
    }
};
