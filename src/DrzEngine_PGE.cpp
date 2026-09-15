#include <chrono>
#ifdef _WIN32
#include <windows.h>
#undef DrawText
#undef SetPort
#endif

#include <DrzEngine_PGE.h>
#include <DrzGraphics.h>
#include <DrzInputs.h>
#include <DrzSerial.h>

#include <IDrzSerial.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>


#ifdef USE_FBGPLATFORM
  #include <FramebufferPlatform.h>
  #undef OLC_PLATFORM_CUSTOM_EX
  #define OLC_PLATFORM_CUSTOM_EX LinuxFBGPlatform
  #define OLC_RENDERER_CUSTOM_EX LinuxFBGRenderer
#endif

#define OLC_PGE_APPLICATION
#include <olcPixelGameEngine.h>

#ifdef _WIN32
//#include <DrzSerial_Win.h>
#endif

#ifdef __EMSCRIPTEN__
#include <DrzSerial_Null.h>
#endif

#ifdef __linux__
#include <DrzSerial_Linux.h>
#endif

using namespace drz;

// Row-major fast paths for the 2D primitives PGE draws one virtual Draw()
// per pixel, column by column (olcPixelGameEngine.h: FillRect, DrawSprite,
// DrawPartialSprite). They have to land on exactly the bytes PGE would, so
// PGE's clipping and its ALPHA arithmetic are copied here verbatim rather
// than simplified; CUSTOM mode and non-NORMAL sprite sampling stay with PGE.
namespace {

// PixelGameEngine::Draw, ALPHA branch. fBlendFactor is private to PGE and
// nothing in this engine calls SetPixelBlend(), so it is 1.0f; the result
// takes nDefaultAlpha like PGE's three-component Pixel constructor.
inline olc::Pixel BlendAlpha(olc::Pixel p, olc::Pixel d) {
  float a = (float)(p.a / 255.0f) * 1.0f;
  float c = 1.0f - a;
  float r = a * (float)p.r + c * (float)d.r;
  float g = a * (float)p.g + c * (float)d.g;
  float b = a * (float)p.b + c * (float)d.b;
  return olc::Pixel((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

// One destination row of a sprite blit: dst[0..n) takes src[0..n) under the
// given paint mode. Same bytes as n calls to Draw(x, y, sprite->GetPixel()).
inline void BlitRow(olc::Pixel *dst, const olc::Pixel *src, int n, olc::Pixel::Mode mode) {
  switch (mode) {
    case olc::Pixel::NORMAL:
      std::copy(src, src + n, dst);
      break;
    case olc::Pixel::MASK:
      for (int i = 0; i < n; i++)
        if (src[i].a == 255) dst[i] = src[i];
      break;
    case olc::Pixel::ALPHA:
      for (int i = 0; i < n; i++) dst[i] = BlendAlpha(src[i], dst[i]);
      break;
    default:
      break;
  }
}

// Same, for the part of a blit that samples outside the sprite: PGE's
// GetPixel returns a transparent black there, which NORMAL still writes,
// MASK skips and ALPHA blends (leaving the colour, setting the alpha).
inline void BlitRowOutside(olc::Pixel *dst, int n, olc::Pixel::Mode mode) {
  const olc::Pixel none(0, 0, 0, 0);
  switch (mode) {
    case olc::Pixel::NORMAL:
      std::fill(dst, dst + n, none);
      break;
    case olc::Pixel::ALPHA:
      for (int i = 0; i < n; i++) dst[i] = BlendAlpha(none, dst[i]);
      break;
    default:
      break;
  }
}

} // namespace

DrzEngine_PGE::DrzEngine_PGE(int width, int height, int pixelSize) : width(width), height(height), pixelSize(pixelSize) {

  std::cout << "DrzEngine_PGE constructor called" << std::endl;

  pge = new PixelGameEngineApp();

  //PGEengine does graphics, main loop, and inputs
  DrzEngine::Set(this);
  DrzGraphics::Set(this);
  DrzInputs::Set(this);

  //TODO: set serial class
  
  #ifdef _WIN32
    //new DrzSerial_Win();
  #elif __linux__
  //TODO: include linux serial
    new DrzSerial_Linux();
  #elif __EMSCRIPTEN__
    // no serial port in the browser: keep a no-op instance so DrzSerial::Get()
    // never returns nullptr to the callers
    new DrzSerial_Null();
  #endif

  //TODO: set audio class
}

#pragma region IDrzEngine

DrzEngine_PGE::~DrzEngine_PGE() {
  std::cout << "DrzEngine_PGE destructor called" << std::endl;
  //start chrono

}

float DrzEngine_PGE::GetRandomFloat() {
  //returns random float between 0 and 1 using std::rand
  return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
}

uint32_t DrzEngine_PGE::Now() {
  auto now = std::chrono::high_resolution_clock::now();
  auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now - start);
  return duration.count();
}

void DrzEngine_PGE::Setup() {
  std::cout << "DrzEngine_PGE::Setup called" << std::endl;
  if(!pge->Construct(width, height, pixelSize, pixelSize)) {
    std::cerr << "Failed to construct PGE" << std::endl;
  }
  pge->sAppName = "DrzEngine";
  //pge->ConsoleCaptureStdOut(true);
}

void DrzEngine_PGE::Start() {
  std::cout << "DrzEngine_PGE::Start called" << std::endl;
  //start pge loop
  start = std::chrono::high_resolution_clock::now();
  pge->Start();
}

void DrzEngine_PGE::SetTitle(const std::string& title) {
  pge->sAppName = title;
}

#pragma endregion

#pragma region IDrzInputs

HardwareButton DrzEngine_PGE::GetKey(Key key) {
  HardwareButton hwButton = {false, false, false};
  // While the console (F1) is open the keystrokes are text for it, not
  // inputs for the app: PGE keeps reporting them, so hide them here.
  if (pge->IsConsoleShowing()) {
    return hwButton;
  }
  auto button = pge->GetKey(static_cast<olc::Key>((int)key));
  hwButton.isPressed = button.bPressed;
  hwButton.isReleased = button.bReleased;
  hwButton.isHeld = button.bHeld;
  return hwButton;
}

#pragma endregion


#pragma region IDrzGraphics

void DrzEngine_PGE::LoadFont(const std::string& fontName, font* f) {
  DrzGraphics::LoadFont(fontName, f);
}

void DrzEngine_PGE::SetPaintMode(Mode mode) {
  if(mode == Mode::ALPHA)
    pge->SetPixelMode(olc::Pixel::ALPHA);
  else if(mode == Mode::MASK)
    pge->SetPixelMode(olc::Pixel::MASK);
  else if(mode == Mode::NORMAL)
    pge->SetPixelMode(olc::Pixel::NORMAL);
  else if(mode == Mode::CUSTOM)
    pge->SetPixelMode(olc::Pixel::CUSTOM);
  else
    pge->SetPixelMode(olc::Pixel::NORMAL);
}

void DrzEngine_PGE::SetFont(font* font) {
  DrzGraphics::SetFont(font);
}

void DrzEngine_PGE::SetFont(std::string fontName) {
  DrzGraphics::SetFont(fontName);
}

void DrzEngine_PGE::Clear(Color color) {
  pge->Clear(olc::Pixel(color.r, color.g, color.b, color.a));
}

bool DrzEngine_PGE::DrawPixel(int x, int y, Color color) {
  // Same layout on both sides (r in the low byte); no need to rebuild it.
  return pge->Draw(x, y, olc::Pixel(color.n));
}

void DrzEngine_PGE::DrawLine(int x1, int y1, int x2, int y2, Color color) {
  // An axis-aligned line is a 1-pixel-wide rectangle over the same inclusive
  // range: PGE clips it to the screen and draws [min, max] pixel by pixel,
  // which FillRect's clamping reproduces as long as the draw target is the
  // screen (PGE's line clipper uses the screen size, not the target's).
  if (x1 == x2 || y1 == y2) {
    olc::Sprite* target = pge->GetDrawTarget();
    if (target != nullptr && target->width == pge->ScreenWidth() && target->height == pge->ScreenHeight()) {
      FillRect(std::min(x1, x2), std::min(y1, y2), std::abs(x2 - x1) + 1, std::abs(y2 - y1) + 1, color);
      return;
    }
  }
  pge->DrawLine(x1, y1, x2, y2, olc::Pixel(color.n));
}

void DrzEngine_PGE::DrawRect(int x, int y, int width, int height, Color color) {
  // PGE's four segments, in its order (the corners are drawn twice).
  DrawLine(x, y, x + width, y, color);
  DrawLine(x + width, y, x + width, y + height, color);
  DrawLine(x + width, y + height, x, y + height, color);
  DrawLine(x, y + height, x, y, color);
}

void DrzEngine_PGE::DrawTriangle(int x1, int y1, int x2, int y2, int x3, int y3, Color color) {
  pge->DrawTriangle(x1, y1, x2, y2, x3, y3, olc::Pixel(color.r, color.g, color.b, color.a));
}

void DrzEngine_PGE::DrawText(std::string text, int x, int y, Color color) {
  //pge->DrawString(x, y, text, olc::Pixel(color.r, color.g, color.b, color.a));
    auto currentFont = DrzGraphics::GetFont();
    if(currentFont==nullptr) {
      std::cout << "[!] No font set" << std::endl;
      return;
    } 
    DrzGraphics::DrawText(text, x, y, color);
}

void DrzEngine_PGE::DrawSprite(int32_t x, int32_t y, drz::graphics::Sprite* sprite) {
  if (sprite == nullptr) return;
  DrawPartialSprite(x, y, sprite, 0, 0, sprite->width, sprite->height);
}

void DrzEngine_PGE::DrawPartialSprite(int32_t x, int32_t y, drz::graphics::Sprite* sprite, int32_t ox, int32_t oy, int32_t w, int32_t h) {
  if (sprite == nullptr) return;
  olc::Sprite* src = (olc::Sprite*)sprite;
  olc::Sprite* target = pge->GetDrawTarget();
  const olc::Pixel::Mode mode = pge->GetPixelMode();
  if (target == nullptr || mode == olc::Pixel::CUSTOM || src->modeSample != olc::Sprite::Mode::NORMAL) {
    pge->DrawPartialSprite(x, y, src, ox, oy, w, h, 1, 0);
    return;
  }

  // PGE: for i in [0, w), j in [0, h): Draw(x + i, y + j, GetPixel(ox + i, oy + j)).
  // Destination rows/columns that miss the target are dropped by SetPixel;
  // source samples that miss the sprite read as transparent black.
  const int tw = target->width, th = target->height;
  const int sw = src->width, sh = src->height;
  const int i0 = std::max(0, -x), i1 = std::min(w, tw - x);
  const int j0 = std::max(0, -y), j1 = std::min(h, th - y);
  if (i0 >= i1 || j0 >= j1) return;
  // Columns whose source sample is inside the sprite.
  const int ia = std::max(i0, -ox), ib = std::min(i1, sw - ox);

  olc::Pixel* dst = target->GetData();
  const olc::Pixel* data = src->GetData();
  for (int j = j0; j < j1; j++) {
    olc::Pixel* row = dst + (y + j) * tw + x;
    const int sy = oy + j;
    if (sy < 0 || sy >= sh || ia >= ib) {
      BlitRowOutside(row + i0, i1 - i0, mode);
      continue;
    }
    BlitRowOutside(row + i0, ia - i0, mode);
    BlitRow(row + ia, data + sy * sw + (ox + ia), ib - ia, mode);
    BlitRowOutside(row + ib, i1 - ib, mode);
  }
}

void DrzEngine_PGE::DrawPartialSprite(vi2d pos, drz::graphics::Sprite* sprite, vi2d srcPos, vi2d size) {
  DrzEngine_PGE::DrawPartialSprite(pos.x, pos.y, sprite, srcPos.x, srcPos.y, size.x, size.y);
}

void DrzEngine_PGE::FillRect(int x, int y, int width, int height, Color color) {
  const olc::Pixel p(color.n);
  olc::Sprite* target = pge->GetDrawTarget();
  const olc::Pixel::Mode mode = pge->GetPixelMode();
  if (target == nullptr || mode == olc::Pixel::CUSTOM) {
    pge->FillRect(x, y, width, height, p);
    return;
  }
  // MASK draws a pixel only when its alpha is 255, and then as a plain copy.
  if (mode == olc::Pixel::MASK && p.a != 255) return;

  // PGE's clipping: both corners clamped to [0, size].
  const int tw = target->width, th = target->height;
  int x2 = x + width, y2 = y + height;
  x = std::clamp(x, 0, tw); x2 = std::clamp(x2, 0, tw);
  y = std::clamp(y, 0, th); y2 = std::clamp(y2, 0, th);
  if (x >= x2 || y >= y2) return;

  olc::Pixel* dst = target->GetData();
  for (int j = y; j < y2; j++) {
    olc::Pixel* row = dst + j * tw;
    if (mode == olc::Pixel::ALPHA) {
      for (int i = x; i < x2; i++) row[i] = BlendAlpha(p, row[i]);
    } else {
      std::fill(row + x, row + x2, p);
    }
  }
}

void DrzEngine_PGE::FillCircle(int x, int y, int radius, Color color) {
  pge->FillCircle(x, y, radius, olc::Pixel(color.r, color.g, color.b, color.a));
}

void DrzEngine_PGE::FillTriangle(int x1, int y1, int x2, int y2, int x3, int y3, Color color) {
  pge->FillTriangle(x1, y1, x2, y2, x3, y3, olc::Pixel(color.r, color.g, color.b, color.a));
}

rect DrzEngine_PGE::GetTextBounds(const std::string& text, int x, int y) {
  return DrzGraphics::GetTextBounds(text, x, y);
}

#pragma endregion



