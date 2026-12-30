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
  std::string s = trim(hex);
  if (!s.empty() && s[0] == '#') s.erase(0, 1);
  if (s.size() == 3) {
    s = {s[0], s[0], s[1], s[1], s[2], s[2]};
  }
  if (s.size() != 6) return fallback;
  for (char c : s) {
    bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    if (!isHex) return fallback;
  }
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
  ID2D1PathGeometry *githubGeo = nullptr;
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
    if (githubGeo) { githubGeo->Release(); githubGeo = nullptr; }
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

  float measureTextWidth(const std::wstring &txt, float px = 12.f, int weight = 400,
                         bool mono = false) {
    if (!dw || txt.empty()) return 0.f;
    const wchar_t *fam = mono ? L"Consolas" : L"Microsoft YaHei UI";
    auto *fmt = getFormat(fam, px, weight, 0, false);
    if (!fmt) return 0.f;
    IDWriteTextLayout *layout = nullptr;
    if (FAILED(dw->CreateTextLayout(txt.c_str(), (UINT32)txt.size(), fmt, 4096.f, 100.f, &layout)) ||
        !layout)
      return 0.f;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    layout->Release();
    return std::ceil(m.widthIncludingTrailingWhitespace);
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

  void drawGitHub(float cx, float cy, float size, D2D1_COLOR_F col) {
    if (!factory) return;
    if (!githubGeo) {
      if (SUCCEEDED(factory->CreatePathGeometry(&githubGeo))) {
        ID2D1GeometrySink *sink = nullptr;
        if (SUCCEEDED(githubGeo->Open(&sink))) {
          auto P = [](float px, float py) {
            return D2D1::Point2F(px / 24.f - 0.5f, py / 24.f - 0.5f);
          };
          auto C = [&](float x1, float y1, float x2, float y2, float x3, float y3) {
            sink->AddBezier(D2D1::BezierSegment(P(x1, y1), P(x2, y2), P(x3, y3)));
          };
          sink->SetFillMode(D2D1_FILL_MODE_WINDING);
          sink->BeginFigure(P(12.f, 0.297f), D2D1_FIGURE_BEGIN_FILLED);
          C(5.37f, 0.297f, 0.f, 5.67f, 0.f, 12.297f);
          C(0.f, 17.6f, 3.438f, 22.097f, 8.205f, 23.682f);
          C(8.805f, 23.795f, 9.025f, 23.424f, 9.025f, 23.105f);
          C(9.025f, 22.82f, 9.015f, 22.065f, 9.01f, 21.065f);
          C(5.672f, 21.789f, 4.968f, 19.455f, 4.968f, 19.455f);
          C(4.422f, 18.07f, 3.633f, 17.7f, 3.633f, 17.7f);
          C(2.546f, 16.956f, 3.717f, 16.971f, 3.717f, 16.971f);
          C(4.922f, 17.055f, 5.555f, 18.207f, 5.555f, 18.207f);
          C(6.625f, 20.042f, 8.364f, 19.512f, 9.05f, 19.205f);
          C(9.158f, 18.429f, 9.467f, 17.9f, 9.81f, 17.6f);
          C(7.145f, 17.3f, 4.344f, 16.268f, 4.344f, 11.67f);
          C(4.344f, 10.36f, 4.809f, 9.29f, 5.579f, 8.45f);
          C(5.444f, 8.147f, 5.039f, 6.927f, 5.684f, 5.274f);
          C(5.684f, 5.274f, 6.689f, 4.952f, 8.984f, 6.504f);
          C(9.944f, 6.237f, 10.964f, 6.105f, 11.984f, 6.099f);
          C(13.004f, 6.105f, 14.024f, 6.237f, 14.984f, 6.504f);
          C(17.264f, 4.952f, 18.269f, 5.274f, 18.269f, 5.274f);
          C(18.914f, 6.927f, 18.509f, 8.147f, 18.389f, 8.45f);
          C(19.154f, 9.29f, 19.619f, 10.36f, 19.619f, 11.67f);
          C(19.619f, 16.28f, 16.814f, 17.295f, 14.144f, 17.59f);
          C(14.564f, 17.95f, 14.954f, 18.686f, 14.954f, 19.81f);
          C(14.954f, 21.416f, 14.939f, 22.706f, 14.939f, 23.096f);
          C(14.939f, 23.411f, 15.149f, 23.786f, 15.764f, 23.666f);
          C(20.565f, 22.092f, 24.f, 17.592f, 24.f, 12.297f);
          C(24.f, 5.67f, 18.627f, 0.297f, 12.f, 0.297f);
          sink->EndFigure(D2D1_FIGURE_END_CLOSED);
          sink->Close();
          sink->Release();
        }
      }
    }
    if (!githubGeo) return;
    brush->SetColor(col);
    D2D1_MATRIX_3X2_F old{};
    rt->GetTransform(&old);
    rt->SetTransform(D2D1::Matrix3x2F::Scale(size, size) *
                     D2D1::Matrix3x2F::Translation(cx, cy) * old);
    rt->FillGeometry(githubGeo, brush);
    rt->SetTransform(old);
  }
};

} // namespace sk::d2d
