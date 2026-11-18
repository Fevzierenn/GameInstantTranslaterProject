#include "companion/windows/local_ocr_provider.hpp"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
using namespace companion;
namespace {
std::string normalized(std::string text) {
    std::string result;for(std::size_t i=0;i<text.size();++i) {
        if(text[i]=='\r') {result+='\n';if(i+1<text.size() && text[i+1]=='\n') ++i;} else result+=text[i];
    }
    const auto first=result.find_first_not_of(" \t\n\r\f\v");if(first==std::string::npos)return {};
    return result.substr(first,result.find_last_not_of(" \t\n\r\f\v")-first+1);
}
std::filesystem::path path_utf8(const std::string& text) {
    const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);
    if(!count)throw std::runtime_error("fixture_path_utf8");
    std::wstring wide(static_cast<std::size_t>(count),L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),wide.data(),count))
        throw std::runtime_error("fixture_path_utf8");
    return std::filesystem::path(wide);
}
std::string file(const std::filesystem::path& path) {
    std::ifstream input(path,std::ios::binary);if(!input)throw std::runtime_error("fixture_input_missing");
    std::string text((std::istreambuf_iterator<char>(input)),{});
    if(text.size()>4*1024*1024)throw std::runtime_error("fixture_input_limit");
    return text;
}
struct CorpusCase { std::filesystem::path image;std::string reference; };
std::vector<CorpusCase> load_corpus(std::istream& input) {
    std::vector<CorpusCase> cases;std::string line;
    while(std::getline(input,line)) {
        if(!line.empty() && line.back()=='\r')line.pop_back();
        const auto split=line.find('\t');if(split==std::string::npos || cases.size()>=32)throw std::runtime_error("corpus_bound");
        cases.push_back({path_utf8(line.substr(0,split)),line.substr(split+1)});
    }
    return cases;
}
struct CaseFrame {
    std::size_t width=0,height=0;
    std::chrono::steady_clock::time_point started{};
    FramePtr frame;
};
CaseFrame case_frame(const CorpusCase& item,std::uint64_t sequence) {
    const auto pgm=file(item.image);
    std::istringstream image(pgm);std::string magic;std::size_t width=0,height=0,max=0;
    image>>magic>>width>>height>>max;image.get();const auto offset=static_cast<std::size_t>(image.tellg());
    if(magic!="P5" || !width || !height || width>1920 || height>1080 || max!=255 || pgm.size()-offset!=width*height)
        throw std::runtime_error("pgm_invalid");
    std::vector<std::byte> pixels(width*height*4);
    for(std::size_t i=0;i<width*height;++i) {
        for(std::size_t c=0;c<3;++c)pixels[i*4+c]=std::byte(static_cast<unsigned char>(pgm[offset+i]));
        pixels[i*4+3]=std::byte{255};
    }
    const auto started=std::chrono::steady_clock::now();
    return {width,height,started,Frame::copy({7,sequence,started,width,height,width*4,
        PixelFormat::bgra8,ColorSpace::srgb_sdr,{}},pixels)};
}
// Shared with the worker thread: constructed/startup/stage snapshots published
// there and read by the owner only after the matching completion is observed.
struct MeasureControl {
    std::mutex mutex;
    std::atomic<bool> constructed{false};
    windows::LocalOcrStartupTiming startup{};
    std::chrono::steady_clock::time_point recognize_started{};
    windows::LocalOcrStageTiming stage{};
};
class MeasuredProvider final : public OcrProvider {
    windows::LocalOcrProvider provider_;std::shared_ptr<MeasureControl> control_;
public:
    MeasuredProvider(windows::LocalOcrOptions options,std::shared_ptr<MeasureControl> control)
        : provider_(options),control_(control) {
        std::lock_guard lock(control_->mutex);
        control_->startup=provider_.startup_timing();
        control_->constructed.store(true,std::memory_order_release);
    }
    OcrResult recognize(const OcrInput& input,std::stop_token stop,
        std::chrono::steady_clock::time_point deadline) override {
        const auto started=std::chrono::steady_clock::now();
        auto result=provider_.recognize(input,std::move(stop),deadline);
        {std::lock_guard lock(control_->mutex);
         control_->recognize_started=started;control_->stage=provider_.last_request_timing();}
        return result;
    }
};
std::int64_t elapsed_us(std::chrono::steady_clock::time_point begin,std::chrono::steady_clock::time_point end) {
    return std::chrono::duration_cast<std::chrono::microseconds>(end-begin).count();
}
struct StageSummary { std::int64_t min=-1,p50=-1,p95=-1,max=-1; };
StageSummary summarize(std::vector<std::int64_t> values) {
    if(values.empty())return {};
    std::sort(values.begin(),values.end());
    const std::size_t n=values.size();
    const auto pick=[&](std::size_t rank) {return values[std::min(rank,n)-1];};
    return {values.front(),pick((50*n+99)/100),pick((95*n+99)/100),values.back()};
}
int run_mode(const std::vector<std::wstring>& args) {
    windows::LocalOcrOptions options{args[2],args[3],args[4]};
    for(int i=2;i<6;++i) if(!std::filesystem::path(args[i]).is_absolute()) throw std::runtime_error("absolute_paths_required");
    std::ifstream corpus{std::filesystem::path(args[5])};if(!corpus)throw std::runtime_error("corpus_missing");
    const auto cases=load_corpus(corpus);
    OcrScheduler scheduler([options] {return std::make_unique<windows::LocalOcrProvider>(options);});
    scheduler.configure(7,11,1);
    std::uint64_t sequence=0;std::size_t exact=0,scored=0,failed=0;
    for(const auto& item:cases) {
        CaseFrame loaded=case_frame(item,++sequence);
        scheduler.submit({RegionUpdate{0,11,{0,0,loaded.width,loaded.height},std::move(loaded.frame)}});
        std::optional<OcrCompletion> completion;
        while(!(completion=scheduler.poll())) {
            if(std::chrono::steady_clock::now()-loaded.started>std::chrono::seconds(40))throw std::runtime_error("fixture_watchdog");
            Sleep(5);
        }
        const auto& result=completion->result;
        const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-loaded.started).count();
        const bool ok=result.status==OcrStatus::success;
        if(!ok)++failed;
        int match=-1;
        if(item.reference!="-") {++scored;match=ok && normalized(result.text_utf8)==normalized(file(path_utf8(item.reference)));exact+=match;}
        std::cout<<"case="<<(sequence-1)<<" status="<<static_cast<int>(result.status)<<" exact="<<match
            <<" bytes="<<result.text_utf8.size()<<" elapsed_ms="<<elapsed<<std::endl;
    }
    scheduler.request_shutdown();
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(35);
    while(!scheduler.shutdown_complete()) {if(std::chrono::steady_clock::now()>until)throw std::runtime_error("shutdown_watchdog");Sleep(5);}
    std::cout<<"cases="<<sequence<<" scored="<<scored<<" exact="<<exact<<" failed="<<failed
        <<" retained_bytes="<<scheduler.image_bytes_in_use()<<" offline_only=1\n";
    return failed || exact!=scored?1:0;
}
// Offline stage measurement over the same corpus; never scores or prints text.
int measure_mode(const std::vector<std::wstring>& args,int repeats) {
    windows::LocalOcrOptions options{args[2],args[3],args[4]};
    for(int i=2;i<6;++i) if(!std::filesystem::path(args[i]).is_absolute()) throw std::runtime_error("absolute_paths_required");
    std::ifstream corpus{std::filesystem::path(args[5])};if(!corpus)throw std::runtime_error("corpus_missing");
    const auto cases=load_corpus(corpus);
    auto control=std::make_shared<MeasureControl>();
    OcrScheduler scheduler([options,control] {return std::make_unique<MeasuredProvider>(options,control);});
    scheduler.configure(7,11,1);
    const auto startup_until=std::chrono::steady_clock::now()+std::chrono::seconds(35);
    while(!control->constructed.load(std::memory_order_acquire)) {
        if(std::chrono::steady_clock::now()>startup_until)throw std::runtime_error("measure_startup_watchdog");
        Sleep(5);
    }
    windows::LocalOcrStartupTiming startup;
    {std::lock_guard lock(control->mutex);startup=control->startup;}
    std::cout<<"measure_startup process_start_us="<<startup.process_start_us
        <<" ready_us="<<startup.ready_us<<" attempts="<<startup.attempts<<std::endl;
    std::uint64_t sequence=0;std::size_t requests=0,failed=0,restarts=0;
    std::vector<std::int64_t> submit,queue,write,reply_wait,read,total;
    for(int pass=1;pass<=repeats;++pass) {
        for(std::size_t index=0;index<cases.size();++index) {
            const bool first=requests==0;
            CaseFrame loaded=case_frame(cases[index],++sequence);
            const auto submit_begin=std::chrono::steady_clock::now();
            scheduler.submit({RegionUpdate{0,11,{0,0,loaded.width,loaded.height},std::move(loaded.frame)}});
            const auto submit_done=std::chrono::steady_clock::now();
            std::optional<OcrCompletion> completion;
            while(!(completion=scheduler.poll())) {
                if(std::chrono::steady_clock::now()-loaded.started>std::chrono::seconds(40))throw std::runtime_error("fixture_watchdog");
                Sleep(5);
            }
            const auto completed=std::chrono::steady_clock::now();
            std::chrono::steady_clock::time_point recognize_started{};
            windows::LocalOcrStageTiming stage;
            {std::lock_guard lock(control->mutex);recognize_started=control->recognize_started;stage=control->stage;}
            const auto submit_us=elapsed_us(submit_begin,submit_done);
            auto queue_us=elapsed_us(submit_done,recognize_started);if(queue_us<0)queue_us=0;
            const auto total_us=elapsed_us(submit_begin,completed);
            ++requests;
            const bool ok=completion->result.status==OcrStatus::success;
            if(!ok)++failed;
            if(stage.restarted)++restarts;
            if(ok) {
                submit.push_back(submit_us);queue.push_back(queue_us);total.push_back(total_us);
                if(stage.write_us>=0)write.push_back(stage.write_us);
                if(stage.reply_wait_us>=0)reply_wait.push_back(stage.reply_wait_us);
                if(stage.read_us>=0)read.push_back(stage.read_us);
            }
            std::cout<<"measure case="<<index<<" pass="<<pass<<" first="<<(first?1:0)
                <<" status="<<static_cast<int>(completion->result.status)
                <<" bytes="<<completion->result.text_utf8.size()
                <<" submit_us="<<submit_us<<" queue_us="<<queue_us
                <<" write_us="<<stage.write_us<<" reply_wait_us="<<stage.reply_wait_us
                <<" read_us="<<stage.read_us<<" restart="<<(stage.restarted?1:0)
                <<" restart_start_us="<<stage.restart_start_us<<" restart_ready_us="<<stage.restart_ready_us
                <<" total_us="<<total_us<<std::endl;
        }
    }
    scheduler.request_shutdown();
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(35);
    while(!scheduler.shutdown_complete()) {if(std::chrono::steady_clock::now()>until)throw std::runtime_error("shutdown_watchdog");Sleep(5);}
    std::cout<<"measure_summary requests="<<requests<<" failed="<<failed<<" restarts="<<restarts<<std::endl;
    const std::pair<const char*,std::vector<std::int64_t>> named[]={
        {"submit",std::move(submit)},{"queue",std::move(queue)},{"write",std::move(write)},
        {"reply_wait",std::move(reply_wait)},{"read",std::move(read)},{"total",std::move(total)}};
    for(auto& [name,values]:named) {
        const auto summary=summarize(values);
        std::cout<<"measure_stage stage="<<name<<" ok_n="<<values.size()
            <<" min_us="<<summary.min<<" p50_us="<<summary.p50
            <<" p95_us="<<summary.p95<<" max_us="<<summary.max<<std::endl;
    }
    std::cout<<"retained_bytes="<<scheduler.image_bytes_in_use()<<" offline_only=1\n";
    return failed?1:0;
}
}
int main(int argc,char** argv) {
    const std::string mode=argc>=2?argv[1]:"";
    if(argc==2 && mode=="--help") {
        std::cout<<"local_ocr_fixture_cli --run <absolute-python> <absolute-bootstrap> <absolute-config> <absolute-corpus-tsv>\n"
            <<"local_ocr_fixture_cli --measure <absolute-python> <absolute-bootstrap> <absolute-config> <absolute-corpus-tsv> <repeats-1-to-6>\n"
            <<"--measure reports offline provider/scheduler stage timings only; not end-to-end latency and never prints recognized text\n";
        return 0;
    }
    if(mode=="--measure") {
        if(argc!=7) {std::cerr<<"explicit_measure_and_five_arguments_required\n";return 2;}
        int repeats=0;
        const std::string_view text(argv[6]);
        const auto parsed=std::from_chars(text.data(),text.data()+text.size(),repeats);
        if(parsed.ec!=std::errc{} || parsed.ptr!=text.data()+text.size() || repeats<1 || repeats>6) {
            std::cerr<<"measure_repeats_must_be_1_to_6\n";return 2;
        }
        try {
            int n=0;auto raw=CommandLineToArgvW(GetCommandLineW(),&n);if(!raw) return 2;
            std::vector<std::wstring> args(raw,raw+n);LocalFree(raw);
            return measure_mode(args,repeats);
        } catch(...) {std::cerr<<"local_ocr_fixture_failed\n";return 1;}
    }
    if(argc!=6 || mode!="--run") {std::cerr<<"explicit_run_and_four_paths_required\n";return 2;}
    try {
        int n=0;auto raw=CommandLineToArgvW(GetCommandLineW(),&n);if(!raw) return 2;
        std::vector<std::wstring> args(raw,raw+n);LocalFree(raw);
        return run_mode(args);
    } catch(...) {std::cerr<<"local_ocr_fixture_failed\n";return 1;}
}
