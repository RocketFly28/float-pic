// FloatPic - a tiny always-on-top image overlay for Windows.
// Pure Win32 + GDI+; no third-party runtime dependencies.

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <windowsx.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <commdlg.h>
#include <shlwapi.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <memory>
#include <string>
#include <vector>

#include "resource.h"

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shlwapi.lib")

using namespace Gdiplus;

#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)-4)
#endif

namespace {

constexpr wchar_t kClassName[] = L"FloatPic.Overlay.Window";
constexpr wchar_t kAppTitle[] = L"悬浮看图";
constexpr float kCornerRadiusDip = 12.0f;
constexpr int kHitEdgeDip = 8;
constexpr int kMinShortSideDip = 120;      // minimum shorter side while keeping the image aspect
constexpr double kWindowWorkFraction = 0.88;
constexpr float kButtonSizeDip = 30.0f;
constexpr float kButtonMarginDip = 10.0f;
constexpr float kButtonGapDip = 8.0f;

enum ButtonId { kBtnNone = 0, kBtnOpen = 1, kBtnClose = 2, kBtnPrev = 3, kBtnNext = 4 };

enum class ButtonIcon { Picture, Close, Prev, Next };

enum EdgeFlags : UINT {
    kEdgeLeft = 1,
    kEdgeRight = 2,
    kEdgeTop = 4,
    kEdgeBottom = 8,
};

struct AppState {
    HINSTANCE instance = nullptr;
    HWND hwnd = nullptr;

    std::unique_ptr<Bitmap> image;
    int imgW = 0;
    int imgH = 0;
    std::wstring path;

    // Every supported image found in the folder of the picture that is open,
    // in natural (Explorer-like) name order, plus the index of `path` in it.
    std::vector<std::wstring> folderImages;
    size_t imageIndex = 0;

    bool trackingMouse = false;
    bool controlsVisible = false;
    int hoverBtn = kBtnNone;
    int pressedBtn = kBtnNone;
    RectF btnOpen{};
    RectF btnClose{};
    RectF btnPrev{};
    RectF btnNext{};

    enum class Mode { Idle, Move, Resize };
    Mode mode = Mode::Idle;
    UINT resizeEdges = 0;
    LONG minAspectW = 1;  // minimum window size that still matches the current image aspect
    LONG minAspectH = 1;
    POINT startCursor{};
    RECT startRect{};
};

AppState g;

inline int WindowDpi(HWND hwnd) {
    const UINT dpi = GetDpiForWindow(hwnd);
    return dpi ? static_cast<int>(dpi) : 96;
}

inline int Dip(HWND hwnd, int value) {
    return MulDiv(value, WindowDpi(hwnd), 96);
}

inline float DipF(HWND hwnd, float value) {
    return value * static_cast<float>(WindowDpi(hwnd)) / 96.0f;
}

RECT WorkAreaForPoint(POINT pt) {
    const HMONITOR monitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(monitor, &mi)) {
        return mi.rcWork;
    }
    RECT fallback{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &fallback, 0);
    return fallback;
}

std::wstring FileNameOf(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? path : path.substr(pos + 1);
}

void UpdateWindowTitle() {
    if (!g.hwnd) return;
    const std::wstring name = FileNameOf(g.path);
    const std::wstring title = name.empty() ? std::wstring(kAppTitle) : (name + L" - " + kAppTitle);
    SetWindowTextW(g.hwnd, title.c_str());
}

