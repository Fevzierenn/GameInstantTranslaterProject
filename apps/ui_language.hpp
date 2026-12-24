#pragma once

// Interface language of one process. Set once at startup, or on the window
// thread before a repaint. Captions stay Turkish in both languages.
enum class UiLanguage { turkish, english };
inline UiLanguage ui_language = UiLanguage::turkish;

inline const wchar_t* tr(const wchar_t* turkish, const wchar_t* english) {
    return ui_language == UiLanguage::english ? english : turkish;
}
