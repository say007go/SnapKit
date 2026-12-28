#pragma once
#include "core.hpp"
#include "icons.inc"
#include <d2d1.h>
#include <dwrite.h>
#include <unordered_map>

namespace sk::d2d {

struct Theme {
  bool dark = false;
  D2D1_COLOR_F surfaceBase;
  D2D1_COLOR_F surfaceCard;
  D2D1_COLOR_F surfaceCardHover;
  D2D1_COLOR_F surfaceCardActive;
  D2D1_COLOR_F surfaceInput;
  D2D1_COLOR_F surfaceToast;
  D2D1_COLOR_F strokeSubtle;
  D2D1_COLOR_F strokeStrong;
  D2D1_COLOR_F strokeElevation;
  D2D1_COLOR_F textPrimary;
  D2D1_COLOR_F textSecondary;
  D2D1_COLOR_F textDisabled;
  D2D1_COLOR_F accent;
  D2D1_COLOR_F accentHover;
  D2D1_COLOR_F accentText;
  D2D1_COLOR_F danger;
};

inline D2D1_COLOR_F rgba(uint8_t r, uint8_t g, uint8_t b, float a = 1.f) {
  return D2D1::ColorF(r / 255.f, g / 255.f, b / 255.f, a);
}

inline Theme makeTheme(bool dark) {
  Theme t{};
  t.dark = dark;
  if (!dark) {
    t.surfaceBase = rgba(245, 245, 245, 0.80f);
    t.surfaceCard = rgba(255, 255, 255, 0.78f);
    t.surfaceCardHover = rgba(255, 255, 255, 0.96f);
    t.surfaceCardActive = rgba(240, 240, 240, 0.85f);
    t.surfaceInput = rgba(255, 255, 255, 0.88f);
    t.surfaceToast = rgba(249, 249, 249, 0.96f);
    t.strokeSubtle = rgba(0, 0, 0, 0.07f);
    t.strokeStrong = rgba(0, 0, 0, 0.14f);
    t.strokeElevation = rgba(0, 0, 0, 0.18f);
    t.textPrimary = rgba(0, 0, 0, 0.895f);
    t.textSecondary = rgba(0, 0, 0, 0.606f);
    t.textDisabled = rgba(0, 0, 0, 0.36f);
    t.accent = rgba(0, 95, 184, 1.f);
    t.accentHover = rgba(0, 84, 166, 1.f);
    t.accentText = rgba(255, 255, 255, 1.f);
    t.danger = rgba(196, 43, 28, 1.f);
  } else {
    t.surfaceBase = rgba(32, 32, 32, 0.78f);
    t.surfaceCard = rgba(255, 255, 255, 0.065f);
    t.surfaceCardHover = rgba(255, 255, 255, 0.11f);
    t.surfaceCardActive = rgba(255, 255, 255, 0.04f);
    t.surfaceInput = rgba(255, 255, 255, 0.07f);
    t.surfaceToast = rgba(44, 44, 44, 0.96f);
    t.strokeSubtle = rgba(255, 255, 255, 0.08f);
    t.strokeStrong = rgba(255, 255, 255, 0.15f);
    t.strokeElevation = rgba(255, 255, 255, 0.22f);
    t.textPrimary = rgba(255, 255, 255, 0.96f);
    t.textSecondary = rgba(255, 255, 255, 0.68f);
    t.textDisabled = rgba(255, 255, 255, 0.36f);
    t.accent = rgba(96, 205, 255, 1.f);
    t.accentHover = rgba(119, 212, 255, 1.f);
    t.accentText = rgba(0, 0, 0, 1.f);
    t.danger = rgba(255, 153, 164, 1.f);
  }
  return t;
}

inline D2D1_COLOR_F parseHexColor(const std::string &hex, D2D1_COLOR_F fallback) {
  std::string s = hex;
  if (!s.empty() && s[0] == '#') s.erase(0, 1);
  if (s.size() != 6) return fallback;
  unsigned int v = 0;
  if (std::sscanf(s.c_str(), "%x", &v) != 1) return fallback;
  return rgba((uint8_t)((v >> 16) & 0xFF), (uint8_t)((v >> 8) & 0xFF), (uint8_t)(v & 0xFF), 1.f);
}

class Renderer {
public:
  ID2D1Factory *factory = nullptr;
  IDWriteFactory *dw = nullptr;
  ID2D1HwndRenderTarget *rt = nullptr;
  ID2D1SolidColorBrush *brush = nullptr;
  std::vector<ID2D1PathGeometry *> iconGeos;
  std::unordered_map<std::string, int> iconIndex;