void EnsureTopmost() {
    if (!g.hwnd) return;
    SetWindowPos(g.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void AddRoundRect(GraphicsPath& path, const RectF& r, float radius) {
    float d = radius * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.0f) {
        path.AddRectangle(r);
        return;
    }
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void DrawControlButton(Graphics& gr, const RectF& r, bool hovered, ButtonIcon icon) {
    if (r.Width <= 0.0f || r.Height <= 0.0f) return;
    const float d = r.Width;
    const float cx = r.X + d * 0.5f;
    const float cy = r.Y + d * 0.5f;
    const float stroke = std::max(1.0f, DipF(g.hwnd, 1.0f));

    GraphicsPath circle;
    circle.AddEllipse(r.X, r.Y, d, d);
    SolidBrush fill(hovered ? Color(244, 42, 46, 58) : Color(200, 20, 22, 28));
    gr.FillPath(&fill, &circle);
    Pen ring(hovered ? Color(130, 255, 255, 255) : Color(72, 255, 255, 255), stroke);
    gr.DrawPath(&ring, &circle);

    const Color ink(255, 255, 255, 255);
    if (icon == ButtonIcon::Close) {
        Pen pen(ink, std::max(1.6f, d * 0.078f));
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        const float s = d * 0.17f;
        gr.DrawLine(&pen, cx - s, cy - s, cx + s, cy + s);
        gr.DrawLine(&pen, cx - s, cy + s, cx + s, cy - s);
        return;
    }
    if (icon == ButtonIcon::Prev || icon == ButtonIcon::Next) {
        // Chevron pointing left (previous) or right (next).
        Pen pen(ink, std::max(1.6f, d * 0.082f));
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        pen.SetLineJoin(LineJoinRound);
        const float dir = (icon == ButtonIcon::Next) ? 1.0f : -1.0f;
        const float halfW = d * 0.10f;
        const float halfH = d * 0.18f;
        const PointF pts[3] = {
            PointF(cx - dir * halfW, cy - halfH),
            PointF(cx + dir * halfW, cy),
            PointF(cx - dir * halfW, cy + halfH),
        };
        gr.DrawLines(&pen, pts, 3);
        return;
    }

    // Picture glyph: rounded frame, sun and two mountain ridges.
    const float fw = d * 0.46f;
    const float fh = d * 0.38f;
    const RectF frame(cx - fw * 0.5f, cy - fh * 0.5f, fw, fh);
    GraphicsPath framePath;
    AddRoundRect(framePath, frame, d * 0.075f);
    Pen framePen(ink, std::max(1.3f, d * 0.062f));
    framePen.SetLineJoin(LineJoinRound);
    gr.DrawPath(&framePen, &framePath);

    SolidBrush sun(ink);
    const float sr = d * 0.05f;
    gr.FillEllipse(&sun, frame.X + fw * 0.24f - sr, frame.Y + fh * 0.34f - sr, sr * 2.0f, sr * 2.0f);

    Pen ridge(ink, std::max(1.2f, d * 0.055f));
    ridge.SetLineJoin(LineJoinRound);
    ridge.SetStartCap(LineCapRound);
    ridge.SetEndCap(LineCapRound);
    const PointF line[3] = {
        PointF(frame.X + fw * 0.10f, frame.Y + fh * 0.86f),
        PointF(frame.X + fw * 0.40f, frame.Y + fh * 0.48f),
        PointF(frame.X + fw * 0.66f, frame.Y + fh * 0.78f),
    };
    gr.DrawLines(&ridge, line, 3);
    const PointF line2[2] = {
        line[2],
        PointF(frame.X + fw * 0.82f, frame.Y + fh * 0.64f),
    };
    gr.DrawLines(&ridge, line2, 2);
}

void LayoutButtons(int w, int h, RectF& openRect, RectF& closeRect, RectF& prevRect, RectF& nextRect) {
    const float wf = static_cast<float>(w);
    const float hf = static_cast<float>(h);
    const float base = DipF(g.hwnd, kButtonSizeDip);
    const float gap = DipF(g.hwnd, kButtonGapDip);
    const float margin = DipF(g.hwnd, kButtonMarginDip);
    const float minMargin = std::max(2.0f, DipF(g.hwnd, 4.0f));
    openRect = RectF(0.0f, 0.0f, 0.0f, 0.0f);
    closeRect = RectF(0.0f, 0.0f, 0.0f, 0.0f);
    prevRect = RectF(0.0f, 0.0f, 0.0f, 0.0f);
    nextRect = RectF(0.0f, 0.0f, 0.0f, 0.0f);

    // Normal case: both buttons side by side in the top-right corner.
    if (wf >= 2.0f * base + gap + 2.0f * margin && hf >= base + 2.0f * margin) {
        closeRect = RectF(wf - margin - base, margin, base, base);
        openRect = RectF(closeRect.X - gap - base, margin, base, base);
    } else if (wf >= base + 2.0f * minMargin && hf >= 2.0f * base + gap + 2.0f * margin) {
        // Narrow but tall (e.g. a locked aspect ratio on a portrait image): stack
        // the two buttons vertically so both stay reachable.
        closeRect = RectF(wf - margin - base, margin, base, base);
        openRect = RectF(closeRect.X, margin + base + gap, base, base);
    } else {
        // Extremely narrow or short: keep a shrunk close button; "open" stays
        // available through the context menu and Ctrl+O.
        const float d = std::max(8.0f, std::min(base, std::min(wf, hf) - 2.0f * minMargin));
        const float m = std::min(margin, std::max(0.0f, (std::min(wf, hf) - d) * 0.5f));
        closeRect = RectF(wf - m - d, m, d, d);
    }

    // Previous / next image buttons: one on each side, vertically centred.
    // They only appear when the folder holds more than one picture and the
    // window is large enough for both without touching each other or the
    // top-right controls; on small windows they are simply omitted.
    if (g.folderImages.size() < 2) return;
    const float side = (hf - base) * 0.5f;
    if (side < margin) return;
    const RectF prev(margin, side, base, base);
    const RectF next(wf - margin - base, side, base, base);
    if (next.X - (prev.X + prev.Width) < base) return;
    auto overlaps = [](const RectF& a, const RectF& b) {
        if (a.Width <= 0.0f || b.Width <= 0.0f) return false;
        return a.X < b.X + b.Width && b.X < a.X + a.Width &&
               a.Y < b.Y + b.Height && b.Y < a.Y + a.Height;
    };
    if (overlaps(prev, closeRect) || overlaps(prev, openRect) ||
        overlaps(next, closeRect) || overlaps(next, openRect)) {
        return;
    }
    prevRect = prev;
    nextRect = next;
}

// Picks an installed family that covers CJK, so Chinese file names are drawn
// with real glyphs instead of falling back to boxes or mojibake.
const FontFamily* PickNameFontFamily() {
    static const wchar_t* const kCandidates[] = {
        L"Microsoft YaHei UI", L"Microsoft YaHei", L"DengXian",
        L"SimHei", L"SimSun", L"Segoe UI",
    };
    for (const wchar_t* name : kCandidates) {
        auto* family = new FontFamily(name);
        if (family->GetLastStatus() == Ok && family->IsAvailable()) return family;
        delete family;
    }
    return FontFamily::GenericSansSerif();
}

// Draws the picture file name as a small capsule in the top-left corner.
// Long names are cut with an ellipsis, and the capsule is omitted entirely
// when the window is too small to show a readable amount of text.
void DrawImageName(Graphics& gr, int w, int h) {
    if (g.path.empty()) return;
    const std::wstring name = FileNameOf(g.path);
    if (name.empty()) return;

    const float scale = static_cast<float>(WindowDpi(g.hwnd)) / 96.0f;
    const float wf = static_cast<float>(w);
    const float hf = static_cast<float>(h);
    const float base = DipF(g.hwnd, kButtonSizeDip);
    const float gap = DipF(g.hwnd, kButtonGapDip);
    const float margin = DipF(g.hwnd, kButtonMarginDip);
    const float padH = DipF(g.hwnd, 9.0f);
    const float padV = DipF(g.hwnd, 4.0f);
    const float fontSize = DipF(g.hwnd, 13.0f);

    // Too short to carry a top row: leave the picture clean.
    if (hf < base + 2.0f * margin) return;

    // Keep clear of the top-right controls (they sit in the same row), so the
    // name never jumps or gets covered when they fade in on hover.
    float rightLimit = wf - margin;
    if (g.btnClose.Width > 0.0f) rightLimit = std::min(rightLimit, g.btnClose.X);
    if (g.btnOpen.Width > 0.0f) rightLimit = std::min(rightLimit, g.btnOpen.X);
    const float availPillW = rightLimit - gap - margin;
    if (availPillW < DipF(g.hwnd, 64.0f)) return;

    std::unique_ptr<const FontFamily> family(PickNameFontFamily());
    if (!family) return;
    Font font(family.get(), fontSize, FontStyleRegular, UnitPixel);
    if (font.GetLastStatus() != Ok) return;

    std::unique_ptr<StringFormat> measureFmt(StringFormat::GenericTypographic()->Clone());
    if (!measureFmt) return;
    measureFmt->SetFormatFlags(measureFmt->GetFormatFlags() | StringFormatFlagsNoWrap |
                               StringFormatFlagsNoClip);
    const auto measure = [&](const std::wstring& s) -> RectF {
        RectF box(0.0f, 0.0f, 0.0f, 0.0f);
        if (!s.empty()) {
            gr.MeasureString(s.c_str(), static_cast<INT>(s.size()), &font, PointF(0.0f, 0.0f),
                             measureFmt.get(), &box);
        }
        return box;
    };

    const float maxTextW = availPillW - 2.0f * padH;
    if (maxTextW <= 0.0f) return;

    const RectF fullBox = measure(name);
    std::wstring shown = name;
    if (fullBox.Width > maxTextW) {
        const std::wstring ellipsis = L"…";
        if (measure(ellipsis).Width > maxTextW) return;
        // Longest prefix that still fits together with the ellipsis.
        size_t lo = 0;
        size_t hi = name.size();
        while (lo < hi) {
            const size_t mid = lo + (hi - lo + 1) / 2;
            if (measure(name.substr(0, mid) + ellipsis).Width <= maxTextW) {
                lo = mid;
            } else {
                hi = mid - 1;
            }
        }
        // Never cut a UTF-16 surrogate pair in half.
        if (lo > 0 && lo < name.size()) {
            const wchar_t ch = name[lo];
            if (ch >= 0xDC00 && ch <= 0xDFFF) --lo;
        }
        shown = name.substr(0, lo) + ellipsis;
    }

    const RectF shownBox = measure(shown);
    const float textH = std::max(fullBox.Height, shownBox.Height);
    const float pillW = std::min(availPillW, shownBox.Width + 2.0f * padH);
    const float pillH = textH + 2.0f * padV;
    const float pillY = std::max(margin, margin + (base - pillH) * 0.5f);
    const RectF pill(margin, pillY, pillW, pillH);

    GraphicsPath path;
    AddRoundRect(path, pill, pillH * 0.5f);
    SolidBrush backdrop(Color(168, 14, 16, 22));
    gr.FillPath(&backdrop, &path);
    Pen ring(Color(46, 255, 255, 255), std::max(1.0f, scale));
    gr.DrawPath(&ring, &path);

    std::unique_ptr<StringFormat> drawFmt(measureFmt->Clone());
    if (!drawFmt) return;
    drawFmt->SetAlignment(StringAlignmentCenter);
    drawFmt->SetLineAlignment(StringAlignmentCenter);
    SolidBrush ink(Color(242, 255, 255, 255));
    const TextRenderingHint oldHint = gr.GetTextRenderingHint();
    gr.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    gr.DrawString(shown.c_str(), static_cast<INT>(shown.size()), &font, pill, drawFmt.get(), &ink);
    gr.SetTextRenderingHint(oldHint);
}

// Returns true when the window should stay hidden (caller decides).
void Render() {
    if (!g.hwnd) return;

    RECT wr{};
    if (!GetWindowRect(g.hwnd, &wr)) return;
    const int w = wr.right - wr.left;
    const int h = wr.bottom - wr.top;
    if (w <= 0 || h <= 0) return;

    const float scale = static_cast<float>(WindowDpi(g.hwnd)) / 96.0f;
    const float radius = kCornerRadiusDip * scale;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    HBITMAP dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        DeleteDC(memDc);
        ReleaseDC(nullptr, screenDc);
        return;
    }
    const HGDIOBJ oldBitmap = SelectObject(memDc, dib);

    {
        // GDI+ writes premultiplied BGRA, exactly what UpdateLayeredWindow expects.
        Bitmap surface(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
        Graphics gr(&surface);
        gr.SetSmoothingMode(SmoothingModeAntiAlias);
        gr.SetPixelOffsetMode(PixelOffsetModeHalf);
        gr.SetCompositingQuality(CompositingQualityHighQuality);
        gr.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        gr.Clear(Color(0, 0, 0, 0));

        const RectF full(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
        GraphicsPath cardPath;
        AddRoundRect(cardPath, full, radius);

        SolidBrush backdrop(Color(255, 22, 24, 30));
        gr.FillPath(&backdrop, &cardPath);

        if (g.image && g.imgW > 0 && g.imgH > 0) {
            // Aspect-locked "cover" fit: the window ratio is locked to the image
            // when it is opened/resized, so this fills the card edge to edge and
            // clips only the sub-pixel rounding difference. No letterbox bars.
            const double s = std::max(static_cast<double>(w) / g.imgW, static_cast<double>(h) / g.imgH);
            const float dw = static_cast<float>(g.imgW * s);
            const float dh = static_cast<float>(g.imgH * s);
            const float dx = (static_cast<float>(w) - dw) * 0.5f;
            const float dy = (static_cast<float>(h) - dh) * 0.5f;

            const GraphicsState state = gr.Save();
            gr.SetClip(&cardPath, CombineModeIntersect);
            gr.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            ImageAttributes attrs;
            attrs.SetWrapMode(WrapModeTileFlipXY, Color(0, 0, 0, 0), FALSE);
            gr.DrawImage(g.image.get(), RectF(dx, dy, dw, dh), 0.0f, 0.0f,
                         static_cast<float>(g.imgW), static_cast<float>(g.imgH), UnitPixel, &attrs);
            gr.Restore(state);
        }

        // Hairline border gives the floating card a crisp edge on any wallpaper.
        {
            const float bw = std::max(1.0f, 1.0f * scale);
            Pen border(Color(52, 255, 255, 255), bw);
            const float inset = bw * 0.5f;
            GraphicsPath borderPath;
            AddRoundRect(borderPath, RectF(inset, inset, w - 2.0f * inset, h - 2.0f * inset),
                         std::max(0.0f, radius - inset));
            gr.DrawPath(&border, &borderPath);
        }

        LayoutButtons(w, h, g.btnOpen, g.btnClose, g.btnPrev, g.btnNext);
        DrawImageName(gr, w, h);
        if (g.controlsVisible) {
            DrawControlButton(gr, g.btnPrev, g.hoverBtn == kBtnPrev || g.pressedBtn == kBtnPrev, ButtonIcon::Prev);
            DrawControlButton(gr, g.btnNext, g.hoverBtn == kBtnNext || g.pressedBtn == kBtnNext, ButtonIcon::Next);
            DrawControlButton(gr, g.btnOpen, g.hoverBtn == kBtnOpen || g.pressedBtn == kBtnOpen, ButtonIcon::Picture);
            DrawControlButton(gr, g.btnClose, g.hoverBtn == kBtnClose || g.pressedBtn == kBtnClose, ButtonIcon::Close);
        }
    }

    POINT srcPt{0, 0};
    SIZE size{w, h};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.BlendFlags = 0;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(g.hwnd, nullptr, nullptr, &size, memDc, &srcPt, 0, &blend, ULW_ALPHA);

    SelectObject(memDc, oldBitmap);
    DeleteObject(dib);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);
}

UINT EdgesAt(POINT pt) {
    RECT rc{};
    GetClientRect(g.hwnd, &rc);
    if (pt.x < 0 || pt.y < 0 || pt.x >= rc.right || pt.y >= rc.bottom) return 0;
    const int b = Dip(g.hwnd, kHitEdgeDip);
    UINT edges = 0;
    if (pt.x <= b) edges |= kEdgeLeft;
    else if (pt.x >= rc.right - b) edges |= kEdgeRight;
    if (pt.y <= b) edges |= kEdgeTop;
    else if (pt.y >= rc.bottom - b) edges |= kEdgeBottom;
    return edges;
}

bool InsideRect(const RectF& r, POINT pt) {
    return static_cast<float>(pt.x) >= r.X && static_cast<float>(pt.x) < r.X + r.Width &&
           static_cast<float>(pt.y) >= r.Y && static_cast<float>(pt.y) < r.Y + r.Height;
}

int ButtonAt(POINT pt) {
    if (!g.controlsVisible) return kBtnNone;
    if (InsideRect(g.btnClose, pt)) return kBtnClose;
    if (InsideRect(g.btnOpen, pt)) return kBtnOpen;
    if (InsideRect(g.btnPrev, pt)) return kBtnPrev;
    if (InsideRect(g.btnNext, pt)) return kBtnNext;
    return kBtnNone;
}

LPCWSTR CursorForEdges(UINT edges) {
    switch (edges) {
        case kEdgeLeft:
        case kEdgeRight:
            return IDC_SIZEWE;
        case kEdgeTop:
        case kEdgeBottom:
            return IDC_SIZENS;
        case kEdgeLeft | kEdgeTop:
        case kEdgeRight | kEdgeBottom:
            return IDC_SIZENWSE;
        case kEdgeRight | kEdgeTop:
        case kEdgeLeft | kEdgeBottom:
            return IDC_SIZENESW;
        default:
            return IDC_ARROW;
    }
}

LPCWSTR CursorForPoint(POINT pt) {
    if (ButtonAt(pt) != kBtnNone) return IDC_HAND;
    return CursorForEdges(EdgesAt(pt));
}

SIZE ComputeIdealSize(int imgW, int imgH, int dpi, const RECT& work) {
    const double availW = static_cast<double>(work.right - work.left) * kWindowWorkFraction;
    const double availH = static_cast<double>(work.bottom - work.top) * kWindowWorkFraction;
    const double k = static_cast<double>(dpi) / 96.0;

    // Default is the image's native pixel size, capped to 88% of the work area.
    double s = 1.0;
    s = std::min(s, availW / imgW);
    s = std::min(s, availH / imgH);

    // Very small pictures (icons, stickers) get a comfortable minimum display
    // size, still keeping the exact image aspect.
    const double longestAtS = std::max(imgW, imgH) * s;
    const double minVisual = 240.0 * k;
    if (longestAtS > 0.0 && longestAtS < minVisual) {
        s = std::min(minVisual / std::max(imgW, imgH), std::min(availW / imgW, availH / imgH));
    }

    SIZE sz{};
    sz.cx = std::max<LONG>(1, static_cast<LONG>(std::lround(imgW * s)));
    sz.cy = std::max<LONG>(1, static_cast<LONG>(std::lround(imgH * s)));
    return sz;
}

// Smallest window size used while resizing with a locked aspect ratio: the
// shorter side stays at least kMinShortSideDip logical pixels. For extremely
// elongated images the longer side is capped to the work area instead, so the
// window never has to leave the screen just to respect the aspect lock.
void ComputeMinAspectSize(int imgW, int imgH, int dpi, const RECT& work, LONG& outW, LONG& outH) {
    const double aspect = (imgH > 0) ? static_cast<double>(imgW) / static_cast<double>(imgH) : 1.0;
    const double k = static_cast<double>(dpi) / 96.0;
    const double longRatio = std::max(aspect, 1.0 / aspect);
    double shortSide = kMinShortSideDip * k;
    double longSide = shortSide * longRatio;
    const double workW = static_cast<double>(work.right - work.left);
    const double workH = static_cast<double>(work.bottom - work.top);
    const double longCap = kWindowWorkFraction * (aspect >= 1.0 ? workW : workH);
    if (longCap > 1.0 && longSide > longCap) {
        longSide = longCap;
        shortSide = longSide / longRatio;
    }
    if (aspect >= 1.0) {
        outW = static_cast<LONG>(std::lround(longSide));
        outH = static_cast<LONG>(std::lround(shortSide));
    } else {
        outW = static_cast<LONG>(std::lround(shortSide));
        outH = static_cast<LONG>(std::lround(longSide));
    }
    outW = std::max<LONG>(1, outW);
    outH = std::max<LONG>(1, outH);
}

void FitWindowToImage(POINT anchorCenter) {
    if (!g.hwnd || !g.image) return;
    const RECT work = WorkAreaForPoint(anchorCenter);
    const SIZE sz = ComputeIdealSize(g.imgW, g.imgH, WindowDpi(g.hwnd), work);
    LONG x = anchorCenter.x - sz.cx / 2;
    LONG y = anchorCenter.y - sz.cy / 2;
    x = std::max<LONG>(work.left, std::min<LONG>(x, work.right - sz.cx));
    y = std::max<LONG>(work.top, std::min<LONG>(y, work.bottom - sz.cy));
    SetWindowPos(g.hwnd, nullptr, x, y, sz.cx, sz.cy, SWP_NOZORDER | SWP_NOACTIVATE);
    Render();
}

void ResetWindowToCurrentCenter() {
    if (!g.hwnd) return;
    RECT rc{};
    GetWindowRect(g.hwnd, &rc);
    const POINT center{(rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2};
    FitWindowToImage(center);
    EnsureTopmost();
}

void ShowLoadError(HWND owner, const std::wstring& path) {
    const std::wstring msg = L"无法打开这张图片：\n" + path +
                             L"\n\n文件可能已损坏，或不是受支持的图片格式（PNG / JPG / BMP / GIF / TIFF / ICO）。";
    MessageBoxW(owner, msg.c_str(), kAppTitle, MB_OK | MB_ICONWARNING | (owner ? 0 : MB_TOPMOST));
}

UINT ReadExifOrientation(Bitmap* bmp) {
    UINT orientation = 1;
    const UINT propSize = bmp->GetPropertyItemSize(PropertyTagOrientation);
    if (propSize >= sizeof(PropertyItem)) {
        std::vector<BYTE> buffer(propSize);
        auto* item = reinterpret_cast<PropertyItem*>(buffer.data());
        if (bmp->GetPropertyItem(PropertyTagOrientation, propSize, item) == Ok &&
            item->type == PropertyTagTypeShort && item->length >= 2 && item->value != nullptr) {
            orientation = *reinterpret_cast<const USHORT*>(item->value);
        }
    }
    return orientation;
}

void ApplyExifOrientation(Bitmap* bmp, UINT orientation) {
    switch (orientation) {
        case 2: bmp->RotateFlip(RotateNoneFlipX); break;
        case 3: bmp->RotateFlip(Rotate180FlipNone); break;
        case 4: bmp->RotateFlip(Rotate180FlipX); break;
        case 5: bmp->RotateFlip(Rotate90FlipX); break;
        case 6: bmp->RotateFlip(Rotate90FlipNone); break;
        case 7: bmp->RotateFlip(Rotate270FlipX); break;
        case 8: bmp->RotateFlip(Rotate270FlipNone); break;
        default: break;
    }
}

bool HasImageExtension(const std::wstring& name) {
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring ext = name.substr(dot + 1);
    for (wchar_t& c : ext) c = static_cast<wchar_t>(towlower(c));
    static const wchar_t* const kExts[] = {L"png", L"jpg", L"jpeg", L"jfif",
                                           L"bmp", L"gif", L"tif", L"tiff", L"ico"};
    for (const wchar_t* e : kExts) {
        if (ext == e) return true;
    }
    return false;
}

std::wstring DirectoryOf(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos + 1);
}

// Collect every supported picture sitting next to the current one, sorted the
// way Explorer sorts names (so "2.png" comes before "10.png"), and remember
// where the current picture sits in that list.
void ScanSiblingImages(const std::wstring& currentPath) {
    g.folderImages.clear();
    g.imageIndex = 0;

    const std::wstring dir = DirectoryOf(currentPath);
    if (!dir.empty()) {
        WIN32_FIND_DATAW fd{};
        const HANDLE h = FindFirstFileW((dir + L"*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (fd.dwFileAttributes &
                    (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) {
                    continue;
                }
                const std::wstring name(fd.cFileName);
                if (HasImageExtension(name)) g.folderImages.push_back(dir + name);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }

    const auto naturalLess = [](const std::wstring& a, const std::wstring& b) {
        return StrCmpLogicalW(FileNameOf(a).c_str(), FileNameOf(b).c_str()) < 0;
    };
    std::sort(g.folderImages.begin(), g.folderImages.end(), naturalLess);

    const auto indexOfCurrent = [&currentPath]() -> size_t {
        for (size_t i = 0; i < g.folderImages.size(); ++i) {
            if (_wcsicmp(g.folderImages[i].c_str(), currentPath.c_str()) == 0) return i;
        }
        return static_cast<size_t>(-1);
    };

    size_t idx = indexOfCurrent();
    if (idx == static_cast<size_t>(-1)) {
        // Opened picture has an unusual extension: keep it navigable anyway.
        g.folderImages.push_back(currentPath);
        std::sort(g.folderImages.begin(), g.folderImages.end(), naturalLess);
        idx = indexOfCurrent();
    }
    g.imageIndex = (idx == static_cast<size_t>(-1)) ? 0 : idx;
}

bool LoadImageFromFile(const std::wstring& path) {
    if (path.empty()) return false;

    std::unique_ptr<Bitmap> source(Bitmap::FromFile(path.c_str(), FALSE));
    if (!source || source->GetLastStatus() != Ok) return false;

    const UINT w = source->GetWidth();
    const UINT h = source->GetHeight();
    if (w == 0 || h == 0 || w > 32768 || h > 32768) return false;

    const UINT orientation = ReadExifOrientation(source.get());

    // Clone into a self-contained 32-bit surface: this also releases the file
    // handle immediately after loading.
    std::unique_ptr<Bitmap> picture(source->Clone(0, 0, static_cast<INT>(w), static_cast<INT>(h),
                                                  PixelFormat32bppPARGB));
    if (!picture) return false;
    if (picture->GetLastStatus() != Ok) return false;
    ApplyExifOrientation(picture.get(), orientation);

    g.image = std::move(picture);
    g.imgW = static_cast<int>(g.image->GetWidth());
    g.imgH = static_cast<int>(g.image->GetHeight());
    g.path = path;
    ScanSiblingImages(path);
    UpdateWindowTitle();
    return true;
}

// Switch to another picture in the current folder without "jumping": the
// window keeps its centre and its approximate footprint, only the aspect
// ratio follows the new picture (never smaller than the usual minimum).
void ShowFolderImage(size_t index) {
    if (!g.hwnd || index >= g.folderImages.size()) return;
    const std::wstring target = g.folderImages[index];

    RECT before{};
    if (!GetWindowRect(g.hwnd, &before)) return;
    const LONG oldW = before.right - before.left;
    const LONG oldH = before.bottom - before.top;
    const POINT center{(before.left + before.right) / 2, (before.top + before.bottom) / 2};

    if (!LoadImageFromFile(target)) {
        ShowLoadError(g.hwnd, target);
        return;
    }

    const RECT work = WorkAreaForPoint(center);
    LONG newW = 1;
    LONG newH = 1;
    if (g.imgW > 0 && g.imgH > 0 && oldW > 0 && oldH > 0) {
        const double s = std::min(static_cast<double>(oldW) / g.imgW,
                                  static_cast<double>(oldH) / g.imgH);
        newW = std::max<LONG>(1, static_cast<LONG>(std::lround(g.imgW * s)));
        newH = std::max<LONG>(1, static_cast<LONG>(std::lround(g.imgH * s)));
        LONG minW = 1;
        LONG minH = 1;
        ComputeMinAspectSize(g.imgW, g.imgH, WindowDpi(g.hwnd), work, minW, minH);
        if (newW < minW || newH < minH) {
            newW = minW;
            newH = minH;
        }
    }
    LONG x = center.x - newW / 2;
    LONG y = center.y - newH / 2;
    x = std::max<LONG>(work.left, std::min<LONG>(x, work.right - newW));
    y = std::max<LONG>(work.top, std::min<LONG>(y, work.bottom - newH));

    SetWindowPos(g.hwnd, nullptr, x, y, newW, newH, SWP_NOZORDER | SWP_NOACTIVATE);
    Render();
    EnsureTopmost();
}

void NavigateFolderImage(int step) {
    const size_t n = g.folderImages.size();
    if (n < 2 || g.imageIndex >= n) return;
    size_t target = 0;
    if (step > 0) {
        target = (g.imageIndex + 1) % n;
    } else {
        target = (g.imageIndex + n - 1) % n;
    }
    ShowFolderImage(target);
}

std::wstring PickImageFile(HWND owner) {
    std::wstring result;

    IFileOpenDialog* dialog = nullptr;
    const HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&dialog));
    if (SUCCEEDED(hr) && dialog) {
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options))) {
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
        }
        static const COMDLG_FILTERSPEC kTypes[] = {
            {L"图片文件 (PNG、JPG、BMP、GIF、TIFF、ICO)",
             L"*.png;*.jpg;*.jpeg;*.jfif;*.bmp;*.gif;*.tif;*.tiff;*.ico"},
            {L"所有文件", L"*.*"},
        };
        dialog->SetFileTypes(ARRAYSIZE(kTypes), kTypes);
        dialog->SetFileTypeIndex(1);
        dialog->SetTitle(L"选择要悬浮显示的图片");
        static const GUID kClientGuid = {0x7c1f0f5a, 0x4a43, 0x4f53,
                                         {0x9a, 0x36, 0x2a, 0xb1, 0x90, 0x5e, 0x3d, 0x11}};
        dialog->SetClientGuid(kClientGuid);

        if (SUCCEEDED(dialog->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                PWSTR filePath = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &filePath)) && filePath) {
                    result.assign(filePath);
                    CoTaskMemFree(filePath);
                }
                item->Release();
            }
        }
        dialog->Release();
        return result;
    }

    // Fallback for systems where the common item dialog is unavailable.
    wchar_t file[MAX_PATH * 4] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"图片文件\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.ico\0所有文件\0*.*\0\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = ARRAYSIZE(file);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"选择要悬浮显示的图片";
    if (GetOpenFileNameW(&ofn)) result = file;
    return result;
}

