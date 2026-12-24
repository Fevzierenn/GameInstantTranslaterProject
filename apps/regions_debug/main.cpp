#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "companion/region_pipeline.hpp"
#include "companion/translation.hpp"
#include "companion/live_text.hpp"
#include "companion/line_store.hpp"
#include "caption_overlay.hpp"
#include "../ui_language.hpp"
#ifdef COMPANION_REGIONS_REPLAY
#include "replay_source.hpp"
#endif
#include "companion/windows/window_capture_source.hpp"
#ifdef COMPANION_REGIONS_OCR
#include "companion/windows/tesseract_cli_provider.hpp"
#include "companion/windows/local_ocr_provider.hpp"
#endif
#ifdef COMPANION_REGIONS_TRANSLATION
#include "companion/windows/deepl_worker_provider.hpp"
#endif
#include "companion/ocr.hpp"
#include "companion/subtitle_presentation.hpp"
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <roapi.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
LRESULT CALLBACK action_procedure(HWND, UINT, WPARAM, LPARAM) noexcept;
LRESULT CALLBACK text_procedure(HWND, UINT, WPARAM, LPARAM) noexcept;
std::wstring control_text(HWND control);
constexpr int primary_action_id = 1001, confirm_action_id = 1002, automatic_toggle_id = 1003;
constexpr int smaller_text_id = 1004, larger_text_id = 1005, home_id = 1006;
// System-wide shortcuts while a live game session is open: Ctrl+Alt+key.
enum LiveHotkey { hotkey_caption = 1, hotkey_smaller, hotkey_larger, hotkey_reselect };
constexpr std::array caption_sizes{75, 100, 140};
constexpr int min_text_points = 12, max_text_points = 32, text_point_step = 2;
// Region 0 is the single-selection English review area.
constexpr int source_text_id_base = 9001;
using namespace companion;
struct Rect { double x, y, w, h; };
constexpr COLORREF ui_background=RGB(15,20,30), ui_surface=RGB(23,31,45),
    ui_editor=RGB(19,26,38), ui_border=RGB(54,67,86), ui_text=RGB(241,245,249),
    ui_muted=RGB(167,183,202), ui_accent=RGB(126,230,190);
