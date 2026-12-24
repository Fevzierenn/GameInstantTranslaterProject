#pragma once
#include "../ui_language.hpp"
#include <windows.h>
#include <dwmapi.h>
#include <optional>
#include <string>

// Small modal text prompt: one line for a name, several lines for a list.
// Runs its own message loop on the owner's thread.
class TextDialog {
public:
    struct Look { COLORREF background, field, text, muted, button, accent; HFONT body, small_font; UINT dpi; };
    static std::optional<std::wstring> ask(HWND owner, const Look& look, const wchar_t* title, const wchar_t* hint,
        const std::wstring& value, bool lines) {
        TextDialog dialog(look, hint, lines);
        return dialog.run(owner, title, value);
    }

private:
    TextDialog(const Look& look, const wchar_t* hint, bool lines) : look_(look), hint_(hint), lines_(lines) {}
    ~TextDialog() { DeleteObject(back_); DeleteObject(field_); }
    TextDialog(const TextDialog&) = delete;
    TextDialog& operator=(const TextDialog&) = delete;
    int px(int value) const { return MulDiv(value, static_cast<int>(look_.dpi), 96); }
    std::optional<std::wstring> run(HWND owner, const wchar_t* title, const std::wstring& value) {
        WNDCLASSW type{};
        type.lpfnWndProc = procedure;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = L"CompanionTextDialog";
        type.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&type);
        const int width = 520, height = lines_ ? 420 : 190, hint_height = lines_ ? 104 : 26;
        constexpr DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
        RECT frame{0, 0, px(width), px(height)}, place{};
        AdjustWindowRectExForDpi(&frame, style, FALSE, 0, look_.dpi);
        GetWindowRect(owner, &place);
        const int w = frame.right - frame.left, h = frame.bottom - frame.top;
        window_ = CreateWindowExW(WS_EX_CONTROLPARENT, type.lpszClassName, title, style,
            (place.left + place.right - w) / 2, (place.top + place.bottom - h) / 2, w, h, owner, nullptr, type.hInstance, this);
        if (!window_) return std::nullopt;
        const BOOL dark = TRUE;
        DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark));
        add(L"STATIC", hint_, 0, 0, {20, 16, width - 20, 16 + hint_height}, look_.small_font);
        edit_ = add(L"EDIT", value.c_str(), WS_TABSTOP | WS_BORDER | (lines_ ? ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL
            : ES_AUTOHSCROLL), 0, {20, 24 + hint_height, width - 20, lines_ ? height - 68 : 56 + hint_height}, look_.body);
        SendMessageW(edit_, EM_SETLIMITTEXT, lines_ ? 20000 : 60, 0);
        add(L"BUTTON", tr(L"Vazgeç", L"Cancel"), WS_TABSTOP | BS_OWNERDRAW, IDCANCEL, {width - 240, height - 52, width - 136, height - 16}, look_.body);
        add(L"BUTTON", tr(L"Kaydet", L"Save"), WS_TABSTOP | BS_OWNERDRAW, IDOK, {width - 124, height - 52, width - 20, height - 16}, look_.body);
        EnableWindow(owner, FALSE);
        ShowWindow(window_, SW_SHOW);
        SetFocus(edit_);
        SendMessageW(edit_, EM_SETSEL, lines_ ? value.size() : 0, -1);
        MSG message{};
        while (!done_) {
            const BOOL status = GetMessageW(&message, nullptr, 0, 0);
            if (status <= 0) { if (!status) PostQuitMessage(static_cast<int>(message.wParam)); break; }
            if (IsDialogMessageW(window_, &message)) continue;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
        DestroyWindow(window_);
        return result_;
    }
    HWND add(const wchar_t* type, const wchar_t* label, DWORD style, int id, RECT box, HFONT font) {
        const HWND control = CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | style, px(box.left), px(box.top),
            px(box.right - box.left), px(box.bottom - box.top), window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr);
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        return control;
    }
    LRESULT handle(UINT message, WPARAM w, LPARAM l) {
        switch (message) {
        case WM_COMMAND:
            if (LOWORD(w) == IDOK) {
                std::wstring value(static_cast<std::size_t>(GetWindowTextLengthW(edit_)) + 1, L'\0');
                value.resize(static_cast<std::size_t>(GetWindowTextW(edit_, value.data(), static_cast<int>(value.size()))));
                result_ = std::move(value);
                done_ = true;
            } else if (LOWORD(w) == IDCANCEL) done_ = true;
            return 0;
        case DM_GETDEFID: return MAKELRESULT(IDOK, DC_HASDEFID); // Enter saves a single line.
        case WM_DRAWITEM: {
            const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(l);
            const bool save = item.CtlID == IDOK;
            const auto fill = CreateSolidBrush(save ? look_.accent : look_.button);
            const auto pen = CreatePen(PS_SOLID, px(1), item.itemState & ODS_FOCUS ? look_.text : save ? look_.accent : look_.button);
            FillRect(item.hDC, &item.rcItem, back_);
            const auto old_fill = SelectObject(item.hDC, fill), old_pen = SelectObject(item.hDC, pen), old_font = SelectObject(item.hDC, look_.body);
            RoundRect(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom, px(9), px(9));
            SetBkMode(item.hDC, TRANSPARENT);
            SetTextColor(item.hDC, save ? look_.field : look_.text);
            RECT box = item.rcItem;
            DrawTextW(item.hDC, save ? tr(L"Kaydet", L"Save") : tr(L"Vazgeç", L"Cancel"), -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(item.hDC, old_fill); SelectObject(item.hDC, old_pen); SelectObject(item.hDC, old_font);
            DeleteObject(fill); DeleteObject(pen);
            return TRUE;
        }
        case WM_CLOSE: done_ = true; return 0;
        case WM_ERASEBKGND: {
            RECT box{};
            GetClientRect(window_, &box);
            FillRect(reinterpret_cast<HDC>(w), &box, back_);
            return TRUE;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            const auto dc = reinterpret_cast<HDC>(w);
            const bool edit = message == WM_CTLCOLOREDIT;
            SetTextColor(dc, edit ? look_.text : look_.muted);
            SetBkColor(dc, edit ? look_.field : look_.background);
            return reinterpret_cast<LRESULT>(edit ? field_ : back_);
        }
        }
        return DefWindowProcW(window_, message, w, l);
    }
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) noexcept {
        if (message == WM_NCCREATE) {
            auto* created = static_cast<TextDialog*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            created->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
        }
        auto* self = reinterpret_cast<TextDialog*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        try { if (self) return self->handle(message, w, l); }
        catch (...) { if (self) self->done_ = true; }
        return DefWindowProcW(window, message, w, l);
    }

    Look look_;
    const wchar_t* hint_;
    bool lines_, done_ = false;
    HWND window_ = nullptr, edit_ = nullptr;
    HBRUSH back_ = CreateSolidBrush(look_.background), field_ = CreateSolidBrush(look_.field);
    std::optional<std::wstring> result_;
};