void ExecuteMenuCommand(int cmd) {
    switch (cmd) {
        case IDM_OPEN: {
            RECT rc{};
            GetWindowRect(g.hwnd, &rc);
            const POINT anchor{(rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2};
            const std::wstring path = PickImageFile(g.hwnd);
            if (!path.empty()) {
                if (LoadImageFromFile(path)) {
                    SetForegroundWindow(g.hwnd);
                    FitWindowToImage(anchor);
                    EnsureTopmost();
                } else {
                    ShowLoadError(g.hwnd, path);
                }
            }
            break;
        }
        case IDM_RESET:
            ResetWindowToCurrentCenter();
            break;
        case IDM_EXIT:
            PostMessageW(g.hwnd, WM_CLOSE, 0, 0);
            break;
        default:
            break;
    }
}

void ShowContextMenu(POINT screenPt) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, IDM_OPEN, L"打开图片(&O)...\tCtrl+O");
    AppendMenuW(menu, MF_STRING, IDM_RESET, L"重置窗口大小(&R)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"退出(&X)\tEsc");
    SetMenuDefaultItem(menu, IDM_OPEN, FALSE);

    SetForegroundWindow(g.hwnd);
    const int cmd = TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
                                     screenPt.x, screenPt.y, g.hwnd, nullptr);
    DestroyMenu(menu);
    PostMessageW(g.hwnd, WM_NULL, 0, 0);
    if (cmd != 0) ExecuteMenuCommand(cmd);
}