struct ViewerLayout {
    RECT english, turkish, primary, confirm, automatic, smaller_button, larger_button;
    LONG top;
};
ViewerLayout viewer_layout(const RECT& client, bool translated) {
    constexpr LONG margin=24, gap=16;
    const LONG right=client.right-margin;
    const LONG split=translated ? (client.right-gap)/2 : right;
    const LONG top=client.bottom-std::clamp(client.bottom/3,192L,360L)-margin;
    return {
        {margin+12,top+64,split-12,client.bottom-margin-12},
        {split+gap+12,top+64,right-12,client.bottom-margin-12},
        {right-160,87,right,123},
        {split-158,top+10,split-12,top+40},
        {right-354,87,right-170,123},
        {right-111,top+10,right-65,top+40},
        {right-59,top+10,right-12,top+40},
        top
    };
}
void solid(HDC dc, const RECT& rect, COLORREF color) {
    SetDCBrushColor(dc,color);
    FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
void rounded(HDC dc, const RECT& rect, COLORREF fill, COLORREF border, int radius=14) {
    const auto old_brush=SelectObject(dc,GetStockObject(DC_BRUSH));
    const auto old_pen=SelectObject(dc,GetStockObject(DC_PEN));
    SetDCBrushColor(dc,fill);
    SetDCPenColor(dc,border);
    RoundRect(dc,rect.left,rect.top,rect.right,rect.bottom,radius,radius);
    SelectObject(dc,old_pen);
    SelectObject(dc,old_brush);
}
HFONT viewer_font(int height, int weight) {
    return CreateFontW(-height,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
}
struct PaintBuffer {
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ previous=nullptr;
    int width=0, height=0;
    PaintBuffer() = default;
    PaintBuffer(const PaintBuffer&) = delete;
    PaintBuffer& operator=(const PaintBuffer&) = delete;
    ~PaintBuffer() { reset(); }
    void reset() {
        if (previous) SelectObject(dc,previous);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        dc=nullptr; bitmap=nullptr; previous=nullptr;
    }
    HDC for_size(HDC target, int w, int h) {
        if (dc && w==width && h==height) return dc;
        reset();
        if (w<=0 || h<=0) return target;
        dc=CreateCompatibleDC(target);
        bitmap=CreateCompatibleBitmap(target,w,h);
        if (!dc || !bitmap) { reset(); return target; }
        previous=SelectObject(dc,bitmap);
        if (!previous) { reset(); return target; }
        width=w; height=h;
        return dc;
    }
};
enum class Mode { content, regions, running };
struct Thumbnail { std::uint64_t sequence=0; int width=0, height=0; std::vector<std::byte> pixels; };
// Identity bridge for translation submissions: the translation identity copies
// the observing OCR scheduler's scope (session, region generation, OCR epoch,
// observation sequence, region index); source_revision separates consecutive
// confirmations of the same observation. The app advances it per DISTINCT
// normalized text so an earlier confirmation's late reply can never surface
// over a newer confirmation of the same observation.
TranslationIdentity translation_identity(const OcrIdentity& identity, std::uint64_t revision) {
    TranslationIdentity value;
    value.session_id=identity.session_id;
    value.region_generation=identity.generation;
    value.ocr_epoch=identity.ocr_epoch;
    value.sequence_id=identity.sequence_id;
    value.source_revision=revision;
    value.region_index=identity.region_index;
    return value;
}
// App-owner telemetry contains only locally generated identities and numeric
// outcomes. Buffering avoids doing log I/O on the timed UI path.
struct ViewerTiming {
    using Clock = std::chrono::steady_clock;
    struct Event {
        std::string_view name;
        TranslationIdentity identity;
        std::int64_t acquired_us, observed_us;
        int status, detail;
    };
    static constexpr std::size_t event_limit = 16384;
    Clock::time_point origin;
    std::vector<Event> events;
    std::size_t dropped = 0;

    explicit ViewerTiming(Clock::time_point start) : origin(start) { events.reserve(event_limit); }

    void record(std::string_view name, const TranslationIdentity& identity, Clock::time_point acquired,
        Clock::time_point observed, int status, int detail) {
        if (events.size()==event_limit) {
            ++dropped;
            return;
        }
        const auto offset = [&](Clock::time_point point) {
            return std::chrono::duration_cast<std::chrono::microseconds>(point-origin).count();
        };
        events.push_back({name,identity,offset(acquired),offset(observed),status,detail});
    }

    void print(std::ostream& output, std::string_view scope, std::uint64_t discarded) const {
        output << "viewer_timing_v1_scope=" << scope << '\n';
        output << "viewer_timing_v1,event,session,generation,ocr_epoch,sequence,revision,region,acquired_us,observed_us,status,detail\n";
        for (const auto& event : events) {
            const auto& id = event.identity;
            output << "viewer_timing_v1," << event.name << ',' << id.session_id << ',' << id.region_generation << ','
                << id.ocr_epoch << ',' << id.sequence_id << ',' << id.source_revision << ',' << id.region_index
                << ',' << event.acquired_us << ',' << event.observed_us << ',' << event.status << ',' << event.detail << '\n';
        }
        output << "viewer_timing_v1_dropped=" << dropped << '\n';
        output << "viewer_timing_v1_discarded_completions=" << discarded << '\n';
    }
};
// Mirrors the translation scheduler's source normalization (fold CRLF to LF,
// trim ASCII space, reject controls other than newline/tab plus DEL) so the
// app's revision and bound-source comparisons agree with what submit() admits.
// Review text is already valid UTF-8 through narrow_text(); the scheduler
// remains the authority and still rejects anything this helper rejects.
bool normalize_source_text(std::string& text) {
    for(std::size_t i=0;i<text.size();) {
        if(text[i]=='\r') {
            text[i]='\n';
            if(i+1<text.size() && text[i+1]=='\n') text.erase(i+1,1);
        }
        ++i;
    }
    const auto space=[](unsigned char c) {
        return c==' ' || c=='\t' || c=='\n' || c=='\r' || c=='\f' || c=='\v';
    };
    std::size_t begin=0, end=text.size();
    while(begin<end && space(static_cast<unsigned char>(text[begin]))) ++begin;
    while(end>begin && space(static_cast<unsigned char>(text[end-1]))) --end;
    text.erase(end);
    text.erase(0,begin);
    for(const char c:text) {
        const auto value=static_cast<unsigned char>(c);
        if((value<0x20 && value!='\n' && value!='\t') || value==0x7f) return false;
    }
    return true;
}
// All source, pipeline, frame and window operations belong to the message-loop thread.
struct App {
    HWND window=nullptr, primary_action=nullptr;
    std::array<HWND,3> source_text{};
    std::unique_ptr<OcrScheduler> ocr;
    std::unique_ptr<SubtitlePresentation> subtitle_presentation;
    std::function<std::chrono::steady_clock::time_point()> presentation_now=[] { return std::chrono::steady_clock::now(); };
    // Translation wiring. Every control below belongs to the message-loop owner
    // thread exactly like the OCR controls; the scheduler's single worker owns
    // the provider and all blocking work, and poll() is the only completion
    // path. The Turkish display refreshes from translation->region_state()
    // after every admission and every completion, including cache refreshes.
    std::unique_ptr<TranslationScheduler> translation;
    std::unique_ptr<ViewerTiming> viewer_timing;
    // Live mode: frequent reads, hands-free translation and a game caption.
    std::unique_ptr<LiveTextGate> live_gate;
    std::unique_ptr<CaptionOverlay> caption;
    HWND caption_target=nullptr;
    bool caption_hidden=false;
    // Local record of read and shown lines; one open entry until its outcome.
    std::unique_ptr<LineHistory> history;
    struct LiveLine { std::string source; std::chrono::steady_clock::time_point first_seen; };
    std::optional<LiveLine> live_line;
    std::chrono::steady_clock::time_point live_submitted_at{};
    std::chrono::milliseconds subtitle_interval{250};
    HWND turkish_text=nullptr, confirm_action=nullptr, automatic_toggle=nullptr;
    HWND smaller_text=nullptr, larger_text=nullptr, home_action=nullptr;
    bool from_home=false; // Started by the home screen, which reopens on close.
    HFONT ui_label=nullptr, ui_heading=nullptr, ui_title=nullptr;
    HBRUSH ui_edit_brush=nullptr;
    PaintBuffer paint_buffer;
    std::array<std::wstring,2> panel_status;
    int presented_readiness=-1;
    // The two child editors borrow this font until they are destroyed or rebound.
    HFONT translation_font=nullptr;
    int translation_text_points=16;
    WNDPROC original_confirm_procedure=nullptr;
    bool translation_automatic=false;     // Explicit user opt-in for hands-free admission.
    bool translation_context_on=true;    // Launch-bound, display-only; the provider fingerprint binds one mode per launch.
    bool translation_simulated=false;    // Banner/evidence labeling for the scripted fake provider.
    bool translation_review_dirty=false;  // The user typed into the English review area.
    bool publishing_source_text=false;   // Guards EN_CHANGE bookkeeping during programmatic publish.
    std::uint64_t translation_published_sequence=0;
    // App-side confirmation ledger, owner thread only. Consecutive
    // confirmations on ONE OCR observation advance the source revision per
    // DISTINCT normalized text; re-confirming the same normalized text keeps
    // the revision so the scheduler's equivalence path serves it without a
    // new provider request. Returning to the raw observation text after
    // corrections is a new distinct revision, never a reuse or reset. The
    // ledger is scoped to the observing identity and restarts on every new
    // observation, reselection or source change.
    bool translation_revision_started=false;
    TranslationIdentity translation_revision_observation{};
    std::uint64_t translation_revision=0;
    std::string translation_last_confirmed;
    // Normalized OCR text that led to the current translation. Keep it
    // separate from the editable source used for the confirmed request.
    std::string translation_bound_ocr_text;
    std::function<std::chrono::steady_clock::time_point()> translation_now=[] { return std::chrono::steady_clock::now(); };
    bool submit_translation(const TranslationObservation& value) {
        const bool accepted = translation->submit(value);
        if (viewer_timing) viewer_timing->record("translation_submit",value.identity,value.acquired_at,
            translation_now(),accepted,static_cast<int>(value.admission));
        return accepted;
    }
    // Mirrored scheduler admission policy so ineligible automatic sources clear
    // the old Turkish instead of leaving a stale translation on screen.
    std::chrono::milliseconds translation_max_admission_age{3500};
    std::size_t translation_min_source_bytes=12, translation_max_source_bytes=8192;
    bool closing=false, subtitle_mode=false, single_selection=true, local_engine=false;
    std::chrono::milliseconds ocr_display_ttl{1500};
    std::shared_ptr<std::atomic<int>> local_readiness=std::make_shared<std::atomic<int>>(0);
    OcrPreparationProfile preparation_profile=OcrPreparationProfile::baseline;
    bool subtitle_sampled=false;
    std::uint64_t subtitle_sequence=0, subtitle_seen_sequence=0;
    std::chrono::steady_clock::time_point subtitle_sample_time{};
    WNDPROC original_action_procedure=nullptr;
    std::unique_ptr<companion::windows::WindowCaptureSource> source;
#ifdef COMPANION_REGIONS_REPLAY
    std::unique_ptr<ReplaySource> replay;
#endif
    bool replay_mode=false, replay_ended=false;
    RegionPipeline pipeline;
    FramePtr preview, frozen;
    RegionConfiguration config{};
    Mode mode=Mode::content;
    bool demo=false, dragging=false;
    const wchar_t* fatal_error = nullptr;
    POINT start{}, finish{};
    std::uint64_t sequence=0, observations=0, events=0;
    double processing_us=0;
    std::wstring message=tr(L"\u0130lk g\u00f6r\u00fcnt\u00fc bekleniyor",L"Waiting for the first image");
    bool selection_preview=false, diagnostic_started=false;
    Mode diagnostic_mode=Mode::content;
    std::size_t diagnostic_regions=0;
    std::uint64_t run_events=0;
    std::vector<Thumbnail> thumbnails{3}, live_thumbnails{3};
    std::uint64_t live_sequence=0;
    bool live_sampled=false, live_diagnostic_started=false;
    std::chrono::steady_clock::time_point live_sample_time{}, live_diagnostic_time{};
    std::uint64_t observed_session=0;
    std::size_t observed_width=0, observed_height=0;
    ~App() {
        // Exceptional teardown also preserves message processing until the workers
        // have released their providers. Normal close finishes this before destruction.
        if (ocr || translation) {
            closing=true;
            if(window) KillTimer(window,1);
            if(ocr) ocr->request_shutdown();
            if(translation) translation->request_shutdown();
            while ((ocr && !ocr->shutdown_complete()) || (translation && !translation->shutdown_complete())) {
                MSG msg{};
                while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                    if (msg.message!=WM_QUIT) { TranslateMessage(&msg); DispatchMessageW(&msg); }
                }
                MsgWaitForMultipleObjects(0,nullptr,FALSE,10,QS_ALLINPUT);
            }
        }
        if (source) source->stop();
        if (window && IsWindow(window)) DestroyWindow(window);
    }
    const FramePtr& displayed() const { return frozen ? frozen : preview; }
    bool translation_panels_visible() const {
        return translation && single_selection && mode==Mode::running && !closing && !fatal_error;
    }
    Rect viewport() const {
        RECT client{}; GetClientRect(window,&client);
        const auto& frame=displayed(); if(!frame) return {0,0,0,0};
        const double top=single_selection?149.0:208.0;
        const double bottom=single_selection?viewer_layout(client,translation!=nullptr).top-22:client.bottom-297;
        const LONG margin=single_selection?36:12;
        const double w=std::max(1L,client.right-2*margin), h=std::max(1.0,bottom-top);
        const auto& m=frame->metadata();
        const double scale=std::min(w/static_cast<double>(m.width),h/static_cast<double>(m.height));
        return {margin+(w-m.width*scale)/2,top+(h-m.height*scale)/2,m.width*scale,m.height*scale};
    }
    void invalidate_preview() {
        RECT client{};
        GetClientRect(window,&client);
        const RECT bounds{24,137,client.right-24,viewer_layout(client,translation!=nullptr).top-10};
        InvalidateRect(window,&bounds,FALSE);
    }
    Rect content_display() const {
        const auto v = viewport();
        if (!displayed() || config.content.width <= 0) return {0, 0, 0, 0};
        Regions geometry;
        geometry.set(std::span<const NormalizedRegion>(&config.content, 1));
        const auto& m = displayed()->metadata();
        const auto bounds = geometry.map(m.width, m.height).front();
        return {v.x + bounds.x * v.w / m.width, v.y + bounds.y * v.h / m.height,
            bounds.width * v.w / m.width, bounds.height * v.h / m.height};
    }
    Rect selectable() const {
        return mode == Mode::content ? viewport() : content_display();
    }
    static bool inside(POINT p,Rect r) { return p.x>=r.x && p.y>=r.y && p.x<=r.x+r.w && p.y<=r.y+r.h; }
    void begin_drag(POINT p) {
        if(closing || mode==Mode::running || !displayed() || !inside(p,selectable())) return;
        if(single_selection) frozen=preview;
        dragging=true; start=finish=p; SetCapture(window);
    }
    void move_drag(POINT p) { if(dragging) { finish=p; InvalidateRect(window,nullptr,FALSE); } }
    void end_drag(POINT p) {
        if(!dragging) return;
        dragging=false; ReleaseCapture(); finish=p;
        const auto r=selectable();
        // Reject outside endpoints consistently; never extrapolate into chrome or bars.
        if(!inside(p,r)) { if(single_selection) frozen.reset(); message=tr(L"Se\u00e7im kabul edilmedi: oyun alan\u0131n\u0131n i\u00e7inde b\u0131rak\u0131n",L"Selection rejected: release the mouse inside the game area"); return; }
        const double x=std::min(start.x,p.x), y=std::min(start.y,p.y);
        const double w=std::abs(start.x-p.x), h=std::abs(start.y-p.y);
        if(w<2 || h<2) { if(single_selection) frozen.reset(); message=tr(L"Se\u00e7im \u00e7ok k\u00fc\u00e7\u00fck; daha b\u00fcy\u00fck bir dikd\u00f6rtgen \u00e7izin",L"Selection is too small; draw a larger rectangle"); return; }
        NormalizedRegion n{(x-r.x)/r.w,(y-r.y)/r.h,w/r.w,h/r.h};
        if(mode==Mode::content) { config.content=n; message=tr(L"Oyun alan\u0131 se\u00e7ildi. Devam etmek i\u00e7in a\u015fa\u011f\u0131daki d\u00fc\u011fmeye t\u0131klay\u0131n",L"Game area selected. Click the button below to continue"); }
        else if(single_selection) { config.regions.assign(1,n); message=tr(L"Alan se\u00e7ildi. OCR ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n",L"Area selected. Click Start reading"); }
        else if(config.regions.size()<3) { config.regions.push_back(n); message=tr(L"Altyaz\u0131 b\u00f6lgesi se\u00e7ildi. Ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n veya ba\u015fka b\u00f6lge se\u00e7in",L"Subtitle area selected. Click Start or select another area"); }
        else message=tr(L"En fazla 3 b\u00f6lge se\u00e7ilebilir. Backspace son b\u00f6lgeyi siler",L"You can select up to 3 areas. Backspace removes the last one");
        refresh_selection_preview();
        if(single_selection) frozen.reset();
        sync_action();
        InvalidateRect(window,nullptr,FALSE);
    }
    void clear_outputs() {
        if (ocr) ocr->reset();
        // Trusted clear of the displayed Turkish (cancel bounded pending work,
        // never redisplay the retained result); confirmed history survives the
        // scene and is only reset by reselection/session configure.
        finish_live_line();
        if (translation) translation->clear_region();
        if (live_gate) live_gate->reset();
        if (caption) caption->hide();
        if (subtitle_presentation) subtitle_presentation->reset();
        subtitle_sampled=false; subtitle_sequence=0; subtitle_seen_sequence=0; subtitle_sample_time={};
        publishing_source_text=true;
        for (auto control:source_text) if (control) SetWindowTextW(control,L"");
        if (turkish_text) SetWindowTextW(turkish_text,L"");
        publishing_source_text=false;
        translation_review_dirty=false; translation_published_sequence=0;
        translation_revision_started=false; translation_last_confirmed.clear();
        translation_bound_ocr_text.clear();
        for(auto& t:thumbnails) t={};
        for(auto& t:live_thumbnails) t={};
        selection_preview=false; live_sampled=false; live_sequence=0;
        live_diagnostic_started=false; live_sample_time={}; live_diagnostic_time={};
    }
    bool action_ready() const {
        return !closing && !fatal_error && !replay_ended && (!local_engine || local_readiness->load()==1) && displayed() && ((mode==Mode::content && config.content.width>0 && config.content.height>0)
            || (mode==Mode::regions && !config.regions.empty()));
    }
    bool primary_enabled() const {
        return single_selection && mode==Mode::running
            ? displayed() && !closing && !fatal_error && !replay_ended
            : action_ready();
    }
    static void enable_control(HWND control, bool enabled) {
        if ((IsWindowEnabled(control)!=FALSE)!=enabled) EnableWindow(control,enabled);
    }
    static void position_control(HWND parent, HWND control, RECT bounds, bool visible) {
        if (!control) return;
        const bool shown=(GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0;
        if (!visible) {
            if (shown) ShowWindow(control,SW_HIDE);
            return;
        }
        RECT current{};
        GetWindowRect(control,&current);
        MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&current),2);
        if (!EqualRect(&current,&bounds)) {
            SetWindowPos(control,nullptr,bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,
                SWP_NOACTIVATE|SWP_NOZORDER);
        }
        if (!shown) ShowWindow(control,SW_SHOWNA);
    }
    void sync_action() {
        if (!diagnostic_started || mode!=diagnostic_mode || config.regions.size()!=diagnostic_regions) {
            std::cout << "phase=" << (mode==Mode::content?"content":mode==Mode::regions?"regions":"running")
                << " selected_regions=" << config.regions.size() << std::endl;
            diagnostic_started=true; diagnostic_mode=mode; diagnostic_regions=config.regions.size();
            InvalidateRect(window,nullptr,FALSE);
        }
        if (!primary_action) return;
        if (local_engine && presented_readiness!=local_readiness->load()) {
            presented_readiness=local_readiness->load();
            InvalidateRect(window,nullptr,FALSE);
        }
        const auto primary_label=single_selection ? (mode==Mode::running?tr(L"Alan\u0131 de\u011fi\u015ftir",L"Change area"):tr(L"Okumay\u0131 ba\u015flat",L"Start reading")) :
            mode==Mode::content ? tr(L"Oyun alan\u0131n\u0131 onayla >",L"Confirm game area >") : mode==Mode::regions ?
            tr(L"Se\u00e7ilen b\u00f6lgelerle ba\u015flat >",L"Start with selected areas >") : tr(L"\u0130zleme \u00e7al\u0131\u015f\u0131yor",L"Watching");
        if (control_text(primary_action)!=primary_label) SetWindowTextW(primary_action,primary_label);
        enable_control(primary_action,primary_enabled());
        if (confirm_action) enable_control(confirm_action,translation_confirm_ready());
        if (automatic_toggle) {
            const auto auto_label=translation_automatic?tr(L"Otomatik \u00e7eviri: A\u00c7IK",L"Auto-translate: ON"):tr(L"Otomatik \u00e7eviri: KAPALI",L"Auto-translate: OFF");
            if (control_text(automatic_toggle)!=auto_label) SetWindowTextW(automatic_toggle,auto_label);
        }
        layout_text();
        sync_panel_status();
    }
    void primary() {
        if (!primary_enabled()) return;
        key(single_selection && mode==Mode::running ? 'R' : VK_RETURN);
        SetFocus(window);
    }
    // Sample directly from source rows; preview memory never scales with full ROI area.
    static Thumbnail thumbnail(const Frame& frame, PixelRegion bounds) {
        Thumbnail t;
        const auto& m=frame.metadata();
        if (!bounds.width || !bounds.height || bounds.x>m.width || bounds.y>m.height ||
            bounds.width>m.width-bounds.x || bounds.height>m.height-bounds.y)
            throw std::invalid_argument("Invalid preview bounds");
        t.sequence=m.sequence_id;
        const double scale=std::min(1.0,std::min(140.0/bounds.width,110.0/bounds.height));
        t.width=std::max(1,static_cast<int>(bounds.width*scale));
        t.height=std::max(1,static_cast<int>(bounds.height*scale));
        t.pixels.resize(static_cast<std::size_t>(t.width*t.height*4));
        for(int y=0;y<t.height;++y) for(int x=0;x<t.width;++x) {
            const auto sy=bounds.y+static_cast<std::size_t>(y)*bounds.height/t.height;
            const auto sx=bounds.x+static_cast<std::size_t>(x)*bounds.width/t.width;
            std::copy_n(frame.pixels().data()+sy*m.stride+sx*4,4,t.pixels.data()+(y*t.width+x)*4);
        }
        return t;
    }
    std::vector<PixelRegion> calibrated_bounds(const Frame& frame) const {
        const auto& m=frame.metadata();
        Regions content;
        content.set(std::span<const NormalizedRegion>(&config.content,1));
        const auto area=content.map(m.width,m.height).front();
        Regions regions;
        regions.set(config.regions);
        auto bounds=regions.map(area.width,area.height);
        for(std::size_t i=0;i<bounds.size();++i) {
            bounds[i].x+=area.x; bounds[i].y+=area.y;
        }
        return bounds;
    }
    void sample_regions(const Frame& frame) {
        const auto bounds=calibrated_bounds(frame);
        for(std::size_t i=0;i<bounds.size();++i) live_thumbnails[i]=thumbnail(frame,bounds[i]);
    }
    void sample_subtitle(const Frame& frame) {
        const auto& m=frame.metadata();
        if(!ocr || !subtitle_mode || config.regions.empty() || m.sequence_id<=subtitle_seen_sequence) return;
        subtitle_seen_sequence=m.sequence_id;
        if(subtitle_sampled && m.acquired_at-subtitle_sample_time<subtitle_interval) return;
        std::vector<RegionUpdate> batch;
        const auto bounds=calibrated_bounds(frame);
        for(std::size_t i=0;i<bounds.size();++i)
            batch.push_back({i,pipeline.generation(),bounds[i],crop_frame(frame,bounds[i])});
        // The scheduler consumes every crop; no FramePtr alias survives this call.
        ocr->submit(std::move(batch));
        // Submission failures have no completion. Forward only an explicitly
        // observed failure for this exact submitted identity, never an old view.
        for(std::size_t i=0;i<bounds.size();++i) {
            const auto state=ocr->region_state(i);
            if(subtitle_presentation && state.phase==OcrPhase::terminal && state.status &&
                *state.status!=OcrStatus::success && state.identity.sequence_id==m.sequence_id)
                subtitle_presentation->consume({state.identity,*state.status,{},m.acquired_at,{}});
        }
        subtitle_sampled=true; subtitle_sequence=m.sequence_id; subtitle_sample_time=m.acquired_at;
    }
    void configure_ocr() {
        if(!ocr) return;
        ocr->configure(config.session_id,pipeline.generation(),config.regions.size());
        if (translation) {
            // Same session/region-generation binding as the OCR scheduler. Every
            // (re)selection resets confirmed history, retained results, pending
            // work and the display; nothing crosses a selection boundary.
            translation->configure(config.session_id,pipeline.generation());
            if (live_gate) live_gate->reset();
            translation_review_dirty=false;
            translation_revision_started=false; translation_last_confirmed.clear();
            translation_bound_ocr_text.clear();
            // The English area becomes the review/correction editor; the
            // scheduler normalizes whatever the confirm action submits.
            for (auto control:source_text) if (control) SendMessageW(control,EM_SETREADONLY,FALSE,0);
        }
        subtitle_presentation.reset();
        if(subtitle_mode && !config.regions.empty()) {
            SubtitlePresentationOptions options;
            options.now=presentation_now;
            options.display_ttl=ocr_display_ttl;
            subtitle_presentation=std::make_unique<SubtitlePresentation>(options);
            const auto identity=ocr->region_state(0).identity;
            subtitle_presentation->configure(identity.session_id,identity.generation,identity.ocr_epoch,config.regions.size());
        }
    }
    void refresh_selection_preview() {
        clear_outputs();
        if (!frozen || config.regions.empty()) return;
        sample_regions(*frozen);
        selection_preview=true;
    }
    void refresh_live_preview(const Frame& frame) {
        const auto& m=frame.metadata();
        if (config.regions.empty() || (live_sampled && (m.sequence_id<=live_sequence ||
            m.acquired_at-live_sample_time<std::chrono::milliseconds(100)))) return;
        sample_regions(frame);
        selection_preview=false; live_sampled=true;
        live_sequence=m.sequence_id; live_sample_time=m.acquired_at;
        const auto now=std::chrono::steady_clock::now();
        if (!live_diagnostic_started || now-live_diagnostic_time>=std::chrono::seconds(5)) {
            std::cout << (live_diagnostic_started?"live_preview_progress":"first_live_preview")
                << " sequence=" << live_sequence << " selected_regions=" << config.regions.size()
                << " stable_events=" << events << std::endl;
            live_diagnostic_started=true; live_diagnostic_time=now;
        }
    }
    void edit(bool content) {
        if(!preview) return;
#ifdef COMPANION_REGIONS_REPLAY
        if (replay && !replay_ended) replay->pause(true);
#endif
        pipeline.reset(); clear_outputs(); frozen=preview; dragging=false; ReleaseCapture();
        mode=single_selection?Mode::regions:(content?Mode::content:Mode::regions);
        if(single_selection) { config.content={0,0,1,1}; frozen.reset(); }
        else if(content) config.content={0,0,0,0};
        config.regions.clear(); message=content?tr(L"Fareyle oyun g\u00f6r\u00fcnt\u00fcs\u00fcn\u00fc \u00e7evreleyen bir dikd\u00f6rtgen \u00e7izin",L"Draw a rectangle around the game image with the mouse"):tr(L"Fareyle altyaz\u0131n\u0131n bulundu\u011fu alan\u0131 se\u00e7in (en fazla 3 b\u00f6lge)",L"Select the subtitle area with the mouse (up to 3 areas)");
        if(single_selection) message=tr(L"Okunacak alan\u0131 oyun g\u00f6r\u00fcnt\u00fcs\u00fc \u00fczerinde \u00e7izin",L"Draw the area to read on the game image");
        sync_action();
    }
    void key(WPARAM key) {
        if(key==VK_ESCAPE) { SendMessageW(window,WM_CLOSE,0,0); return; }
        if(closing || fatal_error) return;
        if(key=='C') edit(true);
        if(key=='R' && config.content.width>0) edit(false);
        if(key=='S' && translation && mode==Mode::running) {
            // Scene boundary: confirmed history is discarded and pending/retained
            // results are invalidated so no old-scene context or completion
            // survives into the new scene. The display is empty, so nothing
            // stays bound to a source either.
            finish_live_line();
            translation->advance_scene();
            if (live_gate) live_gate->reset();
            translation_bound_ocr_text.clear();
            sync_translation_text();
            message=tr(L"Sahne s\u0131n\u0131r\u0131 i\u015flendi: onayl\u0131 ge\u00e7mi\u015f ve bekleyen \u00e7eviri temizlendi",L"Scene boundary set: confirmed history and pending translation cleared");
        }
        if(key==VK_BACK && mode==Mode::regions && !config.regions.empty()) { config.regions.pop_back(); refresh_selection_preview(); message=tr(L"Son b\u00f6lge silindi; yeni bir b\u00f6lge se\u00e7ebilirsiniz",L"Last area removed; you can select a new one"); }
        if(single_selection && key==VK_RETURN && !action_ready()) return;
        if(key==VK_RETURN && displayed()) {
            if(mode==Mode::content && config.content.width>0) { mode=Mode::regions; message=tr(L"Fareyle altyaz\u0131n\u0131n bulundu\u011fu alan\u0131 se\u00e7in; ard\u0131ndan Ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n",L"Select the subtitle area with the mouse, then click Start"); }
            else if(mode==Mode::regions && config.regions.empty()) {
                message=tr(L"\u00d6nce altyaz\u0131n\u0131n bulundu\u011fu alan\u0131 se\u00e7in",L"Select the subtitle area first");
            }
            else if(mode==Mode::regions) {
                const auto& m=displayed()->metadata(); config.session_id=m.session_id; config.frame_width=m.width; config.frame_height=m.height;
                if (single_selection && !config.regions.empty()) {
                    const auto& r=config.regions.front();
                    std::cout << "region=" << std::lround(r.x*1920) << ',' << std::lround(r.y*1080) << ','
                        << std::lround(r.width*1920) << ',' << std::lround(r.height*1080) << std::endl;
                }
                pipeline.configure(config); run_events=0; frozen.reset(); mode=Mode::running;
                configure_ocr();
#ifdef COMPANION_REGIONS_REPLAY
                if (replay) {
                    (void)replay->take_latest();
                    replay->start();
                }
#endif
                message=tr(L"\u0130zleme ba\u015flad\u0131. \u0130lk okuma bekleniyor.",L"Watching started. Waiting for the first reading.");
            }
        }
        sync_action();
        InvalidateRect(window,nullptr,FALSE);
    }
    FramePtr demo_frame(std::size_t width=960,std::size_t height=600,std::uint64_t session=1,bool cycle_lines=true) {
        std::vector<std::byte> pixels(width*height*4);
        for(std::size_t y=0;y<height;++y) for(std::size_t x=0;x<width;++x) {
            unsigned b=12,g=12,r=12;
            if(y<32) { b=80;g=55;r=40; }
            if(x>=40 && x<width-40 && y>=70 && y<height-70) { b=65;g=45;r=26; }
            const auto i=(y*width+x)*4; pixels[i]=std::byte(b);pixels[i+1]=std::byte(g);pixels[i+2]=std::byte(r);pixels[i+3]=std::byte{255};
        }
        // Render only generated pixels in an owned offscreen DIB. No screen DC
        // or capture is involved; these are readable English demo subtitles.
        HDC dc=CreateCompatibleDC(nullptr);
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=static_cast<LONG>(width); info.bmiHeader.biHeight=-static_cast<LONG>(height);
        info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
        void* data=nullptr;
        HBITMAP bitmap=dc?CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0):nullptr;
        HFONT font=CreateFontW(-36,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,ANSI_CHARSET,OUT_TT_PRECIS,
            CLIP_DEFAULT_PRECIS,NONANTIALIASED_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Arial");
        if (!dc || !bitmap || !font || !data) {
            if(font) DeleteObject(font);
            if(bitmap) DeleteObject(bitmap);
            if(dc) DeleteDC(dc);
            throw std::runtime_error("Generated demo surface failed");
        }
        const auto old_bitmap=SelectObject(dc,bitmap), old_font=SelectObject(dc,font);
        std::copy(pixels.begin(),pixels.end(),static_cast<std::byte*>(data));
        RECT subtitle{80,static_cast<LONG>(height)-180,static_cast<LONG>(width)-80,static_cast<LONG>(height)-80};
        FillRect(dc,&subtitle,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        SetBkColor(dc,RGB(255,255,255)); SetTextColor(dc,RGB(0,0,0));
        const wchar_t* line=cycle_lines && (sequence/150)%2?L"The gate is open.":L"Welcome to the adventure.";
        TextOutW(dc,100,static_cast<int>(height)-165,line,lstrlenW(line));
        constexpr std::wstring_view second_line=L"Find the hidden key.";
        TextOutW(dc,100,static_cast<int>(height)-122,second_line.data(),static_cast<int>(second_line.size()));
        GdiFlush(); std::copy_n(static_cast<std::byte*>(data),pixels.size(),pixels.data());
        SelectObject(dc,old_font); SelectObject(dc,old_bitmap); DeleteObject(font); DeleteObject(bitmap); DeleteDC(dc);
        FrameMetadata m{session,++sequence,std::chrono::steady_clock::now(),width,height,width*4,PixelFormat::bgra8,ColorSpace::srgb_sdr,std::nullopt};
        return Frame::copy(m,pixels);
    }
    void accept(FramePtr frame) {
        const auto& m=frame->metadata(); ++observations;
        if (observations==1) std::cout << "first_frame_observed" << std::endl;
        const bool changed=observed_session && (observed_session!=m.session_id || observed_width!=m.width || observed_height!=m.height);
        observed_session=m.session_id; observed_width=m.width; observed_height=m.height;
        if(changed) { pipeline.reset(); frozen.reset(); config={}; clear_outputs(); mode=single_selection?Mode::regions:Mode::content; if(single_selection) config.content={0,0,1,1}; dragging=false; ReleaseCapture(); message=tr(L"Kaynak boyutu veya oturumu de\u011fi\u015fti; oyun alan\u0131n\u0131 yeniden se\u00e7in",L"The source size or session changed; select the game area again"); }
        // While editing, retain one immutable frozen frame and promptly discard incoming frames.
        if(frozen && !single_selection) return;
        preview=std::move(frame);
        if(single_selection && mode!=Mode::running) {
            const bool layout_changed=changed || observations==1 || mode!=Mode::regions;
            config.content={0,0,1,1}; mode=Mode::regions;
            if(config.regions.empty()) message=tr(L"Okunacak alan\u0131 g\u00f6r\u00fcnt\u00fc \u00fczerinde \u00e7izin",L"Draw the area to read on the image");
            if (layout_changed) sync_action();
            return;
        }
        if(mode!=Mode::running) { frozen=preview; message=changed?tr(L"Kaynak de\u011fi\u015fti; oyun alan\u0131n\u0131 yeniden \u00e7izin",L"The source changed; draw the game area again"):tr(L"Fareyle oyun g\u00f6r\u00fcnt\u00fcs\u00fcn\u00fc \u00e7evreleyen bir dikd\u00f6rtgen \u00e7izin",L"Draw a rectangle around the game image with the mouse"); sync_action(); return; }
        const auto before=std::chrono::steady_clock::now();
        // The batch dies before the next process call. Only bounded display thumbnails persist.
        auto updates=pipeline.process(*preview);
        processing_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count();
        for(const auto& u:updates) {
            ++events; ++run_events;
            auto& output=thumbnails.at(u.region_index);
            const auto& cm=u.crop->metadata();
            output=thumbnail(*u.crop,{0,0,cm.width,cm.height});
            message=tr(L"Kararl\u0131 g\u00f6r\u00fcnt\u00fc de\u011fi\u015fimi alg\u0131land\u0131: b\u00f6lge ",L"Stable image change detected: area ")+std::to_wstring(u.region_index+1);
        }
        refresh_live_preview(*preview);
        if (!updates.empty()) std::cout << "new_stable_events=" << updates.size() << " stable_events=" << events << std::endl;
        // submit consumes every pipeline crop synchronously. Previews above own
        // only copied thumbnails; no emitted crop survives the next process call.
        if (ocr && !subtitle_mode) ocr->submit(std::move(updates));
        else { updates.clear(); sample_subtitle(*preview); }
        sync_ocr_text();
    }
    void tick() {
        if (closing || fatal_error) return;
        bool preview_updated=false;
        if(demo) { accept(demo_frame(960,600,1,false)); preview_updated=true; }
#ifdef COMPANION_REGIONS_REPLAY
        else if (replay) {
            replay->sync_transport();
            if (!displayed() || mode==Mode::running) {
                if (auto frame=replay->take_latest()) {
                    if (!displayed()) replay->hold_preview();
                    accept(std::move(frame));
                    preview_updated=true;
                }
            }
            if (!replay_ended && replay->finished()) {
                replay_ended=true;
                sync_action();
                InvalidateRect(window,nullptr,FALSE);
                std::cout << "replay_ended observations=" << observations << std::endl;
            }
        }
#endif
        else if(source) {
            if(auto frame=source->take_latest()) { accept(std::move(frame)); preview_updated=true; }
            if(source->state()!=SourceState::running) { pipeline.reset(); clear_outputs(); frozen.reset(); preview.reset(); config={}; mode=Mode::content; const auto error = source->error_info(); message=tr(L"G\u00f6r\u00fcnt\u00fc alma durdu: kategori=",L"Capture stopped: category=")+std::to_wstring(static_cast<int>(error.category))+tr(L" kod=",L" code=")+std::to_wstring(error.native_code)+tr(L" a\u015fama=",L" stage=")+std::to_wstring(error.native_stage); sync_action(); KillTimer(window,1); }
        }
        if (local_engine && presented_readiness!=local_readiness->load()) sync_action();
        if (!single_selection) InvalidateRect(window,nullptr,FALSE);
        else if (preview_updated) invalidate_preview();
    }
    static std::wstring wide_text(const std::string& text) {
        if(text.empty()) return {};
        const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);
        if(!size) throw std::runtime_error("Invalid OCR UTF-8");
        std::wstring value(static_cast<std::size_t>(size),L'\0');
        if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),value.data(),size))
            throw std::runtime_error("Invalid OCR UTF-8");
        std::wstring lines; lines.reserve(value.size());
        for(auto ch:value) { if(ch==L'\n') lines+=L'\r'; lines+=ch; }
        return lines;
    }
    void sync_ocr_text() {
        for(std::size_t i=0;i<source_text.size();++i) {
            if(!source_text[i]) continue;
            std::wstring value;
            std::uint64_t sequence=0;
            if(ocr && i<config.regions.size() && mode==Mode::running && !closing && !fatal_error) {
                if(subtitle_mode && subtitle_presentation) {
                    const auto presented=subtitle_presentation->region_state(i);
                    value=wide_text(presented.text_utf8);
                    if(presented.displayed_identity) sequence=presented.displayed_identity->sequence_id;
                }
                else {
                    const auto state=ocr->region_state(i);
                    if(state.phase==OcrPhase::terminal && state.status==OcrStatus::success) {
                        value=wide_text(state.text_utf8);
                        sequence=state.identity.sequence_id;
                    }
                }
            }
            // Preserve an in-progress review/correction of the same observation;
            // the confirm action consumes the edited text, and the display only
            // reverts to the raw observation when the observation changes.
            if(translation && i==0 && translation_review_dirty && sequence && sequence==translation_published_sequence)
                continue;
            // Avoid resetting the user's selection/scroll on every timer tick.
            const int length=GetWindowTextLengthW(source_text[i]);
            std::wstring current(static_cast<std::size_t>(length)+1,L'\0');
            GetWindowTextW(source_text[i],current.data(),length+1); current.resize(static_cast<std::size_t>(length));
            if(current!=value) {
                publishing_source_text=true;
                SetWindowTextW(source_text[i],value.c_str());
                publishing_source_text=false;
            }
            if(translation && i==0) {
                if(sequence!=translation_published_sequence) translation_review_dirty=false;
                translation_published_sequence=sequence;
            }
        }
    }
    std::wstring ocr_status(std::size_t i) const {
        if(!ocr) return tr(L"OCR kapal\u0131",L"OCR off");
        if(closing) return tr(L"OCR kapat\u0131l\u0131yor",L"OCR is closing");
        if(fatal_error) return tr(L"OCR durduruldu",L"OCR stopped");
        if(mode!=Mode::running || i>=config.regions.size()) return tr(L"B\u00f6lge se\u00e7ilmedi",L"No area selected");
        const auto state=ocr->region_state(i);
        if(subtitle_mode && state.status==OcrStatus::success) {
            auto value=state.text_utf8.empty()?tr(L"Son OCR bo\u015f",L"Last OCR empty"):tr(L"Son OCR",L"Last OCR");
            return std::wstring(value)+L" #"+std::to_wstring(state.identity.sequence_id)+L" / "+std::to_wstring(state.sample_age.count())+L" ms"+(state.work_pending?tr(L"; yeni OCR",L"; new OCR"):L"");
        }
        if(state.phase==OcrPhase::waiting && subtitle_mode) return tr(L"Deneysel: b\u00f6lge aday\u0131 bekleniyor",L"Experimental: waiting for a candidate area");
        if(state.phase==OcrPhase::waiting) return tr(L"Kararl\u0131 g\u00f6r\u00fcnt\u00fc bekleniyor",L"Waiting for a stable image");
        if(state.phase==OcrPhase::pending) return tr(L"OCR i\u015fleniyor",L"OCR is running");
        if(!state.status) return tr(L"OCR sonucu bekleniyor",L"Waiting for the OCR result");
        switch(*state.status) {
        case OcrStatus::success: return state.text_utf8.empty()?tr(L"Metin bulunamad\u0131",L"No text found"):tr(L"Kaynak metin haz\u0131r",L"Source text ready");
        case OcrStatus::expired: return state.work_pending?tr(L"Metin eskidi; yeni OCR bekliyor",L"Text expired; waiting for new OCR"):tr(L"Metin eskidi; kullan\u0131lam\u0131yor",L"Text expired; not usable");
        case OcrStatus::cancelled: return tr(L"OCR iptal edildi",L"OCR cancelled");
        case OcrStatus::timeout: return tr(L"OCR zaman a\u015f\u0131m\u0131",L"OCR timed out");
        case OcrStatus::unavailable: return tr(L"OCR motoru veya modeli kullan\u0131lam\u0131yor",L"OCR engine or model is unavailable");
        case OcrStatus::invalid_input: return tr(L"OCR g\u00f6r\u00fcnt\u00fcs\u00fc ge\u00e7ersiz",L"Invalid OCR image");
        case OcrStatus::invalid_output: return tr(L"OCR metni ge\u00e7ersiz",L"Invalid OCR text");
        case OcrStatus::output_limit: return tr(L"OCR metin s\u0131n\u0131r\u0131 a\u015f\u0131ld\u0131",L"OCR text limit exceeded");
        case OcrStatus::resource_limit: return tr(L"OCR bellek s\u0131n\u0131r\u0131 a\u015f\u0131ld\u0131",L"OCR memory limit exceeded");
        case OcrStatus::process_failure: return tr(L"OCR i\u015flemi ba\u015far\u0131s\u0131z",L"OCR process failed");
        }
        return tr(L"OCR hatas\u0131",L"OCR error");
    }
    std::wstring presentation_status(std::size_t i) const {
        if(!subtitle_mode) return tr(L"Kaynak metin (\u0130ngilizce)",L"Source text (English)");
        if(!subtitle_presentation || closing || fatal_error || mode!=Mode::running || i>=config.regions.size())
            return tr(L"Deneysel kaynak; do\u011frulanmad\u0131",L"Experimental source; not verified");
        const auto state=subtitle_presentation->region_state(i);
        if(!state.displayed_identity || !state.acquired_at)
            return state.phase==SubtitlePresentationPhase::expired?tr(L"G\u00f6sterim eskidi",L"Display expired"):
                state.phase==SubtitlePresentationPhase::empty?tr(L"Kaynak metin yok",L"No source text"):tr(L"Kaynak bekleniyor",L"Waiting for source text");
        const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(presentation_now()-*state.acquired_at);
        const auto label=state.phase==SubtitlePresentationPhase::temporal_agreement?tr(L"\u0130ki okumada ayn\u0131",L"Same in two readings"):tr(L"\u0130lk okuma",L"First reading");
        return std::wstring(label)+L" #"+std::to_wstring(state.displayed_identity->sequence_id)+L" / "+
            std::to_wstring(std::max<std::int64_t>(0,age.count()))+L" ms";
    }
    static std::string narrow_text(const std::wstring& text) {
        if(text.empty()) return {};
        const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0,nullptr,nullptr);
        if(!size) throw std::runtime_error("Invalid review text");
        std::string value(static_cast<std::size_t>(size),'\0');
        if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),value.data(),size,nullptr,nullptr))
            throw std::runtime_error("Invalid review text");
        return value;
    }
    // Turkish status copy for the translation area. Typed provider failures
    // reuse the review-panel strings and always state that OCR continues.
    std::wstring translation_status() const {
        if(!translation) return tr(L"\u00c7eviri kapal\u0131",L"Translation off");
        if(closing) return tr(L"\u00c7eviri kapat\u0131l\u0131yor",L"Translation is closing");
        if(fatal_error) return tr(L"\u00c7eviri durduruldu",L"Translation stopped");
        if(mode!=Mode::running) return tr(L"\u00c7eviri: b\u00f6lge bekleniyor",L"Translation: waiting for an area");
        const auto state=translation->region_state();
        if (live_gate && translation_automatic && (state.phase==TranslationPhase::waiting ||
            state.phase==TranslationPhase::cleared || state.status==TranslationStatus::expired ||
            state.status==TranslationStatus::cancelled)) return tr(L"Yeni altyaz\u0131 bekleniyor.",L"Waiting for a new subtitle.");
        switch(state.phase) {
        case TranslationPhase::waiting: return tr(L"\u00c7eviri: metin onay\u0131n\u0131z\u0131 bekliyor",L"Translation: waiting for you to confirm the text");
        case TranslationPhase::pending: return tr(L"\u00c7eviri yap\u0131l\u0131yor; birka\u00e7 saniye s\u00fcrebilir",L"Translating; this may take a few seconds");
        case TranslationPhase::cleared: return tr(L"\u00c7eviri temizlendi; yeni kaynak gerekli",L"Translation cleared; new source text needed");
        case TranslationPhase::terminal: break;
        }
        if(!state.status) return tr(L"\u00c7eviri sonucu bekleniyor",L"Waiting for the translation");
        switch(*state.status) {
        case TranslationStatus::success:
            return state.text_utf8.empty()?tr(L"\u00c7eviri metni bo\u015f",L"Translation is empty"):tr(L"T\u00fcrk\u00e7e \u00e7eviri haz\u0131r",L"Turkish translation ready");
        case TranslationStatus::expired:
            return tr(L"\u00c7eviri eskidi; yeni kaynak bekleniyor",L"Translation expired; waiting for new source text");
        case TranslationStatus::cancelled:
            return tr(L"\u00c7eviri iste\u011fi iptal edildi",L"Translation request cancelled");
        case TranslationStatus::timeout:
        case TranslationStatus::request_timeout:
            return tr(L"\u00c7eviri iste\u011fi zaman s\u0131n\u0131r\u0131nda tamamlanmad\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation request timed out. Text reading continues.");
        case TranslationStatus::unavailable:
            return tr(L"\u00c7eviri hizmeti \u015fu anda kullan\u0131lam\u0131yor. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation service is unavailable right now. Text reading continues.");
        case TranslationStatus::invalid_input:
            return tr(L"Onaylanan metin \u00e7evrilemez: ge\u00e7ersiz girdi. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The confirmed text cannot be translated: invalid input. Text reading continues.");
        case TranslationStatus::invalid_output:
            return tr(L"\u00c7eviri yan\u0131t\u0131 do\u011frulanamad\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation reply could not be verified. Text reading continues.");
        case TranslationStatus::output_limit:
            return tr(L"\u00c7eviri metin s\u0131n\u0131r\u0131 a\u015f\u0131ld\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation text limit was exceeded. Text reading continues.");
        case TranslationStatus::process_failure:
            return tr(L"\u00c7eviri i\u015flemi ba\u015far\u0131s\u0131z. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation process failed. Text reading continues.");
        case TranslationStatus::resource_limit:
            return tr(L"\u00c7eviri bellek s\u0131n\u0131r\u0131 a\u015f\u0131ld\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation memory limit was exceeded. Text reading continues.");
        case TranslationStatus::credential_missing:
            return tr(L"Yerel API anahtar\u0131 bulunamad\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"No saved API key was found. Text reading continues.");
        case TranslationStatus::credential_invalid:
            return tr(L"Yerel API anahtar\u0131 do\u011frulanamad\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The saved API key could not be verified. Text reading continues.");
        case TranslationStatus::auth_failed:
            return tr(L"API anahtar\u0131 veya proje eri\u015fimi do\u011frulanamad\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The API key or project access could not be verified. Text reading continues.");
        case TranslationStatus::rate_limited:
            return tr(L"Sa\u011flay\u0131c\u0131n\u0131n istek h\u0131z s\u0131n\u0131r\u0131na ula\u015f\u0131ld\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The provider's request rate limit was reached. Text reading continues.");
        case TranslationStatus::quota_exhausted:
            return tr(L"Kullan\u0131m kotas\u0131 doldu. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The usage quota is used up. Text reading continues.");
        case TranslationStatus::provider_unavailable:
            return tr(L"Sa\u011flay\u0131c\u0131 \u015fu anda yan\u0131t veremiyor. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The provider cannot answer right now. Text reading continues.");
        case TranslationStatus::provider_http_error:
            return tr(L"Sa\u011flay\u0131c\u0131 HTTP hatas\u0131 verdi. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The provider returned an HTTP error. Text reading continues.");
        case TranslationStatus::unsupported_model_type:
            return tr(L"Sa\u011flay\u0131c\u0131 se\u00e7ilen model t\u00fcr\u00fcn\u00fc desteklemiyor. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The provider does not support the selected model type. Text reading continues.");
        case TranslationStatus::input_too_long:
            return tr(L"Metin sa\u011flay\u0131c\u0131n\u0131n uzunluk s\u0131n\u0131r\u0131n\u0131 a\u015f\u0131yor. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The text exceeds the provider's length limit. Text reading continues.");
        case TranslationStatus::network_error:
            return tr(L"A\u011f ba\u011flant\u0131s\u0131 nedeniyle istek tamamlanmad\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The request failed because of the network connection. Text reading continues.");
        case TranslationStatus::tls_error:
            return tr(L"G\u00fcvenli ba\u011flant\u0131 kurulamad\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"A secure connection could not be made. Text reading continues.");
        case TranslationStatus::http_response_bound:
            return tr(L"Sa\u011flay\u0131c\u0131n\u0131n yan\u0131t\u0131 s\u0131n\u0131r\u0131 a\u015ft\u0131. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The provider's reply exceeded the limit. Text reading continues.");
        case TranslationStatus::invalid_argument:
            return tr(L"\u00c7eviri iste\u011fi ge\u00e7ersiz ba\u011f\u0131ms\u0131z de\u011fi\u015fken i\u00e7eriyor. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation request contains an invalid argument. Text reading continues.");
        case TranslationStatus::endpoint_key_mismatch:
            return tr(L"U\u00e7 nokta ile API anahtar\u0131 e\u015fle\u015fmiyor. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The endpoint does not match the API key. Text reading continues.");
        case TranslationStatus::protocol_error:
            return tr(L"\u00c7eviri hizmeti protokol hatas\u0131 verdi. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation service returned a protocol error. Text reading continues.");
        case TranslationStatus::backend_error:
            return tr(L"\u00c7eviri hizmeti ge\u00e7ici bir hata verdi. OCR \u00e7al\u0131\u015fmaya devam eder.",L"The translation service returned a temporary error. Text reading continues.");
        }
        return tr(L"\u00c7eviri hatas\u0131",L"Translation error");
    }
    std::wstring translation_provenance() const {
        if(!translation || closing || fatal_error || mode!=Mode::running) return {};
        const auto state=translation->region_state();
        if(state.phase!=TranslationPhase::terminal || !state.status || *state.status!=TranslationStatus::success)
            return tr(L"Onayl\u0131 ba\u011flam: ",L"Confirmed context: ")+std::to_wstring(translation->confirmed_history_size())+tr(L" kaynak",L" sources");
        std::wstring value=tr(L"\u00c7eviri #",L"Translation #")+std::to_wstring(state.identity.sequence_id)+L" / "+
            std::to_wstring(state.sample_age.count())+L" ms";
        if(state.from_cache) value+=tr(L" \u00b7 e\u015fde\u011fer (yeni istek yok)",L" \u00b7 repeated (no new request)");
        return value;
    }
    // Launch-bound banner: provider kind and the context mode the worker
    // fingerprint binds for this launch; it is display-only and never switched
    // at runtime.
    std::wstring translation_banner() const {
        if(!translation) return tr(L"\u00c7eviri kapal\u0131; ba\u015flatmada \u00e7eviri sa\u011flay\u0131c\u0131s\u0131 se\u00e7in",L"Translation off; select a provider at launch");
        return (translation_simulated?tr(L"\u00c7eviri: S\u0130M\u00dcLE sa\u011flay\u0131c\u0131 (sahte yan\u0131tlar)",L"Translation: SIMULATED provider (fake replies)"):tr(L"\u00c7eviri: DeepL",L"Translation: DeepL"))+
            std::wstring(tr(L" \u00b7 Ba\u011flam: ",L" \u00b7 Context: "))+(translation_context_on?tr(L"a\u00e7\u0131k",L"on"):tr(L"kapal\u0131",L"off"));
    }
    bool translation_confirm_ready() const {
        if(!translation || !ocr || closing || fatal_error || mode!=Mode::running) return false;
        const auto state=ocr->region_state(0);
        return state.phase==OcrPhase::terminal && state.status==OcrStatus::success && !state.text_utf8.empty();
    }
    // Review-then-confirm: the user reviewed (and may have corrected) the
    // displayed English. Identity and acquisition come from the current OCR
    // observation; the app normalizes exactly like the scheduler and keeps a
    // per-observation revision ledger so every DISTINCT confirmed text gets a
    // monotonically advancing source revision. A late reply for an earlier
    // revision is therefore identity-stale and can never surface over a newer
    // confirmation of the same observation.
    void confirm_translation() {
        if(!translation_confirm_ready()) return;
        const auto state=ocr->region_state(0);
        std::string text;
        try { text=narrow_text(control_text(source_text[0])); }
        catch(const std::exception&) { message=tr(L"Onaylanan metin okunamad\u0131: ge\u00e7ersiz karakterler",L"The confirmed text could not be read: invalid characters"); return; }
        // Fold and trim exactly like the scheduler's normalization so the
        // revision ledger and the scheduler's admitted text agree.
        std::string normalized=text;
        const bool normalizable=normalize_source_text(normalized);
        std::string normalized_raw=state.text_utf8;
        (void)normalize_source_text(normalized_raw);
        const auto observation=translation_identity(state.identity,0);
        // Revision for this confirmation: a fresh observation starts at 0 (the
        // raw text); every distinct confirmed text advances monotonically, and
        // returning to the raw text after corrections is a new revision, never
        // a reuse or reset. Re-confirming the same normalized text keeps the
        // revision so the scheduler's equivalence path serves it.
        std::uint64_t revision=translation_revision;
        if(normalizable) {
            std::string last=translation_last_confirmed;
            if(!translation_revision_started || translation_revision_observation!=observation) last.clear();
            if(last.empty()) revision=normalized==normalized_raw?0:1;
            else if(normalized==last) revision=translation_revision;
            else revision=translation_revision+1;
        }
        TranslationObservation observation_value;
        observation_value.identity=translation_identity(state.identity,revision);
        observation_value.source_text=std::move(text);
        observation_value.admission=TranslationAdmission::confirmed_source;
        observation_value.acquired_at=state.acquired_at.value_or(translation_now());
        if(!submit_translation(observation_value)) {
            // Rejected confirmation: never report the source as confirmed and
            // never touch the revision ledger. The scheduler's typed rejection
            // (or the untouched current view) surfaces through the status copy.
            translation_review_dirty=false;
            message=tr(L"Onaylanamad\u0131: \u00e7evrilemez veya eski metin. OCR \u00e7al\u0131\u015fmaya devam eder.",L"Not confirmed: the text is outdated or cannot be translated. Text reading continues.");
            sync_translation_text();
            sync_action();
            return;
        }
        translation_revision=revision;
        translation_last_confirmed=std::move(normalized);
        translation_revision_observation=observation;
        translation_revision_started=true;
        translation_bound_ocr_text=std::move(normalized_raw);
        translation_review_dirty=false;
        // An accepted confirmation publishes the empty pending view that
        // instantly clears the previous Turkish (35f63a0).
        message=tr(L"Metin onayland\u0131; \u00e7eviri bekleniyor",L"Text confirmed; waiting for the translation");
        sync_translation_text();
        sync_action();
    }
    void toggle_automatic() {
        translation_automatic=!translation_automatic;
        message=translation_automatic?tr(L"Otomatik \u00e7eviri a\u00e7\u0131k: taze kaynaklar onay beklemeden \u00e7evrilir",L"Auto-translate on: new text is translated without confirmation")
            :tr(L"Otomatik \u00e7eviri kapal\u0131: \u00e7evirmek i\u00e7in metni onaylay\u0131n",L"Auto-translate off: confirm the text to translate it");
        InvalidateRect(window,nullptr,FALSE);
    }
    // Hands-free admission of a fresh successful OCR observation under the
    // explicit opt-in. Ineligible observations (empty, below the 12-byte floor,
    // oversized or stale) never submit; they clear the old Turkish so a stale
    // translation never survives a newer source. Automatic text never enters
    // the confirmed history; the scheduler enforces that structurally. An
    // admitted submission binds the display to its normalized source text.
    void consider_live_translation(const OcrResult& result) {
        if (!translation || result.status!=OcrStatus::success) return;
        std::string text=result.text_utf8;
        if (!normalize_source_text(text) || text.size()>translation_max_source_bytes) return;
        if (!has_translatable_letters(text)) text.clear();
        const auto now=translation_now();
        const auto action=live_gate->observe(text,now);
        if (action==LiveTextAction::none) return;
        if (action==LiveTextAction::clear || action==LiveTextAction::submit) finish_live_line();
        if (action==LiveTextAction::clear) {
            translation->clear_region();
            translation_bound_ocr_text.clear();
            sync_translation_text();
            return;
        }
        if (action==LiveTextAction::refresh) {
            // Never supersede a running request with the same text. Failures
            // retry slowly; account problems wait for a changed source.
            const auto state=translation->region_state();
            if (state.work_pending) return;
            const bool shown=state.status==TranslationStatus::success || state.status==TranslationStatus::expired;
            const bool account=state.status==TranslationStatus::quota_exhausted ||
                state.status==TranslationStatus::auth_failed || state.status==TranslationStatus::credential_missing ||
                state.status==TranslationStatus::credential_invalid || state.status==TranslationStatus::endpoint_key_mismatch;
            if (!shown && (account || now-live_submitted_at<std::chrono::seconds(3))) return;
        }
        TranslationObservation observation;
        observation.identity=translation_identity(result.identity,0);
        observation.source_text=text;
        observation.admission=TranslationAdmission::automatic_opt_in;
        observation.acquired_at=result.acquired_at;
        if (submit_translation(observation)) {
            live_submitted_at=now;
            if (history && action==LiveTextAction::submit) live_line=LiveLine{text,live_gate->first_seen()};
            translation_bound_ocr_text=std::move(text);
        }
        sync_translation_text();
    }
    void write_history(LineOutcome outcome,const std::string& turkish) {
        const auto delay=std::chrono::duration_cast<std::chrono::milliseconds>(translation_now()-live_line->first_seen);
        if (!history->add(std::chrono::system_clock::now(),delay,outcome,live_line->source,turkish)) {
            std::cout << "history_write_failed" << std::endl;
            history.reset();
        }
        live_line.reset();
    }
    // The open line leaves the screen without a shown translation. Call before
    // clearing or replacing the translation state.
    void finish_live_line() {
        if (!live_line || !translation) return;
        const auto state=translation->region_state();
        const bool late=state.phase!=TranslationPhase::terminal || !state.status ||
            state.status==TranslationStatus::success || state.status==TranslationStatus::expired ||
            state.status==TranslationStatus::cancelled;
        write_history(late ? LineOutcome::missed : LineOutcome::failed,{});
    }
    void sync_caption(const std::wstring& text) {
        if (!caption || config.regions.empty()) return;
        const auto& region=config.regions.front();
        caption->update(caption_target,window,caption_hidden ? std::wstring{} : text,
            region.x,region.y,region.width,region.height);
    }
    void hotkey(int id) {
        if (closing || fatal_error || !caption) return;
        if (id==hotkey_caption) caption_hidden=!caption_hidden;
        else if (id==hotkey_smaller || id==hotkey_larger) {
            const auto current=std::find_if(caption_sizes.begin(),caption_sizes.end(),
                [&](int size) { return size>=caption->percent(); });
            const auto index=std::clamp<std::ptrdiff_t>(current-caption_sizes.begin()+(id==hotkey_larger ? 1 : -1),
                0,static_cast<std::ptrdiff_t>(caption_sizes.size())-1);
            caption->set_percent(caption_sizes[static_cast<std::size_t>(index)]);
            caption_hidden=false;
            // The home screen keeps the last size for the next session.
            std::cout << "caption=" << caption->percent() << std::endl;
        }
        else if (id==hotkey_reselect) {
            if (IsIconic(window)) ShowWindow(window,SW_RESTORE);
            SetForegroundWindow(window);
            if (mode==Mode::running) edit(true);
        }
        sync_translation_text();
    }
    void consider_automatic_translation(const OcrResult& result) {
        if(!translation || !translation_automatic || result.status!=OcrStatus::success) return;
        const auto now=translation_now();
        const bool eligible=!result.text_utf8.empty() &&
            result.text_utf8.size()>=translation_min_source_bytes &&
            result.text_utf8.size()<=translation_max_source_bytes &&
            now>=result.acquired_at && now-result.acquired_at<=translation_max_admission_age;
        if(eligible) {
            TranslationObservation observation;
            observation.identity=translation_identity(result.identity,0);
            observation.source_text=result.text_utf8;
            observation.admission=TranslationAdmission::automatic_opt_in;
            observation.acquired_at=result.acquired_at;
            // A scheduler policy rejection also counts as ineligible.
            if(submit_translation(observation)) {
                std::string bound=result.text_utf8;
                (void)normalize_source_text(bound);
                translation_bound_ocr_text=std::move(bound);
            } else {
                translation->clear_region();
                translation_bound_ocr_text.clear();
            }
        } else {
            if (viewer_timing) {
                // Ordered reasons match the eligibility checks. This event
                // deliberately stays separate from a scheduler submission.
                const int reason = result.text_utf8.empty() ? 0 :
                    result.text_utf8.size()<translation_min_source_bytes ? 1 :
                    result.text_utf8.size()>translation_max_source_bytes ? 2 : 3;
                viewer_timing->record("translation_skip",translation_identity(result.identity,0),
                    result.acquired_at,now,reason,0);
            }
            translation->clear_region();
            translation_bound_ocr_text.clear();
        }
        sync_translation_text();
    }
    // A fresh region-0 OCR observation drives the Turkish display in BOTH
    // modes. Automatic mode admits or clears per the eligibility policy
    // above. Manual mode compares raw OCR with the original observation
    // behind the translation. A changed observation clears the old Turkish
    // immediately through the scheduler's trusted clear (cancelling pending
    // work, so a late reply for the old source is discarded before display),
    // while an observation IDENTICAL to the bound source does nothing at all.
    void consider_translation_observation(const OcrResult& result) {
        if(!translation) return;
        if(translation_automatic && live_gate) { consider_live_translation(result); return; }
        if(translation_automatic) { consider_automatic_translation(result); return; }
        if(result.status!=OcrStatus::success) return;
        std::string source=result.text_utf8;
        const bool identical=normalize_source_text(source) && source==translation_bound_ocr_text;
        if(identical) return;
        translation->clear_region();
        translation_bound_ocr_text.clear();
        sync_translation_text();
    }
    // Read the scheduler view after each admission and completion. An empty
    // pending view clears replaced text, while an equivalent automatic refresh
    // keeps the current text unchanged through completion.
    void sync_translation_text() {
        if(!turkish_text) return;
        std::wstring value;
        std::optional<TranslationRegionState> displayed_state;
        if(translation && !closing && !fatal_error && mode==Mode::running) {
            auto state=translation->region_state();
            if(state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success) {
                value=wide_text(state.text_utf8);
                if (live_line && !value.empty() && !state.work_pending && live_line->source==translation_bound_ocr_text)
                    write_history(state.from_cache ? LineOutcome::memory : LineOutcome::deepl,state.text_utf8);
                if (viewer_timing && !value.empty()) displayed_state=std::move(state);
            }
        }
        sync_caption(value);
        const int length=GetWindowTextLengthW(turkish_text);
        std::wstring current(static_cast<std::size_t>(length)+1,L'\0');
        GetWindowTextW(turkish_text,current.data(),length+1); current.resize(static_cast<std::size_t>(length));
        if(current!=value && SetWindowTextW(turkish_text,value.c_str()) && displayed_state &&
            displayed_state->acquired_at && translation_panels_visible() && IsWindowVisible(turkish_text) &&
            !IsIconic(window)) {
            viewer_timing->record("translation_control_set",displayed_state->identity,
                *displayed_state->acquired_at,translation_now(),0,displayed_state->from_cache);
        }
    }
    void set_translation_font(int points) {
        const auto dc = GetDC(window);
        const int dpi = dc ? GetDeviceCaps(dc,LOGPIXELSY) : 96;
        if (dc) ReleaseDC(window,dc);
        const int height = -MulDiv(points,dpi,72);
        const auto font = CreateFontW(height,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        if (!font) return;
        SendMessageW(source_text[0],WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        SendMessageW(turkish_text,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        if (translation_font) DeleteObject(translation_font);
        translation_font = font;
        translation_text_points = points;
        EnableWindow(smaller_text,points > min_text_points);
        EnableWindow(larger_text,points < max_text_points);
    }
    void layout_text() {
        RECT client{}; GetClientRect(window,&client);
        if (client.right < 36 || client.bottom < 200 || IsIconic(window)) return;
        const bool has_translation=single_selection && translation;
        const bool translated = translation_panels_visible();
        const auto layout = viewer_layout(client,has_translation);
        if (single_selection) {
            position_control(window,primary_action,layout.primary,true);
            position_control(window,automatic_toggle,layout.automatic,has_translation);
            position_control(window,confirm_action,layout.confirm,translated);
        } else {
            position_control(window,primary_action,{12,132,std::min(342L,client.right-12),162},true);
            position_control(window,automatic_toggle,{},false);
            position_control(window,confirm_action,{},false);
        }
        const int slot=std::max(1L,(client.right-24)/3);
        for(std::size_t i=0;i<source_text.size();++i) {
            const LONG x=12+static_cast<LONG>(i)*slot;
            const RECT legacy{x,client.bottom-85,x+std::max(1,slot-12),client.bottom-12};
            position_control(window,source_text[i],single_selection?layout.english:legacy,
                !single_selection || (mode==Mode::running && i==0 && !closing && !fatal_error));
        }
        position_control(window,home_action,{client.right-154,18,client.right-24,54},true);
        position_control(window,turkish_text,layout.turkish,translated);
        position_control(window,smaller_text,layout.smaller_button,translated);
        position_control(window,larger_text,layout.larger_button,translated);
        if (translated && !translation_font) set_translation_font(translation_text_points);
    }
    void sync_panel_status() {
        if (!single_selection) return;
        std::array<std::wstring,2> next;
        next[0]=tr(L"Alan se\u00e7ildi\u011finde kaynak metin burada g\u00f6r\u00fcnecek.",L"The source text will appear here once an area is selected.");
        if (mode==Mode::running && ocr && !config.regions.empty() && !closing && !fatal_error) {
            const auto state=ocr->region_state(0);
            if (GetWindowTextLengthW(source_text[0])>0)
                next[0]=translation ? tr(L"Metni d\u00fczenleyebilir ve \u00e7evirebilirsin.",L"You can edit and translate the text.") : tr(L"Kaynak metin haz\u0131r.",L"Source text ready.");
            else if (state.status && *state.status!=OcrStatus::success) next[0]=ocr_status(0);
            else next[0]=tr(L"Se\u00e7ili alanda metin bekleniyor.",L"Waiting for text in the selected area.");
        }
        if (translation) next[1]=mode==Mode::running ? translation_status() : tr(L"\u00c7eviri burada g\u00f6r\u00fcnecek.",L"The translation will appear here.");
        if (next==panel_status) return;
        panel_status=std::move(next);
        RECT client{};
        GetClientRect(window,&client);
        client.top=viewer_layout(client,translation!=nullptr).top;
        InvalidateRect(window,&client,FALSE);
    }
    void begin_close() {
        if(closing) return;
        closing=true; KillTimer(window,1); dragging=false; ReleaseCapture();
        if(source) source->stop();
#ifdef COMPANION_REGIONS_REPLAY
        replay.reset();
#endif
        pipeline.reset(); clear_outputs(); sync_action();
        if(ocr) ocr->request_shutdown();
        if(translation) translation->request_shutdown();
        service_ocr();
    }
    void service_ocr() {
        if(closing) {
            if((!ocr || ocr->shutdown_complete()) && (!translation || translation->shutdown_complete()))
                DestroyWindow(window);
            return;
        }
        if(ocr) {
            if(auto completion=ocr->poll()) {
                if (viewer_timing && completion->result.identity.region_index==0) {
                    const auto& result=completion->result;
                    viewer_timing->record("ocr_poll",translation_identity(result.identity,0),result.acquired_at,
                        translation_now(),static_cast<int>(result.status),!result.text_utf8.empty());
                }
                if(subtitle_mode && subtitle_presentation) subtitle_presentation->consume(completion->result);
                // Every fresh region-0 observation drives the translation
                // display: automatic admission under the opt-in, or the
                // manual-mode bound-source clear/no-op logic.
                if(translation && completion->result.identity.region_index==0)
                    consider_translation_observation(completion->result);
            }
            sync_ocr_text();
        }
        if(translation) {
            // poll() is the only completion path; a discarded late reply returns
            // nothing and the display below always re-reads region_state().
            if (const auto completion=translation->poll(); viewer_timing && completion) {
                const auto& result=completion->result;
                const int detail=(result.from_cache ? 1 : 0) | (!result.text_utf8.empty() ? 2 : 0);
                viewer_timing->record("translation_poll",result.identity,result.acquired_at,
                    translation_now(),static_cast<int>(result.status),detail);
            }
            sync_translation_text();
            if(confirm_action) enable_control(confirm_action,translation_confirm_ready());
        }
        if (single_selection) sync_panel_status();
        else if(ocr || translation) InvalidateRect(window,nullptr,FALSE);
    }
    static void bitmap(HDC dc,Rect r,const void* pixels,int width,int height) {
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        // The default monochrome merge mode distorts colors when shrinking
        // a video into the preview. Keep the actual source pixels for OCR.
        const int old_mode=SetStretchBltMode(dc,COLORONCOLOR);
        StretchDIBits(dc,static_cast<int>(r.x),static_cast<int>(r.y),static_cast<int>(r.w),static_cast<int>(r.h),0,0,width,height,pixels,&info,DIB_RGB_COLORS,SRCCOPY);
        if (old_mode) SetStretchBltMode(dc,old_mode);
    }
    static void outline(HDC dc,Rect r,COLORREF color) {
        HPEN pen=CreatePen(PS_SOLID,2,color); const auto old=SelectObject(dc,pen); const auto brush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
        Rectangle(dc,static_cast<int>(r.x),static_cast<int>(r.y),static_cast<int>(r.x+r.w),static_cast<int>(r.y+r.h)); SelectObject(dc,brush);SelectObject(dc,old);DeleteObject(pen);
    }
    void draw_preview(HDC dc) {
        if (!displayed()) return;
        const auto& frame=*displayed();
        const auto& m=frame.metadata();
        const auto v=viewport();
        if (m.stride==m.width*4) {
            bitmap(dc,v,frame.pixels().data(),static_cast<int>(m.width),static_cast<int>(m.height));
        } else {
            std::vector<std::byte> packed(m.width*m.height*4);
            for (std::size_t y=0;y<m.height;++y)
                std::copy_n(frame.pixels().data()+y*m.stride,m.width*4,packed.data()+y*m.width*4);
            bitmap(dc,v,packed.data(),static_cast<int>(m.width),static_cast<int>(m.height));
        }
        if (config.content.width>0) {
            const auto c=content_display();
            if (!single_selection) outline(dc,c,RGB(50,255,70));
            for (const auto& n:config.regions) outline(dc,{c.x+n.x*c.w,c.y+n.y*c.h,n.width*c.w,n.height*c.h},
                single_selection ? ui_accent : RGB(255,210,40));
        }
        if (dragging) outline(dc,{static_cast<double>(std::min(start.x,finish.x)),
            static_cast<double>(std::min(start.y,finish.y)),static_cast<double>(std::abs(start.x-finish.x)),
            static_cast<double>(std::abs(start.y-finish.y))},ui_text);
    }
    static void draw_label(HDC dc, RECT rect, const wchar_t* value, HFONT font, COLORREF color, UINT alignment=DT_LEFT) {
        const auto previous=SelectObject(dc,font ? font : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(dc,color);
        SetBkMode(dc,TRANSPARENT);
        DrawTextW(dc,value,-1,&rect,alignment|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,previous);
    }
    void paint_product(HDC dc, const RECT& client) {
        const bool has_translation=translation!=nullptr;
        const auto layout=viewer_layout(client,has_translation);
        const LONG right=client.right-24;
        solid(dc,client,ui_background);
        solid(dc,{0,0,client.right,72},ui_surface);
        solid(dc,{0,71,client.right,72},ui_border);
        solid(dc,{24,20,28,52},ui_accent);
        draw_label(dc,{40,12,right-150,60},tr(L"Oyun \u00c7eviri Yard\u0131mc\u0131s\u0131",L"Game Translation Companion"),ui_title,ui_text);
        const LONG source_right=home_action ? right-146 : right;
        draw_label(dc,{source_right-144,20,source_right,52},replay_mode ? tr(L"Kay\u0131tl\u0131 video",L"Saved video") : demo ? L"Demo" :
            translation_simulated ? tr(L"Chiaki \u00b7 Sim\u00fclasyon",L"Chiaki \u00b7 Simulation") : tr(L"Chiaki \u00b7 Canl\u0131",L"Chiaki \u00b7 Live"),
            ui_label,ui_accent,DT_RIGHT);
        draw_label(dc,{24,79,layout.automatic.left-12,105},tr(L"Oyun \u00f6nizlemesi",L"Game preview"),ui_heading,ui_text);
        const auto hint=fatal_error ? fatal_error : closing ? tr(L"Kapat\u0131l\u0131yor\u2026",L"Closing\u2026") :
            replay_ended ? (displayed() ? tr(L"Video kesiti tamamland\u0131.",L"The video clip has finished.") : tr(L"Video g\u00f6r\u00fcnt\u00fcs\u00fc a\u00e7\u0131lamad\u0131.",L"The video could not be opened.")) :
            local_engine && presented_readiness==0 ? tr(L"Okuma motoru haz\u0131rlan\u0131yor\u2026",L"Preparing the text reader\u2026") :
            local_engine && presented_readiness==2 ? tr(L"Okuma motoru ba\u015flat\u0131lamad\u0131.",L"The text reader could not start.") :
            !displayed() && mode==Mode::content ? tr(L"G\u00f6r\u00fcnt\u00fc kesildi.",L"The image was lost.") :
            !displayed() ? tr(L"G\u00f6r\u00fcnt\u00fc bekleniyor\u2026",L"Waiting for the image\u2026") :
            mode==Mode::running ? tr(L"Se\u00e7ili b\u00f6lge izleniyor.",L"Watching the selected area.") :
            !config.regions.empty() ? tr(L"Alan haz\u0131r. Okumay\u0131 ba\u015flat.",L"Area ready. Start reading.") :
            tr(L"Okunacak yaz\u0131lar\u0131n \u00e7evresine bir alan \u00e7iz.",L"Draw an area around the text to read.");
        draw_label(dc,{24,105,(has_translation?layout.automatic.left:layout.primary.left)-12,130},hint,ui_label,ui_muted);
        const RECT preview_card{24,137,right,layout.top-10};
        if (RectVisible(dc,&preview_card)) {
            rounded(dc,preview_card,ui_editor,ui_border);
            draw_preview(dc);
        }
        const auto panel=[&](RECT body, LONG title_right, const wchar_t* label, const std::wstring& status) {
            rounded(dc,{body.left-12,layout.top,body.right+12,client.bottom-24},ui_surface,ui_border);
            draw_label(dc,{body.left,layout.top+9,title_right,layout.top+40},label,ui_heading,ui_text);
            draw_label(dc,{body.left,layout.top+40,body.right,layout.top+63},status.c_str(),ui_label,ui_muted);
            solid(dc,body,ui_editor);
        };
        panel(layout.english,has_translation && mode==Mode::running ? layout.confirm.left-8 : layout.english.right,
            tr(L"\u0130ngilizce kaynak",L"English source"),panel_status[0]);
        if (has_translation) panel(layout.turkish,layout.smaller_button.left-8,tr(L"T\u00fcrk\u00e7e",L"Turkish"),panel_status[1]);
    }
    void paint_button(const DRAWITEMSTRUCT& item) {
        const bool disabled=(item.itemState&ODS_DISABLED)!=0, pressed=(item.itemState&ODS_SELECTED)!=0;
        const bool prominent=item.hwndItem==primary_action && mode!=Mode::running;
        const bool active_toggle=item.hwndItem==automatic_toggle && translation_automatic;
        const COLORREF background=disabled ? ui_surface :
            prominent ? (pressed ? RGB(90,203,160) : ui_accent) :
            pressed ? RGB(53,70,93) : RGB(38,50,69);
        const auto id=item.CtlID;
        solid(item.hDC,item.rcItem,id==home_id || id==confirm_action_id || id==smaller_text_id || id==larger_text_id ? ui_surface : ui_background);
        rounded(item.hDC,item.rcItem,background,
            !disabled && (prominent || active_toggle || (item.itemState&ODS_FOCUS)) ? ui_accent : ui_border,9);
        const auto label=control_text(item.hwndItem);
        draw_label(item.hDC,item.rcItem,label.c_str(),ui_label,disabled ? ui_muted : prominent ? ui_background : ui_text,DT_CENTER);
    }
    void paint() {
        PAINTSTRUCT ps{}; HDC dc=BeginPaint(window,&ps);
        struct PaintEnd { HWND window; PAINTSTRUCT* paint; ~PaintEnd() { EndPaint(window,paint); } } paint_end{window,&ps};
        RECT client{};GetClientRect(window,&client);
        if (single_selection) {
            const auto back=paint_buffer.for_size(dc,client.right,client.bottom);
            const int saved=SaveDC(back);
            if (saved) IntersectClipRect(back,ps.rcPaint.left,ps.rcPaint.top,ps.rcPaint.right,ps.rcPaint.bottom);
            paint_product(back,client);
            if (saved) RestoreDC(back,saved);
            if (back!=dc) BitBlt(dc,ps.rcPaint.left,ps.rcPaint.top,ps.rcPaint.right-ps.rcPaint.left,
                ps.rcPaint.bottom-ps.rcPaint.top,back,ps.rcPaint.left,ps.rcPaint.top,SRCCOPY);
            return;
        }
        FillRect(dc,&client,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH))); SetTextColor(dc,RGB(240,240,240));SetBkMode(dc,TRANSPARENT);
        auto text=[&](int x,int y,const std::wstring& s,int height=20){ RECT bounds{x,y,client.right-12,y+height}; DrawTextW(dc,s.c_str(),static_cast<int>(s.size()),&bounds,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX); };
        text(12,8,demo?tr(L"YAPAY DEMO - oyun g\u00f6r\u00fcnt\u00fcs\u00fc al\u0131nm\u0131yor",L"SYNTHETIC DEMO - no game image is captured"):tr(L"Oyun penceresi g\u00f6r\u00fcnt\u00fcs\u00fc - b\u00f6lge se\u00e7imi denemesi",L"Game window image - area selection test"));
        const auto title=mode==Mode::content ? tr(L"ADIM 1 / 3: Oyun alan\u0131n\u0131 se\u00e7in",L"STEP 1 / 3: Select the game area") :
            mode==Mode::regions ? tr(L"ADIM 2 / 3: Altyaz\u0131 b\u00f6lgelerini se\u00e7in",L"STEP 2 / 3: Select the subtitle areas") : tr(L"ADIM 3 / 3: B\u00f6lgeler izleniyor",L"STEP 3 / 3: Watching the areas");
        HFONT banner=CreateFontW(26,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        const auto old_font=SelectObject(dc,banner);
        text(12,30,title,32);
        SelectObject(dc,old_font); DeleteObject(banner);
        text(12,65,mode==Mode::content ? tr(L"1. Fareyi bas\u0131l\u0131 tutup oyun g\u00f6r\u00fcnt\u00fcs\u00fcn\u00fcn \u00e7evresini \u00e7izin.  2. Oyun alan\u0131n\u0131 onayla d\u00fc\u011fmesine t\u0131klay\u0131n.",L"1. Hold the mouse button and draw around the game image.  2. Click Confirm game area.") :
            mode==Mode::regions ? tr(L"1. Oyun i\u00e7inde altyaz\u0131 alan\u0131n\u0131 \u00e7izin (en fazla 3).  2. Se\u00e7ilen b\u00f6lgelerle ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n.",L"1. Draw the subtitle areas inside the game (up to 3).  2. Click Start with selected areas.") :
            run_events ? tr(L"Canl\u0131: g\u00fcncel b\u00f6lge g\u00f6r\u00fcnt\u00fcs\u00fc. Son kararl\u0131: son alg\u0131lanan sabit de\u011fi\u015fim; eski kalabilir.",L"Live: current image of the area. Last stable: last detected steady change; may be old.") :
            tr(L"\u0130zleme \u00e7al\u0131\u015f\u0131yor; hen\u00fcz kararl\u0131 de\u011fi\u015fim alg\u0131lanmad\u0131. Sabit kalan g\u00f6r\u00fcnt\u00fc yeni olay \u00fcretmez.",L"Watching; no stable change detected yet. A still image produces no new events."));
        text(12,87,tr(L"Se\u00e7ilen altyaz\u0131 b\u00f6lgesi: ",L"Selected subtitle areas: ")+std::to_wstring(config.regions.size())+L" / 3    |    "+(ocr?(subtitle_mode?tr(L"Deneysel altyaz\u0131 OCR; do\u011frulanmam\u0131\u015f",L"Experimental subtitle OCR; not verified"):tr(L"OCR etkin (\u0130ngilizce)",L"OCR on (English)")):tr(L"OCR kapal\u0131",L"OCR off"))+tr(L"; \u00e7eviri hen\u00fcz uygulanmad\u0131.",L"; translation is not applied yet."));
        text(12,109,fatal_error ? fatal_error : message);
        text(12,166,tr(L"Enter: devam  |  C: oyun alan\u0131n\u0131 yeniden se\u00e7  |  R: b\u00f6lgeleri yenile  |  Backspace: son b\u00f6lgeyi sil  |  Esc: \u00e7\u0131k",L"Enter: continue  |  C: select the game area again  |  R: reset areas  |  Backspace: remove last area  |  Esc: exit"));
        // Selection provenance only; this does not describe a later observation
        // or the independently retained subtitle presentation sample.
        const auto profile_label=preparation_profile==OcrPreparationProfile::glyph_mask_v3 ? tr(L"  Se\u00e7ili deneysel profil: glyph_mask_v3",L"  Selected experimental profile: glyph_mask_v3") :
            preparation_profile==OcrPreparationProfile::glyph_union_v2 ? tr(L"  Se\u00e7ili deneysel profil: glyph_union_v2",L"  Selected experimental profile: glyph_union_v2") : L"";
        text(12,186,tr(L"G\u00f6r\u00fcnt\u00fc=",L"Images=")+std::to_wstring(observations)+tr(L"  Kararl\u0131 de\u011fi\u015fim=",L"  Stable changes=")+std::to_wstring(events)+tr(L"  Son i\u015flem (\u00b5s)=",L"  Last processing (\u00b5s)=")+std::to_wstring(static_cast<unsigned long long>(processing_us))+profile_label);
        draw_preview(dc);
        const int slot=std::max(1L,(client.right-24)/3);
        const int card=std::max(1,(slot-12)/2);
        const int status_width=std::max(1,slot-12);
        for(std::size_t i=0;i<live_thumbnails.size();++i) {
            const int x=12+static_cast<int>(i)*slot;
            auto draw_card=[&](int left,const Thumbnail& t,const std::wstring& label) {
                RECT label_bounds{left,client.bottom-275,left+card,client.bottom-252};
                DrawTextW(dc,label.c_str(),static_cast<int>(label.size()),&label_bounds,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
                if(t.pixels.empty()) return;
                const double scale=std::min(1.0,static_cast<double>(card)/t.width);
                bitmap(dc,{static_cast<double>(left),static_cast<double>(client.bottom-252),t.width*scale,t.height*scale},t.pixels.data(),t.width,t.height);
            };
            draw_card(x,live_thumbnails[i],(selection_preview?tr(L"Donmu\u015f se\u00e7im ",L"Frozen selection "):tr(L"Canl\u0131 ",L"Live "))+std::to_wstring(i+1));
            draw_card(x+card+4,thumbnails[i],tr(L"Son kararl\u0131 ",L"Last stable ")+std::to_wstring(i+1));
            const auto status=ocr_status(i);
            RECT status_bounds{x,client.bottom-137,x+status_width,client.bottom-112};
            DrawTextW(dc,status.c_str(),-1,&status_bounds,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
            const auto provenance=presentation_status(i);
            RECT provenance_bounds{x,client.bottom-108,x+status_width,client.bottom-87};
            DrawTextW(dc,provenance.c_str(),-1,&provenance_bounds,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        }

    }
};
LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) noexcept {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        app->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    try {
        if (app) {
            switch (message) {
            case WM_CREATE:
                app->ui_label=viewer_font(14,FW_SEMIBOLD);
                app->ui_heading=viewer_font(18,FW_SEMIBOLD);
                app->ui_title=viewer_font(25,FW_SEMIBOLD);
                app->ui_edit_brush=CreateSolidBrush(ui_editor);
                app->primary_action=CreateWindowW(L"BUTTON",tr(L"Oyun alan\u0131n\u0131 onayla >",L"Confirm game area >"),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
                    12,132,330,30,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(primary_action_id)),GetModuleHandleW(nullptr),nullptr);
                if (!app->primary_action) return -1;
                app->original_action_procedure=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(app->primary_action,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(action_procedure)));
                for(std::size_t i=0;i<app->source_text.size();++i) {
                    // ES_WANTRETURN keeps the review editor multiline-capable when
                    // a wired translation scheduler makes it editable.
                    app->source_text[i]=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|(app->from_home?0:WS_VSCROLL)|
                        ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|ES_WANTRETURN,0,0,1,1,window,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(source_text_id_base+static_cast<int>(i))),
                        GetModuleHandleW(nullptr),nullptr);
                    if(!app->source_text[i]) return -1;
                    SendMessageW(app->source_text[i],EM_SETLIMITTEXT,128*1024,0);
                    SendMessageW(app->source_text[i],EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(10,10));
                    if (app->ui_label) SendMessageW(app->source_text[i],WM_SETFONT,reinterpret_cast<WPARAM>(app->ui_label),FALSE);
                    const auto original=SetWindowLongPtrW(app->source_text[i],GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(text_procedure));
                    SetWindowLongPtrW(app->source_text[i],GWLP_USERDATA,original);
                }
                // Translation chrome always exists so late-created schedulers in
                // the generated fixtures find real controls; visibility follows
                // the wired scheduler in sync_action/layout_text.
                app->turkish_text=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_TABSTOP|(app->from_home?0:WS_VSCROLL)|
                    ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,0,0,1,1,window,nullptr,GetModuleHandleW(nullptr),nullptr);
                if(!app->turkish_text) return -1;
                SendMessageW(app->turkish_text,EM_SETLIMITTEXT,128*1024,0);
                SendMessageW(app->turkish_text,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(10,10));
                {
                    const auto turkish_original=SetWindowLongPtrW(app->turkish_text,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(text_procedure));
                    SetWindowLongPtrW(app->turkish_text,GWLP_USERDATA,turkish_original);
                }
                app->confirm_action=CreateWindowW(L"BUTTON",tr(L"Metni \u00e7evir",L"Translate text"),WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
                    348,132,190,30,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(confirm_action_id)),GetModuleHandleW(nullptr),nullptr);
                if(!app->confirm_action) return -1;
                app->original_confirm_procedure=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(app->confirm_action,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(action_procedure)));
                app->automatic_toggle=CreateWindowW(L"BUTTON",tr(L"Otomatik \u00e7eviri: KAPALI",L"Auto-translate: OFF"),WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
                    544,132,250,30,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(automatic_toggle_id)),GetModuleHandleW(nullptr),nullptr);
                if(!app->automatic_toggle) return -1;
                app->smaller_text=CreateWindowW(L"BUTTON",tr(L"Yaz\u0131 -",L"Text -"),WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
                    0,0,1,1,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(smaller_text_id)),GetModuleHandleW(nullptr),nullptr);
                app->larger_text=CreateWindowW(L"BUTTON",tr(L"Yaz\u0131 +",L"Text +"),WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
                    0,0,1,1,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(larger_text_id)),GetModuleHandleW(nullptr),nullptr);
                if (!app->smaller_text || !app->larger_text) return -1;
                if (app->from_home) app->home_action=CreateWindowW(L"BUTTON",tr(L"\u2039  Ana ekran",L"\u2039  Home"),WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
                    0,0,1,1,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(home_id)),GetModuleHandleW(nullptr),nullptr);
                app->layout_text();
                if(!SetTimer(window,2,30,nullptr)) return -1;
                app->sync_action();
                return 0;
            case WM_DRAWITEM:
                if (l && reinterpret_cast<const DRAWITEMSTRUCT*>(l)->CtlType==ODT_BUTTON) {
                    app->paint_button(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));
                    return TRUE;
                }
                break;
            case WM_CTLCOLOREDIT:
            case WM_CTLCOLORSTATIC:
                if (app->single_selection && app->ui_edit_brush) {
                    const auto dc=reinterpret_cast<HDC>(w);
                    SetTextColor(dc,ui_text);
                    SetBkColor(dc,ui_editor);
                    return reinterpret_cast<LRESULT>(app->ui_edit_brush);
                }
                break;
            case WM_ERASEBKGND:
                return TRUE; // WM_PAINT renders the background with the frame.
            case WM_COMMAND:
                if (LOWORD(w)==primary_action_id && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==app->primary_action) app->primary();
                else if (LOWORD(w)==home_id && HIWORD(w)==BN_CLICKED) app->begin_close();
                else if (app->translation && LOWORD(w)==confirm_action_id && HIWORD(w)==BN_CLICKED &&
                    reinterpret_cast<HWND>(l)==app->confirm_action) {
                    app->confirm_translation();
                    SetFocus(window);
                }
                else if (app->translation && LOWORD(w)==automatic_toggle_id && HIWORD(w)==BN_CLICKED &&
                    reinterpret_cast<HWND>(l)==app->automatic_toggle) {
                    app->toggle_automatic();
                    app->sync_action();
                    SetFocus(window);
                }
                else if (app->translation_panels_visible() && HIWORD(w)==BN_CLICKED &&
                    ((LOWORD(w)==smaller_text_id && reinterpret_cast<HWND>(l)==app->smaller_text) ||
                    (LOWORD(w)==larger_text_id && reinterpret_cast<HWND>(l)==app->larger_text))) {
                    const int step = LOWORD(w)==smaller_text_id ? -text_point_step : text_point_step;
                    const int points = std::clamp(app->translation_text_points+step,min_text_points,max_text_points);
                    if (points!=app->translation_text_points) app->set_translation_font(points);
                    SetFocus(window);
                }
                // A user edit (not the app's own publish) marks the English
                // review area dirty so timer ticks cannot clobber a correction.
                else if (HIWORD(w)==EN_CHANGE && LOWORD(w)==source_text_id_base && !app->publishing_source_text)
                    app->translation_review_dirty=true;
                return 0;
            case WM_PAINT:
                app->paint();
                return 0;
            case WM_TIMER:
                if(w==2) app->service_ocr(); else if(w==1) app->tick();
                return 0;
            case WM_CLOSE:
                app->begin_close();
                return 0;
            case WM_HOTKEY:
                app->hotkey(static_cast<int>(w));
                return 0;
            case WM_KEYDOWN:
                if (w==VK_TAB && app->primary_enabled()) SetFocus(app->primary_action);
                else app->key(w);
                return 0;
            case WM_LBUTTONDOWN:
                SetFocus(window);
                app->begin_drag({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
                return 0;
            case WM_MOUSEMOVE:
                app->move_drag({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
                return 0;
            case WM_LBUTTONUP:
                app->end_drag({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
                return 0;
            case WM_CAPTURECHANGED:
                if(app->single_selection && app->dragging) app->frozen.reset();
                app->dragging = false;
                return 0;
            case WM_GETMINMAXINFO:
                if (app->single_selection) {
                    auto* info = reinterpret_cast<MINMAXINFO*>(l);
                    info->ptMinTrackSize.x = std::max(info->ptMinTrackSize.x,720L);
                    info->ptMinTrackSize.y = std::max(info->ptMinTrackSize.y,550L);
                }
                return 0;
            case WM_SIZE:
                if(app->single_selection) app->frozen.reset();
                app->dragging = false;
                ReleaseCapture();
                app->layout_text();
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            case WM_DESTROY:
                KillTimer(window, 1);
                KillTimer(window, 2);
                if (app->source) app->source->stop();
                PostQuitMessage(0);
                return 0;
            case WM_NCDESTROY:
                for (auto font : {app->ui_label,app->ui_heading,app->ui_title}) if (font) DeleteObject(font);
                app->ui_label=app->ui_heading=app->ui_title=nullptr;
                if (app->ui_edit_brush) DeleteObject(app->ui_edit_brush);
                app->ui_edit_brush=nullptr;
                app->paint_buffer.reset();
                if (app->translation_font) {
                    DeleteObject(app->translation_font);
                    app->translation_font=nullptr;
                }
                break;
            }
        }
    } catch (...) {
        // No allocation or throwing diagnostic work may cross the Win32 callback boundary.
        if (app) {
            KillTimer(window, 1);
            app->pipeline.reset();
            app->clear_outputs();
            app->dragging = false;
            ReleaseCapture();
            app->fatal_error = tr(L"Aray\u00fcz hatas\u0131: i\u015flem durduruldu. Esc ile \u00e7\u0131k\u0131n",L"Interface error: stopped. Press Esc to exit");
            app->sync_action();
            InvalidateRect(window, nullptr, FALSE);
        }
    }
    return DefWindowProcW(window, message, w, l);
}
// A focused native button routes keyboard shortcuts through the owner, too.
LRESULT CALLBACK action_procedure(HWND button, UINT message, WPARAM w, LPARAM l) noexcept {
    auto* app=reinterpret_cast<App*>(GetWindowLongPtrW(GetParent(button),GWLP_USERDATA));
    if (app && message==WM_KEYDOWN && (w==VK_RETURN || w==VK_TAB || w==VK_ESCAPE || w=='C' || w=='R' || w=='S' || w==VK_BACK)) {
        if (w==VK_RETURN && button==app->confirm_action)
            SendMessageW(app->window,WM_COMMAND,MAKEWPARAM(confirm_action_id,BN_CLICKED),reinterpret_cast<LPARAM>(button));
        else if (w==VK_RETURN) SendMessageW(app->window,WM_COMMAND,MAKEWPARAM(primary_action_id,BN_CLICKED),reinterpret_cast<LPARAM>(button));
        else if (w==VK_TAB) SetFocus(app->window);
        else SendMessageW(app->window,WM_KEYDOWN,w,l);
        return 0;
    }
    const auto original=(app && button==app->confirm_action) ? app->original_confirm_procedure :
        (app ? app->original_action_procedure : nullptr);
    return original ? CallWindowProcW(original,button,message,w,l) : DefWindowProcW(button,message,w,l);
}
LRESULT CALLBACK text_procedure(HWND control, UINT message, WPARAM w, LPARAM l) noexcept {
    if(message==WM_KEYDOWN && w==VK_ESCAPE) { SendMessageW(GetParent(control),WM_CLOSE,0,0); return 0; }
    const auto original=reinterpret_cast<WNDPROC>(GetWindowLongPtrW(control,GWLP_USERDATA));
    return original?CallWindowProcW(original,control,message,w,l):DefWindowProcW(control,message,w,l);
}
struct Target { DWORD pid; HWND window=nullptr;unsigned count=0; HWND requested=nullptr;bool matched=false; };
BOOL CALLBACK enumerate(HWND window,LPARAM value) { auto& t=*reinterpret_cast<Target*>(value); DWORD pid=0;GetWindowThreadProcessId(window,&pid);if(pid==t.pid && IsWindowVisible(window)){t.window=window;++t.count;if(window==t.requested)t.matched=true;}return TRUE; }
HWND verify_target(DWORD pid,std::uintptr_t selected) {
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);if(!process)throw std::runtime_error("Target process unavailable"); wchar_t path[32768];DWORD length=32768;const bool ok=QueryFullProcessImageNameW(process,0,path,&length)!=FALSE;CloseHandle(process);
    if(!ok || _wcsicmp(std::filesystem::path(std::wstring(path,length)).filename().c_str(),L"chiaki.exe")!=0)throw std::runtime_error("Target executable must be chiaki.exe");
    Target t{pid,nullptr,0,reinterpret_cast<HWND>(selected)};EnumWindows(enumerate,reinterpret_cast<LPARAM>(&t));if(selected){if(!t.matched)throw std::runtime_error("HWND is not a visible window of the verified target PID");return t.requested;}if(t.count!=1)throw std::runtime_error("Expected one visible target window; supply --hwnd");return t.window;
}
struct Runtime { HRESULT result=E_FAIL; ~Runtime(){if(SUCCEEDED(result))RoUninitialize();} };
void require(bool ok,const char* description) { if(!ok)throw std::runtime_error(description); }
void single_selection_test(App& a) {
    a.single_selection=true; a.mode=Mode::regions; a.config={}; a.config.content={0,0,1,1};
    a.sync_action();
    require(!a.action_ready(),"Single selection enabled without an image");
    a.accept(a.demo_frame());
    const auto first=a.displayed()->metadata().sequence_id;
    a.accept(a.demo_frame());
    require(!a.frozen && a.displayed()->metadata().sequence_id>first,"Selection froze on initial frame");
    require(a.mode==Mode::regions && a.config.content.width==1,"Single selection required content calibration");
    auto drag=[&](double left,double right) {
        const auto r=a.selectable();
        POINT start{static_cast<LONG>(r.x+r.w*left),static_cast<LONG>(r.y+r.h*.70)};
        POINT end{static_cast<LONG>(r.x+r.w*right),static_cast<LONG>(r.y+r.h*.95)};
        a.begin_drag(start); require(a.frozen!=nullptr,"Drag did not retain coordinate snapshot");
        const auto held=a.frozen->metadata().sequence_id;
        a.accept(a.demo_frame());
        require(a.displayed()->metadata().sequence_id==held,"Frame changed during drag");
        a.end_drag(end);
        require(!a.frozen && a.config.regions.size()==1,"Single drag retained extra regions/frozen image");
    };
    drag(.1,.9); const auto width=a.config.regions[0].width;
    drag(.3,.7);
    require(a.config.regions[0].width<width && a.action_ready(),"Replacement drag appended or lost selection");
    const auto r=a.selectable();
    POINT point{static_cast<LONG>(r.x+r.w*.5),static_cast<LONG>(r.y+r.h*.8)};
    a.begin_drag(point);a.end_drag(point);
    require(!a.frozen && a.config.regions.size()==1,"Tiny drag froze selection or erased prior area");
    a.begin_drag(point);
    SendMessageW(a.window,WM_SIZE,0,MAKELPARAM(1080,850));
    require(!a.dragging && !a.frozen && a.config.regions.size()==1,"Resize left a frozen drag or lost selection");
    a.local_engine=true;
    a.key(VK_RETURN);
    require(a.mode==Mode::regions && !a.pipeline.configured(),"Enter bypassed model startup readiness");
    a.local_readiness->store(1);
    const auto selection_view=a.viewport();
    a.primary();
    require(a.mode==Mode::running && a.pipeline.configured() && a.config.regions.size()==1,
        "Single start failed to configure one region");
    require(!IsWindowVisible(a.turkish_text) && !IsWindowVisible(a.larger_text) &&
        !IsWindowVisible(a.smaller_text),"OCR-only mode showed translation controls");
    const auto running_view=a.viewport();
    require(running_view.x==selection_view.x && running_view.y==selection_view.y &&
        running_view.w==selection_view.w && running_view.h==selection_view.h,
        "Starting moved or resized the preview");
    require(IsWindowEnabled(a.primary_action) && control_text(a.primary_action)==L"Alan\u0131 de\u011fi\u015ftir",
        "Running view did not expose the reselect action");
    InvalidateRect(a.window,nullptr,FALSE);
    UpdateWindow(a.window);
    require(a.paint_buffer.dc && GetPixel(a.paint_buffer.dc,5,5)==ui_surface,
        "The product shell was not drawn into its own paint buffer");
    a.invalidate_preview();
    RECT dirty{}, client{};
    GetClientRect(a.window,&client);
    require(GetUpdateRect(a.window,&dirty,FALSE) && dirty.top>=137 &&
        dirty.bottom<=viewer_layout(client,false).top-10,"Preview refresh invalidated the surrounding interface");
    a.primary();
    require(a.mode==Mode::regions && a.config.regions.empty() && !a.frozen && !a.action_ready(),
        "Reselect retained old region or froze the view");
    a.accept(a.demo_frame(800,600,5));
    require(a.config.regions.empty() && a.config.content.width==1 && !a.frozen,
        "Source change retained old calibration");
    // Restore the legacy internal multi-region contract harness, not a user flow.
    a.single_selection=false; a.local_engine=false; a.mode=Mode::content; a.config={}; a.preview.reset(); a.frozen.reset();
    a.pipeline.reset(); a.clear_outputs(); a.observed_session=0; a.observed_width=0; a.observed_height=0;
    a.observations=0; a.sync_action();
    std::cout<<"single_selection_checks=passed"<<std::endl;
}
void self_test(App& a) {
    auto key=[&](WPARAM value){SendMessageW(a.window,WM_KEYDOWN,value,0);};
    auto click=[&](){SendMessageW(a.window,WM_COMMAND,MAKEWPARAM(primary_action_id,BN_CLICKED),reinterpret_cast<LPARAM>(a.primary_action));};
    auto drag=[&](POINT first,POINT last){SendMessageW(a.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(first.x,first.y));SendMessageW(a.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(last.x,last.y));SendMessageW(a.window,WM_LBUTTONUP,0,MAKELPARAM(last.x,last.y));};
    auto select=[&](){const auto r=a.selectable();drag({static_cast<LONG>(r.x+r.w*.8),static_cast<LONG>(r.y+r.h*.8)},{static_cast<LONG>(r.x+r.w*.2),static_cast<LONG>(r.y+r.h*.2)});};
    require(!IsWindowEnabled(a.primary_action),"Action enabled before first frame");
    click(); require(a.mode==Mode::content,"Empty action changed phase");
    a.accept(a.demo_frame());
    require(!IsWindowEnabled(a.primary_action),"Action enabled without content");
    select();require(a.config.content.width>.59 && a.config.content.width<.61,"Backward content drag failed");
    require(IsWindowEnabled(a.primary_action),"Content action not enabled");
    SetFocus(a.primary_action);
    SendMessageW(a.primary_action,WM_KEYDOWN,VK_RETURN,0);
    require(a.mode==Mode::regions && GetFocus()==a.window,"Focused button Enter did not advance and restore focus");
    require(!IsWindowEnabled(a.primary_action),"Action enabled for zero regions");
    click(); require(a.mode==Mode::regions && !a.pipeline.configured(),"Disabled button started zero-region run");
    for(int i=0;i<4;++i) { select(); }
    require(a.config.regions.size()==3,"Three region cap failed");
    require(a.selection_preview && !a.live_thumbnails[0].pixels.empty() && a.thumbnails[0].pixels.empty() && a.events==0,"Immediate selection preview missing or mislabelled");
    key(VK_BACK);require(a.config.regions.size()==2,"Backspace failed");
    const auto r=a.selectable();drag({static_cast<LONG>(r.x+2),static_cast<LONG>(r.y+2)},{-10,-10});require(a.config.regions.size()==2,"Outside drag not rejected");
    const auto original=a.config.content;SetWindowPos(a.window,nullptr,0,0,820,700,SWP_NOMOVE|SWP_NOZORDER);require(a.config.content.width==original.width,"Viewport resize invalidated calibration");
    select();require(a.config.regions.size()==3,"Resized viewport selection failed");
    SetFocus(a.primary_action); click();
    require(a.pipeline.configured() && a.mode==Mode::running && GetFocus()==a.window,"Button configuration/focus failed");
    require(a.selection_preview && !IsWindowEnabled(a.primary_action),"Running should retain frozen preview until first live frame");
    for(int i=0;i<16;++i) { a.tick(); Sleep(30); }
    require(a.events == 3, "Expected one stable event per selected region");
    require(!a.selection_preview && std::all_of(a.thumbnails.begin(), a.thumbnails.end(), [](const Thumbnail& t) { return !t.pixels.empty(); }), "Stable crop previews missing");
    const auto stable_events = a.events;
    for (int i = 0; i < 12; ++i) { a.tick(); Sleep(30); }
    require(a.events == stable_events, "Unchanged input emitted again");
    // Fast-changing padded frames must refresh live cards without replacing stable snapshots.
    const auto stable_pixels=a.thumbnails[0].pixels;
    const auto stable_sequence=a.thumbnails[0].sequence;
    const auto live_before=a.live_sequence;
    auto generated=a.preview->metadata();
    generated.stride=generated.width*4+16;
    generated.acquired_at=a.live_sample_time;
    auto changing_frame=[&](unsigned color,std::chrono::milliseconds elapsed) {
        generated.sequence_id=++a.sequence;
        generated.acquired_at+=elapsed;
        std::vector<std::byte> pixels(generated.stride*generated.height,std::byte{99});
        for(std::size_t y=0;y<generated.height;++y)
            std::fill_n(pixels.data()+y*generated.stride,generated.width*4,static_cast<std::byte>(color));
        return Frame::copy(generated,pixels);
    };
    a.accept(changing_frame(20,std::chrono::milliseconds(50)));
    require(a.live_sequence==live_before,"Live preview ignored 100ms cadence");
    for(int i=0;i<8;++i) {
        const unsigned color=i%2?200:20;
        a.accept(changing_frame(color,std::chrono::milliseconds(100)));
        require(a.live_sequence==generated.sequence_id && a.live_thumbnails[0].sequence==generated.sequence_id,
            "Changing live preview did not advance frame sequence");
        const auto& live=a.live_thumbnails[0];
        require(!live.pixels.empty() && live.pixels.front()==static_cast<std::byte>(color) && live.pixels.back()==static_cast<std::byte>(color),
            "Live preview sampling ignored padded stride or newest pixels");
        require(live.width<=140 && live.height<=110 && live.pixels.size()<=140*110*4,"Live preview memory bound exceeded");
        require(a.events==stable_events && a.thumbnails[0].sequence==stable_sequence && a.thumbnails[0].pixels==stable_pixels,
            "Live preview changed stable snapshot or emitted an unstable event");
    }
    key('R');require(a.frozen!=nullptr,"R did not freeze");
    select(); SetFocus(a.primary_action); SendMessageW(a.primary_action,WM_KEYDOWN,'C',0);
    require(a.mode==Mode::content && a.config.content.width==0,"Focused button C did not recalibrate");
    select(); key(VK_RETURN); select();
    SetFocus(a.primary_action); SendMessageW(a.primary_action,WM_KEYDOWN,'R',0);
    require(a.mode==Mode::regions && a.config.regions.empty(),"Focused button R did not clear regions");
    select(); require(GetFocus()==a.window,"Preview drag did not restore parent keyboard focus");
    a.accept(a.demo_frame(800,500));require(a.mode==Mode::content && a.config.regions.empty() && a.config.content.width==0 && !a.pipeline.configured(),"Geometry change during edit not invalidated");
    require(a.live_thumbnails[0].pixels.empty() && a.thumbnails[0].pixels.empty(),"Geometry change retained old preview cards");
    select();key(VK_RETURN);select();key(VK_RETURN);a.accept(a.demo_frame(800,500,2));require(a.mode==Mode::content && !a.pipeline.configured(),"Session change not invalidated");
    select(); key(VK_RETURN);
    require(!IsWindowEnabled(a.primary_action),"Zero-region action should remain disabled");
    click(); require(a.mode==Mode::regions,"Zero-region command bypassed guard");
    key(VK_RETURN);
    require(!a.pipeline.configured() && a.config.regions.empty() && a.mode == Mode::regions, "Enter skipped region selection");
    key(VK_RETURN); require(a.mode==Mode::regions,"Repeated Enter skipped region selection");
    UpdateWindow(a.window);std::cout<<"Synthetic owned-window selection self-test passed; no WGC; observations="<<a.observations<<" stable_events="<<a.events<<std::endl;
}
// Integration checks gate the worker explicitly. Timeouts below are deadlock
// guards, never assumptions about OCR or scheduling speed.
struct FakeOcrState {
    std::mutex mutex;
    std::condition_variable changed;
    unsigned started=0, permits=0;
    std::string text="First line\nSecond line";
    OcrStatus status=OcrStatus::success;
    bool hold_cleanup=false, release_cleanup=false;
    std::thread::id owner=std::this_thread::get_id();
};
class UiFakeProvider final:public OcrProvider {
public:
    explicit UiFakeProvider(std::shared_ptr<FakeOcrState> state):state_(std::move(state)) {
        if(std::this_thread::get_id()==state_->owner) throw std::runtime_error("Provider constructed on UI thread");
    }
    ~UiFakeProvider() override {
        std::unique_lock lock(state_->mutex);
        state_->changed.wait_for(lock,std::chrono::seconds(5),[&]{return !state_->hold_cleanup || state_->release_cleanup;});
    }
    OcrResult recognize(const OcrInput& input,std::stop_token stop,std::chrono::steady_clock::time_point) override {
        std::stop_callback callback(stop,[&]{state_->changed.notify_all();});
        std::unique_lock lock(state_->mutex);
        ++state_->started; state_->changed.notify_all();
        state_->changed.wait(lock,[&]{return state_->permits || stop.stop_requested();});
        if(stop.stop_requested()) return {input.identity,OcrStatus::cancelled,{}};
        --state_->permits;
        return {input.identity,state_->status,state_->status==OcrStatus::success?state_->text:std::string{}};
    }
private:
    std::shared_ptr<FakeOcrState> state_;
};
template<class Predicate> void pump_until(Predicate ready) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while(!ready()) {
        require(std::chrono::steady_clock::now()<deadline,"UI integration wait timed out");
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if(msg.message!=WM_QUIT) {TranslateMessage(&msg);DispatchMessageW(&msg);}
        }
        MsgWaitForMultipleObjects(0,nullptr,FALSE,5,QS_ALLINPUT);
    }
}
std::wstring control_text(HWND control) {
    const int size=GetWindowTextLengthW(control);
    std::wstring value(static_cast<std::size_t>(size)+1,L'\0');
    GetWindowTextW(control,value.data(),size+1); value.resize(static_cast<std::size_t>(size)); return value;
}
void configure_demo_regions(App& a) {
    a.frozen.reset(); a.config={1,960,600,{0,0,1,1},{{80.0/960,420.0/600,800.0/960,100.0/600}}};
    a.pipeline.configure(a.config); a.mode=Mode::running;
    a.configure_ocr();
    a.sync_action();
}
void three_region_ocr_test(App& a) {
    auto state=std::make_shared<FakeOcrState>();
    a.ocr=std::make_unique<OcrScheduler>([state]{return std::make_unique<UiFakeProvider>(state);});
    configure_demo_regions(a);
    a.config.regions.resize(3,a.config.regions.front());
    a.pipeline.configure(a.config); a.ocr->configure(1,a.pipeline.generation(),3);
    a.observed_session=1; a.observed_width=960; a.observed_height=600;
    const auto initial_events=a.events;
    const auto acquired=std::chrono::steady_clock::now();
    unsigned sample=0;
    auto stable_batch=[&](std::byte shade) {
        for(unsigned i=0;i<4;++i) {
            std::vector<std::byte> pixels(960*600*4,shade);
            FrameMetadata metadata{1,++a.sequence,acquired+std::chrono::milliseconds(100*sample++),960,600,960*4,
                PixelFormat::bgra8,ColorSpace::srgb_sdr,{}};
            a.accept(Frame::copy(metadata,pixels));
        }
    };
    stable_batch(std::byte{30});
    {
        std::unique_lock lock(state->mutex);
        require(state->changed.wait_for(lock,std::chrono::seconds(5),[&]{return state->started==1;}),"Three-region provider did not start");
    }
    require(a.events==initial_events+3,"OCR-enabled first batch did not admit all three regions");
    // No worker gate is opened. A new eligible batch must still fit the crop
    // ledger: retaining even one old pipeline crop prevents three-slot admission.
    stable_batch(std::byte{200});
    require(a.events==initial_events+6,"OCR integration retained a pipeline crop across the next batch");
    for(std::size_t i=0;i<3;++i) {
        const auto region=a.ocr->region_state(i);
        require(region.phase==OcrPhase::pending && region.identity.sequence_id==a.sequence,"Three-region latest identities did not advance together");
        require(a.thumbnails[i].sequence==a.sequence,"Stable preview did not copy the newest three-region batch");
    }
    require(a.ocr->image_bytes_in_use()>0 && a.ocr->image_bytes_in_use()<=4*800*100,"OCR grayscale bound exceeded across replacement");
    a.mode=Mode::regions; a.config.regions.clear(); a.clear_outputs(); a.ocr->request_shutdown();
    pump_until([&]{return a.ocr->shutdown_complete();});
    a.ocr.reset();
    std::cout<<"Generated OCR-enabled three-region pipeline test passed; stable_batches=2 no retained pipeline crops"<<std::endl;
}
void subtitle_ui_test(App& a) {
    auto state=std::make_shared<FakeOcrState>();
    const auto origin=std::chrono::steady_clock::now();
    auto elapsed=std::make_shared<std::atomic<std::int64_t>>(0);
    OcrSchedulerOptions options;
    options.admission_policy=OcrAdmissionPolicy::subtitle_latest_pending;
    options.max_recognition_age=std::chrono::milliseconds(1500);
    options.display_ttl=std::chrono::milliseconds(1500);
    options.now=[origin,elapsed]{return origin+std::chrono::milliseconds(elapsed->load());};
    a.subtitle_mode=true; a.clear_outputs();
    a.presentation_now=options.now;
    a.ocr=std::make_unique<OcrScheduler>([state]{return std::make_unique<UiFakeProvider>(state);},options);
    configure_demo_regions(a);
    a.observed_session=1; a.observed_width=960; a.observed_height=600;
    const auto initial_events=a.events;
    FramePtr latest;
    for(unsigned sample=0;sample<8;++sample) {
        elapsed->store(sample*100);
        // Constant generated subtitle patch, continuously changing ROI background.
        std::vector<std::byte> pixels(960*600*4,sample%2?std::byte{210}:std::byte{20});
        for(std::size_t y=450;y<470;++y) for(std::size_t x=150;x<750;++x)
            std::fill_n(pixels.data()+(y*960+x)*4,4,std::byte{255});
        latest=Frame::copy({1,++a.sequence,options.now(),960,600,960*4,
            PixelFormat::bgra8,ColorSpace::srgb_sdr,{}},pixels);
        a.accept(latest);
        if(sample==0) {
            std::unique_lock lock(state->mutex);
            require(state->changed.wait_for(lock,std::chrono::seconds(5),[&]{return state->started==1;}),"Subtitle UI provider did not start");
        }
    }
    require(a.events==initial_events,"Moving-background UI fixture unexpectedly stabilized");
    require(a.subtitle_sequence==a.sequence-1,"Subtitle UI sampling did not use independent 250ms interval");
    const auto sampled=a.subtitle_sequence;
    a.sample_subtitle(*latest); a.sample_subtitle(*a.preview);
    require(a.subtitle_sequence==sampled,"Duplicate source sequence was sampled twice");
    { std::lock_guard lock(state->mutex); ++state->permits; }
    state->changed.notify_all();
    pump_until([&]{a.service_ocr();return a.ocr->region_state(0).status==OcrStatus::success;});
    require(control_text(a.source_text[0])==L"First line\r\nSecond line","Active subtitle result starved under newer frames");
    require(a.ocr->region_state(0).work_pending,"Accepted subtitle did not retain newer pending-work metadata");
    require(a.ocr_status(0).find(L"700 ms")!=std::wstring::npos,"Subtitle source age missing from status");
    const auto first_display=a.subtitle_presentation->region_state(0);
    require(first_display.phase==SubtitlePresentationPhase::provisional && first_display.displayed_identity &&
        a.presentation_status(0).find(L"\u0130lk okuma #"+std::to_wstring(first_display.displayed_identity->sequence_id))==0,
        "First subtitle observation lacked provisional displayed provenance");
    require(!a.live_thumbnails[0].pixels.empty() && a.thumbnails[0].pixels.empty(),"Subtitle mode coupled independent preview cards");
    auto await_started=[&](unsigned count) {
        std::unique_lock lock(state->mutex);
        require(state->changed.wait_for(lock,std::chrono::seconds(5),[&]{return state->started>=count;}),"Subtitle provider did not start next input");
    };
    auto complete=[&](std::uint64_t sequence,std::string text,OcrStatus status=OcrStatus::success) {
        {std::lock_guard lock(state->mutex);state->text=std::move(text);state->status=status;++state->permits;}
        state->changed.notify_all();
        pump_until([&]{a.service_ocr(); const auto view=a.ocr->region_state(0); return view.identity.sequence_id==sequence && view.status==status;});
    };
    await_started(2); complete(sampled,"First line\nSecond line");
    require(a.presentation_status(0).find(L"\u0130ki okumada ayn\u0131 #"+std::to_wstring(sampled))==0,
        "Two separately acquired readings did not label temporal agreement");
    unsigned calls=2;
    auto observation=[&](std::int64_t time,std::string text,OcrStatus status=OcrStatus::success) {
        elapsed->store(time);
        auto metadata=latest->metadata(); metadata.sequence_id=++a.sequence; metadata.acquired_at=options.now();
        a.accept(Frame::copy(metadata,latest->pixels()));
        await_started(++calls); complete(metadata.sequence_id,std::move(text),status);
    };
    observation(900,"");
    require(control_text(a.source_text[0])==L"First line\r\nSecond line" &&
        a.presentation_status(0).find(L"#"+std::to_wstring(sampled)+L" / 300 ms")!=std::wstring::npos &&
        a.ocr_status(0).find(L"Son OCR bo\u015f #"+std::to_wstring(a.sequence))==0,
        "One empty reading erased fresh text or confused raw/displayed provenance");
    observation(1200,"",OcrStatus::unavailable);
    require(!control_text(a.source_text[0]).empty() && a.ocr_status(0)==L"OCR motoru veya modeli kullan\u0131lam\u0131yor",
        "Failure erased fresh text or hid raw failure context");
    observation(1500,"");
    require(!control_text(a.source_text[0]).empty(),"Failure incorrectly voted as the second empty reading");
    observation(1800,"");
    require(control_text(a.source_text[0]).empty() && a.presentation_status(0)==L"Kaynak metin yok",
        "Two consecutive empty readings did not clear the source control");
    observation(2100,"Fresh subtitle");
    // Advancing only the fake clock tests no-frame expiry without sleeping.
    elapsed->store(3600); a.service_ocr();
    require(control_text(a.source_text[0]).empty() && a.ocr->region_state(0).status==OcrStatus::expired,"No-frame subtitle TTL did not clear the source control");
    a.key('R');
    require(control_text(a.source_text[0]).empty() && !a.subtitle_sampled,"Recalibration retained subtitle sample state");
    a.ocr->request_shutdown(); pump_until([&]{return a.ocr->shutdown_complete();}); a.ocr.reset();
    a.subtitle_mode=false;
    a.presentation_now=[] {return std::chrono::steady_clock::now();};
    std::cout<<"Generated experimental subtitle UI test passed; moving_background=1 temporal_agreement=1 retained_empty=1 retained_failure=1 two_empty_clear=1 provenance=1 no_frame_expiry=1 no WGC or game-quality claim"<<std::endl;
}
void ocr_self_test(App& a) {
    auto state=std::make_shared<FakeOcrState>();
    a.ocr=std::make_unique<OcrScheduler>([state]{return std::make_unique<UiFakeProvider>(state);});
    configure_demo_regions(a);
    auto submit=[&] {
        auto frame=a.demo_frame();
        std::vector<RegionUpdate> batch;
        batch.push_back({0,a.pipeline.generation(),{80,420,800,100},crop_frame(*frame,{80,420,800,100})});
        a.ocr->submit(std::move(batch)); a.sync_ocr_text();
    };
    auto await_started=[&](unsigned count) {
        std::unique_lock lock(state->mutex);
        require(state->changed.wait_for(lock,std::chrono::seconds(5),[&]{return state->started>=count;}),"Fake provider did not start");
    };
    auto complete=[&](std::string text,OcrStatus status=OcrStatus::success) {
        { std::lock_guard lock(state->mutex); state->text=std::move(text); state->status=status; ++state->permits; }
        state->changed.notify_all();
        pump_until([&]{a.service_ocr();return a.ocr->region_state(0).phase==OcrPhase::terminal;});
    };
    submit(); await_started(1);
    require(control_text(a.source_text[0]).empty() && a.ocr_status(0)==L"OCR i\u015fleniyor","Pending UI state missing");
    complete("First line\nSecond line");
    require(control_text(a.source_text[0])==L"First line\r\nSecond line","Multiline source text missing");
    submit(); await_started(2);
    require(control_text(a.source_text[0]).empty(),"Pending update displayed obsolete text");
    complete("First line\nSecond line");
    require(!control_text(a.source_text[0]).empty(),"Deduplicated result did not restore current text");
    submit(); await_started(3); complete("");
    require(control_text(a.source_text[0]).empty() && a.ocr_status(0)==L"Metin bulunamad\u0131","Empty success did not clear UI");
    submit(); await_started(4); complete("",OcrStatus::unavailable);
    require(control_text(a.source_text[0]).empty() && a.ocr_status(0)==L"OCR motoru veya modeli kullan\u0131lam\u0131yor","Safe failure state missing");
    submit(); await_started(5);
    a.key('R');
    require(control_text(a.source_text[0]).empty() && a.mode==Mode::regions,"R did not invalidate OCR");
    pump_until([&]{a.service_ocr(); return a.ocr->image_bytes_in_use()==0;});
    require(control_text(a.source_text[0]).empty(),"Cancelled obsolete completion reached UI");
    configure_demo_regions(a);
    submit(); await_started(6);
    {std::lock_guard lock(state->mutex);state->hold_cleanup=true;}
    // Mirror callback fatal cleanup while a configured run is active. Polling
    // and paint must never query the now-reset scheduler's removed regions.
    a.clear_outputs(); a.fatal_error=L"Synthetic UI failure";
    a.sync_ocr_text(); a.service_ocr();
    require(a.ocr_status(0)==L"OCR durduruldu","Fatal state queried invalidated OCR regions");
    InvalidateRect(a.window,nullptr,FALSE); UpdateWindow(a.window);
    require(control_text(a.source_text[0]).empty(),"Fatal cleanup retained source text");
    // Esc from a focused read-only edit must enter the same asynchronous close.
    SetFocus(a.source_text[0]); SendMessageW(a.source_text[0],WM_KEYDOWN,VK_ESCAPE,0);
    require(a.closing && IsWindow(a.window),"Close destroyed a still-owned OCR worker");
    require(SendMessageW(a.window,WM_NULL,0,0)==0,"Closing window stopped processing messages");
    {std::lock_guard lock(state->mutex);state->release_cleanup=true;}
    state->changed.notify_all();
    pump_until([&]{a.service_ocr();return !IsWindow(a.window);});
    require(a.ocr->shutdown_complete(),"UI destroyed before worker cleanup completed");
    std::cout<<"Generated fake-provider OCR UI self-test passed; no real engine or WGC; calls=6"<<std::endl;
}
// Generated scripted fake translation provider. It mirrors the gated fake OCR
// provider: construction happens on the scheduler worker thread, the fixture
// decides when each reply is released, and no network, credential or real
// provider is involved. Its replies are synthetic Turkish strings invented for
// this suite; they are never real translation quality evidence.
struct FakeTranslationState {
    std::mutex mutex;
    std::condition_variable changed;
    unsigned started=0, permits=0;
    std::string text="Macera ba\xC5\x9Fl\xC4\xB1yor.";
    TranslationStatus status=TranslationStatus::success;
    // Interactive simulated launches reply immediately; fixtures gate replies.
    bool hold_cleanup=false, release_cleanup=false, immediate=false;
    std::vector<TranslationInput> submitted;
    std::thread::id owner=std::this_thread::get_id();
};
// Exact-match synthetic pairs for generated demo text only; anything else gets
// an honest labeled placeholder, never a presented-as-real translation.
std::string simulated_reply(const std::string& english) {
    if(english=="Welcome to the adventure.\nFind the hidden key.")
        return "Maceraya ho\xC5\x9F" " geldiniz.\nGizli anahtar\xC4\xB1 bulun.";
    if(english=="The gate is open.") return "Kap\xC4\xB1 a\xC3\xA7\xC4\xB1k.";
    if(english=="Find the hidden key.") return "Gizli anahtar\xC4\xB1 bulun.";
    return "[Sim\xC3\xBCle \xC3\xA7" "eviri] "+english;
}
class UiFakeTranslationProvider final:public TranslationProvider {
public:
    explicit UiFakeTranslationProvider(std::shared_ptr<FakeTranslationState> state):state_(std::move(state)) {
        if(std::this_thread::get_id()==state_->owner) throw std::runtime_error("Translation provider constructed on UI thread");
    }
    ~UiFakeTranslationProvider() override {
        std::unique_lock lock(state_->mutex);
        state_->changed.wait_for(lock,std::chrono::seconds(5),[&]{return !state_->hold_cleanup || state_->release_cleanup;});
    }
    TranslationResult translate(const TranslationInput& input,std::stop_token stop,std::chrono::steady_clock::time_point) override {
        std::stop_callback callback(stop,[&]{state_->changed.notify_all();});
        std::unique_lock lock(state_->mutex);
        ++state_->started;
        state_->submitted.push_back(input);
        state_->changed.notify_all();
        if(!state_->immediate)
            state_->changed.wait(lock,[&]{return state_->permits || stop.stop_requested();});
        if(stop.stop_requested()) return {input.identity,TranslationStatus::cancelled,{}};
        if(!state_->immediate) --state_->permits;
        if(state_->immediate) return {input.identity,TranslationStatus::success,simulated_reply(input.source_text)};
        return {input.identity,state_->status,state_->status==TranslationStatus::success?state_->text:std::string{}};
    }
private:
    std::shared_ptr<FakeTranslationState> state_;
};
// The translation fixture ends with the app window closed by its own
// orderly-shutdown check; rebuild the generated window for a following legacy
// self-test that still needs controls.
void recreate_window(App& a) {
    a.closing=false; a.fatal_error=nullptr; a.window=nullptr; a.primary_action=nullptr;
    a.turkish_text=nullptr; a.confirm_action=nullptr; a.automatic_toggle=nullptr;
    a.smaller_text=nullptr; a.larger_text=nullptr;
    a.source_text={}; a.original_action_procedure=nullptr; a.original_confirm_procedure=nullptr;
    a.mode=Mode::content;
    if(!CreateWindowW(L"CompanionRegionsDebugM3",L"Oyun \u00c7eviri Yard\u0131mc\u0131s\u0131 - B\u00f6lge Se\u00e7imi",
        WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1080,850,nullptr,nullptr,GetModuleHandleW(nullptr),&a))
        throw std::runtime_error("Generated window re-creation failed");
    ShowWindow(a.window,SW_SHOW); UpdateWindow(a.window);
}
void translation_ui_test(App& a, bool print_timing) {
    // Generated owned-window translation fixture: the app's own window plus two
    // gated fake providers (OCR and translation). No capture, engine, network
    // or PS5 evidence is involved, and no reply here is real translation
    // quality. One injected monotonic clock drives both schedulers so
    // freshness, expiry and pending states stay deterministic.
    a.single_selection=true;
    auto ocr_state=std::make_shared<FakeOcrState>();
    auto translation_state=std::make_shared<FakeTranslationState>();
    const auto origin=std::chrono::steady_clock::now();
    a.viewer_timing=std::make_unique<ViewerTiming>(origin);
    auto elapsed=std::make_shared<std::atomic<std::int64_t>>(0);
    auto fixture_now=[origin,elapsed]{return origin+std::chrono::milliseconds(elapsed->load());};
    OcrSchedulerOptions ocr_options;
    ocr_options.now=fixture_now;
    TranslationSchedulerOptions translation_options;
    translation_options.now=fixture_now;
    // The scheduler-side flags stay permissive; the app's explicit opt-in
    // toggle gates every automatic submission.
    translation_options.automatic_admission_enabled=true;
    translation_options.automatic_min_source_bytes=12;
    translation_options.provider_identity="simulated-fixture-v1";
    a.ocr=std::make_unique<OcrScheduler>([ocr_state]{return std::make_unique<UiFakeProvider>(ocr_state);},ocr_options);
    a.translation_now=fixture_now;
    a.translation_max_admission_age=translation_options.max_admission_age;
    a.translation_min_source_bytes=translation_options.automatic_min_source_bytes;
    a.translation_max_source_bytes=translation_options.max_source_bytes;
    a.translation=std::make_unique<TranslationScheduler>([translation_state]{return std::make_unique<UiFakeTranslationProvider>(translation_state);},translation_options);
    a.translation_simulated=true;
    a.translation_context_on=true;
    a.preview=a.demo_frame();
    configure_demo_regions(a);
    require(a.turkish_text && a.confirm_action && a.automatic_toggle,"Translation controls missing from the generated window");
    require(control_text(a.automatic_toggle)==L"Otomatik \u00e7eviri: KAPALI","Automatic opt-in control not visible in Turkish");
    require(a.translation_banner()==L"\u00c7eviri: S\u0130M\u00dcLE sa\u011flay\u0131c\u0131 (sahte yan\u0131tlar) \u00b7 Ba\u011flam: a\u00e7\u0131k",
        "Launch-bound provider/context banner missing");
    require(a.translation->region_state().phase==TranslationPhase::waiting &&
        a.translation->confirmed_history_size()==0,"Fresh selection did not start from an empty translation view");
    unsigned ocr_calls=0;
    auto ocr_observe=[&](std::int64_t time,const std::string& text) {
        elapsed->store(time);
        { std::lock_guard lock(ocr_state->mutex); ocr_state->text=text; ocr_state->status=OcrStatus::success; }
        std::vector<std::byte> pixels(8*4*4,std::byte{30});
        FrameMetadata metadata{1,++a.sequence,fixture_now(),8,4,32,PixelFormat::bgra8,ColorSpace::srgb_sdr,{}};
        std::vector<RegionUpdate> batch;
        batch.push_back({0,a.pipeline.generation(),{0,0,8,4},crop_frame(*Frame::copy(metadata,pixels),{0,0,8,4})});
        a.ocr->submit(std::move(batch));
        ++ocr_calls;
        a.sync_ocr_text();
    };
    auto await_ocr_started=[&](unsigned count) {
        std::unique_lock lock(ocr_state->mutex);
        require(ocr_state->changed.wait_for(lock,std::chrono::seconds(5),[&]{return ocr_state->started>=count;}),
            "Fake OCR provider did not start");
    };
    auto release_ocr=[&] {
        { std::lock_guard lock(ocr_state->mutex); ++ocr_state->permits; }
        ocr_state->changed.notify_all();
    };
    auto await_ocr_terminal=[&] {
        pump_until([&]{a.service_ocr();
            const auto state=a.ocr->region_state(0);
            return state.phase==OcrPhase::terminal && state.status==OcrStatus::success &&
                state.identity.sequence_id==a.sequence; });
    };
    auto observe=[&](std::int64_t time,const std::string& text) {
        ocr_observe(time,text);
        await_ocr_started(ocr_calls);
        release_ocr();
        await_ocr_terminal();
    };
    auto await_translation_started=[&](unsigned count) {
        std::unique_lock lock(translation_state->mutex);
        require(translation_state->changed.wait_for(lock,std::chrono::seconds(5),[&]{return translation_state->started>=count;}),
            "Fake translation provider did not start");
    };
    auto release_translation=[&] {
        { std::lock_guard lock(translation_state->mutex); ++translation_state->permits; }
        translation_state->changed.notify_all();
    };
    auto script_translation=[&](std::string text,TranslationStatus status=TranslationStatus::success) {
        std::lock_guard lock(translation_state->mutex);
        translation_state->text=std::move(text); translation_state->status=status;
    };
    auto translation_calls=[&] { std::lock_guard lock(translation_state->mutex); return translation_state->started; };
    auto submitted_inputs=[&] { std::lock_guard lock(translation_state->mutex); return translation_state->submitted; };
    auto click_button=[&](HWND button,int id) {
        SendMessageW(a.window,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(button));
    };

    // (a) One selection -> OCR -> English shown, then an explicit review-then-
    // confirm translation shows the Turkish, both multiline.
    const std::string first_english="The gate is open.\nBring the torch.";
    const std::wstring expected_turkish=
        L"Kap\u0131 a\u00e7\u0131k.\r\nMe\u015faleyi getir.\r\n\u00c7\u011e\u0130\u00d6\u015e\u00dc \u00e7\u011f\u0131\u00f6\u015f\u00fc\r\n"
        L"Bu sat\u0131r dar pencerede okunabilmesi i\u00e7in birden fazla sat\u0131ra b\u00f6l\u00fcnecek kadar uzun.";
    auto provider_turkish=expected_turkish;
    std::erase(provider_turkish,L'\r');
    const auto first_turkish=App::narrow_text(provider_turkish);
    observe(50,first_english);
    require(control_text(a.source_text[0])==L"The gate is open.\r\nBring the torch.",
        "English review area missing the generated OCR text");
    require(IsWindowEnabled(a.confirm_action),"Confirm action not enabled for a fresh successful source");
    const auto calls_before_confirm=translation_calls();
    script_translation(first_turkish);
    click_button(a.confirm_action,confirm_action_id);
    {
        // 35f63a0: the accepted submission instantly publishes an empty pending
        // view; displayed Turkish and its metadata clear on every admission.
        const auto pending=a.translation->region_state();
        require(pending.phase==TranslationPhase::pending && pending.work_pending && !pending.status &&
            pending.identity.sequence_id==a.sequence && pending.text_utf8.empty() &&
            !pending.acquired_at && !pending.display_expires_at && !pending.from_cache,
            "Accepted confirmation did not clear the displayed Turkish into a pending view");
    }
    require(control_text(a.turkish_text).empty(),"Pending admission retained the previous Turkish text");
    require(a.translation_status()==L"\u00c7eviri yap\u0131l\u0131yor; birka\u00e7 saniye s\u00fcrebilir","Pending status copy missing");
    await_translation_started(calls_before_confirm+1);
    {
        const auto submitted=submitted_inputs();
        require(submitted.size()==1 && submitted.back().admission==TranslationAdmission::confirmed_source &&
            submitted.back().identity.source_revision==0 && submitted.back().source_text==first_english &&
            submitted.back().context.empty(),
            "Confirmed submission was not the exact normalized observation text");
    }
    elapsed->store(75);
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success; });
    require(control_text(a.turkish_text)==expected_turkish,
        "Turkish multiline area missing the synthetic translation");
    {
        const auto& trace=a.viewer_timing->events;
        require(trace.size()==4 && trace[0].name=="ocr_poll" && trace[1].name=="translation_submit" &&
            trace[2].name=="translation_poll" && trace[3].name=="translation_control_set",
            "Timing trace missed or reordered the first delivery stages");
        require(std::all_of(trace.begin(),trace.end(),[&](const auto& event) {
            return event.identity==trace.front().identity && event.acquired_us==50000;
        }),"Timing trace lost the source identity or acquisition time");
        require(trace[0].observed_us==50000 && trace[1].observed_us==50000 &&
            trace[2].observed_us==75000 && trace[3].observed_us==75000 &&
            trace[1].status==1 && trace[3].detail==0,"Timing trace used an incorrect stage timestamp or result");
    }
    require(a.translation->confirmed_history_size()==1,"Confirmed source did not enter the confirmed history");
    auto font_height = [](HWND control) {
        const auto font = reinterpret_cast<HFONT>(SendMessageW(control,WM_GETFONT,0,0));
        LOGFONTW details{};
        require(font && GetObjectW(font,sizeof(details),&details)==sizeof(details) &&
            std::wstring_view(details.lfFaceName)==L"Segoe UI","Translation editor font missing");
        return -details.lfHeight;
    };
    const int original_height = font_height(a.turkish_text);
    require(a.translation_text_points==16 && font_height(a.source_text[0])==original_height &&
        IsWindowVisible(a.smaller_text) && IsWindowVisible(a.larger_text),"Translation readability controls missing");
    click_button(a.larger_text,larger_text_id);
    require(font_height(a.turkish_text)>original_height &&
        font_height(a.turkish_text)==font_height(a.source_text[0]),"Increasing text size did not update both editors");
    for (int points=18;points<=max_text_points;points+=text_point_step)
        click_button(a.larger_text,larger_text_id);
    require(a.translation_text_points==max_text_points && !IsWindowEnabled(a.larger_text),"Maximum text size was not enforced");
    require(SendMessageW(a.turkish_text,EM_GETLINECOUNT,0,0)>4,"Long translation did not wrap at maximum text size");
    for (int points=max_text_points;points>=min_text_points;points-=text_point_step)
        click_button(a.smaller_text,smaller_text_id);
    require(a.translation_text_points==min_text_points && !IsWindowEnabled(a.smaller_text),"Minimum text size was not enforced");
    click_button(a.larger_text,larger_text_id);
    click_button(a.larger_text,larger_text_id);
    require(font_height(a.turkish_text)==original_height,"Text size did not return to its original value");
    auto bounds = [](HWND control) {
        RECT rect{};
        require(GetWindowRect(control,&rect)!=FALSE,"Could not read translation control bounds");
        return rect;
    };
    const auto original_window = bounds(a.window);
    const auto original_editor = bounds(a.turkish_text);
    const auto selection = a.config.regions.front();
    const auto generation = a.pipeline.generation();
    require(SetWindowPos(a.window,nullptr,0,0,720,550,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=FALSE,
        "Could not resize the generated viewer");
    const auto english_bounds = bounds(a.source_text[0]);
    const auto turkish_bounds = bounds(a.turkish_text);
    RECT client{};
    GetClientRect(a.window,&client);
    MapWindowPoints(a.window,nullptr,reinterpret_cast<POINT*>(&client),2);
    require(english_bounds.left>=client.left && english_bounds.right<turkish_bounds.left &&
        english_bounds.bottom==turkish_bounds.bottom && turkish_bounds.right<=client.right &&
        turkish_bounds.bottom<=client.bottom && turkish_bounds.bottom-turkish_bounds.top>=116 &&
        original_editor.bottom-original_editor.top>turkish_bounds.bottom-turkish_bounds.top &&
        bounds(a.smaller_text).left>=turkish_bounds.left && bounds(a.larger_text).right<=turkish_bounds.right &&
        bounds(a.automatic_toggle).right<=client.right,"Resized translation controls overlap or leave the client area");
    const auto preview = a.viewport();
    require(preview.w>0 && preview.h>0 && client.top+preview.y+preview.h<=bounds(a.larger_text).top &&
        a.pipeline.generation()==generation && a.config.regions.size()==1 &&
        a.config.regions.front().x==selection.x && a.config.regions.front().y==selection.y &&
        a.config.regions.front().width==selection.width && a.config.regions.front().height==selection.height,
        "Resizing overlapped the game preview or changed the OCR selection");
    require(SetWindowPos(a.window,nullptr,0,0,original_window.right-original_window.left,original_window.bottom-original_window.top,
        SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=FALSE,"Could not restore the generated viewer size");
    require(control_text(a.turkish_text)==expected_turkish && control_text(a.source_text[0])==L"The gate is open.\r\nBring the torch." &&
        translation_calls()==calls_before_confirm+1,"Text size or resize changed the displayed text or submitted a translation");
    // Correction: an edited confirmation advances the source revision; the
    // scheduler normalizes the edited text and the in-progress review survives
    // timer ticks for the same observation. The editing messages prove the
    // review area is genuinely editable and raise a real EN_CHANGE.
    SendMessageW(a.source_text[0],EM_SETSEL,0,-1);
    SendMessageW(a.source_text[0],EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(L"  The gate is closed!  "));
    require(control_text(a.source_text[0])==L"  The gate is closed!  ","Review editor rejected the user edit");
    require(a.translation_review_dirty,"User edit did not mark the review dirty");
    for(int i=0;i<4;++i) a.service_ocr();
    require(control_text(a.source_text[0])==L"  The gate is closed!  ","Timer ticks clobbered the in-progress review");
    const std::string corrected_turkish="Kap\xC4\xB1 kapand\xC4\xB1.";
    script_translation(corrected_turkish);
    click_button(a.confirm_action,confirm_action_id);
    await_translation_started(calls_before_confirm+2);
    {
        const auto submitted=submitted_inputs();
        require(submitted.back().admission==TranslationAdmission::confirmed_source &&
            submitted.back().identity.source_revision==1 && submitted.back().source_text=="The gate is closed!",
            "Corrected confirmation lost the normalization or the source revision");
    }
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            state.identity.source_revision==1; });
    require(control_text(a.turkish_text)==L"Kap\u0131 kapand\u0131.","Corrected translation missing");
    require(a.translation->confirmed_history_size()==1,"Correction duplicated the confirmed history entry");
    a.service_ocr();
    require(control_text(a.source_text[0])==L"The gate is open.\r\nBring the torch.",
        "Consumed review did not return to the raw observation");

    // (b) Automatic opt-in: a new source clears the old Turkish instantly
    // while its reply is gated; a superseded old reply is discarded and never
    // restores the old text; the new source's Turkish then appears.
    click_button(a.automatic_toggle,automatic_toggle_id);
    require(control_text(a.automatic_toggle)==L"Otomatik \u00e7eviri: A\u00c7IK","Automatic opt-in label missing");
    const std::string second_english="A lantern swings above the quiet deck.";
    const std::string third_english="Harbour bells ring across the water.";
    const std::string third_turkish="Sular\xC4\xB1n \xC3\xB6tesinde liman \xC3\xA7" "anlar\xC4\xB1 \xC3\xA7" "alar.";
    const auto late_base=translation_calls();
    const auto discards_before=a.translation->discarded_completions();
    script_translation(third_turkish);
    observe(100,second_english);
    {
        const auto state=a.translation->region_state();
        require(state.phase==TranslationPhase::pending && state.text_utf8.empty() &&
            state.identity.sequence_id==a.sequence,
            "Automatic admission did not clear the old Turkish instantly");
    }
    require(control_text(a.turkish_text).empty(),"Automatic pending retained the previous Turkish");
    await_translation_started(late_base+1);
    observe(150,third_english);
    pump_until([&]{a.service_ocr(); return a.translation->discarded_completions()>discards_before; });
    {
        const auto state=a.translation->region_state();
        require(state.phase==TranslationPhase::pending && state.text_utf8.empty() &&
            state.identity.sequence_id==a.sequence,
            "A discarded late completion changed the newer pending view");
        require(a.translation->discarded_completions()==discards_before+1,
            "The superseded old reply was not discarded exactly once");
    }
    require(control_text(a.turkish_text).empty(),"The discarded late old reply surfaced in the Turkish area");
    await_translation_started(late_base+2);
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success; });
    require(control_text(a.turkish_text)==L"Sular\u0131n \u00f6tesinde liman \u00e7anlar\u0131 \u00e7alar.",
        "The newer source's Turkish never appeared");
    {
        // Automatic text uses the confirmed context but never enters it.
        const auto submitted=submitted_inputs();
        require(submitted.back().admission==TranslationAdmission::automatic_opt_in &&
            submitted.back().context.size()==1 && submitted.back().context.front().source_text=="The gate is closed!",
            "Automatic admission lost the confirmed context");
    }
    require(a.translation->confirmed_history_size()==1,"Automatic admission leaked into the confirmed history");

    // (c) Ineligible new sources (below the 12-byte floor, empty, stale) submit
    // nothing and clear the old Turkish instead of retaining it. The floor is
    // inclusive: exactly 12 UTF-8 bytes counts as valid short dialogue.
    const auto calls_before_ineligible=translation_calls();
    observe(200,"OK");
    require(a.translation->region_state().phase==TranslationPhase::cleared &&
        control_text(a.turkish_text).empty() && translation_calls()==calls_before_ineligible,
        "Short automatic source retained the old Turkish or started a request");
    require(!a.translation->region_state().work_pending,"Ineligible source queued translation work");
    observe(250,"");
    require(a.translation->region_state().phase==TranslationPhase::cleared &&
        control_text(a.turkish_text).empty() && translation_calls()==calls_before_ineligible,
        "Empty automatic source was treated as eligible");
    observe(275,"Fire light.");
    require(a.translation->region_state().phase==TranslationPhase::cleared &&
        control_text(a.turkish_text).empty() && translation_calls()==calls_before_ineligible,
        "An 11-byte automatic source was treated as eligible");
    const std::string boundary_turkish="Ate\xC5\x9F" " yan\xC4\xB1yor.";
    script_translation(boundary_turkish);
    observe(300,"Fire alight.");
    await_translation_started(calls_before_ineligible+1);
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success; });
    require(control_text(a.turkish_text)==L"Ate\u015f yan\u0131yor.",
        "A 12-byte short dialogue was not admitted at the documented floor");
    require(translation_calls()==calls_before_ineligible+1,"Floor-boundary admission ran an extra request");
    ocr_observe(350,"This reading arrived after the admission window closed.");
    await_ocr_started(ocr_calls);
    elapsed->store(4350);
    release_ocr();
    pump_until([&]{a.service_ocr();
        return a.ocr->region_state(0).phase==OcrPhase::terminal &&
            a.ocr->region_state(0).identity.sequence_id==a.sequence; });
    require(a.translation->region_state().phase==TranslationPhase::cleared &&
        control_text(a.turkish_text).empty() && translation_calls()==calls_before_ineligible+1,
        "Stale automatic source was admitted or retained the old Turkish");

    // (d) Reselection drops both displays and the confirmed history.
    require(a.translation->confirmed_history_size()==1,"Fixture expected one confirmed entry before reselection");
    a.key('R');
    require(a.mode==Mode::regions,"R did not return to selection");
    require(control_text(a.source_text[0]).empty() && control_text(a.turkish_text).empty(),
        "Reselection kept old displays");
    require(a.translation->region_state().phase==TranslationPhase::cleared,"Reselection kept a live translation view");
    configure_demo_regions(a);
    require(a.translation->confirmed_history_size()==0,"Reselection retained confirmed history");
    require(a.translation->region_state().phase==TranslationPhase::waiting,"Reselection did not reset the translation view");

    // (e) When frames stop, display expiry passes: expired view, no fabricated text.
    const std::string fourth_english="The cart rolls down the cobbled street.";
    const std::string fourth_turkish="Araba ta\xC5\x9F d\xC3\xB6\xC5\x9F" "eli sokakta yuvarlan\xC4\xB1r.";
    const auto expiry_base=translation_calls();
    script_translation(fourth_turkish);
    observe(4400,fourth_english);
    await_translation_started(expiry_base+1);
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success; });
    require(control_text(a.turkish_text)==L"Araba ta\u015f d\u00f6\u015feli sokakta yuvarlan\u0131r.",
        "Fresh eligible source did not translate after reselection");
    elapsed->store(8400);
    a.service_ocr();
    {
        const auto state=a.translation->region_state();
        require(state.status==TranslationStatus::expired && state.text_utf8.empty(),
            "No-frame expiry kept the Turkish text or fabricated a status");
    }
    require(control_text(a.turkish_text).empty(),"Expired Turkish stayed on screen");
    require(a.translation_status()==L"\u00c7eviri eskidi; yeni kaynak bekleniyor","Expiry status copy missing");

    // (f) A typed provider failure shows the Turkish error and the viewer
    // continues: OCR stays usable and a later confirmed source succeeds.
    const std::string fifth_english="The blacksmith counts her coins.";
    const std::string sixth_english="The blacksmith hides a silver key.";
    const std::string sixth_turkish="Demirci g\xC3\xBCm\xC3\xBC\xC5\x9F bir anahtar saklar.";
    const auto quota_base=translation_calls();
    script_translation("",TranslationStatus::quota_exhausted);
    observe(8450,fifth_english);
    await_translation_started(quota_base+1);
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::quota_exhausted; });
    require(a.translation_status()==L"Kullan\u0131m kotas\u0131 doldu. OCR \u00e7al\u0131\u015fmaya devam eder.",
        "Quota failure copy missing");
    require(control_text(a.turkish_text).empty(),"Provider failure left Turkish text on screen");
    require(control_text(a.source_text[0])==L"The blacksmith counts her coins.",
        "OCR display died with the translation failure");
    require(IsWindowEnabled(a.confirm_action),"Confirm action disabled by a provider failure");
    click_button(a.automatic_toggle,automatic_toggle_id);
    const auto recovery_base=translation_calls();
    script_translation(sixth_turkish);
    observe(8500,sixth_english);
    require(translation_calls()==recovery_base,"Manual mode submitted an automatic request");
    click_button(a.confirm_action,confirm_action_id);
    await_translation_started(recovery_base+1);
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success; });
    require(control_text(a.turkish_text)==L"Demirci g\u00fcm\u00fc\u015f bir anahtar saklar.",
        "Confirmed recovery after a provider failure failed");
    require(a.translation->confirmed_history_size()==1,"Recovered confirmation did not enter history");

    // (g) An equivalent automatic observation refreshes the visible result
    // without a second provider request or a blank interval.
    click_button(a.automatic_toggle,automatic_toggle_id);
    const std::string repeated_english="The harbour lights flicker twice.";
    const std::string repeated_turkish="Liman \xC4\xB1\xC5\x9F\xC4\xB1klar\xC4\xB1 iki kez titrer.";
    const auto repeat_base=translation_calls();
    const auto hits_before=a.translation->equivalence_hits();
    script_translation(repeated_turkish);
    observe(8550,repeated_english);
    await_translation_started(repeat_base+1);
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success; });
    const auto repeated_display=control_text(a.turkish_text);
    require(repeated_display==L"Liman \u0131\u015f\u0131klar\u0131 iki kez titrer.","First automatic repeat source missing");
    ocr_observe(8600,repeated_english);
    await_ocr_started(ocr_calls);
    release_ocr();
    // Drive the app's own admission call on the owner thread (the same call
    // service_ocr makes) so the view while refreshing is observable before the
    // equivalent completion is polled.
    std::optional<OcrCompletion> completion;
    const auto spin_until=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    for(;;) {
        completion=a.ocr->poll();
        if(completion) break;
        require(std::chrono::steady_clock::now()<spin_until,"Repeat admission wait timed out");
        Sleep(1);
    }
    a.consider_automatic_translation(completion->result);
    {
        const auto state=a.translation->region_state();
        require(state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            state.identity.sequence_id!=a.sequence && state.work_pending,
            "Equivalent automatic refresh disturbed the fresh displayed observation");
    }
    require(control_text(a.turkish_text)==repeated_display,"Equivalent automatic refresh blanked the Turkish control");
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            state.identity.sequence_id==a.sequence; });
    require(control_text(a.turkish_text)==repeated_display,
        "Equivalent automatic refresh changed the displayed Turkish");
    require(a.translation->region_state().from_cache,"Repeat completion was not an equivalence hit");
    require(a.translation->equivalence_hits()==hits_before+1,"Equivalence hit not counted");
    require(translation_calls()==repeat_base+1,"Repeat observation started a second provider request");
    // Scene boundary action: confirmed history and pending work are discarded.
    a.key('S');
    require(a.translation->confirmed_history_size()==0,"Scene boundary retained confirmed history");
    require(a.translation->region_state().phase==TranslationPhase::cleared &&
        control_text(a.turkish_text).empty(),"Scene boundary retained the translation view");

    // (g2) Manual mode (automatic opt-in off): an app-side revision ledger
    // separates consecutive confirmations on ONE observation, and the Turkish
    // display follows the source text without any provider request. Every
    // reply below is a synthetic fixture string, never translation quality.
    click_button(a.automatic_toggle,automatic_toggle_id);
    require(control_text(a.automatic_toggle)==L"Otomatik \u00e7eviri: KAPALI","Manual mode label missing");
    auto edit_review=[&](const std::wstring& text) {
        SendMessageW(a.source_text[0],EM_SETSEL,0,-1);
        SendMessageW(a.source_text[0],EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(text.c_str()));
    };
    // Distinct corrections A then B on the same observation: A's reply stays
    // gated until after B's confirmation, is then discarded for its superseded
    // revision and never reaches the screen, while B's Turkish displays.
    const std::string ledger_raw="The gate is open. Bring the torch.";
    const std::string correction_a="The gate is closed. Bring the lantern.";
    const std::string correction_b="The gate is locked. Bring the key.";
    const std::string correction_a_turkish="Kap\xC4\xB1 kapand\xC4\xB1. Feneri getir.";
    const std::string correction_b_turkish="Kap\xC4\xB1 kilitli. Anahtar\xC4\xB1 getir.";
    observe(8700,ledger_raw);
    const auto revision_base=translation_calls();
    const auto revision_discards=a.translation->discarded_completions();
    script_translation(correction_a_turkish);
    edit_review(L"  The gate is closed. Bring the lantern.  ");
    click_button(a.confirm_action,confirm_action_id);
    await_translation_started(revision_base+1);
    {
        const auto submitted=submitted_inputs();
        require(submitted.back().identity.source_revision==1 &&
            submitted.back().source_text==correction_a,
            "The first distinct correction did not advance to revision 1");
    }
    script_translation(correction_b_turkish);
    edit_review(L"The gate is locked. Bring the key.");
    click_button(a.confirm_action,confirm_action_id);
    {
        // submit() publishes the pending view synchronously; B's provider call
        // cannot start while A's reply is still held in flight.
        const auto pending=a.translation->region_state();
        require(pending.phase==TranslationPhase::pending && pending.text_utf8.empty() &&
            pending.identity.source_revision==2,
            "The second distinct correction did not advance to revision 2");
    }
    // The first correction's reply was held gated until after B's confirmation;
    // released late, it must be discarded exactly once and never displayed.
    pump_until([&]{a.service_ocr(); return a.translation->discarded_completions()>revision_discards; });
    require(a.translation->discarded_completions()==revision_discards+1,
        "The superseded first correction was not discarded exactly once");
    require(control_text(a.turkish_text).empty(),
        "A's late reply surfaced after B's confirmation");
    await_translation_started(revision_base+2);
    {
        const auto submitted=submitted_inputs();
        require(submitted.back().identity.source_revision==2 &&
            submitted.back().source_text==correction_b,
            "The second confirmation lost its revision or normalized text");
    }
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            state.identity.source_revision==2; });
    require(control_text(a.turkish_text)==L"Kap\u0131 kilitli. Anahtar\u0131 getir.",
        "B's Turkish never appeared after A's late reply was discarded");
    // Re-confirming the SAME normalized text keeps revision 2: the
    // equivalence path serves it without a new provider request.
    const auto revision_hits=a.translation->equivalence_hits();
    edit_review(L"  The gate is locked. Bring the key.  ");
    click_button(a.confirm_action,confirm_action_id);
    {
        // The re-confirmation is an equivalence submission: no provider call
        // starts, so the kept revision is read from the synchronous view.
        const auto pending=a.translation->region_state();
        require(pending.phase==TranslationPhase::pending && pending.text_utf8.empty() &&
            pending.identity.source_revision==2,
            "Re-confirming the same normalized text advanced the revision");
        require(translation_calls()==revision_base+2,
            "Re-confirming the same normalized text started a provider request");
    }
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            state.identity.source_revision==2 && state.from_cache; });
    require(a.translation->equivalence_hits()==revision_hits+1,
        "Same-text re-confirmation was not served by the equivalence path");
    require(control_text(a.turkish_text)==L"Kap\u0131 kilitli. Anahtar\u0131 getir.",
        "Same-text re-confirmation lost the corrected Turkish display");

    // Raw -> correction -> raw again on one observation: the second raw
    // confirmation is a NEW revision (never a reset to 0), and the earlier
    // revision's late reply cannot display.
    const std::string variant_raw="Harbour bells ring across the water.";
    const std::string variant_correction="Harbour bells ring across the dark water.";
    const std::string variant_raw_turkish="Sular\xC4\xB1n \xC3\xB6tesinde liman \xC3\xA7" "anlar\xC4\xB1 \xC3\xA7" "alar.";
    const std::string variant_correction_turkish="Karanl\xC4\xB1k sular\xC4\xB1n \xC3\xB6tesinde liman \xC3\xA7" "anlar\xC4\xB1.";
    const std::string variant_raw_again_turkish="Liman \xC3\xA7" "anlar\xC4\xB1 yeniden \xC3\xA7" "al\xC4\xB1yor.";
    observe(8800,variant_raw);
    require(control_text(a.turkish_text).empty() &&
        a.translation->region_state().phase==TranslationPhase::cleared,
        "A manual source change kept the previous correction's Turkish on screen");
    const auto variant_base=translation_calls();
    const auto variant_discards=a.translation->discarded_completions();
    script_translation(variant_raw_turkish);
    click_button(a.confirm_action,confirm_action_id);
    await_translation_started(variant_base+1);
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            state.identity.source_revision==0; });
    require(control_text(a.turkish_text)==L"Sular\u0131n \u00f6tesinde liman \u00e7anlar\u0131 \u00e7alar.",
        "The raw confirmation's Turkish missing");
    script_translation(variant_correction_turkish);
    edit_review(L"Harbour bells ring across the dark water.");
    click_button(a.confirm_action,confirm_action_id);
    await_translation_started(variant_base+2);
    {
        const auto submitted=submitted_inputs();
        require(submitted.back().identity.source_revision==1 &&
            submitted.back().source_text==variant_correction,
            "The variant correction did not advance to revision 1");
    }
    // Return the review area to the raw observation without polling the
    // translation mailbox, then confirm the raw text again.
    a.sync_ocr_text();
    require(control_text(a.source_text[0])==L"Harbour bells ring across the water.",
        "The review area did not return to the raw observation");
    script_translation(variant_raw_again_turkish);
    click_button(a.confirm_action,confirm_action_id);
    {
        // The pending view proves the second raw text was admitted as a NEW
        // revision 2 (never a reset to 0); its provider call starts only after
        // the earlier revision's held reply is discarded.
        const auto pending=a.translation->region_state();
        require(pending.phase==TranslationPhase::pending && pending.text_utf8.empty() &&
            pending.identity.source_revision==2,
            "Returning to the raw text did not advance to a new revision 2");
    }
    pump_until([&]{a.service_ocr(); return a.translation->discarded_completions()>variant_discards; });
    require(a.translation->discarded_completions()==variant_discards+1,
        "The earlier revision's late reply was not discarded exactly once");
    require(control_text(a.turkish_text).empty(),
        "The earlier revision's late reply reached the screen");
    await_translation_started(variant_base+3);
    {
        const auto submitted=submitted_inputs();
        require(submitted.back().identity.source_revision==2 &&
            submitted.back().source_text==variant_raw,
            "The second raw confirmation lost its revision or normalized text");
    }
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            state.identity.source_revision==2; });
    require(control_text(a.turkish_text)==L"Liman \u00e7anlar\u0131 yeniden \u00e7al\u0131yor.",
        "The second raw confirmation's Turkish never appeared");

    // A rejected confirmation never reports the source as confirmed, starts
    // no request, leaves the revision ledger intact and surfaces the typed
    // failure through the existing status copy.
    const std::wstring oversize(9000,L'a');
    const auto reject_calls=translation_calls();
    const auto reject_history=a.translation->confirmed_history_size();
    const auto reject_hits=a.translation->equivalence_hits();
    edit_review(oversize);
    click_button(a.confirm_action,confirm_action_id);
    require(a.message==L"Onaylanamad\u0131: \u00e7evrilemez veya eski metin. OCR \u00e7al\u0131\u015fmaya devam eder.",
        "A rejected confirmation reported the source as confirmed");
    require(a.translation_status()==L"Onaylanan metin \u00e7evrilemez: ge\u00e7ersiz girdi. OCR \u00e7al\u0131\u015fmaya devam eder.",
        "The typed rejection copy did not surface");
    require(control_text(a.turkish_text).empty(),"A rejected confirmation displayed Turkish");
    require(translation_calls()==reject_calls,"A rejected confirmation started a provider request");
    require(a.translation->confirmed_history_size()==reject_history,
        "A rejected confirmation changed the confirmed history");
    require(IsWindowEnabled(a.confirm_action),"A rejected confirmation disabled the review flow");
    // The ledger survived the rejection: re-confirming the raw text keeps
    // revision 2 and the retained result serves it without a new request.
    a.sync_ocr_text();
    require(control_text(a.source_text[0])==L"Harbour bells ring across the water.",
        "The review area did not return to the raw text after a rejection");
    click_button(a.confirm_action,confirm_action_id);
    require(a.message==L"Metin onayland\u0131; \u00e7eviri bekleniyor",
        "The post-rejection recovery confirmation was not accepted");
    {
        // The recovery keeps revision 2 (the rejected attempt never touched
        // the ledger); the equivalence path serves it without a provider call.
        const auto pending=a.translation->region_state();
        require(pending.phase==TranslationPhase::pending && pending.text_utf8.empty() &&
            pending.identity.source_revision==2,
            "A rejected confirmation disturbed the revision ledger");
        require(translation_calls()==reject_calls,
            "The recovery confirmation started a provider request");
    }
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            state.from_cache; });
    require(a.translation->equivalence_hits()==reject_hits+1,
        "The recovery confirmation was not served by the equivalence path");
    require(control_text(a.turkish_text)==L"Liman \u00e7anlar\u0131 yeniden \u00e7al\u0131yor.",
        "The recovery confirmation lost the retained Turkish");

    // Manual-mode source change: the display follows the source text. A new
    // observation with DIFFERENT text clears the old Turkish instantly before
    // any reply, a pending old reply is invalidated, and an IDENTICAL source
    // leaves the display untouched with no provider request.
    const std::string manual_first="A lantern swings above the quiet deck.";
    const std::string manual_second="Wolves howl beyond the frozen river.";
    const std::string manual_third="Stars fade over the sleeping bay.";
    const std::string manual_first_turkish="Sessiz g\xC3\xBCvertede bir fener sallan\xC4\xB1r.";
    const std::string manual_third_turkish="Uyuyan k\xC3\xB6rfezin \xC3\xBCst\xC3\xBCnde y\xC4\xB1ld\xC4\xB1zlar s\xC3\xB6ner.";
    const auto manual_calls=translation_calls();
    const auto manual_history=a.translation->confirmed_history_size();
    observe(8900,manual_first);
    require(control_text(a.turkish_text).empty(),
        "A manual-mode source change kept the stale Turkish on screen");
    {
        const auto state=a.translation->region_state();
        require(state.phase==TranslationPhase::cleared && !state.work_pending,
            "A manual-mode source change did not clear the translation view");
    }
    require(translation_calls()==manual_calls,
        "A manual-mode source change started a provider request");
    require(a.translation->confirmed_history_size()==manual_history,
        "A manual-mode clear dropped the confirmed history");
    // A pending reply for the old source: the user confirms the new source,
    // its reply stays gated, and ANOTHER different observation must cancel it
    // so the late old reply never restores anything.
    const auto pending_calls=translation_calls();
    const auto pending_discards=a.translation->discarded_completions();
    script_translation(manual_first_turkish);
    click_button(a.confirm_action,confirm_action_id);
    await_translation_started(pending_calls+1);
    {
        const auto submitted=submitted_inputs();
        require(submitted.back().source_text==manual_first,
            "The manual confirmation lost the observed source text");
    }
    observe(9000,manual_second);
    pump_until([&]{a.service_ocr(); return a.translation->discarded_completions()>pending_discards; });
    require(a.translation->discarded_completions()==pending_discards+1,
        "The pending old-source completion was not discarded exactly once");
    require(control_text(a.turkish_text).empty(),
        "A late reply for the old manual source reached the screen");
    require(translation_calls()==pending_calls+1,
        "The newer manual source started a provider request");
    // An IDENTICAL observation does nothing in manual mode: the confirmed
    // source's display stays intact and no provider request runs.
    observe(9100,manual_third);
    const auto identical_calls=translation_calls();
    const auto identical_discards=a.translation->discarded_completions();
    script_translation(manual_third_turkish);
    edit_review(L"The stars fade over the sleeping bay.");
    click_button(a.confirm_action,confirm_action_id);
    await_translation_started(identical_calls+1);
    require(submitted_inputs().back().source_text=="The stars fade over the sleeping bay.",
        "The provider did not receive the corrected source");
    observe(9150,manual_third);
    require(a.translation->region_state().phase==TranslationPhase::pending,
        "Repeating raw OCR cancelled the pending corrected translation");
    release_translation();
    pump_until([&]{a.service_ocr(); const auto state=a.translation->region_state();
        return state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success; });
    const auto identical_display=control_text(a.turkish_text);
    require(identical_display==L"Uyuyan k\u00f6rfezin \u00fcst\u00fcnde y\u0131ld\u0131zlar s\u00f6ner.",
        "The identical-source setup confirmation lost its Turkish");
    observe(9200,manual_third);
    require(control_text(a.turkish_text)==identical_display,
        "An identical manual source cleared or flickered the display");
    {
        const auto state=a.translation->region_state();
        require(state.phase==TranslationPhase::terminal && state.status==TranslationStatus::success &&
            !state.work_pending,"An identical manual source disturbed the translation view");
    }
    require(translation_calls()==identical_calls+1,
        "An identical manual source started a provider request");
    require(a.translation->discarded_completions()==identical_discards,
        "An identical manual source discarded pending work");

    // (h) Orderly close: request_shutdown, keep processing messages while the
    // worker owns its held cleanup, then await shutdown_complete before destroy.
    { std::lock_guard lock(translation_state->mutex); translation_state->hold_cleanup=true; }
    SetFocus(a.turkish_text);
    SendMessageW(a.turkish_text,WM_KEYDOWN,VK_ESCAPE,0);
    require(a.closing && IsWindow(a.window),"Close destroyed a window whose translation worker still owns cleanup");
    require(!a.translation->shutdown_complete(),"Translation worker finished while its cleanup was held");
    require(SendMessageW(a.window,WM_NULL,0,0)==0,"Closing window stopped processing messages");
    { std::lock_guard lock(translation_state->mutex); translation_state->release_cleanup=true; }
    translation_state->changed.notify_all();
    pump_until([&]{a.service_ocr();return !IsWindow(a.window);});
    require(a.translation->shutdown_complete() && a.ocr->shutdown_complete(),
        "Close finished before worker cleanup completed");
    {
        const auto& timing=*a.viewer_timing;
        const auto has_event=[&](std::string_view name, int status, int detail) {
            return std::any_of(timing.events.begin(),timing.events.end(),[&](const auto& event) {
                return event.name==name && event.status==status && event.detail==detail;
            });
        };
        require(timing.dropped==0 && has_event("translation_submit",0,0) &&
            has_event("translation_skip",1,0) && has_event("translation_skip",3,0) &&
            has_event("translation_poll",static_cast<int>(TranslationStatus::quota_exhausted),0) &&
            has_event("translation_poll",static_cast<int>(TranslationStatus::success),3),
            "Timing trace lost rejection, skip, quota or cache information");
        for (std::size_t i=0;i<timing.events.size();++i) {
            const auto& event=timing.events[i];
            if (event.name!="translation_control_set") continue;
            require(i>0 && timing.events[i-1].name=="translation_poll" &&
                timing.events[i-1].identity==event.identity && timing.events[i-1].status==static_cast<int>(TranslationStatus::success),
                "Control write was attributed to a different or unsuccessful completion");
        }
        if (print_timing) timing.print(std::cout,"synthetic_fixture",a.translation->discarded_completions());
        a.viewer_timing.reset();
    }
    a.translation.reset(); a.ocr.reset(); a.translation_simulated=false;
    // Restore the legacy internal multi-region contract harness, not a user flow.
    a.single_selection=false; a.mode=Mode::content; a.config={};
    std::cout<<"Generated fake-provider translation UI test passed; confirm=12 rejected_confirm=1 "
        "automatic_admissions=7 ineligible_clears=4 floor_boundary_12bytes=1 late_discard=1 "
        "revision_separation=2 revision_late_discard=2 manual_source_clear=3 manual_pending_discard=1 "
        "manual_identical_noop=1 manual_equivalence=2 quota_error=1 no_frame_expiry=1 "
        "reselect_history_reset=1 scene_reset=1 equivalence=3 orderly_close=1; "
        "synthetic replies only, no capture, engine, network or PS5 evidence"<<std::endl;
}
void engine_demo_test(App& a) {
    require(a.ocr!=nullptr,"Generated engine UI test requires both explicit OCR paths");
    configure_demo_regions(a);
    if(a.subtitle_mode) {
        // Submit the first generated source sample; the second uses identical
        // pixels and a separate real acquisition after the sample interval.
        // Before polling, work includes active, queued or completed-mailbox input.
        a.accept(a.demo_frame());
        const auto pending=a.ocr->region_state(0);
        require(a.subtitle_sampled && a.ocr->has_work() && pending.work_pending,
            "Generated subtitle engine input was not admitted as pending work");
        require(pending.status!=OcrStatus::success && control_text(a.source_text[0]).empty(),
            "Pending subtitle input was presented as accepted text");
    } else {
        require(SetTimer(a.window,1,30,nullptr)!=0,"Demo timer creation failed");
        const auto initial_events=a.events;
        pump_until([&]{return a.events>initial_events;});
        // Freeze source generation after the first submitted fixture; a slow but
        // valid engine must not race the interactive demo's later subtitle changes.
        KillTimer(a.window,1);
    }
    pump_until([&]{a.service_ocr();return a.ocr->region_state(0).phase==OcrPhase::terminal;});
    const auto result=a.ocr->region_state(0);
    require(result.status==OcrStatus::success,"Generated engine UI recognition failed");
    const auto source_bounds=a.calibrated_bounds(*a.preview).at(0);
    require(result.preparation_profile==a.preparation_profile &&
        result.source_bounds.x==source_bounds.x && result.source_bounds.y==source_bounds.y &&
        result.source_bounds.width==source_bounds.width && result.source_bounds.height==source_bounds.height,
        "Generated engine UI preparation provenance mismatch");
    if(a.preparation_profile==OcrPreparationProfile::baseline)
        require(!result.prepared_bounds,"Generated baseline UI result claimed a prepared candidate");
    if(a.preparation_profile==OcrPreparationProfile::glyph_mask_v3)
        require(!result.prepared_bounds,"Generated glyph mask UI fixture did not preserve its full ROI");
    require(result.text_utf8=="Welcome to the adventure.\nFind the hidden key.","Generated engine UI text mismatch");
    require(control_text(a.source_text[0])==L"Welcome to the adventure.\r\nFind the hidden key.","Generated engine result missing from multiline UI");
    if(a.subtitle_mode) {
        require(!a.live_thumbnails[0].pixels.empty() && a.thumbnails[0].pixels.empty(),
            "Single sampled subtitle input altered independent stable preview behavior");
        require(result.identity.sequence_id==a.subtitle_sequence && result.acquired_at &&
            result.display_expires_at==*result.acquired_at+std::chrono::milliseconds(1500) &&
            result.sample_age<std::chrono::milliseconds(1500),
            "Generated subtitle result lacked acquisition-based freshness metadata");
        require(a.presentation_status(0).find(L"\u0130lk okuma #")==0,"First real-engine reading lacked provisional provenance");
        pump_until([&]{return std::chrono::steady_clock::now()-a.subtitle_sample_time>=std::chrono::milliseconds(250);});
        auto repeated=a.preview->metadata(); repeated.sequence_id=++a.sequence; repeated.acquired_at=std::chrono::steady_clock::now();
        a.accept(Frame::copy(repeated,a.preview->pixels()));
        pump_until([&]{a.service_ocr();return a.ocr->region_state(0).identity.sequence_id==repeated.sequence_id && a.ocr->region_state(0).status==OcrStatus::success;});
        require(a.ocr->region_state(0).text_utf8=="Welcome to the adventure.\nFind the hidden key." &&
            a.presentation_status(0).find(L"\u0130ki okumada ayn\u0131 #")==0,
            "Second unchanged generated reading did not establish temporal agreement");
        pump_until([&]{a.service_ocr();return a.ocr->region_state(0).status==OcrStatus::expired;});
        a.service_ocr();
        const auto expired=a.ocr->region_state(0);
        require(expired.status==OcrStatus::expired && expired.text_utf8.empty() &&
            expired.sample_age>=std::chrono::milliseconds(1500) && control_text(a.source_text[0]).empty(),
            "Real-engine subtitle source text did not expire without incoming frames");
        std::cout<<"Generated real-engine experimental subtitle UI test passed; exact_match=2 temporal_agreement=1 pending_input=1 no_frame_expiry=1 ttl_ms=1500 regions=1 no WGC; not game accuracy evidence"<<std::endl;
    } else {
        require(!a.live_thumbnails[0].pixels.empty() && !a.thumbnails[0].pixels.empty(),"Generated engine test lost independent preview cards");
        std::cout<<"Generated real-engine OCR UI test passed; exact_match=1 regions=1 no WGC; not game accuracy evidence"<<std::endl;
    }
    a.begin_close(); pump_until([&]{a.service_ocr();return !IsWindow(a.window);});
    require(a.ocr->shutdown_complete(),"Generated engine UI close did not finish cleanup");
}
}
int main(int argc,char** argv) {
    try {
        int wide_count=0;
        auto wide_values=CommandLineToArgvW(GetCommandLineW(),&wide_count);
        struct ArgumentsGuard { LPWSTR* values; ~ArgumentsGuard(){if(values) LocalFree(values);} } arguments_guard{wide_values};
        if(!wide_values || wide_count!=argc) throw std::runtime_error("Command line parsing failed");
        std::filesystem::path ocr_executable,ocr_tessdata,local_python,local_bootstrap,local_config;
        std::filesystem::path deepl_python,deepl_bootstrap,deepl_config;
        std::filesystem::path replay_media,replay_library;
        std::optional<unsigned> replay_start,replay_seconds;
        std::optional<NormalizedRegion> replay_check_region,start_region;
        std::string deepl_fingerprint;
        std::filesystem::path store;
        bool deepl_simulated=false,deepl_context_on=true,deepl_context_selected=false;
        bool measure_translation=false,live=false,from_home=false;
        int caption_percent=100;
        bool demo=false,self=false,engine_test=false,run=false,subtitle_mode=false,subtitle_prepare=false;DWORD pid=0;std::uintptr_t hwnd=0;
        auto preparation_profile=OcrPreparationProfile::baseline;
        for(int i=1;i<argc;++i) {
            const std::string_view f=argv[i];
            if(f=="--help" && argc==2) {
                std::cout<<"regions_debug --demo | --pid <chiaki.exe PID> [--hwnd <decimal HWND>] | --self-test --run\n"
                    "Saved video (replay-enabled build): --replay <absolute-video> --replay-vlc <absolute-libvlc.dll> "
                    "[--replay-start <seconds>] [--replay-seconds <1..60>].\n"
                    "Replay check: --replay-check <x,y,width,height> (1080p pixels; requires --measure-translation).\n"
                    "Generated real-engine UI check: --demo-ocr-test --run with both OCR paths. Optional subtitle flags; no capture.\n"
                    "Local OCR: --ocr-local-python <base-python> --ocr-local-bootstrap <frozen-bootstrap> --ocr-local-config <frozen-config>\n"
                    "Optional OCR: --ocr-executable <absolute-local-exe> --ocr-tessdata <absolute-local-directory>\n"
                    "Experimental: --ocr-subtitle-mode (paired OCR paths required; sampled ROI, temporal agreement).\n"
                    "Optional --ocr-subtitle-prepare requires subtitle mode; experimental glyph_union_v2 for bright-on-dark 1080p.\n"
                    "Or --ocr-subtitle-profile <glyph_union_v2|glyph_mask_v3>; explicit experimental profile, requires subtitle mode.\n"
                    "Preparation selectors cannot repeat or combine; profiles do not establish text correctness.\n"
                    "Translation: --deepl-simulated (scripted fake provider; synthetic replies only, never real quality).\n"
                    "DeepL bridge: --deepl-python <absolute-python> --deepl-bootstrap <absolute-tools/deepl_translation_worker.py> "
                    "--deepl-config <absolute-private-config> --deepl-fingerprint <64-lowercase-hex> (all four required; translation-enabled build).\n"
                    "Display-only: --deepl-context <on|off> (launch-bound; the worker fingerprint binds one mode per launch).\n"
                    "Start immediately in a known area: --region <x,y,width,height> (as if the source were 1920x1080).\n"
                    "Live: --live (requires --ocr-subtitle-mode, local OCR and translation; automatic Turkish caption over the game).\n"
                    "Keep lines and translations locally: --store <absolute-directory> (requires --live).\n"
                    "Live caption size: --caption <0|50..200> percent; 0 hides it. --home adds a return button.\n"
                    "Interface language: --language <tr|en> (default tr). Captions stay Turkish.\n"
                    "Optional --measure-translation emits text-free viewer stage timings on orderly close.\n"
                    "Requires an OCR-enabled build and an explicitly verified engine/model. No engine discovery.\n"
                    "Draw one region directly, then start; R/C: reselect; S: scene boundary; Esc: close. No saved images/settings.\n";
                return 0;
            }
            if(f=="--demo"&&!demo) demo=true;
            else if (f=="--replay" || f=="--replay-vlc") {
                auto& path=f=="--replay" ? replay_media : replay_library;
                if (++i>=argc || !path.empty() || !*wide_values[i])
                    throw std::invalid_argument("Missing or repeated video replay path");
                path=wide_values[i];
            }
            else if (f=="--replay-start" || f=="--replay-seconds") {
                auto& option=f=="--replay-start" ? replay_start : replay_seconds;
                if (++i>=argc || option) throw std::invalid_argument("Missing or repeated video replay interval");
                const std::string_view value=argv[i];
                unsigned number=0;
                const auto parsed=std::from_chars(value.data(),value.data()+value.size(),number);
                if (parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size() ||
                    (f=="--replay-start" ? number>86400 : number==0 || number>60))
                    throw std::invalid_argument("Invalid video replay interval");
                option=number;
            }
            else if (f=="--replay-check" || f=="--region") {
                auto& chosen=f=="--region" ? start_region : replay_check_region;
                if (++i>=argc || chosen) throw std::invalid_argument("Missing or repeated replay check region");
                std::array<unsigned,4> values{};
                std::string_view rest=argv[i];
                for (std::size_t index=0; index<values.size(); ++index) {
                    const auto separator=rest.find(',');
                    const auto field=rest.substr(0,separator);
                    const auto parsed=std::from_chars(field.data(),field.data()+field.size(),values[index]);
                    if (parsed.ec!=std::errc{} || parsed.ptr!=field.data()+field.size() ||
                        ((separator==std::string_view::npos)!=(index+1==values.size())))
                        throw std::invalid_argument("Invalid replay check region");
                    if (separator!=std::string_view::npos) rest.remove_prefix(separator+1);
                }
                const auto [x,y,width,height]=values;
                if (x>=1920 || y>=1080 || !width || !height || width>1920-x || height>1080-y)
                    throw std::invalid_argument("Replay check region falls outside the frame");
                chosen=NormalizedRegion{x/1920.0,y/1080.0,width/1920.0,height/1080.0};
            }
            else if(f=="--self-test"&&!self) self=true;
            else if(f=="--demo-ocr-test"&&!engine_test) engine_test=true;
            else if(f=="--run"&&!run) run=true;
            else if(f=="--measure-translation"&&!measure_translation) measure_translation=true;
            else if(f=="--live"&&!live) live=true;
            else if(f=="--home"&&!from_home) from_home=true;
            else if(f=="--language") {
                const std::string_view value=++i<argc?argv[i]:"";
                if(value!="tr" && value!="en") throw std::invalid_argument("Language must be tr or en");
                ui_language=value=="en"?UiLanguage::english:UiLanguage::turkish;
            }
            else if(f=="--store" && store.empty()) {
                if(++i>=argc) throw std::invalid_argument("Missing store directory");
                store=wide_values[i];
                if(!store.is_absolute() || !std::filesystem::is_directory(store))
                    throw std::invalid_argument("The store must be an existing absolute directory");
            }
            else if(f=="--caption") {
                if(++i>=argc) throw std::invalid_argument("Missing caption size");
                const std::string_view value=argv[i];
                const auto p=std::from_chars(value.data(),value.data()+value.size(),caption_percent);
                if(p.ec!=std::errc{} || p.ptr!=value.data()+value.size() || caption_percent<0 || caption_percent>200 ||
                    (caption_percent && caption_percent<50)) throw std::invalid_argument("Invalid caption size");
            }
            else if(f=="--ocr-subtitle-prepare"&&!subtitle_prepare) {
#ifndef COMPANION_REGIONS_OCR
                throw std::invalid_argument("OCR is disabled in this build");
#else
                subtitle_prepare=true;
                preparation_profile=OcrPreparationProfile::glyph_union_v2;
#endif
            }
            else if(f=="--ocr-subtitle-profile") {
#ifndef COMPANION_REGIONS_OCR
                throw std::invalid_argument("OCR is disabled in this build");
#else
                if(subtitle_prepare) throw std::invalid_argument("Unknown or repeated option");
                if(++i>=argc) throw std::invalid_argument("Missing subtitle profile");
                const std::string_view value=argv[i];
                if(value=="glyph_union_v2") preparation_profile=OcrPreparationProfile::glyph_union_v2;
                else if(value=="glyph_mask_v3") preparation_profile=OcrPreparationProfile::glyph_mask_v3;
                else throw std::invalid_argument("Unknown subtitle profile");
                subtitle_prepare=true;
#endif
            }
            else if(f=="--ocr-subtitle-mode"&&!subtitle_mode) {
#ifndef COMPANION_REGIONS_OCR
                throw std::invalid_argument("OCR is disabled in this build");
#else
                subtitle_mode=true;
#endif
            }
            else if(f=="--ocr-local-python" || f=="--ocr-local-bootstrap" || f=="--ocr-local-config") {
#ifndef COMPANION_REGIONS_OCR
                throw std::invalid_argument("OCR is disabled in this build");
#else
                auto& path=f=="--ocr-local-python"?local_python:(f=="--ocr-local-bootstrap"?local_bootstrap:local_config);
                if(!path.empty()) throw std::invalid_argument("Unknown or repeated option");
                if(++i>=argc || !*wide_values[i]) throw std::invalid_argument("Missing OCR path");
                path=wide_values[i];
#endif
            }
            else if(f=="--ocr-executable" || f=="--ocr-tessdata") {
#ifndef COMPANION_REGIONS_OCR
                throw std::invalid_argument("OCR is disabled in this build");
#else
                auto& path=f=="--ocr-executable"?ocr_executable:ocr_tessdata;
                if(!path.empty()) throw std::invalid_argument("Unknown or repeated option");
                if(++i>=argc || !*wide_values[i]) throw std::invalid_argument("Missing OCR path");
                path=wide_values[i];
#endif
            }
            else if(f=="--deepl-simulated"&&!deepl_simulated) {
                deepl_simulated=true;
            }
            else if(f=="--deepl-python" || f=="--deepl-bootstrap" || f=="--deepl-config") {
                auto& path=f=="--deepl-python"?deepl_python:(f=="--deepl-bootstrap"?deepl_bootstrap:deepl_config);
                if(!path.empty()) throw std::invalid_argument("Unknown or repeated option");
                if(++i>=argc || !*wide_values[i]) throw std::invalid_argument("Missing DeepL path");
                path=wide_values[i];
            }
            else if(f=="--deepl-fingerprint") {
                if(!deepl_fingerprint.empty()) throw std::invalid_argument("Unknown or repeated option");
                if(++i>=argc) throw std::invalid_argument("Missing DeepL fingerprint");
                deepl_fingerprint=argv[i];
            }
            else if(f=="--deepl-context"&&!deepl_context_selected) {
                if(++i>=argc) throw std::invalid_argument("Missing DeepL context mode");
                const std::string_view value=argv[i];
                if(value=="on") deepl_context_on=true;
                else if(value=="off") deepl_context_on=false;
                else throw std::invalid_argument("DeepL context must be on or off");
                deepl_context_selected=true;
            }
            else if((f=="--pid"&&!pid)||(f=="--hwnd"&&!hwnd)) {
                if(++i>=argc) throw std::invalid_argument("Missing option value");
                const std::string_view value=argv[i]; std::uint64_t n=0;
                const auto p=std::from_chars(value.data(),value.data()+value.size(),n);
                if(p.ec!=std::errc{}||p.ptr!=value.data()+value.size()||!n) throw std::invalid_argument("Invalid target number");
                if(f=="--pid") { if(n>MAXDWORD) throw std::invalid_argument("Invalid PID"); pid=static_cast<DWORD>(n); }
                else hwnd=static_cast<std::uintptr_t>(n);
            } else throw std::invalid_argument("Unknown or repeated option");
        }
        if(subtitle_prepare && !subtitle_mode) throw std::invalid_argument("Subtitle preparation requires subtitle mode");
        const bool local_requested=!local_python.empty() || !local_bootstrap.empty() || !local_config.empty();
        if(local_requested && (local_python.empty() || local_bootstrap.empty() || local_config.empty()))
            throw std::invalid_argument("All three local OCR paths are required");
        if(local_requested && (!ocr_executable.empty() || !ocr_tessdata.empty() || subtitle_prepare || self || engine_test))
            throw std::invalid_argument("Local OCR cannot combine with Tesseract paths, preparation or engine tests");
        if(ocr_executable.empty()!=ocr_tessdata.empty()) throw std::invalid_argument("Both OCR paths are required together");
        auto absolute_local=[](const std::filesystem::path& path) {
            const auto& value=path.native();
            return path.is_absolute() && value.size()>=3 && value[1]==L':' &&
                ((value[0]>=L'A' && value[0]<=L'Z') || (value[0]>=L'a' && value[0]<=L'z')) && (value[2]==L'\\' || value[2]==L'/');
        };
        const bool replay_requested=!replay_media.empty() || !replay_library.empty() || replay_start || replay_seconds;
        if (replay_check_region && (!replay_requested || !measure_translation))
            throw std::invalid_argument("Replay check requires saved video and translation timing");
        if (replay_requested) {
#ifndef COMPANION_REGIONS_REPLAY
            throw std::invalid_argument("Video replay is disabled in this build");
#else
            if (demo || pid || hwnd || self || engine_test || run)
                throw std::invalid_argument("Video replay cannot combine with other source modes");
            if (!absolute_local(replay_media) || !absolute_local(replay_library) ||
                !std::filesystem::is_regular_file(replay_media) || !std::filesystem::is_regular_file(replay_library))
                throw std::invalid_argument("Video replay requires an existing absolute local video and VLC library");
#endif
        }
        if(!ocr_executable.empty() && (!absolute_local(ocr_executable) || !absolute_local(ocr_tessdata)))
            throw std::invalid_argument("OCR paths must be absolute local paths");
        if(local_requested && (!absolute_local(local_python) || !absolute_local(local_bootstrap) || !absolute_local(local_config)))
            throw std::invalid_argument("OCR paths must be absolute local paths");
        // Translation provider selection mirrors the local-OCR three-path style:
        // either the scripted simulated provider or all four explicit bridge
        // options; the private config path is passed, never a key.
        const bool deepl_requested=!deepl_python.empty() || !deepl_bootstrap.empty() ||
            !deepl_config.empty() || !deepl_fingerprint.empty();
        if(deepl_requested && (deepl_python.empty() || deepl_bootstrap.empty() ||
            deepl_config.empty() || deepl_fingerprint.empty()))
            throw std::invalid_argument("All four DeepL bridge options are required");
        if(deepl_requested && deepl_simulated)
            throw std::invalid_argument("DeepL bridge options cannot combine with the simulated provider");
        if(deepl_requested && (self || engine_test))
            throw std::invalid_argument("DeepL bridge options cannot combine with self-test or engine tests");
        if(deepl_simulated && self)
            throw std::invalid_argument("Simulated translation cannot combine with self-test");
        if(deepl_requested) {
#ifndef COMPANION_REGIONS_TRANSLATION
            throw std::invalid_argument("DeepL bridge options require a translation-enabled build");
#else
            auto hex64=[](const std::string& value) {
                if(value.size()!=64) return false;
                for(const char c:value) {
                    const auto v=static_cast<unsigned char>(c);
                    if(!((v>='0'&&v<='9')||(v>='a'&&v<='f'))) return false;
                }
                return true;
            };
            if(!absolute_local(deepl_python) || !absolute_local(deepl_bootstrap) || !absolute_local(deepl_config))
                throw std::invalid_argument("DeepL paths must be absolute local paths");
            if(!hex64(deepl_fingerprint))
                throw std::invalid_argument("DeepL fingerprint must be 64 lowercase hex characters");
#endif
        }
        if(self && !ocr_executable.empty()) throw std::invalid_argument("Self-test uses a fake provider; real engine paths are not accepted");
        if((self||engine_test)!=run || (self&&engine_test) || ((self||engine_test)&&(demo||pid||hwnd)) || (demo&&(pid||hwnd)) || (!replay_requested&&!demo&&!self&&!engine_test&&!pid) || (hwnd&&!pid))throw std::invalid_argument("Use --demo, explicit --pid [--hwnd], or --self-test --run");
        if(engine_test && ocr_executable.empty()) throw std::invalid_argument("Generated engine UI test requires both explicit OCR paths");
        if(subtitle_mode && ocr_executable.empty() && !local_requested) throw std::invalid_argument("Subtitle mode requires both explicit OCR paths");
        if (measure_translation && !self && (engine_test || (!deepl_requested && !deepl_simulated) ||
            (ocr_executable.empty() && !local_requested)))
            throw std::invalid_argument("Viewer timing requires both OCR and translation, or --self-test --run");
        if (start_region && (replay_check_region || self || engine_test))
            throw std::invalid_argument("A start region requires an interactive source");
        if (live && (!subtitle_mode || !local_requested || (!deepl_requested && !deepl_simulated)))
            throw std::invalid_argument("Live mode requires subtitle mode, local OCR and translation");
        if (!store.empty() && !live) throw std::invalid_argument("A store requires live mode");
        // Sharp text on scaled displays without changing the fixed layout units.
        if (!self && !engine_test) SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
        Runtime runtime;App app;app.from_home=from_home;app.single_selection=!(self||engine_test); if(app.single_selection) { app.mode=Mode::regions; app.config.content={0,0,1,1}; } app.demo=demo||self||engine_test; app.subtitle_mode=subtitle_mode; app.preparation_profile=preparation_profile;
        if (measure_translation && !self) app.viewer_timing=std::make_unique<ViewerTiming>(app.translation_now());
#ifdef COMPANION_REGIONS_OCR
        if(!ocr_executable.empty() || local_requested) {
            companion::windows::TesseractCliOptions options{ocr_executable,ocr_tessdata};
            OcrSchedulerOptions scheduler_options;
            scheduler_options.preparation_profile=preparation_profile;
            if(subtitle_mode) {
                scheduler_options.admission_policy=OcrAdmissionPolicy::subtitle_latest_pending;
                scheduler_options.max_recognition_age=std::chrono::milliseconds(local_requested?3500:1500);
                scheduler_options.display_ttl=scheduler_options.max_recognition_age;
            }
            app.local_engine=local_requested;
            app.ocr_display_ttl=scheduler_options.display_ttl;
            companion::windows::LocalOcrOptions local_options{local_python,local_bootstrap,local_config};
            const auto readiness=app.local_readiness;
            app.ocr=std::make_unique<OcrScheduler>([options,local_options,local_requested,readiness]() -> std::unique_ptr<OcrProvider> {
                if(local_requested) {
                    auto provider=std::make_unique<companion::windows::LocalOcrProvider>(local_options);
                    readiness->store(provider->available()?1:2);
                    return provider;
                }
                return std::make_unique<companion::windows::TesseractCliProvider>(options);
            },scheduler_options);
            std::cout<<"ocr_preparation="<<(preparation_profile==OcrPreparationProfile::glyph_mask_v3?"glyph_mask_v3":
                preparation_profile==OcrPreparationProfile::glyph_union_v2?"glyph_union_v2":"baseline")
                <<" admission="<<(subtitle_mode?"subtitle_latest_pending":"stable")<<" quality=unverified"<<std::endl;
        }
#endif
        // Translation provider: the real warm-worker bridge through explicit
        // absolute paths, or the scripted simulated provider for generated
        // demos. The single scheduler worker owns the provider; every scheduler
        // control stays on this UI owner thread.
        {
            TranslationSchedulerOptions deepl_scheduler_options;
            // The scheduler-side policy stays permissive; the app's explicit
            // Turkish opt-in control gates every automatic submission.
            deepl_scheduler_options.automatic_admission_enabled=true;
            if (live) {
                deepl_scheduler_options.automatic_min_source_bytes=2;
                app.live_gate=std::make_unique<LiveTextGate>();
                app.translation_automatic=true;
                if (!store.empty()) app.history=std::make_unique<LineHistory>(store / "history.tsv");
                app.subtitle_interval=std::chrono::milliseconds(120);
            }
            deepl_scheduler_options.provider_identity=deepl_requested?deepl_fingerprint:std::string("simulated-translation-v1");
            app.translation_context_on=deepl_context_on;
            app.translation_now=deepl_scheduler_options.now;
            app.translation_max_admission_age=deepl_scheduler_options.max_admission_age;
            app.translation_min_source_bytes=deepl_scheduler_options.automatic_min_source_bytes;
            app.translation_max_source_bytes=deepl_scheduler_options.max_source_bytes;
            if(deepl_requested) {
#ifdef COMPANION_REGIONS_TRANSLATION
                companion::windows::DeeplWorkerOptions deepl_options;
                deepl_options.python_executable=deepl_python;
                deepl_options.bootstrap=deepl_bootstrap;
                deepl_options.configuration=deepl_config;
                deepl_options.provider_fingerprint=deepl_fingerprint;
                app.translation=std::make_unique<TranslationScheduler>([deepl_options,live,store]() -> std::unique_ptr<TranslationProvider> {
                    auto provider=std::make_unique<companion::windows::DeeplWorkerProvider>(deepl_options);
                    if (live) return std::make_unique<LiveTranslationProvider>(std::move(provider),256,
                        store.empty() ? nullptr : std::make_unique<TranslationMemory>(store / "memory.tsv"));
                    return provider;
                },deepl_scheduler_options);
                // Identity metadata only; no key ever crosses this line.
                std::cout<<"translation_provider=deepl context="<<(deepl_context_on?"on":"off")
                    <<" fingerprint_prefix="<<deepl_fingerprint.substr(0,8)<<" quality=unverified"<<std::endl;
#endif
            } else if(deepl_simulated) {
                auto scripted=std::make_shared<FakeTranslationState>();
                scripted->immediate=true;
                app.translation=std::make_unique<TranslationScheduler>([scripted] {
                    return std::make_unique<UiFakeTranslationProvider>(scripted);
                },deepl_scheduler_options);
                app.translation_simulated=true;
                std::cout<<"translation_provider=simulated synthetic_replies_only quality=unverified"<<std::endl;
            }
        }
#ifdef COMPANION_REGIONS_REPLAY
        if (replay_requested) {
            app.replay=std::make_unique<ReplaySource>(replay_library,replay_media,replay_start.value_or(0),replay_seconds.value_or(45));
            app.replay_mode=true;
            std::cout << "source=saved_video timestamps=host_decoder_callback audio=off\n";
        }
#endif
        if(!app.demo && !app.replay_mode){const auto target=verify_target(pid,hwnd);runtime.result=RoInitialize(RO_INIT_MULTITHREADED);if(FAILED(runtime.result))throw std::runtime_error("WinRT initialization failed");app.source=std::make_unique<companion::windows::WindowCaptureSource>(reinterpret_cast<std::uintptr_t>(target),companion::windows::CaptureBounds{},pid);app.source->start();if(live){app.caption_target=target;app.caption_hidden=!caption_percent;app.caption=std::make_unique<CaptionOverlay>(caption_percent?caption_percent:100);}}
        WNDCLASSW wc{};wc.lpfnWndProc=procedure;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"CompanionRegionsDebugM3";wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32515));if(!RegisterClassW(&wc))throw std::runtime_error("Window class registration failed");
        if(!CreateWindowW(wc.lpszClassName,tr(L"Oyun \u00c7eviri Yard\u0131mc\u0131s\u0131",L"Game Translation Companion"),WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1080,850,nullptr,nullptr,wc.hInstance,&app))throw std::runtime_error("Window creation failed");
        ShowWindow(app.window,SW_SHOW);UpdateWindow(app.window);
        if(self){single_selection_test(app);self_test(app);three_region_ocr_test(app);subtitle_ui_test(app);
            translation_ui_test(app,measure_translation);recreate_window(app);ocr_self_test(app);return 0;}
        if(engine_test){engine_demo_test(app);return 0;}
        if(app.caption) {
            constexpr UINT keys=MOD_CONTROL|MOD_ALT;
            for(const auto& [id,modifiers,key] : {std::tuple{hotkey_caption,keys|MOD_NOREPEAT,UINT{'G'}},
                {hotkey_smaller,keys,UINT{VK_DOWN}},{hotkey_larger,keys,UINT{VK_UP}},{hotkey_reselect,keys|MOD_NOREPEAT,UINT{'Y'}}})
                if(!RegisterHotKey(app.window,id,modifiers,key)) std::cout<<"hotkey_unavailable="<<id<<std::endl;
        }
        if(!SetTimer(app.window,1,demo?100:30,nullptr))throw std::runtime_error("Timer creation failed");
        MSG msg{};
        int status;
        bool replay_check_started=false;
        while ((status=GetMessageW(&msg,nullptr,0,0))>0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (start_region && !app.closing && app.displayed() && app.mode!=Mode::running &&
                (!app.local_engine || app.local_readiness->load()==1)) {
                app.config.regions={*start_region};
                start_region.reset(); // Applied once; the user can reselect freely.
                app.primary();
            }
            if (!replay_check_region || app.closing) continue;
            if (app.fatal_error || app.replay_ended || app.local_readiness->load()==2) {
                app.begin_close();
            } else if (!replay_check_started && app.displayed() &&
                (!app.local_engine || app.local_readiness->load()==1)) {
                app.config.regions={*replay_check_region};
                if (!app.translation_automatic) app.toggle_automatic();
                app.primary();
                replay_check_started=app.mode==Mode::running;
            }
        }
        if(status<0)throw std::runtime_error("Message loop failed");
        if (app.viewer_timing) {
            const auto scope = app.replay_mode ? (deepl_simulated ? "saved_video_simulated_translation" : "saved_video_deepl") : demo
                ? (deepl_simulated ? "generated_source_simulated_translation" : "generated_source_deepl")
                : (deepl_simulated ? "game_capture_simulated_translation" : "game_capture_deepl");
            app.viewer_timing->print(std::cout,scope,app.translation->discarded_completions());
        }
        if (replay_check_region) {
            const auto& events=app.viewer_timing->events;
            const bool delivered=replay_check_started && app.replay_ended &&
                std::any_of(events.begin(),events.end(),[](const auto& event) { return event.name=="translation_control_set"; });
            std::cout << "replay_check=" << (delivered ? "passed" : "failed") << '\n';
            if (!delivered) return 1;
        }
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
