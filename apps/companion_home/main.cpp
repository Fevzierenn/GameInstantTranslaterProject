// Home screen: pick a source, manage settings, then run the viewer as a child.
// The window thread owns all state; helper processes run on a worker thread
// and report back with a posted message.
#include "text_dialog.hpp"
#include "../ui_language.hpp"
#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace fs = std::filesystem;
using Values = std::map<std::string, std::string>;
constexpr COLORREF background = RGB(15, 20, 30), surface = RGB(23, 31, 45), raised = RGB(38, 50, 69),
    line = RGB(54, 67, 86), text_color = RGB(241, 245, 249), muted = RGB(167, 183, 202),
    accent = RGB(126, 230, 190), warning = RGB(250, 204, 120);
constexpr int width = 860, height = 640;
constexpr UINT helper_done = WM_APP + 1;
enum Id { id_game = 101, id_video, id_key, id_save, id_small, id_medium, id_large, id_caption, id_region,
    id_record, id_profile, id_terms, id_history, id_language };
enum MenuItem { menu_add = 1, menu_rename, menu_forget, menu_delete, menu_first_profile = 100 };
enum class Quota { checking, key_needed, unverified, known };
enum class Job { status, usage, save_key, save_terms, history, forget };
constexpr std::array caption_percents{L"75", L"100", L"140"};
struct HelperResult { Job job; Values values; };

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { close(); }
    void close() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); value = nullptr; }
};
std::wstring quote(const std::wstring& value) { return L"\"" + value + L"\""; }
std::wstring widen(const std::string& value) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size);
    return result;
}
std::string narrow(const std::wstring& value) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
    return result;
}
std::wstring read_text(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return widen({std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()});
}
bool write_text(const fs::path& path, const std::wstring& value) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << narrow(value);
    stream.close();
    return static_cast<bool>(stream);
}
fs::path find_root() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    for (fs::path directory = fs::path(path).parent_path(); ; directory = directory.parent_path()) {
        if (fs::exists(directory / L"tools" / L"ocr_fast_worker.py")) return directory;
        if (directory == directory.parent_path()) return {};
    }
}
// Runs one hidden helper process. Secrets travel through stdin only.
Values run_helper(const fs::path& python, const fs::path& script, const std::wstring& command, const std::string& input) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    Handle in_read, in_write, out_read, out_write, null;
    if (!CreatePipe(&in_read.value, &in_write.value, &inherit, 4096) ||
        !CreatePipe(&out_read.value, &out_write.value, &inherit, 65536)) return {{"error", "setup_failed"}};
    SetHandleInformation(in_write.value, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_read.value, HANDLE_FLAG_INHERIT, 0);
    null.value = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = in_read.value;
    startup.hStdOutput = out_write.value;
    startup.hStdError = null.value;
    PROCESS_INFORMATION process{};
    std::wstring line_text = quote(python.wstring()) + L" -I " + quote(script.wstring()) + L" " + command;
    if (!CreateProcessW(python.c_str(), line_text.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
            &startup, &process)) return {{"error", "setup_failed"}};
    CloseHandle(process.hThread);
    Handle owned{process.hProcess};
    in_read.close();
    out_write.close();
    DWORD count = 0;
    // A long list can exceed the pipe buffer, so one call may be partial.
    for (std::size_t sent = 0; sent < input.size(); sent += count)
        if (!WriteFile(in_write.value, input.data() + sent, static_cast<DWORD>(input.size() - sent), &count, nullptr) || !count) break;
    in_write.close();
    std::string output;
    std::array<char, 1024> block{};
    while (ReadFile(out_read.value, block.data(), static_cast<DWORD>(block.size()), &count, nullptr) && count)
        output.append(block.data(), count);
    Values values;
    std::istringstream lines(output);
    for (std::string item; std::getline(lines, item);) {
        if (const auto split = item.find('='); split != std::string::npos) values[item.substr(0, split)] = item.substr(split + 1);
    }
    if (values.empty()) values["error"] = "setup_failed";
    return values;
}
std::wstring error_message(const std::string& code) {
    if (code == "auth_failed" || code == "credential_invalid" || code == "endpoint_key_mismatch")
        return tr(L"DeepL bu anahtarı kabul etmedi. Anahtarı kontrol edip yeniden yapıştır.", L"DeepL did not accept this key. Check it and paste it again.");
    if (code == "network_error" || code == "tls_error" || code == "request_timeout" || code == "provider_unavailable")
        return tr(L"DeepL'e ulaşılamadı. İnternet bağlantını kontrol et.", L"Could not reach DeepL. Check your internet connection.");
    if (code == "quota_exhausted") return tr(L"DeepL karakter kotan dolmuş.", L"Your DeepL character quota is used up.");
    if (code == "rate_limited") return tr(L"DeepL şu anda çok yoğun. Biraz sonra yeniden dene.", L"DeepL is very busy right now. Try again in a moment.");
    return tr(L"Kurulum bilgisi okunamadı.", L"The setup details could not be read.");
}
std::wstring grouped(const std::string& digits) {
    std::wstring result = widen(digits);
    for (int at = static_cast<int>(result.size()) - 3; at > 0; at -= 3) result.insert(static_cast<std::size_t>(at), 1, ui_language == UiLanguage::english ? L',' : L'.');
    return result;
}
struct GameWindow { HWND window = nullptr; DWORD pid = 0; long long area = 0; };
BOOL CALLBACK find_game(HWND window, LPARAM value) {
    auto& best = *reinterpret_cast<GameWindow*>(value);
    if (!IsWindowVisible(window)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    Handle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)};
    if (!process.value) return TRUE;
    std::array<wchar_t, 32768> path{};
    DWORD length = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process.value, 0, path.data(), &length) ||
        _wcsicmp(fs::path(path.data()).filename().c_str(), L"chiaki.exe") != 0) return TRUE;
    RECT bounds{};
    GetWindowRect(window, &bounds);
    // The stream is larger than Chiaki's own dialogs.
    const long long area = static_cast<long long>(bounds.right - bounds.left) * (bounds.bottom - bounds.top);
    if (area > best.area) best = {window, pid, area};
    return TRUE;
}