void HandleDropFiles(HDROP drop) {
    std::wstring file;
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    if (count > 0) {
        const UINT len = DragQueryFileW(drop, 0, nullptr, 0);
        if (len > 0) {
            std::vector<wchar_t> buffer(static_cast<size_t>(len) + 1, L'\0');
            if (DragQueryFileW(drop, 0, buffer.data(), len + 1) > 0) {
                file.assign(buffer.data());
            }
        }
    }
    DragFinish(drop);
    if (file.empty()) return;

    RECT rc{};
    GetWindowRect(g.hwnd, &rc);
    const POINT anchor{(rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2};
    if (LoadImageFromFile(file)) {
        FitWindowToImage(anchor);
        EnsureTopmost();
    } else {
        ShowLoadError(g.hwnd, file);
    }
}

#ifdef FLOATPIC_TEST_DROP
// Test-only hook, compiled only into the automated test build. It lets the
// harness exercise the WM_DROPFILES path without a physical drag from Explorer.
void TestFireDrop(HWND hwnd, const std::wstring& path) {
    struct DropFilesHeader {
        DWORD pFiles;
        POINT pt;
        BOOL fNC;
        BOOL fWide;
    };
    const size_t bytes = sizeof(DropFilesHeader) + (path.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GHND, bytes);
    if (!mem) return;
    auto* df = static_cast<DropFilesHeader*>(GlobalLock(mem));
    if (!df) {
        GlobalFree(mem);
        return;
    }
    df->pFiles = sizeof(DropFilesHeader);
    df->fWide = TRUE;
    memcpy(reinterpret_cast<BYTE*>(df) + sizeof(DropFilesHeader), path.c_str(),
           (path.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(mem);
    SendMessageW(hwnd, WM_DROPFILES, reinterpret_cast<WPARAM>(mem), 0);
}
#endif

void BeginDragOrResize(POINT pt) {
    g.resizeEdges = EdgesAt(pt);
    g.mode = g.resizeEdges ? AppState::Mode::Resize : AppState::Mode::Move;
    GetCursorPos(&g.startCursor);
    GetWindowRect(g.hwnd, &g.startRect);
    if (g.mode == AppState::Mode::Resize && g.imgW > 0 && g.imgH > 0) {
        // The aspect lock is re-bound to the picture that is open right now,
        // so opening/dropping another image adopts its aspect automatically.
        const POINT center{(g.startRect.left + g.startRect.right) / 2,
                           (g.startRect.top + g.startRect.bottom) / 2};
        ComputeMinAspectSize(g.imgW, g.imgH, WindowDpi(g.hwnd), WorkAreaForPoint(center),
                             g.minAspectW, g.minAspectH);
    }
    SetCapture(g.hwnd);
    if (g.mode == AppState::Mode::Resize) {
        SetCursor(LoadCursorW(nullptr, CursorForEdges(g.resizeEdges)));
    }
}

void UpdateDragOrResize() {
    POINT cur{};
    GetCursorPos(&cur);
    const int dx = cur.x - g.startCursor.x;
    const int dy = cur.y - g.startCursor.y;

    if (g.mode == AppState::Mode::Move) {
        // Let the window travel freely across monitors, but keep a strip of it
        // reachable on the virtual desktop so it can never be lost off-screen.
        const LONG vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const LONG vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const LONG vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const LONG vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        const LONG winW = g.startRect.right - g.startRect.left;
        const LONG winH = g.startRect.bottom - g.startRect.top;
        const LONG keepX = std::min<LONG>(winW, Dip(g.hwnd, 72));
        const LONG keepY = std::min<LONG>(winH, Dip(g.hwnd, 48));
        LONG nx = g.startRect.left + dx;
        LONG ny = g.startRect.top + dy;
        if (vw > 0 && vh > 0) {
            nx = std::max<LONG>(vx - winW + keepX, std::min<LONG>(nx, vx + vw - keepX));
            ny = std::max<LONG>(vy - winH + keepY, std::min<LONG>(ny, vy + vh - keepY));
        }
        SetWindowPos(g.hwnd, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return;
    }
    if (g.mode == AppState::Mode::Resize) {
        if (g.imgW <= 0 || g.imgH <= 0) return;

        const LONG w0 = g.startRect.right - g.startRect.left;
        const LONG h0 = g.startRect.bottom - g.startRect.top;
        const double aspect = static_cast<double>(g.imgW) / static_cast<double>(g.imgH);
        const bool horizontal = (g.resizeEdges & (kEdgeLeft | kEdgeRight)) != 0;
        const bool vertical = (g.resizeEdges & (kEdgeTop | kEdgeBottom)) != 0;

        // Effective growth: the right/bottom edges grow when the pointer moves
        // right/down, while the left/top edges grow when it moves left/up.
        // Without this sign flip, dragging the left or top edge would resize
        // in the opposite direction of the pointer.
        const double effDx = (g.resizeEdges & kEdgeLeft) ? -static_cast<double>(dx)
                                                         : static_cast<double>(dx);
        const double effDy = (g.resizeEdges & kEdgeTop) ? -static_cast<double>(dy)
                                                        : static_cast<double>(dy);
        const double scaleW = (static_cast<double>(w0) + effDx) / static_cast<double>(w0);
        const double scaleH = (static_cast<double>(h0) + effDy) / static_cast<double>(h0);

        // The dragged axis drives the scale. On a corner the pointer moves on
        // both axes; the one that moved further wins. On a side edge only that
        // axis counts. The other dimension is always derived from the picture's
        // aspect ratio, so the window can never drift into a letterbox shape.
        bool widthDriven = horizontal;
        if (horizontal && vertical) widthDriven = std::abs(effDx) >= std::abs(effDy);
        const double scale = widthDriven ? scaleW : scaleH;

        LONG newW = 0;
        LONG newH = 0;
        if (widthDriven) {
            newW = static_cast<LONG>(std::lround(static_cast<double>(w0) * scale));
            newH = static_cast<LONG>(std::lround(static_cast<double>(newW) / aspect));
        } else {
            newH = static_cast<LONG>(std::lround(static_cast<double>(h0) * scale));
            newW = static_cast<LONG>(std::lround(static_cast<double>(newH) * aspect));
        }
        if (newW < g.minAspectW || newH < g.minAspectH) {
            newW = g.minAspectW;
            newH = g.minAspectH;
        }
        if (newW < 1) newW = 1;
        if (newH < 1) newH = 1;

        RECT r{};
        r.left = g.startRect.left;
        r.top = g.startRect.top;
        r.right = r.left + newW;
        r.bottom = r.top + newH;

        if (horizontal && vertical) {
            // Corner drag: the opposite corner stays put; the dragged corner
            // follows the pointer along the locking diagonal.
            if (g.resizeEdges & kEdgeLeft) {
                r.left = g.startRect.right - newW;
                r.right = g.startRect.right;
            }
            if (g.resizeEdges & kEdgeTop) {
                r.top = g.startRect.bottom - newH;
                r.bottom = g.startRect.bottom;
            }
        } else if (horizontal) {
            // Left/right edge: opposite edge fixed, vertically centered.
            if (g.resizeEdges & kEdgeLeft) {
                r.left = g.startRect.right - newW;
                r.right = g.startRect.right;
            }
            const LONG cy = (g.startRect.top + g.startRect.bottom) / 2;
            r.top = cy - newH / 2;
            r.bottom = r.top + newH;
        } else {
            // Top/bottom edge: opposite edge fixed, horizontally centered.
            if (g.resizeEdges & kEdgeTop) {
                r.top = g.startRect.bottom - newH;
                r.bottom = g.startRect.bottom;
            }
            const LONG cx = (g.startRect.left + g.startRect.right) / 2;
            r.left = cx - newW / 2;
            r.right = r.left + newW;
        }

        SetWindowPos(g.hwnd, nullptr, r.left, r.top, newW, newH, SWP_NOZORDER | SWP_NOACTIVATE);
        SetCursor(LoadCursorW(nullptr, CursorForEdges(g.resizeEdges)));
    }
}

void HandleLeftButtonUp(POINT pt) {
    if (g.pressedBtn != kBtnNone) {
        const int pressed = g.pressedBtn;
        g.pressedBtn = kBtnNone;
        if (GetCapture() == g.hwnd) ReleaseCapture();
        const int over = ButtonAt(pt);
        g.hoverBtn = over;
        Render();
        if (over == pressed) {
            if (pressed == kBtnClose) {
                PostMessageW(g.hwnd, WM_CLOSE, 0, 0);
            } else if (pressed == kBtnOpen) {
                ExecuteMenuCommand(IDM_OPEN);
            } else if (pressed == kBtnPrev) {
                NavigateFolderImage(-1);
            } else if (pressed == kBtnNext) {
                NavigateFolderImage(1);
            }
        }
        return;
    }

    if (g.mode != AppState::Mode::Idle) {
        g.mode = AppState::Mode::Idle;
        g.resizeEdges = 0;
        if (GetCapture() == g.hwnd) ReleaseCapture();
        Render();
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            g.hwnd = hwnd;
            DragAcceptFiles(hwnd, TRUE);
            return 0;

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) Render();
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                POINT p{};
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                LPCWSTR id = CursorForPoint(p);
                if (g.mode == AppState::Mode::Resize) id = CursorForEdges(g.resizeEdges);
                else if (g.mode == AppState::Mode::Move) id = IDC_ARROW;
                SetCursor(LoadCursorW(nullptr, id));
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE: {
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (!g.trackingMouse) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                g.trackingMouse = true;
            }
            if (g.mode != AppState::Mode::Idle) {
                UpdateDragOrResize();
                return 0;
            }
            bool changed = !g.controlsVisible;
            g.controlsVisible = true;
            const int btn = ButtonAt(pt);
            if (btn != g.hoverBtn) {
                g.hoverBtn = btn;
                changed = true;
            }
            if (changed) Render();
            SetCursor(LoadCursorW(nullptr, CursorForPoint(pt)));
            return 0;
        }

        case WM_MOUSELEAVE:
            g.trackingMouse = false;
            if (g.mode == AppState::Mode::Idle && g.pressedBtn == kBtnNone) {
                const bool changed = g.controlsVisible || g.hoverBtn != kBtnNone;
                g.controlsVisible = false;
                g.hoverBtn = kBtnNone;
                if (changed) Render();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            SetFocus(hwnd);
            const int btn = ButtonAt(pt);
            if (btn != kBtnNone) {
                g.pressedBtn = btn;
                SetCapture(hwnd);
                Render();
                return 0;
            }
            BeginDragOrResize(pt);
            return 0;
        }

        case WM_LBUTTONUP: {
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            HandleLeftButtonUp(pt);
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            const POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (g.mode == AppState::Mode::Idle && g.pressedBtn == kBtnNone &&
                ButtonAt(pt) == kBtnNone && EdgesAt(pt) == 0) {
                ResetWindowToCurrentCenter();
            }
            return 0;
        }

        case WM_CAPTURECHANGED:
            if (g.mode != AppState::Mode::Idle) {
                g.mode = AppState::Mode::Idle;
                g.resizeEdges = 0;
            }
            if (g.pressedBtn != kBtnNone) g.pressedBtn = kBtnNone;
            return 0;

        case WM_RBUTTONUP: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClientToScreen(hwnd, &pt);
            ShowContextMenu(pt);
            return 0;
        }

        case WM_KEYDOWN: {
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (wParam == VK_ESCAPE) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                return 0;
            }
            if (!ctrl && !alt && (wParam == VK_LEFT || wParam == VK_RIGHT)) {
                NavigateFolderImage(wParam == VK_RIGHT ? 1 : -1);
                return 0;
            }
            if (ctrl && wParam == 'O') {
                ExecuteMenuCommand(IDM_OPEN);
                return 0;
            }
            if (ctrl && wParam == 'R') {
                ResetWindowToCurrentCenter();
                return 0;
            }
            break;
        }

        case WM_DROPFILES:
            HandleDropFiles(reinterpret_cast<HDROP>(wParam));
            return 0;

        case WM_DPICHANGED: {
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested) {
                SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            Render();
            return 0;
        }

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            DragAcceptFiles(hwnd, FALSE);
            g.image.reset();
            g.imgW = g.imgH = 0;
            g.hwnd = nullptr;
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool RegisterWindowClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                                             GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void EnablePerMonitorDpi() {
    // The embedded manifest already requests PerMonitorV2; this is a harmless
    // fallback for hosts that ignore manifests.
    using SetDpiContextFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    const auto fn = reinterpret_cast<SetDpiContextFn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
    if (fn) fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

bool AcquireInitialImage(int& exitCode) {
    exitCode = 0;
    std::wstring path;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        if (argc >= 2 && argv[1] && argv[1][0] != L'\0') path.assign(argv[1]);
        LocalFree(argv);
    }

    if (!path.empty()) {
        if (LoadImageFromFile(path)) return true;
        ShowLoadError(nullptr, path);
        const std::wstring picked = PickImageFile(nullptr);
        if (picked.empty()) return false;
        if (LoadImageFromFile(picked)) return true;
        ShowLoadError(nullptr, picked);
        return false;
    }

    const std::wstring picked = PickImageFile(nullptr);
    if (picked.empty()) return false;
    if (LoadImageFromFile(picked)) return true;
    ShowLoadError(nullptr, picked);
    return false;
}

}  // namespace

int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int) {
    EnablePerMonitorDpi();

    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    GdiplusStartupInput startupInput;
    ULONG_PTR gdiplusToken = 0;
    if (GdiplusStartup(&gdiplusToken, &startupInput, nullptr) != Ok) {
        MessageBoxW(nullptr, L"图形组件初始化失败，无法启动。", kAppTitle, MB_OK | MB_ICONERROR | MB_TOPMOST);
        if (SUCCEEDED(hrCo)) CoUninitialize();
        return 1;
    }

    int exitCode = 0;
    {
        int acquireCode = 0;
        if (!AcquireInitialImage(acquireCode)) {
            GdiplusShutdown(gdiplusToken);
            if (SUCCEEDED(hrCo)) CoUninitialize();
            return acquireCode;
        }

        g.instance = hInstance;
        if (!RegisterWindowClass(hInstance)) {
            MessageBoxW(nullptr, L"窗口类注册失败，无法启动。", kAppTitle, MB_OK | MB_ICONERROR | MB_TOPMOST);
            g.image.reset();
            GdiplusShutdown(gdiplusToken);
            if (SUCCEEDED(hrCo)) CoUninitialize();
            return 1;
        }

        // Open on the monitor that currently hosts the mouse cursor.
        POINT cursor{};
        GetCursorPos(&cursor);
        const RECT work = WorkAreaForPoint(cursor);
        const POINT center{(work.left + work.right) / 2, (work.top + work.bottom) / 2};

        const DWORD exStyle = WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_ACCEPTFILES;
        g.hwnd = CreateWindowExW(exStyle, kClassName, kAppTitle, WS_POPUP,
                                 center.x - 300, center.y - 200, 600, 400,
                                 nullptr, nullptr, hInstance, nullptr);
        if (!g.hwnd) {
            MessageBoxW(nullptr, L"窗口创建失败，无法启动。", kAppTitle, MB_OK | MB_ICONERROR | MB_TOPMOST);
            g.image.reset();
            GdiplusShutdown(gdiplusToken);
            if (SUCCEEDED(hrCo)) CoUninitialize();
            return 1;
        }

        UpdateWindowTitle();
        FitWindowToImage(center);  // size to the picture, capped to the work area
        ShowWindow(g.hwnd, SW_SHOW);
        EnsureTopmost();
        SetForegroundWindow(g.hwnd);

#ifdef FLOATPIC_TEST_DROP
        {
            wchar_t dropPath[1024] = L"";
            if (GetEnvironmentVariableW(L"FLOATPIC_TEST_DROP", dropPath, ARRAYSIZE(dropPath)) > 0) {
                TestFireDrop(g.hwnd, dropPath);
            }
        }
#endif

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        exitCode = static_cast<int>(msg.wParam);
    }

    GdiplusShutdown(gdiplusToken);
    if (SUCCEEDED(hrCo)) CoUninitialize();
    return exitCode;
}
