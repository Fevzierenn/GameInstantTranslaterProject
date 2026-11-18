#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "companion/region_pipeline.hpp"
#include "companion/windows/window_capture_source.hpp"
#ifdef COMPANION_REGIONS_OCR
#include "companion/windows/tesseract_cli_provider.hpp"
#include "companion/windows/local_ocr_provider.hpp"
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
#include <vector>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
LRESULT CALLBACK action_procedure(HWND, UINT, WPARAM, LPARAM) noexcept;
LRESULT CALLBACK text_procedure(HWND, UINT, WPARAM, LPARAM) noexcept;
constexpr int primary_action_id = 1001;
using namespace companion;
struct Rect { double x, y, w, h; };
enum class Mode { content, regions, running };
struct Thumbnail { std::uint64_t sequence=0; int width=0, height=0; std::vector<std::byte> pixels; };
// All source, pipeline, frame and window operations belong to the message-loop thread.
struct App {
    HWND window=nullptr, primary_action=nullptr;
    std::array<HWND,3> source_text{};
    std::unique_ptr<OcrScheduler> ocr;
    std::unique_ptr<SubtitlePresentation> subtitle_presentation;
    std::function<std::chrono::steady_clock::time_point()> presentation_now=[] { return std::chrono::steady_clock::now(); };
    bool closing=false, subtitle_mode=false, single_selection=true, local_engine=false;
    std::chrono::milliseconds ocr_display_ttl{1500};
    std::shared_ptr<std::atomic<int>> local_readiness=std::make_shared<std::atomic<int>>(0);
    OcrPreparationProfile preparation_profile=OcrPreparationProfile::baseline;
    bool subtitle_sampled=false;
    std::uint64_t subtitle_sequence=0, subtitle_seen_sequence=0;
    std::chrono::steady_clock::time_point subtitle_sample_time{};
    WNDPROC original_action_procedure=nullptr;
    std::unique_ptr<companion::windows::WindowCaptureSource> source;
    RegionPipeline pipeline;
    FramePtr preview, frozen;
    RegionConfiguration config{};
    Mode mode=Mode::content;
    bool demo=false, dragging=false;
    const wchar_t* fatal_error = nullptr;
    POINT start{}, finish{};
    std::uint64_t sequence=0, observations=0, events=0;
    double processing_us=0;
    std::wstring message=L"\u0130lk g\u00f6r\u00fcnt\u00fc bekleniyor";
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
        // Exceptional teardown also preserves message processing until the worker
        // has released its provider. Normal close finishes this before destruction.
        if (ocr) {
            closing=true;
            if(window) KillTimer(window,1);
            ocr->request_shutdown();
            while (!ocr->shutdown_complete()) {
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
    Rect viewport() const {
        RECT client{}; GetClientRect(window,&client);
        const auto& frame=displayed(); if(!frame) return {0,0,0,0};
        const double top=single_selection?178.0:208.0;
        const double reserve=single_selection?(mode==Mode::running?280.0:18.0):297.0;
        const double w=std::max(1L,client.right-24), h=std::max(1.0,client.bottom-top-reserve);
        const auto& m=frame->metadata();
        const double scale=std::min(w/static_cast<double>(m.width),h/static_cast<double>(m.height));
        return {12+(w-m.width*scale)/2,top+(h-m.height*scale)/2,m.width*scale,m.height*scale};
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
        if(!inside(p,r)) { if(single_selection) frozen.reset(); message=L"Se\u00e7im kabul edilmedi: oyun alan\u0131n\u0131n i\u00e7inde b\u0131rak\u0131n"; return; }
        const double x=std::min(start.x,p.x), y=std::min(start.y,p.y);
        const double w=std::abs(start.x-p.x), h=std::abs(start.y-p.y);
        if(w<2 || h<2) { if(single_selection) frozen.reset(); message=L"Se\u00e7im \u00e7ok k\u00fc\u00e7\u00fck; daha b\u00fcy\u00fck bir dikd\u00f6rtgen \u00e7izin"; return; }
        NormalizedRegion n{(x-r.x)/r.w,(y-r.y)/r.h,w/r.w,h/r.h};
        if(mode==Mode::content) { config.content=n; message=L"Oyun alan\u0131 se\u00e7ildi. Devam etmek i\u00e7in a\u015fa\u011f\u0131daki d\u00fc\u011fmeye t\u0131klay\u0131n"; }
        else if(single_selection) { config.regions.assign(1,n); message=L"Alan se\u00e7ildi. OCR ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n"; }
        else if(config.regions.size()<3) { config.regions.push_back(n); message=L"Altyaz\u0131 b\u00f6lgesi se\u00e7ildi. Ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n veya ba\u015fka b\u00f6lge se\u00e7in"; }
        else message=L"En fazla 3 b\u00f6lge se\u00e7ilebilir. Backspace son b\u00f6lgeyi siler";
        refresh_selection_preview();
        if(single_selection) frozen.reset();
        sync_action();
        InvalidateRect(window,nullptr,FALSE);
    }
    void clear_outputs() {
        if (ocr) ocr->reset();
        if (subtitle_presentation) subtitle_presentation->reset();
        subtitle_sampled=false; subtitle_sequence=0; subtitle_seen_sequence=0; subtitle_sample_time={};
        for (auto control:source_text) if (control) SetWindowTextW(control,L"");
        for(auto& t:thumbnails) t={};
        for(auto& t:live_thumbnails) t={};
        selection_preview=false; live_sampled=false; live_sequence=0;
        live_diagnostic_started=false; live_sample_time={}; live_diagnostic_time={};
    }
    bool action_ready() const {
        return !closing && !fatal_error && (!local_engine || local_readiness->load()==1) && displayed() && ((mode==Mode::content && config.content.width>0 && config.content.height>0)
            || (mode==Mode::regions && !config.regions.empty()));
    }
    void sync_action() {
        if (!diagnostic_started || mode!=diagnostic_mode || config.regions.size()!=diagnostic_regions) {
            std::cout << "phase=" << (mode==Mode::content?"content":mode==Mode::regions?"regions":"running")
                << " selected_regions=" << config.regions.size() << std::endl;
            diagnostic_started=true; diagnostic_mode=mode; diagnostic_regions=config.regions.size();
        }
        if (!primary_action) return;
        SetWindowTextW(primary_action, single_selection ? (mode==Mode::running?L"OCR \u00e7al\u0131\u015f\u0131yor":L"OCR ba\u015flat") : mode==Mode::content ? L"Oyun alan\u0131n\u0131 onayla >" :
            mode==Mode::regions ? L"Se\u00e7ilen b\u00f6lgelerle ba\u015flat >" : L"\u0130zleme \u00e7al\u0131\u015f\u0131yor");
        EnableWindow(primary_action, action_ready());
        layout_text();
    }
    void primary() {
        if (!action_ready()) return;
        key(VK_RETURN);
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
        if(subtitle_sampled && m.acquired_at-subtitle_sample_time<std::chrono::milliseconds(250)) return;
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
        pipeline.reset(); clear_outputs(); frozen=preview; dragging=false; ReleaseCapture();
        mode=single_selection?Mode::regions:(content?Mode::content:Mode::regions);
        if(single_selection) { config.content={0,0,1,1}; frozen.reset(); }
        else if(content) config.content={0,0,0,0};
        config.regions.clear(); message=content?L"Fareyle oyun g\u00f6r\u00fcnt\u00fcs\u00fcn\u00fc \u00e7evreleyen bir dikd\u00f6rtgen \u00e7izin":L"Fareyle altyaz\u0131n\u0131n bulundu\u011fu alan\u0131 se\u00e7in (en fazla 3 b\u00f6lge)";
        if(single_selection) message=L"Okunacak alan\u0131 oyun g\u00f6r\u00fcnt\u00fcs\u00fc \u00fczerinde \u00e7izin";
        sync_action();
    }
    void key(WPARAM key) {
        if(key==VK_ESCAPE) { SendMessageW(window,WM_CLOSE,0,0); return; }
        if(closing || fatal_error) return;
        if(key=='C') edit(true);
        if(key=='R' && config.content.width>0) edit(false);
        if(key==VK_BACK && mode==Mode::regions && !config.regions.empty()) { config.regions.pop_back(); refresh_selection_preview(); message=L"Son b\u00f6lge silindi; yeni bir b\u00f6lge se\u00e7ebilirsiniz"; }
        if(single_selection && key==VK_RETURN && !action_ready()) return;
        if(key==VK_RETURN && displayed()) {
            if(mode==Mode::content && config.content.width>0) { mode=Mode::regions; message=L"Fareyle altyaz\u0131n\u0131n bulundu\u011fu alan\u0131 se\u00e7in; ard\u0131ndan Ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n"; }
            else if(mode==Mode::regions && config.regions.empty()) {
                message=L"\u00d6nce altyaz\u0131n\u0131n bulundu\u011fu alan\u0131 se\u00e7in";
            }
            else if(mode==Mode::regions) {
                const auto& m=displayed()->metadata(); config.session_id=m.session_id; config.frame_width=m.width; config.frame_height=m.height;
                pipeline.configure(config); run_events=0; frozen.reset(); mode=Mode::running;
                configure_ocr();
                message=L"\u0130zleme ba\u015flad\u0131. Hen\u00fcz kararl\u0131 de\u011fi\u015fim yok; canl\u0131 b\u00f6lgeler a\u015fa\u011f\u0131da";
            }
        }
        sync_action();
        InvalidateRect(window,nullptr,FALSE);
    }
    FramePtr demo_frame(std::size_t width=960,std::size_t height=600,std::uint64_t session=1) {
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
        const wchar_t* line=(sequence/150)%2?L"The gate is open.":L"Welcome to the adventure.";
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
        if(changed) { pipeline.reset(); frozen.reset(); config={}; clear_outputs(); mode=single_selection?Mode::regions:Mode::content; if(single_selection) config.content={0,0,1,1}; dragging=false; ReleaseCapture(); message=L"Kaynak boyutu veya oturumu de\u011fi\u015fti; oyun alan\u0131n\u0131 yeniden se\u00e7in"; }
        // While editing, retain one immutable frozen frame and promptly discard incoming frames.
        if(frozen && !single_selection) return;
        preview=std::move(frame);
        if(single_selection && mode!=Mode::running) {
            config.content={0,0,1,1}; mode=Mode::regions;
            if(config.regions.empty()) message=L"Okunacak alan\u0131 g\u00f6r\u00fcnt\u00fc \u00fczerinde \u00e7izin";
            sync_action(); return;
        }
        if(mode!=Mode::running) { frozen=preview; message=changed?L"Kaynak de\u011fi\u015fti; oyun alan\u0131n\u0131 yeniden \u00e7izin":L"Fareyle oyun g\u00f6r\u00fcnt\u00fcs\u00fcn\u00fc \u00e7evreleyen bir dikd\u00f6rtgen \u00e7izin"; sync_action(); return; }
        const auto before=std::chrono::steady_clock::now();
        // The batch dies before the next process call. Only bounded display thumbnails persist.
        auto updates=pipeline.process(*preview);
        processing_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count();
        for(const auto& u:updates) {
            ++events; ++run_events;
            auto& output=thumbnails.at(u.region_index);
            const auto& cm=u.crop->metadata();
            output=thumbnail(*u.crop,{0,0,cm.width,cm.height});
            message=L"Kararl\u0131 g\u00f6r\u00fcnt\u00fc de\u011fi\u015fimi alg\u0131land\u0131: b\u00f6lge "+std::to_wstring(u.region_index+1);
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
        if(demo) accept(demo_frame());
        else if(source) {
            if(auto frame=source->take_latest()) accept(std::move(frame));
            if(source->state()!=SourceState::running) { pipeline.reset(); clear_outputs(); frozen.reset(); preview.reset(); config={}; mode=Mode::content; const auto error = source->error_info(); message=L"G\u00f6r\u00fcnt\u00fc alma durdu: kategori="+std::to_wstring(static_cast<int>(error.category))+L" kod="+std::to_wstring(error.native_code)+L" a\u015fama="+std::to_wstring(error.native_stage); sync_action(); KillTimer(window,1); }
        }
        if(local_engine) sync_action();
        InvalidateRect(window,nullptr,FALSE);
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
            if(ocr && i<config.regions.size() && mode==Mode::running && !closing && !fatal_error) {
                if(subtitle_mode && subtitle_presentation) value=wide_text(subtitle_presentation->region_state(i).text_utf8);
                else {
                    const auto state=ocr->region_state(i);
                    if(state.phase==OcrPhase::terminal && state.status==OcrStatus::success) value=wide_text(state.text_utf8);
                }
            }
            // Avoid resetting the user's selection/scroll on every timer tick.
            const int length=GetWindowTextLengthW(source_text[i]);
            std::wstring current(static_cast<std::size_t>(length)+1,L'\0');
            GetWindowTextW(source_text[i],current.data(),length+1); current.resize(static_cast<std::size_t>(length));
            if(current!=value) SetWindowTextW(source_text[i],value.c_str());
        }
    }
    std::wstring ocr_status(std::size_t i) const {
        if(!ocr) return L"OCR kapal\u0131";
        if(closing) return L"OCR kapat\u0131l\u0131yor";
        if(fatal_error) return L"OCR durduruldu";
        if(mode!=Mode::running || i>=config.regions.size()) return L"B\u00f6lge se\u00e7ilmedi";
        const auto state=ocr->region_state(i);
        if(subtitle_mode && state.status==OcrStatus::success) {
            auto value=state.text_utf8.empty()?L"Son OCR bo\u015f":L"Son OCR";
            return std::wstring(value)+L" #"+std::to_wstring(state.identity.sequence_id)+L" / "+std::to_wstring(state.sample_age.count())+L" ms"+(state.work_pending?L"; yeni OCR":L"");
        }
        if(state.phase==OcrPhase::waiting && subtitle_mode) return L"Deneysel: b\u00f6lge aday\u0131 bekleniyor";
        if(state.phase==OcrPhase::waiting) return L"Kararl\u0131 g\u00f6r\u00fcnt\u00fc bekleniyor";
        if(state.phase==OcrPhase::pending) return L"OCR i\u015fleniyor";
        if(!state.status) return L"OCR sonucu bekleniyor";
        switch(*state.status) {
        case OcrStatus::success: return state.text_utf8.empty()?L"Metin bulunamad\u0131":L"Kaynak metin haz\u0131r";
        case OcrStatus::expired: return state.work_pending?L"Metin eskidi; yeni OCR bekliyor":L"Metin eskidi; kullan\u0131lam\u0131yor";
        case OcrStatus::cancelled: return L"OCR iptal edildi";
        case OcrStatus::timeout: return L"OCR zaman a\u015f\u0131m\u0131";
        case OcrStatus::unavailable: return L"OCR motoru veya modeli kullan\u0131lam\u0131yor";
        case OcrStatus::invalid_input: return L"OCR g\u00f6r\u00fcnt\u00fcs\u00fc ge\u00e7ersiz";
        case OcrStatus::invalid_output: return L"OCR metni ge\u00e7ersiz";
        case OcrStatus::output_limit: return L"OCR metin s\u0131n\u0131r\u0131 a\u015f\u0131ld\u0131";
        case OcrStatus::resource_limit: return L"OCR bellek s\u0131n\u0131r\u0131 a\u015f\u0131ld\u0131";
        case OcrStatus::process_failure: return L"OCR i\u015flemi ba\u015far\u0131s\u0131z";
        }
        return L"OCR hatas\u0131";
    }
    std::wstring presentation_status(std::size_t i) const {
        if(!subtitle_mode) return L"Kaynak metin (\u0130ngilizce)";
        if(!subtitle_presentation || closing || fatal_error || mode!=Mode::running || i>=config.regions.size())
            return L"Deneysel kaynak; do\u011frulanmad\u0131";
        const auto state=subtitle_presentation->region_state(i);
        if(!state.displayed_identity || !state.acquired_at)
            return state.phase==SubtitlePresentationPhase::expired?L"G\u00f6sterim eskidi":
                state.phase==SubtitlePresentationPhase::empty?L"Kaynak metin yok":L"Kaynak bekleniyor";
        const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(presentation_now()-*state.acquired_at);
        const auto label=state.phase==SubtitlePresentationPhase::temporal_agreement?L"\u0130ki okumada ayn\u0131":L"\u0130lk okuma";
        return std::wstring(label)+L" #"+std::to_wstring(state.displayed_identity->sequence_id)+L" / "+
            std::to_wstring(std::max<std::int64_t>(0,age.count()))+L" ms";
    }
    void layout_text() {
        RECT client{}; GetClientRect(window,&client);
        const int slot=std::max(1L,(client.right-24)/3);
        for(std::size_t i=0;i<source_text.size();++i) if(source_text[i]) {
            const bool visible=!single_selection || (mode==Mode::running && i==0);
            ShowWindow(source_text[i],visible?SW_SHOW:SW_HIDE);
            MoveWindow(source_text[i],single_selection?12:12+static_cast<int>(i)*slot,client.bottom-85,
                std::max(1L,single_selection?client.right-24:static_cast<LONG>(slot-12)),73,TRUE);
        }
    }
    void begin_close() {
        if(closing) return;
        closing=true; KillTimer(window,1); dragging=false; ReleaseCapture();
        if(source) source->stop();
        pipeline.reset(); clear_outputs(); sync_action();
        if(ocr) ocr->request_shutdown();
        service_ocr();
    }
    void service_ocr() {
        if(closing) {
            if(!ocr || ocr->shutdown_complete()) DestroyWindow(window);
            return;
        }
        if(ocr) {
            if(auto completion=ocr->poll(); completion && subtitle_mode && subtitle_presentation)
                subtitle_presentation->consume(completion->result);
            sync_ocr_text(); InvalidateRect(window,nullptr,FALSE);
        }
    }
    static void bitmap(HDC dc,Rect r,const void* pixels,int width,int height) {
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        StretchDIBits(dc,static_cast<int>(r.x),static_cast<int>(r.y),static_cast<int>(r.w),static_cast<int>(r.h),0,0,width,height,pixels,&info,DIB_RGB_COLORS,SRCCOPY);
    }
    static void outline(HDC dc,Rect r,COLORREF color) {
        HPEN pen=CreatePen(PS_SOLID,2,color); const auto old=SelectObject(dc,pen); const auto brush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
        Rectangle(dc,static_cast<int>(r.x),static_cast<int>(r.y),static_cast<int>(r.x+r.w),static_cast<int>(r.y+r.h)); SelectObject(dc,brush);SelectObject(dc,old);DeleteObject(pen);
    }
    void paint() {
        PAINTSTRUCT ps{}; HDC dc=BeginPaint(window,&ps);
        struct PaintEnd { HWND window; PAINTSTRUCT* paint; ~PaintEnd() { EndPaint(window,paint); } } paint_end{window,&ps};
        RECT client{};GetClientRect(window,&client); FillRect(dc,&client,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH))); SetTextColor(dc,RGB(240,240,240));SetBkMode(dc,TRANSPARENT);
        auto text=[&](int x,int y,const std::wstring& s,int height=20){ RECT bounds{x,y,client.right-12,y+height}; DrawTextW(dc,s.c_str(),static_cast<int>(s.size()),&bounds,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX); };
        if(single_selection) {
            text(12,8,local_engine?L"Yerel OCR - tek alan":L"Tesseract OCR - tek alan",26);
            text(12,38,mode==Mode::running?L"Se\u00e7ti\u011finiz alan okunuyor. Yeni alan i\u00e7in R tu\u015funa bas\u0131n.":
                L"1. Okunacak alan\u0131 fareyle \u00e7izin.  2. OCR ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n.",24);
            text(12,68,local_engine && local_readiness->load()==0?L"Yerel OCR haz\u0131rlan\u0131yor; birka\u00e7 saniye bekleyin...":
                local_engine && local_readiness->load()==2?L"Yerel OCR a\u00e7\u0131lamad\u0131; yap\u0131land\u0131rmay\u0131 kontrol edip pencereyi yeniden a\u00e7\u0131n.":message,24);
            text(12,98,L"T\u00fcm yaz\u0131lar\u0131 se\u00e7imin i\u00e7inde b\u0131rak\u0131n. R: yeniden se\u00e7 | Esc: kapat",24);
            text(360,138,L"Deneysel OCR; T\u00fcrk\u00e7e \u00e7eviri hen\u00fcz ba\u011fl\u0131 de\u011fil.",24);
        } else {
        text(12,8,demo?L"YAPAY DEMO - oyun g\u00f6r\u00fcnt\u00fcs\u00fc al\u0131nm\u0131yor":L"Oyun penceresi g\u00f6r\u00fcnt\u00fcs\u00fc - b\u00f6lge se\u00e7imi denemesi");
        const auto title=mode==Mode::content ? L"ADIM 1 / 3: Oyun alan\u0131n\u0131 se\u00e7in" :
            mode==Mode::regions ? L"ADIM 2 / 3: Altyaz\u0131 b\u00f6lgelerini se\u00e7in" : L"ADIM 3 / 3: B\u00f6lgeler izleniyor";
        HFONT banner=CreateFontW(26,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        const auto old_font=SelectObject(dc,banner);
        text(12,30,title,32);
        SelectObject(dc,old_font); DeleteObject(banner);
        text(12,65,mode==Mode::content ? L"1. Fareyi bas\u0131l\u0131 tutup oyun g\u00f6r\u00fcnt\u00fcs\u00fcn\u00fcn \u00e7evresini \u00e7izin.  2. Oyun alan\u0131n\u0131 onayla d\u00fc\u011fmesine t\u0131klay\u0131n." :
            mode==Mode::regions ? L"1. Oyun i\u00e7inde altyaz\u0131 alan\u0131n\u0131 \u00e7izin (en fazla 3).  2. Se\u00e7ilen b\u00f6lgelerle ba\u015flat d\u00fc\u011fmesine t\u0131klay\u0131n." :
            run_events ? L"Canl\u0131: g\u00fcncel b\u00f6lge g\u00f6r\u00fcnt\u00fcs\u00fc. Son kararl\u0131: son alg\u0131lanan sabit de\u011fi\u015fim; eski kalabilir." :
            L"\u0130zleme \u00e7al\u0131\u015f\u0131yor; hen\u00fcz kararl\u0131 de\u011fi\u015fim alg\u0131lanmad\u0131. Sabit kalan g\u00f6r\u00fcnt\u00fc yeni olay \u00fcretmez.");
        text(12,87,L"Se\u00e7ilen altyaz\u0131 b\u00f6lgesi: "+std::to_wstring(config.regions.size())+L" / 3    |    "+(ocr?(subtitle_mode?L"Deneysel altyaz\u0131 OCR; do\u011frulanmam\u0131\u015f":L"OCR etkin (\u0130ngilizce)"):L"OCR kapal\u0131")+L"; \u00e7eviri hen\u00fcz uygulanmad\u0131.");
        text(12,109,fatal_error ? fatal_error : message);
        text(12,166,L"Enter: devam  |  C: oyun alan\u0131n\u0131 yeniden se\u00e7  |  R: b\u00f6lgeleri yenile  |  Backspace: son b\u00f6lgeyi sil  |  Esc: \u00e7\u0131k");
        // Selection provenance only; this does not describe a later observation
        // or the independently retained subtitle presentation sample.
        const auto profile_label=preparation_profile==OcrPreparationProfile::glyph_mask_v3 ? L"  Se\u00e7ili deneysel profil: glyph_mask_v3" :
            preparation_profile==OcrPreparationProfile::glyph_union_v2 ? L"  Se\u00e7ili deneysel profil: glyph_union_v2" : L"";
        text(12,186,L"G\u00f6r\u00fcnt\u00fc="+std::to_wstring(observations)+L"  Kararl\u0131 de\u011fi\u015fim="+std::to_wstring(events)+L"  Son i\u015flem (\u00b5s)="+std::to_wstring(static_cast<unsigned long long>(processing_us))+profile_label);
        }
        if(displayed()) {
            const auto& m=displayed()->metadata(); const auto v=viewport();
            // Frame rows may be padded; GDI expects tightly packed rows at this width.
            if(m.stride==m.width*4) bitmap(dc,v,displayed()->pixels().data(),static_cast<int>(m.width),static_cast<int>(m.height));
            else { std::vector<std::byte> packed(m.width*m.height*4); for(std::size_t y=0;y<m.height;++y) std::copy_n(displayed()->pixels().data()+y*m.stride,m.width*4,packed.data()+y*m.width*4); bitmap(dc,v,packed.data(),static_cast<int>(m.width),static_cast<int>(m.height)); }
            if(config.content.width>0) { const auto c = content_display();if(!single_selection) outline(dc,c,RGB(50,255,70)); for(const auto& n:config.regions) outline(dc,{c.x+n.x*c.w,c.y+n.y*c.h,n.width*c.w,n.height*c.h},RGB(255,210,40)); }
            if(dragging) outline(dc,{static_cast<double>(std::min(start.x,finish.x)),static_cast<double>(std::min(start.y,finish.y)),static_cast<double>(std::abs(start.x-finish.x)),static_cast<double>(std::abs(start.y-finish.y))},RGB(255,255,255));
        }
        if(single_selection && mode!=Mode::running) return;
        const int slot=std::max(1L,(client.right-24)/(single_selection?1:3));
        const int card=std::max(1,(slot-12)/2);
        for(std::size_t i=0;i<(single_selection?1:live_thumbnails.size());++i) {
            const int x=12+static_cast<int>(i)*slot;
            auto draw_card=[&](int left,const Thumbnail& t,const std::wstring& label) {
                RECT label_bounds{left,client.bottom-275,left+card,client.bottom-252};
                DrawTextW(dc,label.c_str(),static_cast<int>(label.size()),&label_bounds,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
                if(t.pixels.empty()) return;
                const double scale=std::min(1.0,static_cast<double>(card)/t.width);
                bitmap(dc,{static_cast<double>(left),static_cast<double>(client.bottom-252),t.width*scale,t.height*scale},t.pixels.data(),t.width,t.height);
            };
            draw_card(x,live_thumbnails[i],(selection_preview?L"Donmu\u015f se\u00e7im ":L"Canl\u0131 ")+std::to_wstring(i+1));
            draw_card(x+card+4,thumbnails[i],L"Son kararl\u0131 "+std::to_wstring(i+1));
            const auto status=ocr_status(i);
            RECT status_bounds{x,client.bottom-137,x+slot-12,client.bottom-112};
            DrawTextW(dc,status.c_str(),-1,&status_bounds,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
            const auto provenance=presentation_status(i);
            RECT provenance_bounds{x,client.bottom-108,x+slot-12,client.bottom-87};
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
                app->primary_action=CreateWindowW(L"BUTTON",L"Oyun alan\u0131n\u0131 onayla >",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_DEFPUSHBUTTON,
                    12,132,330,30,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(primary_action_id)),GetModuleHandleW(nullptr),nullptr);
                if (!app->primary_action) return -1;
                app->original_action_procedure=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(app->primary_action,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(action_procedure)));
                for(auto& control:app->source_text) {
                    control=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|
                        ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,0,0,1,1,window,nullptr,GetModuleHandleW(nullptr),nullptr);
                    if(!control) return -1;
                    SendMessageW(control,EM_SETLIMITTEXT,128*1024,0);
                    const auto original=SetWindowLongPtrW(control,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(text_procedure));
                    SetWindowLongPtrW(control,GWLP_USERDATA,original);
                }
                app->layout_text();
                if(!SetTimer(window,2,30,nullptr)) return -1;
                app->sync_action();
                return 0;
            case WM_COMMAND:
                if (LOWORD(w)==primary_action_id && HIWORD(w)==BN_CLICKED && reinterpret_cast<HWND>(l)==app->primary_action) app->primary();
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
            case WM_KEYDOWN:
                if (w==VK_TAB && app->action_ready()) SetFocus(app->primary_action);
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
            case WM_SIZE:
                if(app->single_selection) app->frozen.reset();
                app->dragging = false;
                ReleaseCapture();
                if (app->primary_action) MoveWindow(app->primary_action,12,132,std::max(1, std::min(330,GET_X_LPARAM(l)-24)),30,TRUE);
                app->layout_text();
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            case WM_DESTROY:
                KillTimer(window, 1);
                KillTimer(window, 2);
                if (app->source) app->source->stop();
                PostQuitMessage(0);
                return 0;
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
            app->fatal_error = L"Aray\u00fcz hatas\u0131: i\u015flem durduruldu. Esc ile \u00e7\u0131k\u0131n";
            app->sync_action();
            InvalidateRect(window, nullptr, FALSE);
        }
    }
    return DefWindowProcW(window, message, w, l);
}
// A focused native button routes keyboard shortcuts through the owner, too.
LRESULT CALLBACK action_procedure(HWND button, UINT message, WPARAM w, LPARAM l) noexcept {
    auto* app=reinterpret_cast<App*>(GetWindowLongPtrW(GetParent(button),GWLP_USERDATA));
    if (app && message==WM_KEYDOWN && (w==VK_RETURN || w==VK_TAB || w==VK_ESCAPE || w=='C' || w=='R' || w==VK_BACK)) {
        if (w==VK_RETURN) SendMessageW(app->window,WM_COMMAND,MAKEWPARAM(primary_action_id,BN_CLICKED),reinterpret_cast<LPARAM>(button));
        else if (w==VK_TAB) SetFocus(app->window);
        else SendMessageW(app->window,WM_KEYDOWN,w,l);
        return 0;
    }
    return app && app->original_action_procedure ? CallWindowProcW(app->original_action_procedure,button,message,w,l) : DefWindowProcW(button,message,w,l);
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
    a.primary();
    require(a.mode==Mode::running && a.pipeline.configured() && a.config.regions.size()==1,
        "Single start failed to configure one region");
    a.key('R');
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
        bool demo=false,self=false,engine_test=false,run=false,subtitle_mode=false,subtitle_prepare=false;DWORD pid=0;std::uintptr_t hwnd=0;
        auto preparation_profile=OcrPreparationProfile::baseline;
        for(int i=1;i<argc;++i) {
            const std::string_view f=argv[i];
            if(f=="--help" && argc==2) {
                std::cout<<"regions_debug --demo | --pid <chiaki.exe PID> [--hwnd <decimal HWND>] | --self-test --run\n"
                    "Generated real-engine UI check: --demo-ocr-test --run with both OCR paths. Optional subtitle flags; no capture.\n"
                    "Local OCR: --ocr-local-python <base-python> --ocr-local-bootstrap <frozen-bootstrap> --ocr-local-config <frozen-config>\n"
                    "Optional OCR: --ocr-executable <absolute-local-exe> --ocr-tessdata <absolute-local-directory>\n"
                    "Experimental: --ocr-subtitle-mode (paired OCR paths required; sampled ROI, temporal agreement).\n"
                    "Optional --ocr-subtitle-prepare requires subtitle mode; experimental glyph_union_v2 for bright-on-dark 1080p.\n"
                    "Or --ocr-subtitle-profile <glyph_union_v2|glyph_mask_v3>; explicit experimental profile, requires subtitle mode.\n"
                    "Preparation selectors cannot repeat or combine; profiles do not establish text correctness.\n"
                    "Requires an OCR-enabled build and an explicitly verified engine/model. No engine discovery.\n"
                    "Draw one region directly, then start; R/C: reselect; Esc: close. No saved images/settings.\n";
                return 0;
            }
            if(f=="--demo"&&!demo) demo=true;
            else if(f=="--self-test"&&!self) self=true;
            else if(f=="--demo-ocr-test"&&!engine_test) engine_test=true;
            else if(f=="--run"&&!run) run=true;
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
        if(!ocr_executable.empty() && (!absolute_local(ocr_executable) || !absolute_local(ocr_tessdata)))
            throw std::invalid_argument("OCR paths must be absolute local paths");
        if(local_requested && (!absolute_local(local_python) || !absolute_local(local_bootstrap) || !absolute_local(local_config)))
            throw std::invalid_argument("OCR paths must be absolute local paths");
        if(self && !ocr_executable.empty()) throw std::invalid_argument("Self-test uses a fake provider; real engine paths are not accepted");
        if((self||engine_test)!=run || (self&&engine_test) || ((self||engine_test)&&(demo||pid||hwnd)) || (demo&&(pid||hwnd)) || (!demo&&!self&&!engine_test&&!pid) || (hwnd&&!pid))throw std::invalid_argument("Use --demo, explicit --pid [--hwnd], or --self-test --run");
        if(engine_test && ocr_executable.empty()) throw std::invalid_argument("Generated engine UI test requires both explicit OCR paths");
        if(subtitle_mode && ocr_executable.empty() && !local_requested) throw std::invalid_argument("Subtitle mode requires both explicit OCR paths");
        Runtime runtime;App app;app.single_selection=!(self||engine_test); if(app.single_selection) { app.mode=Mode::regions; app.config.content={0,0,1,1}; } app.demo=demo||self||engine_test; app.subtitle_mode=subtitle_mode; app.preparation_profile=preparation_profile;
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
        if(!app.demo){const auto target=verify_target(pid,hwnd);runtime.result=RoInitialize(RO_INIT_MULTITHREADED);if(FAILED(runtime.result))throw std::runtime_error("WinRT initialization failed");app.source=std::make_unique<companion::windows::WindowCaptureSource>(reinterpret_cast<std::uintptr_t>(target),companion::windows::CaptureBounds{},pid);app.source->start();}
        WNDCLASSW wc{};wc.lpfnWndProc=procedure;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"CompanionRegionsDebugM3";wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32515));if(!RegisterClassW(&wc))throw std::runtime_error("Window class registration failed");
        if(!CreateWindowW(wc.lpszClassName,L"Oyun \u00c7eviri Yard\u0131mc\u0131s\u0131 - B\u00f6lge Se\u00e7imi",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1080,850,nullptr,nullptr,wc.hInstance,&app))throw std::runtime_error("Window creation failed");
        ShowWindow(app.window,SW_SHOW);UpdateWindow(app.window);
        if(self){single_selection_test(app);self_test(app);three_region_ocr_test(app);subtitle_ui_test(app);ocr_self_test(app);return 0;}
        if(engine_test){engine_demo_test(app);return 0;}
        if(!SetTimer(app.window,1,30,nullptr))throw std::runtime_error("Timer creation failed");
        MSG msg{};int status;while((status=GetMessageW(&msg,nullptr,0,0))>0){TranslateMessage(&msg);DispatchMessageW(&msg);}if(status<0)throw std::runtime_error("Message loop failed");return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
