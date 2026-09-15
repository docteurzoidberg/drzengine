#pragma once

#include <fbgraphics.h>
#include <fbg_fbdev.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

#include <sys/ioctl.h>

#include <DrzFrameStats.h>

#define OLC_GFX_CUSTOM_EX
#define OLC_PLATFORM_CUSTOM_EX

#include "olcPixelGameEngine.h"

// Custom Platform for Linux Framebuffer using libfbg
class LinuxFBGPlatform : public olc::Platform {
private:
    struct _fbg* fbg_instance = nullptr;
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

    // No input handling
    olc::rcode HandleSystemEvent() override {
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

private:
    LinuxFBGPlatform*           platform = nullptr;
    struct _fbg*                fbg_instance = nullptr;
    struct _fbg_fbdev_context*  fbdev = nullptr;   // fbg's device context: fd, mmap, vinfo, finfo
    Format                      format;
    bool                        waitVsync = true;  // cleared by DRZENGINE_FB_NO_VSYNC=1 or a failing ioctl

    uint8_t* FrontBuffer() const {
        return fbdev->buffer + fbdev->vinfo.yoffset * fbdev->finfo.line_length +
               fbdev->vinfo.xoffset * format.bytesPerPixel;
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
        WaitForVsync();
#ifdef DRZENGINE_FRAME_STATS
        drz::FrameStats::Get().vsync.Add(drz::FrameStats::Ms(t0));
        t0 = drz::FrameStats::clock::now();
#endif
        const int w = std::min(spr->width, (int)fbdev->vinfo.xres);
        const int h = std::min(spr->height, (int)fbdev->vinfo.yres);
        const olc::Pixel* src = spr->GetData();
        uint8_t* dst = FrontBuffer();
        const int pitch = (int)fbdev->finfo.line_length;
        const bool aligned = (reinterpret_cast<uintptr_t>(dst) % 4 == 0) && (pitch % 4 == 0);
        for (int y = 0; y < h; y++)
            ConvertRow(src + y * spr->width, dst + y * pitch, w, format, aligned);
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

    // Decals are not supported on the framebuffer: they never were, in
    // effect -- the old code plotted them into fbgraphics' back buffer after
    // the frame had already been copied out of it -- and nothing draws any.
    void DrawDecal(const olc::DecalInstance& /*decal*/) override {}
};