class Home {
public:
    bool create(HINSTANCE instance) {
        root_ = find_root();
        ui_language = system_language();
        if (root_.empty()) {
            MessageBoxW(nullptr, tr(L"Program dosyaları bulunamadı. Uygulamayı proje klasöründen çalıştır.", L"The program files were not found. Run the app from its own folder."),
                L"Oyun Çeviri Yardımcısı", MB_ICONERROR);
            return false;
        }
        settings_ = root_ / L"config" / L"local" / L"app.ini";
        std::error_code ignored;
        fs::create_directories(settings_.parent_path(), ignored);
        load_language();
        caption_size_ = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"app", L"caption_size", 1, settings_.c_str())), 0, 2);
        caption_ = GetPrivateProfileIntW(L"app", L"caption", 1, settings_.c_str()) != 0;
        remember_ = GetPrivateProfileIntW(L"app", L"remember_region", 1, settings_.c_str()) != 0;
        record_ = GetPrivateProfileIntW(L"app", L"record", 1, settings_.c_str()) != 0;
        load_profiles();
        find_runtime();
        WNDCLASSW type{};
        type.lpfnWndProc = procedure;
        type.hInstance = instance;
        type.lpszClassName = L"CompanionHome";
        type.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        type.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&type);
        dpi_ = GetDpiForSystem();
        RECT frame{0, 0, px(width), px(height)};
        constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
        AdjustWindowRectExForDpi(&frame, style, FALSE, 0, dpi_);
        const int w = frame.right - frame.left, h = frame.bottom - frame.top;
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        window_ = CreateWindowExW(0, type.lpszClassName, tr(L"Oyun Çeviri Yardımcısı", L"Game Translation Companion"), style,
            work.left + std::max(0L, (work.right - work.left - w) / 2), work.top + std::max(0L, (work.bottom - work.top - h) / 2),
            w, h, nullptr, nullptr, instance, this);
        if (!window_) return false;
        const BOOL dark = TRUE;
        DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark));
        ShowWindow(window_, SW_SHOW);
        return true;
    }
    HWND window() const { return window_; }
    ~Home() { if (worker_.joinable()) worker_.join(); }

