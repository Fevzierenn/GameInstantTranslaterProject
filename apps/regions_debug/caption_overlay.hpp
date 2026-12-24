#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <string>

// Click-through Turkish caption drawn over the game window. It is a separate
// top-level window, so window capture never sees it. UI thread only.
class CaptionOverlay {
public:
    explicit CaptionOverlay(int percent = 100) : percent_(percent) {}
    ~CaptionOverlay() { if (window_) DestroyWindow(window_); if (font_) DeleteObject(font_); }
    CaptionOverlay(const CaptionOverlay&) = delete;
    CaptionOverlay& operator=(const CaptionOverlay&) = delete;

    // x/y/w/h: selected region as fractions of the captured window.
    void update(HWND target, HWND viewer, const std::wstring& text, double x, double y, double w, double h) {
        // Window bounds from DWM are physical pixels; match them on scaled displays.
        const DpiScope dpi;
        const HWND front = GetForegroundWindow();
        RECT bounds{};
        if (text.empty() || !IsWindow(target) || IsIconic(target) || (front != target && front != viewer) ||
            FAILED(DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds)))) {
            hide();
            return;
        }
        if (!window_ && !create()) return;
        const LONG width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        const RECT region{bounds.left + static_cast<LONG>(x * width), bounds.top + static_cast<LONG>(y * height),
            bounds.left + static_cast<LONG>((x + w) * width), bounds.top + static_cast<LONG>((y + h) * height)};
        const int font_height = std::clamp(static_cast<int>(height / 26), 18, 64) * percent_ / 100;
        if (font_height != font_height_) {
            if (font_) DeleteObject(font_);
            font_ = CreateFontW(-font_height, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            font_height_ = font_height;
        }
        const LONG limit = std::min(width * 9 / 10, std::max(region.right - region.left, width * 6 / 10));
        RECT text_box{0, 0, limit, 0};
        const HDC dc = GetDC(window_);
        const auto old = SelectObject(dc, font_);
        DrawTextW(dc, text.c_str(), -1, &text_box, format | DT_CALCRECT);
        SelectObject(dc, old);
        ReleaseDC(window_, dc);
        const LONG box_width = text_box.right + 2 * padding, box_height = text_box.bottom + 2 * padding;
        const LONG left = std::clamp((region.left + region.right - box_width) / 2, bounds.left,
            std::max(bounds.left, bounds.right - box_width));
        // Prefer the space above the source line so both stay readable.
        LONG top = region.top - box_height - padding;
        if (top < bounds.top) top = std::min(region.bottom + padding, std::max(bounds.top, bounds.bottom - box_height));
        const RECT next{left, top, left + box_width, top + box_height};
        if (visible_ && text == text_ && EqualRect(&next, &placed_)) return;
        text_ = text;
        placed_ = next;
        visible_ = true;
        SetWindowPos(window_, HWND_TOPMOST, left, top, box_width, box_height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(window_, nullptr, FALSE);
    }
    int percent() const { return percent_; }
    void set_percent(int percent) { percent_ = percent; } // Applied by the next update.
    void hide() {
        if (visible_) ShowWindow(window_, SW_HIDE);
        visible_ = false;
    }

private:
    struct DpiScope {
        DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        ~DpiScope() { if (previous) SetThreadDpiAwarenessContext(previous); }
    };
    static constexpr LONG padding = 12;
    static constexpr UINT format = DT_CENTER | DT_WORDBREAK | DT_NOPREFIX;
    bool create() {
        WNDCLASSW type{};
        type.lpfnWndProc = procedure;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = L"CompanionCaptionOverlay";
        RegisterClassW(&type);
        window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            type.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, type.hInstance, this);
        if (window_) SetLayeredWindowAttributes(window_, 0, 225, LWA_ALPHA);
        return window_ != nullptr;
    }
    void paint(HWND window) {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        RECT box{};
        GetClientRect(window, &box);
        FillRect(dc, &box, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        InflateRect(&box, -padding, -padding);
        const auto old = SelectObject(dc, font_);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        DrawTextW(dc, text_.c_str(), -1, &box, format);
        SelectObject(dc, old);
        EndPaint(window, &paint);
    }
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) noexcept {
        if (message == WM_NCCREATE)
            SetWindowLongPtrW(window, GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
        auto* self = reinterpret_cast<CaptionOverlay*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_PAINT && self) { self->paint(window); return 0; }
        if (message == WM_ERASEBKGND) return TRUE;
        return DefWindowProcW(window, message, w, l);
    }
    HWND window_ = nullptr;
    HFONT font_ = nullptr;
    int percent_, font_height_ = 0;
    bool visible_ = false;
    std::wstring text_;
    RECT placed_{};
};
