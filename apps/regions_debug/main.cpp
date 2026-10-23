#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "companion/region_pipeline.hpp"
#include "companion/windows/window_capture_source.hpp"
#include <windows.h>
#include <windowsx.h>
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

namespace {
using namespace companion;
struct Rect { double x, y, w, h; };
enum class Mode { content, regions, running };
struct Thumbnail { int width=0, height=0; std::vector<std::byte> pixels; };
// All source, pipeline, frame and window operations belong to the message-loop thread.
struct App {
    HWND window=nullptr;
    std::unique_ptr<companion::windows::WindowCaptureSource> source;
    RegionPipeline pipeline;
    FramePtr preview, frozen;
    RegionConfiguration config{};
    Mode mode=Mode::content;
    bool demo=false, dragging=false;
    const char* fatal_error = nullptr;
    POINT start{}, finish{};
    std::uint64_t sequence=0, observations=0, events=0;
    double processing_us=0;
    std::string message="Waiting for first frame";
    std::vector<Thumbnail> thumbnails{3};
    std::uint64_t observed_session=0;
    std::size_t observed_width=0, observed_height=0;
    ~App() {
        if (source) source->stop();
        if (window && IsWindow(window)) DestroyWindow(window);
    }
    const FramePtr& displayed() const { return frozen ? frozen : preview; }
    Rect viewport() const {
        RECT client{}; GetClientRect(window,&client);
        const auto& frame=displayed(); if(!frame) return {0,0,0,0};
        const double w=std::max(1L,client.right-24), h=std::max(1L,client.bottom-265);
        const auto& m=frame->metadata();
        const double scale=std::min(w/static_cast<double>(m.width),h/static_cast<double>(m.height));
        return {12+(w-m.width*scale)/2,88+(h-m.height*scale)/2,m.width*scale,m.height*scale};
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
        if(mode==Mode::running || !frozen || !inside(p,selectable())) return;
        dragging=true; start=finish=p; SetCapture(window);
    }
    void move_drag(POINT p) { if(dragging) { finish=p; InvalidateRect(window,nullptr,FALSE); } }
    void end_drag(POINT p) {
        if(!dragging) return;
        dragging=false; ReleaseCapture(); finish=p;
        const auto r=selectable();
        // Reject outside endpoints consistently; never extrapolate into chrome or bars.
        if(!inside(p,r)) { message="Drag rejected: endpoint outside selection bounds"; return; }
        const double x=std::min(start.x,p.x), y=std::min(start.y,p.y);
        const double w=std::abs(start.x-p.x), h=std::abs(start.y-p.y);
        if(w<2 || h<2) { message="Drag rejected: rectangle too small"; return; }
        NormalizedRegion n{(x-r.x)/r.w,(y-r.y)/r.h,w/r.w,h/r.h};
        if(mode==Mode::content) { config.content=n; message="Content selected; Enter accepts"; }
        else if(config.regions.size()<3) { config.regions.push_back(n); message="Region selected; Enter runs (maximum three)"; }
        else message="Maximum three regions; Backspace removes last";
        InvalidateRect(window,nullptr,FALSE);
    }
    void clear_outputs() { for(auto& t:thumbnails) t={}; }
    void edit(bool content) {
        if(!preview) return;
        pipeline.reset(); clear_outputs(); frozen=preview; dragging=false; ReleaseCapture();
        mode=content?Mode::content:Mode::regions;
        if(content) config.content={0,0,0,0};
        config.regions.clear(); message=content?"Drag video content, then Enter":"Drag up to three regions, then Enter";
    }
    void key(WPARAM key) {
        if(key==VK_ESCAPE) { DestroyWindow(window); return; }
        if(key=='C') edit(true);
        if(key=='R' && config.content.width>0) edit(false);
        if(key==VK_BACK && mode==Mode::regions && !config.regions.empty()) config.regions.pop_back();
        if(key==VK_RETURN && frozen) {
            if(mode==Mode::content && config.content.width>0) { mode=Mode::regions; message="Drag up to three regions, then Enter"; }
            else if(mode==Mode::regions) {
                const auto& m=frozen->metadata(); config.session_id=m.session_id; config.frame_width=m.width; config.frame_height=m.height;
                pipeline.configure(config); frozen.reset(); mode=Mode::running;
                message=config.regions.empty()?"Idle: zero regions selected":"Running: waiting for stable observations";
            }
        }
        InvalidateRect(window,nullptr,FALSE);
    }
    FramePtr demo_frame(std::size_t width=960,std::size_t height=600,std::uint64_t session=1) {
        std::vector<std::byte> pixels(width*height*4);
        for(std::size_t y=0;y<height;++y) for(std::size_t x=0;x<width;++x) {
            unsigned b=12,g=12,r=12;
            if(y<32) { b=80;g=55;r=40; }
            if(x>=40 && x<width-40 && y>=70 && y<height-70) { b=65;g=45;r=26; }
            const auto phase=(sequence/60)%3;
            if(y>height-160 && y<height-135 && x>150 && x<width-150 && ((x/22+phase)%5!=0)) { b=230;g=230;r=230; }
            const auto i=(y*width+x)*4; pixels[i]=std::byte(b);pixels[i+1]=std::byte(g);pixels[i+2]=std::byte(r);pixels[i+3]=std::byte{255};
        }
        FrameMetadata m{session,++sequence,std::chrono::steady_clock::now(),width,height,width*4,PixelFormat::bgra8,ColorSpace::srgb_sdr,std::nullopt};
        return Frame::copy(m,pixels);
    }
    void accept(FramePtr frame) {
        const auto& m=frame->metadata(); ++observations;
        const bool changed=observed_session && (observed_session!=m.session_id || observed_width!=m.width || observed_height!=m.height);
        observed_session=m.session_id; observed_width=m.width; observed_height=m.height;
        if(changed) { pipeline.reset(); frozen.reset(); config={}; clear_outputs(); mode=Mode::content; dragging=false; ReleaseCapture(); message="Source geometry/session changed: recalibrate"; }
        // While editing, retain one immutable frozen frame and promptly discard incoming frames.
        if(frozen) return;
        preview=std::move(frame);
        if(mode!=Mode::running) { frozen=preview; message=changed?"Source changed: drag content again":"Drag video content, then Enter"; return; }
        const auto before=std::chrono::steady_clock::now();
        // The batch dies before the next process call. Only bounded display thumbnails persist.
        const auto updates=pipeline.process(*preview);
        processing_us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count();
        for(const auto& u:updates) {
            ++events; auto& t=thumbnails.at(u.region_index); const auto& cm=u.crop->metadata();
            const double scale=std::min(1.0, std::min(280.0/cm.width,110.0/cm.height));
            t.width=std::max(1,static_cast<int>(cm.width*scale)); t.height=std::max(1,static_cast<int>(cm.height*scale)); t.pixels.resize(static_cast<std::size_t>(t.width*t.height*4));
            for(int y=0;y<t.height;++y) for(int x=0;x<t.width;++x) {
                const auto sy=static_cast<std::size_t>(y)*cm.height/t.height, sx=static_cast<std::size_t>(x)*cm.width/t.width;
                std::copy_n(u.crop->pixels().data()+sy*cm.stride+sx*4,4,t.pixels.data()+(y*t.width+x)*4);
            }
            message="Stable region="+std::to_string(u.region_index)+" generation="+std::to_string(u.generation);
        }
    }
    void tick() {
        if(demo) accept(demo_frame());
        else if(source) {
            if(auto frame=source->take_latest()) accept(std::move(frame));
            if(source->state()!=SourceState::running) { pipeline.reset(); clear_outputs(); frozen.reset(); preview.reset(); config={}; mode=Mode::content; const auto error = source->error_info(); message="Capture stopped: category="+std::to_string(static_cast<int>(error.category))+" native="+std::to_string(error.native_code)+" stage="+std::to_string(error.native_stage); KillTimer(window,1); }
        }
        InvalidateRect(window,nullptr,FALSE);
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
        auto text=[&](int x,int y,const std::string& s){TextOutA(dc,x,y,s.c_str(),static_cast<int>(s.size()));};
        text(12,10,demo?"SYNTHETIC DEMO - no game capture":"Explicit chiaki window capture - debug only");
        text(12,30,"Drag / Enter: content > regions > run | C: recalibrate | R: replace regions | Backspace | Esc");
        text(12,50,fatal_error ? fatal_error : message);
        text(12,68,"Observations="+std::to_string(observations)+" stable events="+std::to_string(events)+" last process us="+std::to_string(static_cast<unsigned long long>(processing_us)));
        if(displayed()) {
            const auto& m=displayed()->metadata(); const auto v=viewport();
            // Frame rows may be padded; GDI expects tightly packed rows at this width.
            if(m.stride==m.width*4) bitmap(dc,v,displayed()->pixels().data(),static_cast<int>(m.width),static_cast<int>(m.height));
            else { std::vector<std::byte> packed(m.width*m.height*4); for(std::size_t y=0;y<m.height;++y) std::copy_n(displayed()->pixels().data()+y*m.stride,m.width*4,packed.data()+y*m.width*4); bitmap(dc,v,packed.data(),static_cast<int>(m.width),static_cast<int>(m.height)); }
            if(config.content.width>0) { const auto c = content_display();outline(dc,c,RGB(50,255,70)); for(const auto& n:config.regions) outline(dc,{c.x+n.x*c.w,c.y+n.y*c.h,n.width*c.w,n.height*c.h},RGB(255,210,40)); }
            if(dragging) outline(dc,{static_cast<double>(std::min(start.x,finish.x)),static_cast<double>(std::min(start.y,finish.y)),static_cast<double>(std::abs(start.x-finish.x)),static_cast<double>(std::abs(start.y-finish.y))},RGB(255,255,255));
        }
        for(std::size_t i=0;i<thumbnails.size();++i) { const auto& t=thumbnails[i]; int x=12+static_cast<int>(i)*300; text(x,client.bottom-155,"Stable crop "+std::to_string(i));if(!t.pixels.empty())bitmap(dc,{static_cast<double>(x),static_cast<double>(client.bottom-132),static_cast<double>(t.width),static_cast<double>(t.height)},t.pixels.data(),t.width,t.height); }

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
            case WM_PAINT:
                app->paint();
                return 0;
            case WM_TIMER:
                app->tick();
                return 0;
            case WM_KEYDOWN:
                app->key(w);
                return 0;
            case WM_LBUTTONDOWN:
                app->begin_drag({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
                return 0;
            case WM_MOUSEMOVE:
                app->move_drag({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
                return 0;
            case WM_LBUTTONUP:
                app->end_drag({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
                return 0;
            case WM_CAPTURECHANGED:
                app->dragging = false;
                return 0;
            case WM_SIZE:
                app->dragging = false;
                ReleaseCapture();
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            case WM_DESTROY:
                KillTimer(window, 1);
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
            app->fatal_error = "UI error: processing stopped; Esc exits";
            InvalidateRect(window, nullptr, FALSE);
        }
    }
    return DefWindowProcW(window, message, w, l);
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
void self_test(App& a) {
    a.accept(a.demo_frame());
    auto drag=[&](POINT first,POINT last){SendMessageW(a.window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(first.x,first.y));SendMessageW(a.window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(last.x,last.y));SendMessageW(a.window,WM_LBUTTONUP,0,MAKELPARAM(last.x,last.y));};
    auto select=[&](){const auto r=a.selectable();drag({static_cast<LONG>(r.x+r.w*.8),static_cast<LONG>(r.y+r.h*.8)},{static_cast<LONG>(r.x+r.w*.2),static_cast<LONG>(r.y+r.h*.2)});};
    select();require(a.config.content.width>.59 && a.config.content.width<.61,"Backward content drag failed");a.key(VK_RETURN);
    for(int i=0;i<4;++i) { select(); }
    require(a.config.regions.size()==3,"Three region cap failed");a.key(VK_BACK);require(a.config.regions.size()==2,"Backspace failed");
    const auto r=a.selectable();drag({static_cast<LONG>(r.x+2),static_cast<LONG>(r.y+2)},{-10,-10});require(a.config.regions.size()==2,"Outside drag not rejected");
    const auto original=a.config.content;SetWindowPos(a.window,nullptr,0,0,820,700,SWP_NOMOVE|SWP_NOZORDER);require(a.config.content.width==original.width,"Viewport resize invalidated calibration");select();require(a.config.regions.size()==3,"Resized viewport selection failed");a.key(VK_RETURN);require(a.pipeline.configured(),"Configuration failed");
    for(int i=0;i<16;++i) { a.tick(); Sleep(30); }
    require(a.events == 3, "Expected one stable event per selected region");
    require(std::all_of(a.thumbnails.begin(), a.thumbnails.end(), [](const Thumbnail& t) { return !t.pixels.empty(); }), "Stable crop previews missing");
    const auto stable_events = a.events;
    for (int i = 0; i < 12; ++i) { a.tick(); Sleep(30); }
    require(a.events == stable_events, "Unchanged input emitted again");
    a.key('R');require(a.frozen!=nullptr,"R did not freeze");a.accept(a.demo_frame(800,500));require(a.mode==Mode::content && a.config.regions.empty() && a.config.content.width==0 && !a.pipeline.configured(),"Geometry change during edit not invalidated");
    select();a.key(VK_RETURN);select();a.key(VK_RETURN);a.accept(a.demo_frame(800,500,2));require(a.mode==Mode::content && !a.pipeline.configured(),"Session change not invalidated");
    select(); a.key(VK_RETURN); a.key(VK_RETURN);
    require(a.pipeline.configured() && a.config.regions.empty() && a.mode == Mode::running, "Zero-region idle configuration failed");
    UpdateWindow(a.window);std::cout<<"Synthetic owned-window selection self-test passed; no WGC; observations="<<a.observations<<" stable_events="<<a.events<<'\n';
}
}
int main(int argc,char** argv) {
    try {
        bool demo=false,self=false,run=false;DWORD pid=0;std::uintptr_t hwnd=0;
        for(int i=1;i<argc;++i){const std::string_view f=argv[i];if(f=="--help" && argc==2){std::cout<<"regions_debug --demo | --pid <chiaki.exe PID> [--hwnd <decimal HWND>] | --self-test --run\nC: content calibration; R: regions; drag then Enter; Backspace; Esc. No saved images/settings.\n";return 0;}if(f=="--demo"&&!demo)demo=true;else if(f=="--self-test"&&!self)self=true;else if(f=="--run"&&!run)run=true;else if((f=="--pid"&&!pid)||(f=="--hwnd"&&!hwnd)){if(++i>=argc)throw std::invalid_argument("Missing option value");const std::string_view value=argv[i];std::uint64_t n=0;const auto p=std::from_chars(value.data(),value.data()+value.size(),n);if(p.ec!=std::errc{}||p.ptr!=value.data()+value.size()||!n)throw std::invalid_argument("Invalid target number");if(f=="--pid"){if(n>MAXDWORD)throw std::invalid_argument("Invalid PID");pid=static_cast<DWORD>(n);}else hwnd=static_cast<std::uintptr_t>(n);}else throw std::invalid_argument("Unknown or repeated option");}
        if(self!=run || (self&&(demo||pid||hwnd)) || (demo&&(pid||hwnd)) || (!demo&&!self&&!pid) || (hwnd&&!pid))throw std::invalid_argument("Use --demo, explicit --pid [--hwnd], or --self-test --run");
        Runtime runtime;App app;app.demo=demo||self;
        if(!app.demo){const auto target=verify_target(pid,hwnd);runtime.result=RoInitialize(RO_INIT_MULTITHREADED);if(FAILED(runtime.result))throw std::runtime_error("WinRT initialization failed");app.source=std::make_unique<companion::windows::WindowCaptureSource>(reinterpret_cast<std::uintptr_t>(target),companion::windows::CaptureBounds{},pid);app.source->start();}
        WNDCLASSW wc{};wc.lpfnWndProc=procedure;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"CompanionRegionsDebugM3";wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32515));if(!RegisterClassW(&wc))throw std::runtime_error("Window class registration failed");
        if(!CreateWindowW(wc.lpszClassName,L"M3 Regions Debug",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1080,850,nullptr,nullptr,wc.hInstance,&app))throw std::runtime_error("Window creation failed");
        ShowWindow(app.window,SW_SHOW);UpdateWindow(app.window);
        if(self){self_test(app);DestroyWindow(app.window);return 0;}
        if(!SetTimer(app.window,1,30,nullptr))throw std::runtime_error("Timer creation failed");
        MSG msg{};int status;while((status=GetMessageW(&msg,nullptr,0,0))>0){TranslateMessage(&msg);DispatchMessageW(&msg);}if(status<0)throw std::runtime_error("Message loop failed");return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