private:
    int px(int value) const { return MulDiv(value, static_cast<int>(dpi_), 96); }
    RECT area(int left, int top, int right, int bottom) const { return {px(left), px(top), px(right), px(bottom)}; }
    void find_runtime() {
        const auto supply = root_ / L"build" / L"ocr-candidates" / L"ppocrv5";
        std::ifstream stream(supply / L"venv" / L"pyvenv.cfg");
        for (std::string item; std::getline(stream, item);) {
            if (item.rfind("home = ", 0) == 0) {
                item.erase(0, 7);
                while (!item.empty() && (item.back() == '\r' || item.back() == ' ')) item.pop_back();
                python_ = fs::path(widen(item)) / L"python.exe";
            }
        }
        viewer_ = root_ / L"build" / L"release" / L"regions_debug.exe";
        engine_ready_ = !python_.empty() && fs::exists(python_) && fs::exists(viewer_) &&
            fs::exists(supply / L"models" / L"ch_PP-OCRv5_det_mobile.onnx") &&
            fs::exists(supply / L"models" / L"en_PP-OCRv5_rec_mobile.onnx");
    }
    void save_setting(const wchar_t* name, const std::wstring& value) {
        WritePrivateProfileStringW(L"app", name, value.c_str(), settings_.c_str());
    }
    static UiLanguage system_language() {
        return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_TURKISH ? UiLanguage::turkish : UiLanguage::english;
    }
    void save_language() { save_setting(L"language", ui_language == UiLanguage::english ? L"en" : L"tr"); }
    void load_language() {
        std::array<wchar_t, 8> saved{};
        GetPrivateProfileStringW(L"app", L"language", L"", saved.data(), static_cast<DWORD>(saved.size()), settings_.c_str());
        const std::wstring value = saved.data();
        if (value == L"en" || value == L"tr") { ui_language = value == L"en" ? UiLanguage::english : UiLanguage::turkish; return; }
        // Settings from before this choice existed belong to a Turkish interface.
        if (fs::exists(settings_)) ui_language = UiLanguage::turkish;
        save_language();
    }
    // One directory per game: name.txt, region.txt, terms.txt and the line files.
    fs::path profile_directory(const std::wstring& id) const { return root_ / L"config" / L"local" / L"profiles" / id; }
    bool store_profile(const std::wstring& id, const std::wstring& name) {
        std::error_code error;
        fs::create_directories(profile_directory(id), error);
        if (error || !write_text(profile_directory(id) / L"name.txt", name)) return false;
        profiles_[id] = name;
        return true;
    }
    void load_profiles() {
        std::error_code error;
        for (const auto& item : fs::directory_iterator(profile_directory(L""), error)) {
            const auto id = item.path().filename().wstring();
            const bool valid = id.size() > 1 && id.size() < 8 && id[0] == L'p' &&
                std::all_of(id.begin() + 1, id.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
            if (const auto name = valid ? read_text(item.path() / L"name.txt") : L""; !name.empty()) profiles_[id] = name;
        }
        if (profiles_.empty() && store_profile(L"p1", tr(L"Genel", L"General"))) {
            // Keep the area chosen before games had their own settings.
            std::array<wchar_t, 64> region{};
            GetPrivateProfileStringW(L"app", L"region_game", L"", region.data(), static_cast<DWORD>(region.size()), settings_.c_str());
            if (region[0]) write_text(profile_directory(L"p1") / L"region.txt", region.data());
        }
        std::array<wchar_t, 16> chosen{};
        GetPrivateProfileStringW(L"app", L"profile", L"", chosen.data(), static_cast<DWORD>(chosen.size()), settings_.c_str());
        if (profiles_.contains(chosen.data())) profile_ = chosen.data();
        else if (!profiles_.empty()) profile_ = profiles_.begin()->first;
    }
    void choose_profile(const std::wstring& id) {
        profile_ = id;
        save_setting(L"profile", id);
        refresh_provider();
    }
    // Names and fixed translations belong to the game, so the provider
    // settings must be read again before the next start.
    void refresh_provider() {
        provider_.clear();
        if (busy_) status_wanted_ = true;
        else start_job(Job::status);
    }
    TextDialog::Look look() const { return {surface, background, text_color, muted, raised, accent, body_, small_, dpi_}; }
    static std::wstring tidy(std::wstring value) {
        std::replace_if(value.begin(), value.end(), [](wchar_t c) { return c < 32; }, L' ');
        const auto first = value.find_first_not_of(L' ');
        return first == std::wstring::npos ? L"" : value.substr(first, value.find_last_not_of(L' ') - first + 1);
    }
    bool confirm(const std::wstring& question) const {
        return MessageBoxW(window_, question.c_str(), L"Oyun Çeviri Yardımcısı", MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES;
    }
    void profile_menu() {
        const HMENU menu = CreatePopupMenu();
        std::vector<std::wstring> ids;
        for (const auto& [id, name] : profiles_) {
            std::wstring label = name;
            for (std::size_t at = 0; (at = label.find(L'&', at)) != std::wstring::npos; at += 2) label.insert(at, 1, L'&');
            AppendMenuW(menu, MF_STRING | (id == profile_ ? MF_CHECKED : 0), menu_first_profile + ids.size(), label.c_str());
            ids.push_back(id);
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, menu_add, tr(L"Yeni oyun ekle…", L"Add a game…"));
        AppendMenuW(menu, MF_STRING, menu_rename, tr(L"Adını değiştir…", L"Rename…"));
        AppendMenuW(menu, MF_STRING, menu_forget, tr(L"Kayıtlı replikleri sil…", L"Delete saved lines…"));
        AppendMenuW(menu, MF_STRING | (profiles_.size() < 2 ? MF_GRAYED : 0), menu_delete, tr(L"Bu oyunu sil…", L"Delete this game…"));
        RECT place{};
        GetWindowRect(controls_[id_profile], &place);
        const auto picked = static_cast<std::size_t>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, place.left, place.bottom, 0, window_, nullptr));
        DestroyMenu(menu);
        if (picked >= menu_first_profile) { if (ids[picked - menu_first_profile] != profile_) choose_profile(ids[picked - menu_first_profile]); }
        else if (picked == menu_add) add_profile();
        else if (picked == menu_rename) {
            const auto name = TextDialog::ask(window_, look(), tr(L"Oyunun adını değiştir", L"Rename game"), tr(L"Oyunun adı", L"Game name"), profiles_[profile_], false);
            if (name && !tidy(*name).empty() && !store_profile(profile_, tidy(*name))) say(tr(L"Oyunun adı kaydedilemedi.", L"The game name could not be saved."), true);
        }
        else if (picked == menu_forget) {
            if (confirm(profiles_[profile_] + tr(L" için kayıtlı replikler ve çeviriler silinsin mi?\n\nAynı replikler yeniden çıkarsa DeepL hakkından düşer.", L": delete the saved lines and translations?\n\nIf the same lines appear again, they will use your DeepL quota.")))
                start_job(Job::forget);
        }
        else if (picked == menu_delete) delete_profile();
    }
    void add_profile() {
        const auto answer = TextDialog::ask(window_, look(), tr(L"Yeni oyun ekle", L"Add a game"), tr(L"Oyunun adı", L"Game name"), L"", false);
        if (!answer || tidy(*answer).empty()) return;
        int number = 1;
        while (fs::exists(profile_directory(L"p" + std::to_wstring(number)))) ++number;
        const auto id = L"p" + std::to_wstring(number);
        if (!store_profile(id, tidy(*answer))) { say(tr(L"Oyun eklenemedi.", L"The game could not be added."), true); return; }
        choose_profile(id);
        say(tidy(*answer) + tr(L" eklendi. İlk başlatmada altyazı alanını çiz.", L" added. Draw the subtitle area on the first start."));
    }
    void delete_profile() {
        if (busy_) { say(tr(L"Hazırlanıyor, birkaç saniye sonra yeniden dene.", L"Getting ready. Try again in a few seconds.")); return; }
        const auto name = profiles_[profile_];
        if (!confirm(name + tr(L" silinsin mi?\n\nAlanı, isim sözlüğü ve kayıtlı replikleri de silinir. Bu işlem geri alınamaz.", L": delete this game?\n\nIts subtitle area, names and saved lines will be deleted too. This cannot be undone."))) return;
        std::error_code error;
        fs::remove_all(profile_directory(profile_), error);
        if (error) { say(tr(L"Oyun tamamen silinemedi.", L"The game could not be deleted completely."), true); return; }
        profiles_.erase(profile_);
        choose_profile(profiles_.begin()->first);
        say(name + tr(L" silindi.", L" deleted."));
    }
    void edit_terms() {
        const auto before = read_text(profile_directory(profile_) / L"terms.txt");
        std::wstring shown;
        for (const wchar_t c : before) { if (c == L'\n') shown += L'\r'; shown += c; }
        const auto answer = TextDialog::ask(window_, look(), (profiles_[profile_] + tr(L" · İsim sözlüğü", L" · Names")).c_str(),
            tr(L"Her satıra bir isim yaz. Yazdığın isimler çevrilmeden kalır.\nBelirli bir karşılık istersen eşittir kullan:\n\n"
            L"Dutch\nbounty = ödül", L"Write one name per line. These names stay untranslated.\nTo set a fixed translation, use an equals sign:\n\n"
            L"Dutch\nbounty = ödül"), shown, true);
        if (!answer || *answer == shown) return;
        if (busy_) { say(tr(L"Sözlük kaydedilemedi. Birkaç saniye sonra yeniden dene.", L"The names could not be saved. Try again in a few seconds."), true); return; }
        start_job(Job::save_terms, narrow(*answer));
    }
    void say(std::wstring value, bool problem = false) {
        message_ = std::move(value);
        problem_ = problem;
        InvalidateRect(window_, nullptr, FALSE);
    }
    std::wstring job_command(Job job) const {
        switch (job) {
        case Job::status: return L"status " + profile_;
        case Job::usage: return L"usage";
        case Job::save_key: return L"save-key";
        case Job::save_terms: return L"save-terms " + profile_;
        case Job::history: return L"history " + profile_ + (ui_language == UiLanguage::english ? L" en" : L" tr");
        case Job::forget: return L"forget " + profile_;
        }
        return {};
    }
    void ask_for_key() { say(tr(L"Başlamak için DeepL API anahtarını aşağıya yapıştırıp Kaydet'e bas.", L"To begin, paste your DeepL API key below and click Save."), true); }
    std::wstring quota_text() const {
        switch (quota_) {
        case Quota::checking: return tr(L"Kontrol ediliyor…", L"Checking…");
        case Quota::key_needed: return tr(L"Anahtar gerekli", L"Key needed");
        case Quota::unverified: return tr(L"Doğrulanamadı", L"Not verified");
        case Quota::known: return grouped(remaining_) + tr(L" karakter kaldı", L" characters left");
        }
        return {};
    }
    void start_job(Job job, std::string input = {}) {
        if (python_.empty()) return;
        if (busy_) { say(tr(L"Hazırlanıyor, birkaç saniye sonra yeniden dene.", L"Getting ready. Try again in a few seconds.")); return; }
        if (worker_.joinable()) worker_.join();
        busy_ = true;
        worker_ = std::thread([window = window_, python = python_, script = root_ / L"tools" / L"app_setup.py", job,
            command = job_command(job), input = std::move(input)] {
            auto result = std::make_unique<HelperResult>(HelperResult{job, run_helper(python, script, command, input)});
            if (PostMessageW(window, helper_done, 0, reinterpret_cast<LPARAM>(result.get()))) (void)result.release();
        });
        EnableWindow(controls_[id_save], FALSE);
    }
    void finish_job(const HelperResult& result) {
        worker_.join();
        busy_ = false;
        EnableWindow(controls_[id_save], TRUE);
        const auto error = result.values.find("error");
        if (result.job == Job::status) {
            provider_ = error == result.values.end() ? result.values : Values{};
            key_ready_ = provider_["key"] == "present";
            if (!key_ready_) quota_ = Quota::key_needed;
            else if (quota_ != Quota::known) quota_ = Quota::checking;
            if (key_ready_ && quota_ != Quota::known) start_job(Job::usage);
            else if (!key_ready_) ask_for_key();
        } else if (error != result.values.end()) {
            if (result.job == Job::usage) quota_ = Quota::unverified;
            say(result.job == Job::save_terms ? tr(L"Sözlük kaydedilemedi.", L"The names could not be saved.") : result.job == Job::history ? tr(L"Replik geçmişi açılamadı.", L"The line history could not be opened.") :
                result.job == Job::forget ? tr(L"Kayıtlı replikler silinemedi.", L"The saved lines could not be deleted.") : error_message(error->second), true);
        } else if (result.job == Job::save_terms) {
            say(tr(L"Sözlük kaydedildi: ", L"Names saved. Entries: ") + widen(result.values.at("terms")) + tr(L" kayıt.", L"."));
            refresh_provider();
        } else if (result.job == Job::history) {
            ShellExecuteW(window_, L"open", widen(result.values.at("page")).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else if (result.job == Job::forget) {
            say(tr(L"Kayıtlı replikler silindi.", L"Saved lines deleted."));
        } else {
            quota_ = Quota::known;
            remaining_ = result.values.at("remaining");
            if (result.job == Job::save_key) {
                SetWindowTextW(controls_[id_key], L"");
                say(tr(L"Anahtar doğrulandı ve kaydedildi.", L"The key was verified and saved."));
                start_job(Job::status);
            }
        }
        if (status_wanted_ && !busy_) { status_wanted_ = false; start_job(Job::status); }
        InvalidateRect(window_, nullptr, FALSE);
    }
    void save_key() {
        const int length = GetWindowTextLengthW(controls_[id_key]);
        std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
        GetWindowTextW(controls_[id_key], value.data(), length + 1);
        std::string key;
        for (const wchar_t c : value) if (c > 32) key += c < 127 ? static_cast<char>(c) : '?';
        if (key.empty()) { say(tr(L"Önce anahtarı kutuya yapıştır.", L"Paste the key into the box first."), true); return; }
        say(tr(L"Anahtar DeepL ile kontrol ediliyor…", L"Checking the key with DeepL…"));
        start_job(Job::save_key, key);
    }
    bool ready_to_start() {
        if (!engine_ready_) { say(tr(L"Okuma motorunun dosyaları eksik. Programı yeniden kur.", L"Text reader files are missing. Reinstall the program."), true); return false; }
        if (provider_.empty() && busy_) { say(tr(L"Hazırlanıyor, birkaç saniye sonra yeniden dene.", L"Getting ready. Try again in a few seconds.")); return false; }
        if (!key_ready_) { say(tr(L"Önce DeepL API anahtarını kaydet.", L"Save your DeepL API key first."), true); SetFocus(controls_[id_key]); return false; }
        return true;
    }
    void start_game() {
        refresh_game();
        if (!ready_to_start()) return;
        if (!game_.window) { say(tr(L"Chiaki açık değil. Chiaki'yi aç, PS5'ine bağlan ve yeniden dene.", L"Chiaki is not open. Open Chiaki, connect to your PS5 and try again."), true); return; }
        if (IsIconic(game_.window)) ShowWindow(game_.window, SW_RESTORE);
        launch(L"--pid " + std::to_wstring(game_.pid) + L" --hwnd " +
            std::to_wstring(reinterpret_cast<std::uintptr_t>(game_.window)), L"game");
    }
    void start_video() {
        if (!ready_to_start()) return;
        std::array<wchar_t, 512> program_files{};
        GetEnvironmentVariableW(L"ProgramFiles", program_files.data(), static_cast<DWORD>(program_files.size()));
        const fs::path vlc = fs::path(program_files.data()) / L"VideoLAN" / L"VLC" / L"libvlc.dll";
        if (!fs::exists(vlc)) { say(tr(L"Video ile denemek için VLC'nin kurulu olması gerekiyor.", L"VLC must be installed to try with a video."), true); return; }
        std::array<wchar_t, 32768> path{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window_;
        dialog.lpstrFilter = tr(L"Videolar\0*.mp4;*.mkv;*.avi;*.webm;*.mov\0Tüm dosyalar\0*.*\0",
            L"Videos\0*.mp4;*.mkv;*.avi;*.webm;*.mov\0All files\0*.*\0");
        dialog.lpstrFile = path.data();
        dialog.nMaxFile = static_cast<DWORD>(path.size());
        dialog.lpstrTitle = tr(L"İngilizce altyazılı bir oyun videosu seç", L"Choose a game video with English subtitles");
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
        if (!GetOpenFileNameW(&dialog)) return;
        launch(L"--replay " + quote(path.data()) + L" --replay-vlc " + quote(vlc.wstring()) + L" --replay-seconds 60", L"video");
    }
    // Digits and commas only: the value becomes a command-line argument.
    std::wstring saved_region() const {
        const auto region = read_text(profile_directory(profile_) / L"region.txt");
        return region.size() < 32 && region.find_first_not_of(L"0123456789,") == std::wstring::npos ? region : L"";
    }
    void launch(const std::wstring& source, const wchar_t* kind) {
        const auto tools = root_ / L"tools";
        std::wstring arguments = quote(viewer_.wstring()) + L" " + source + L" --live --home --ocr-subtitle-mode" +
            L" --language " + (ui_language == UiLanguage::english ? L"en" : L"tr") +
            L" --ocr-local-python " + quote(python_.wstring()) +
            L" --ocr-local-bootstrap " + quote((tools / L"ocr_fast_worker.py").wstring()) +
            L" --ocr-local-config " + quote((root_ / L"config" / L"ocr-fast.json").wstring()) +
            L" --deepl-python " + quote(widen(provider_["python"])) + L" --deepl-bootstrap " + quote(widen(provider_["bootstrap"])) +
            L" --deepl-config " + quote(widen(provider_["config"])) + L" --deepl-fingerprint " + widen(provider_["fingerprint"]) +
            L" --deepl-context " + widen(provider_["context"]) +
            L" --caption " + (caption_ ? caption_percents[static_cast<std::size_t>(caption_size_)] : L"0");
        if (record_ && !profile_.empty()) arguments += L" --store " + quote(profile_directory(profile_).wstring());
        kind_ = kind;
        // A saved area only makes sense for the same picture: the game stream.
        if (remember_ && kind_ == L"game") {
            if (const auto region = saved_region(); !region.empty()) arguments += L" --region " + region;
        }
        const auto logs = root_ / L"logs";
        std::error_code ignored;
        fs::create_directories(logs, ignored);
        log_ = logs / L"app-viewer.local.log";
        SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
        Handle output{CreateFileW(log_.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, nullptr)};
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = startup.hStdError = output.value;
        PROCESS_INFORMATION process{};
        if (output.value == INVALID_HANDLE_VALUE || !CreateProcessW(viewer_.c_str(), arguments.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW, nullptr, root_.c_str(), &startup, &process)) {
            say(tr(L"Çeviri ekranı açılamadı.", L"The translation screen could not be opened."), true);
            return;
        }
        CloseHandle(process.hThread);
        AllowSetForegroundWindow(process.dwProcessId);
        child_.value = process.hProcess;
        ShowWindow(window_, SW_HIDE);
    }
    void check_child() {
        if (!child_.value || WaitForSingleObject(child_.value, 0) != WAIT_OBJECT_0) return;
        DWORD code = 1;
        GetExitCodeProcess(child_.value, &code);
        child_.close();
        std::ifstream stream(log_);
        std::string region, caption;
        for (std::string item; std::getline(stream, item);) {
            if (item.rfind("region=", 0) == 0) region = item.substr(7);
            if (item.rfind("caption=", 0) == 0) caption = item.substr(8);
        }
        for (auto* value : {&region, &caption}) while (!value->empty() && value->back() == '\r') value->pop_back();
        if (!region.empty() && kind_ == L"game") write_text(profile_directory(profile_) / L"region.txt", widen(region));
        for (std::size_t i = 0; i < caption_percents.size(); ++i) {
            if (widen(caption) != caption_percents[i]) continue;
            caption_size_ = static_cast<int>(i);
            save_setting(L"caption_size", std::to_wstring(i));
        }
        if (code) say(tr(L"Çeviri ekranı beklenmedik şekilde kapandı. Ayrıntılar: logs\\app-viewer.local.log", L"The translation screen closed unexpectedly. Details: logs\\app-viewer.local.log"), true);
        else say(L"");
        ShowWindow(window_, SW_SHOW);
        SetForegroundWindow(window_);
        start_job(Job::usage);
    }
    void refresh_game() {
        GameWindow found;
        EnumWindows(find_game, reinterpret_cast<LPARAM>(&found));
        const bool changed = (found.window != nullptr) != (game_.window != nullptr);
        game_ = found;
        if (changed) InvalidateRect(window_, nullptr, FALSE);
        if (changed) InvalidateRect(controls_[id_game], nullptr, FALSE);
    }
    void add(Id id, const wchar_t* type, const wchar_t* label, DWORD style) {
        controls_[id] = CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 1, 1, window_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    }
    void label_controls() {
        SetWindowTextW(controls_[id_game], tr(L"Oyunu çevir", L"Translate game"));
        SetWindowTextW(controls_[id_video], tr(L"Video ile dene", L"Try with a video"));
        SetWindowTextW(controls_[id_save], tr(L"Kaydet", L"Save"));
        SetWindowTextW(controls_[id_small], tr(L"Küçük", L"Small"));
        SetWindowTextW(controls_[id_medium], tr(L"Orta", L"Medium"));
        SetWindowTextW(controls_[id_large], tr(L"Büyük", L"Large"));
        SetWindowTextW(controls_[id_terms], tr(L"İsim sözlüğü", L"Names"));
        SetWindowTextW(controls_[id_history], tr(L"Replik geçmişi", L"Line history"));
        // Named in the language it switches to.
        SetWindowTextW(controls_[id_language], tr(L"English", L"Türkçe"));
        SetWindowTextW(window_, tr(L"Oyun Çeviri Yardımcısı", L"Game Translation Companion"));
    }
    void switch_language() {
        ui_language = ui_language == UiLanguage::english ? UiLanguage::turkish : UiLanguage::english;
        save_language();
        label_controls();
        // Texts are translated when written, so drop the old one.
        if (quota_ == Quota::key_needed) ask_for_key();
        else say(L"");
    }
    void create_controls() {
        add(id_game, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_video, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_key, L"EDIT", L"", ES_PASSWORD | ES_AUTOHSCROLL);
        add(id_save, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_small, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_medium, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_large, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_caption, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_region, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_record, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_profile, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_terms, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_history, L"BUTTON", L"", BS_OWNERDRAW);
        add(id_language, L"BUTTON", L"", BS_OWNERDRAW);
        label_controls();
        SendMessageW(controls_[id_key], EM_SETLIMITTEXT, 256, 0);
        edit_brush_ = CreateSolidBrush(background);
        layout();
    }
    HFONT font(int size, int weight) const {
        return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    }
    void layout() {
        for (auto* item : {&small_, &body_, &heading_, &title_}) if (*item) DeleteObject(*item);
        small_ = font(13, FW_NORMAL); body_ = font(15, FW_SEMIBOLD); heading_ = font(21, FW_SEMIBOLD); title_ = font(28, FW_BOLD);
        const std::map<int, RECT> places{
            {id_language, area(724, 28, 828, 62)}, {id_game, area(32, 100, 422, 196)}, {id_video, area(438, 100, 828, 196)},
            {id_profile, area(212, 298, 480, 334)}, {id_terms, area(492, 298, 642, 334)}, {id_history, area(654, 298, 804, 334)},
            {id_key, area(222, 398, 690, 420)}, {id_save, area(712, 390, 804, 428)},
            {id_small, area(212, 442, 302, 478)}, {id_medium, area(310, 442, 400, 478)}, {id_large, area(408, 442, 498, 478)},
            {id_caption, area(56, 494, 298, 530)}, {id_region, area(309, 494, 551, 530)}, {id_record, area(562, 494, 804, 530)}};
        for (const auto& [id, place] : places)
            MoveWindow(controls_[id], place.left, place.top, place.right - place.left, place.bottom - place.top, FALSE);
        SendMessageW(controls_[id_key], WM_SETFONT, reinterpret_cast<WPARAM>(body_), FALSE);
        InvalidateRect(window_, nullptr, FALSE);
    }
    static void fill(HDC dc, const RECT& box, COLORREF color) {
        const auto brush = CreateSolidBrush(color);
        FillRect(dc, &box, brush);
        DeleteObject(brush);
    }
    void card(HDC dc, const RECT& box, COLORREF color, COLORREF border, int radius) const {
        const auto brush = CreateSolidBrush(color);
        const auto pen = CreatePen(PS_SOLID, std::max(1, px(1)), border);
        const auto old_brush = SelectObject(dc, brush), old_pen = SelectObject(dc, pen);
        RoundRect(dc, box.left, box.top, box.right, box.bottom, px(radius), px(radius));
        SelectObject(dc, old_brush); SelectObject(dc, old_pen);
        DeleteObject(brush); DeleteObject(pen);
    }
    static void write(HDC dc, RECT box, const std::wstring& value, HFONT face, COLORREF color, UINT align = DT_LEFT) {
        const auto old = SelectObject(dc, face);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        DrawTextW(dc, value.c_str(), -1, &box, align | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old);
    }
    void status_cell(HDC dc, int left, const wchar_t* name, const std::wstring& value, bool good) const {
        const auto brush = CreateSolidBrush(good ? accent : warning);
        const auto old = SelectObject(dc, brush), pen = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, px(left), px(239), px(left + 11), px(250));
        SelectObject(dc, old); SelectObject(dc, pen);
        DeleteObject(brush);
        write(dc, area(left + 20, 224, left + 240, 244), name, small_, muted);
        write(dc, area(left + 20, 244, left + 240, 268), value, body_, text_color);
    }
    void paint() {
        PAINTSTRUCT paint_data{};
        const HDC screen = BeginPaint(window_, &paint_data);
        RECT client{};
        GetClientRect(window_, &client);
        const HDC dc = CreateCompatibleDC(screen);
        const HBITMAP bitmap = CreateCompatibleBitmap(screen, client.right, client.bottom);
        const auto old = SelectObject(dc, bitmap);
        fill(dc, client, background);
        fill(dc, area(32, 24, 37, 76), accent);
        write(dc, area(52, 18, 712, 56), tr(L"Oyun Çeviri Yardımcısı", L"Game Translation Companion"), title_, text_color);
        write(dc, area(52, 56, 712, 80), tr(L"Oyundaki İngilizce altyazıyı anında Türkçeye çevirir.", L"Translates English game subtitles into Turkish as you play."), body_, muted);
        card(dc, area(32, 212, 828, 276), surface, line, 14);
        status_cell(dc, 56, tr(L"Okuma motoru", L"Text reader"), engine_ready_ ? tr(L"Hazır", L"Ready") : tr(L"Dosyalar eksik", L"Files missing"), engine_ready_);
        status_cell(dc, 316, tr(L"DeepL çeviri", L"DeepL translation"), quota_text(), key_ready_ && quota_ != Quota::unverified);
        status_cell(dc, 576, L"Chiaki (PS5)", game_.window ? tr(L"Açık", L"Open") : tr(L"Bekleniyor", L"Waiting"), game_.window != nullptr);
        card(dc, area(32, 288, 828, 344), surface, line, 14);
        write(dc, area(56, 298, 206, 334), tr(L"Oynadığın oyun", L"Your game"), body_, text_color);
        card(dc, area(32, 356, 828, 544), surface, line, 14);
        write(dc, area(212, 366, 804, 388), key_ready_ ? tr(L"Kayıtlı bir anahtarın var. Değiştirmek istersen yenisini yapıştır.", L"You have a saved key. Paste a new one to replace it.")
            : tr(L"deepl.com hesabındaki API anahtarını buraya yapıştır.", L"Paste the API key from your deepl.com account here."), small_, muted);
        write(dc, area(56, 390, 206, 428), tr(L"DeepL anahtarı", L"DeepL key"), body_, text_color);
        card(dc, area(212, 390, 700, 428), background, line, 9);
        write(dc, area(56, 442, 206, 478), tr(L"Altyazı boyutu", L"Caption size"), body_, text_color);
        write(dc, area(32, 552, 828, 584), message_, body_, problem_ ? warning : muted);
        write(dc, area(32, 592, 828, 612), tr(L"Oyun sırasında:  Ctrl+Alt+G altyazıyı gizler veya gösterir  ·  Ctrl+Alt+↑ / ↓ boyutu değiştirir  ·  Ctrl+Alt+Y alanı yeniden seçer", L"While playing:  Ctrl+Alt+G hides or shows captions  ·  Ctrl+Alt+↑ / ↓ changes their size  ·  Ctrl+Alt+Y selects a new area"), small_, muted);
        BitBlt(screen, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
        EndPaint(window_, &paint_data);
    }
    std::wstring profile_label() const {
        const auto found = profiles_.find(profile_);
        if (found == profiles_.end()) return tr(L"Oyun ekle", L"Add a game");
        return found->second.size() > 26 ? found->second.substr(0, 25) + L"…" : found->second;
    }
    void draw_button(const DRAWITEMSTRUCT& item) const {
        const int id = static_cast<int>(item.CtlID);
        const bool pressed = (item.itemState & ODS_SELECTED) != 0, focused = (item.itemState & ODS_FOCUS) != 0;
        const bool big = id == id_game || id == id_video;
        const bool chosen = (id >= id_small && id <= id_large && id - id_small == caption_size_) ||
            (id == id_caption && caption_) || (id == id_region && remember_) || (id == id_record && record_);
        const bool solid = id == id_game || (id >= id_small && id <= id_large && chosen);
        fill(item.hDC, item.rcItem, big || id == id_language ? background : surface);
        const COLORREF color = solid ? (pressed ? RGB(90, 203, 160) : accent) : pressed ? RGB(53, 70, 93) : raised;
        card(item.hDC, item.rcItem, color, focused ? text_color : chosen ? accent : solid ? color : line, big ? 16 : 9);
        std::array<wchar_t, 64> label{};
        GetWindowTextW(item.hwndItem, label.data(), static_cast<int>(label.size()));
        const COLORREF ink = solid ? background : (item.itemState & ODS_DISABLED) ? muted : text_color;
        if (big) {
            const std::wstring detail = id == id_video ? tr(L"Bilgisayarındaki bir oyun videosunu seç", L"Choose a game video on your computer") :
                game_.window ? tr(L"Chiaki açık. Başlatmak için tıkla", L"Chiaki is open. Click to start") : tr(L"Önce Chiaki'yi açıp PS5'ine bağlan", L"Open Chiaki and connect to your PS5 first");
            RECT box = item.rcItem;
            box.left += px(24); box.right -= px(16); box.top += px(16); box.bottom = box.top + px(34);
            write(item.hDC, box, label.data(), heading_, ink);
            box.top = box.bottom; box.bottom += px(30);
            write(item.hDC, box, detail, body_, solid ? RGB(32, 66, 54) : muted);
            return;
        }
        const std::wstring value = id == id_caption ? (caption_ ? tr(L"Oyun üstünde altyazı: AÇIK", L"Captions over game: ON") : tr(L"Oyun üstünde altyazı: KAPALI", L"Captions over game: OFF")) :
            id == id_region ? (remember_ ? tr(L"Son seçilen alanı kullan: AÇIK", L"Reuse last area: ON") : tr(L"Son seçilen alanı kullan: KAPALI", L"Reuse last area: OFF")) :
            id == id_record ? (record_ ? tr(L"Replikleri kaydet: AÇIK", L"Save lines: ON") : tr(L"Replikleri kaydet: KAPALI", L"Save lines: OFF")) :
            id == id_profile ? profile_label() + L"  ▾" : label.data();
        write(item.hDC, item.rcItem, value, body_, ink, DT_CENTER);
    }
    void command(int id) {
        if (id == id_game) start_game();
        else if (id == id_video) start_video();
        else if (id == id_save || id == IDOK) save_key();
        else if (id >= id_small && id <= id_large) {
            caption_size_ = id - id_small;
            save_setting(L"caption_size", std::to_wstring(caption_size_));
        }
        else if (id == id_language) switch_language();
        else if (id == id_caption) { caption_ = !caption_; save_setting(L"caption", caption_ ? L"1" : L"0"); }
        else if (id == id_region) { remember_ = !remember_; save_setting(L"remember_region", remember_ ? L"1" : L"0"); }
        else if (id == id_record) { record_ = !record_; save_setting(L"record", record_ ? L"1" : L"0"); }
        else if (profile_.empty() && (id == id_profile || id == id_terms || id == id_history)) add_profile();
        else if (id == id_profile) profile_menu();
        else if (id == id_terms) edit_terms();
        else if (id == id_history) start_job(Job::history);
        else return;
        for (const auto& [name, control] : controls_) if (name != id_key) InvalidateRect(control, nullptr, FALSE);
    }
    LRESULT handle(UINT message, WPARAM w, LPARAM l) {
        switch (message) {
        case WM_CREATE:
            create_controls();
            refresh_game();
            SetTimer(window_, 1, 300, nullptr);
            start_job(Job::status);
            return 0;
        case WM_TIMER:
            if (child_.value) check_child();
            else if (++ticks_ % 4 == 0) refresh_game();
            return 0;
        case helper_done: {
            const std::unique_ptr<HelperResult> result(reinterpret_cast<HelperResult*>(l));
            finish_job(*result);
            return 0;
        }
        case WM_COMMAND: if (HIWORD(w) == BN_CLICKED) command(LOWORD(w)); return 0;
        case WM_DRAWITEM: draw_button(*reinterpret_cast<const DRAWITEMSTRUCT*>(l)); return TRUE;
        case WM_CTLCOLOREDIT:
            SetTextColor(reinterpret_cast<HDC>(w), text_color);
            SetBkColor(reinterpret_cast<HDC>(w), background);
            return reinterpret_cast<LRESULT>(edit_brush_);
        case WM_ERASEBKGND: return TRUE;
        case WM_PAINT: paint(); return 0;
        case WM_DPICHANGED: {
            dpi_ = HIWORD(w);
            const auto& box = *reinterpret_cast<const RECT*>(l);
            SetWindowPos(window_, nullptr, box.left, box.top, box.right - box.left, box.bottom - box.top, SWP_NOZORDER | SWP_NOACTIVATE);
            layout();
            return 0;
        }
        case WM_DESTROY: PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(window_, message, w, l);
    }
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) noexcept {
        if (message == WM_NCCREATE) {
            auto* created = static_cast<Home*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            created->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
        }
        auto* self = reinterpret_cast<Home*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        try { if (self) return self->handle(message, w, l); }
        catch (...) { if (self) { self->message_ = tr(L"Beklenmeyen bir hata oluştu.", L"An unexpected error occurred."); self->problem_ = true; InvalidateRect(window, nullptr, FALSE); } }
        return DefWindowProcW(window, message, w, l);
    }

    fs::path root_, settings_, python_, viewer_, log_;
    HWND window_ = nullptr;
    std::map<int, HWND> controls_;
    HFONT small_ = nullptr, body_ = nullptr, heading_ = nullptr, title_ = nullptr;
    HBRUSH edit_brush_ = nullptr;
    UINT dpi_ = 96;
    std::thread worker_;
    Values provider_;
    GameWindow game_;
    Handle child_;
    std::map<std::wstring, std::wstring> profiles_;
    std::wstring profile_, message_, kind_;
    std::string remaining_;
    Quota quota_ = Quota::checking;
    bool problem_ = false, busy_ = false, engine_ready_ = false, key_ready_ = false, caption_ = true, remember_ = true,
        record_ = true, status_wanted_ = false;
    int caption_size_ = 1;
    unsigned ticks_ = 0;
};
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    const Handle single{CreateMutexW(nullptr, FALSE, L"Local\\CompanionHomeSingle")};
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (const HWND open = FindWindowW(L"CompanionHome", nullptr); open && IsWindowVisible(open)) SetForegroundWindow(open);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Home home;
    if (!home.create(instance)) return 1;
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (IsDialogMessageW(home.window(), &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