  struct FmtKey {
    std::wstring family;
    int sizeQ;
    int weight;
    int align;
    bool wrap;
    IDWriteTextFormat *fmt;
  };
  std::vector<FmtKey> formats;

  bool initFactories() {
    if (factory && dw) return true;
    D2D1_FACTORY_OPTIONS opt{};
    if (!factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, opt, &factory)))
      return false;
    if (!dw && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                          reinterpret_cast<IUnknown **>(&dw))))
      return false;
    ensureIcons();
    return true;
  }

  void ensureIcons() {
    if (!iconGeos.empty() || !factory) return;
    iconGeos.resize(SK_ICON_COUNT, nullptr);
    constexpr float u = 1.f / (20.f * 256.f);
    for (int i = 0; i < SK_ICON_COUNT; ++i) {
      iconIndex[SK_ICON_NAMES[i]] = i;
      const short *p = SK_ICON_OUTLINES[i];
      ID2D1PathGeometry *geo = nullptr;
      if (FAILED(factory->CreatePathGeometry(&geo))) continue;
      ID2D1GeometrySink *sink = nullptr;
      if (SUCCEEDED(geo->Open(&sink))) {
        sink->SetFillMode(*p == -1 ? D2D1_FILL_MODE_ALTERNATE : D2D1_FILL_MODE_WINDING);
        auto nextPt = [&]() -> D2D1_POINT_2F {
          D2D1_POINT_2F pt{-0.5f + p[0] * u, -0.5f + p[1] * u};
          p += 2;
          return pt;
        };
        while (*p) {
          int fm = *p++;
          (void)fm;
          bool open = false;
          while (*p > 0) {
            int c = *p++;
            if (c == 1) {
              if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
              sink->BeginFigure(nextPt(), D2D1_FIGURE_BEGIN_FILLED);
              open = true;
            } else if (c == 2) {
              sink->AddLine(nextPt());
            } else if (c == 3) {
              auto a = nextPt(), b = nextPt(), d = nextPt();
              sink->AddBezier(D2D1::BezierSegment(a, b, d));
            } else if (c == 5) {
              int n = *p++;
              if (n == 2) {
                auto a = nextPt(), b = nextPt();
                sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(a, b));
              } else {
                for (int k = 0; k < n; ++k) sink->AddLine(nextPt());
              }
            } else if (c == 4) {
              if (open) {
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                open = false;
              }
            }
          }
          if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
        }
        sink->Close();
        sink->Release();
      }
      iconGeos[i] = geo;
    }
  }

  bool ensureTarget(HWND hwnd, UINT physW, UINT physH, float dpi) {
    if (!initFactories()) return false;
    if (!rt) {
      D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
          D2D1_RENDER_TARGET_TYPE_SOFTWARE,
          D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
      D2D1_HWND_RENDER_TARGET_PROPERTIES hrtp =
          D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(physW, physH));
      if (FAILED(factory->CreateHwndRenderTarget(rtp, hrtp, &rt))) return false;
      rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
      rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush);
    } else {
      rt->SetDpi(dpi, dpi);
      D2D1_SIZE_U cur = rt->GetPixelSize();
      if (cur.width != physW || cur.height != physH) {
        rt->Resize(D2D1::SizeU(physW, physH));
      }
    }
    return rt && brush;
  }

  void releaseTarget() {
    if (brush) { brush->Release(); brush = nullptr; }
    if (rt) { rt->Release(); rt = nullptr; }
  }

  void shutdown() {
    releaseTarget();
    for (auto &f : formats)
      if (f.fmt) f.fmt->Release();
    formats.clear();
    for (auto *g : iconGeos)
      if (g) g->Release();
    iconGeos.clear();
    if (dw) { dw->Release(); dw = nullptr; }
    if (factory) { factory->Release(); factory = nullptr; }
  }

  IDWriteTextFormat *getFormat(const wchar_t *family, float px, int weight = 400, int align = 0,
                               bool wrap = false) {
    int sq = (int)std::round(px * 4.f);
    for (auto &e : formats) {
      if (e.sizeQ == sq && e.weight == weight && e.align == align && e.wrap == wrap &&
          e.family == family)
        return e.fmt;
    }
    if (formats.size() >= 64) {
      for (auto &e : formats)
        if (e.fmt) e.fmt->Release();
      formats.clear();
    }
    IDWriteTextFormat *fmt = nullptr;
    if (FAILED(dw->CreateTextFormat(family, nullptr, (DWRITE_FONT_WEIGHT)weight,
                                    DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, px,
                                    L"zh-CN", &fmt)))
      return nullptr;
    fmt->SetTextAlignment(align == 1   ? DWRITE_TEXT_ALIGNMENT_CENTER
                          : align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                       : DWRITE_TEXT_ALIGNMENT_LEADING);
    fmt->SetParagraphAlignment(wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR
                                    : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    fmt->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_EMERGENCY_BREAK : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (!wrap) {
      DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
      IDWriteInlineObject *el = nullptr;
      if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt, &el))) {
        fmt->SetTrimming(&trim, el);
        el->Release();
      } else {
        fmt->SetTrimming(&trim, nullptr);
      }
    }
    formats.push_back({family, sq, weight, align, wrap, fmt});
    return fmt;
  }

  void fillRR(D2D1_RECT_F rc, float r, D2D1_COLOR_F col) {
    brush->SetColor(col);
    rt->FillRoundedRectangle(D2D1::RoundedRect(rc, r, r), brush);
  }

  void drawRR(D2D1_RECT_F rc, float r, D2D1_COLOR_F col, float w = 1.f) {
    brush->SetColor(col);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(rc, r, r), brush, w);
  }

  float measureTextHeight(const std::wstring &txt, float maxW, float px = 12.f,
                          int weight = 400, bool mono = false) {
    if (!dw || txt.empty() || maxW <= 1.f) return px * 1.4f;
    const wchar_t *fam = mono ? L"Consolas" : L"Microsoft YaHei UI";
    auto *fmt = getFormat(fam, px, weight, 0, true);
    if (!fmt) return px * 1.4f;
    IDWriteTextLayout *layout = nullptr;
    if (FAILED(dw->CreateTextLayout(txt.c_str(), (UINT32)txt.size(), fmt, maxW, 2000.f, &layout)) ||
        !layout)
      return px * 1.4f;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    layout->Release();
    return std::ceil(m.height);
  }

  void drawText(const std::wstring &txt, D2D1_RECT_F rc, D2D1_COLOR_F col, float px = 12.5f,
                int weight = 400, int align = 0, bool wrap = false, bool mono = false) {
    const wchar_t *fam = mono ? L"Consolas" : L"Microsoft YaHei UI";
    auto *fmt = getFormat(fam, px, weight, align, wrap);
    if (!fmt) return;
    brush->SetColor(col);
    rt->DrawTextW(txt.c_str(), (UINT32)txt.size(), fmt, rc, brush,
                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
  }

  void drawIcon(const std::string &name, float cx, float cy, float size, D2D1_COLOR_F col,
                float rotateDeg = 0.f) {
    auto it = iconIndex.find(name);
    int idx = (it != iconIndex.end()) ? it->second : (iconIndex.count("apps") ? iconIndex["apps"] : 0);
    if (idx < 0 || idx >= (int)iconGeos.size() || !iconGeos[idx]) return;
    brush->SetColor(col);
    D2D1_MATRIX_3X2_F old{};
    rt->GetTransform(&old);
    D2D1_MATRIX_3X2_F m = D2D1::Matrix3x2F::Scale(size, size);
    if (rotateDeg != 0.f) m = m * D2D1::Matrix3x2F::Rotation(rotateDeg);
    m = m * D2D1::Matrix3x2F::Translation(cx, cy);
    rt->SetTransform(m * old);
    rt->FillGeometry(iconGeos[idx], brush);
    rt->SetTransform(old);
  }
};

} // namespace sk::d2d
