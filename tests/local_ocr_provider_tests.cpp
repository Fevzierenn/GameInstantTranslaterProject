#include "companion/windows/local_ocr_provider.hpp"
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
using namespace companion;
using namespace companion::windows;
namespace {
void check(bool value,const char* reason) { if(!value) throw std::runtime_error(reason); }
template<class F> void await(F ready) {
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while(!ready()) { check(std::chrono::steady_clock::now()<until,"Local OCR test watchdog");Sleep(5); }
}
struct Control {
    std::mutex mutex;std::vector<OcrResult> results;
    std::stop_source stop;
    std::chrono::milliseconds timeout{1000};
    LocalOcrStartupTiming startup{};
    std::vector<LocalOcrStageTiming> stages;
};
class RecordingProvider final : public OcrProvider {
    LocalOcrProvider provider_;std::shared_ptr<Control> control_;
public:
    RecordingProvider(LocalOcrOptions options,std::shared_ptr<Control> control):provider_(options),control_(control) {
        {std::lock_guard lock(control_->mutex);control_->startup=provider_.startup_timing();}
    }
    OcrResult recognize(const OcrInput& input,std::stop_token,std::chrono::steady_clock::time_point) override {
        auto result=provider_.recognize(input,control_->stop.get_token(),std::chrono::steady_clock::now()+control_->timeout);
        {std::lock_guard lock(control_->mutex);
         control_->results.push_back(result);
         control_->stages.push_back(provider_.last_request_timing());
         control_->startup=provider_.startup_timing();}return result;
    }
};
void submit(OcrScheduler& scheduler,std::uint64_t sequence,std::size_t width=4,std::size_t height=2) {
    auto frame=Frame::copy({7,sequence,std::chrono::steady_clock::now(),width,height,width*4,
        PixelFormat::bgra8,ColorSpace::srgb_sdr,{}},std::vector<std::byte>(width*height*4,std::byte{42}));
    scheduler.submit({RegionUpdate{0,11,{0,0,width,height},std::move(frame)}});
}
void run(const std::filesystem::path& child,const std::filesystem::path& root,const std::string& mode,OcrStatus expected,bool cancel=false) {
    const auto config=root/(mode+".cfg");std::ofstream(config)<<"fixture";
    LocalOcrOptions options{child,config,config};auto control=std::make_shared<Control>();
    OcrScheduler scheduler([options,control] {return std::make_unique<RecordingProvider>(options,control);});
    scheduler.configure(7,11,1);
    submit(scheduler,1,mode=="blocked_input"?512:4,mode=="blocked_input"?512:2);
    auto pidfile=config;pidfile.replace_extension(".pid");
    // Wait for written content, not mere existence: the child creates the
    // file before inserting the PID, so an empty window must not fail a poll.
    DWORD pid=0;
    await([&] {std::ifstream input(pidfile);return static_cast<bool>(input>>pid) && pid!=0;});
    HANDLE process=OpenProcess(SYNCHRONIZE,FALSE,pid);
    if(mode=="cancel_once") {auto marker=config;marker.replace_extension(".once");await([&] {return std::filesystem::exists(marker);});}
    if(cancel) control->stop.request_stop();
    await([&] {scheduler.poll();std::lock_guard lock(control->mutex);return !control->results.empty();});
    {std::lock_guard lock(control->mutex);
        if(control->results[0].status!=expected) std::cerr<<"mode="<<mode<<" actual="<<static_cast<int>(control->results[0].status)<<" expected="<<static_cast<int>(expected)<<'\n';
        check(control->results[0].status==expected,"Local OCR expected status");
        check(control->results[0].identity==OcrIdentity{7,11,1,1,0},"Local OCR identity preserved");
        if(expected!=OcrStatus::success) check(control->results[0].text_utf8.empty(),"Failed output not retained");
        if(mode=="success") {
            check(control->startup.process_start_us>=0,"Construction spawn timing recorded");
            check(control->startup.ready_us>=0,"Construction readiness timing recorded");
            check(control->startup.attempts==1,"Construction counted once");
            check(control->stages.size()==1,"First request stage timing recorded");
            check(!control->stages[0].restarted && control->stages[0].restart_start_us==-1 &&
                control->stages[0].restart_ready_us==-1,"First request did not spawn");
            check(control->stages[0].write_us>=0 && control->stages[0].reply_wait_us>=0 &&
                control->stages[0].read_us>=0,"First request stages recorded");
        }
    }
    if(mode=="cancel_once") {
        control->stop=std::stop_source{};
        submit(scheduler,2);
        await([&] {scheduler.poll();std::lock_guard lock(control->mutex);return control->results.size()==2;});
        std::lock_guard lock(control->mutex);
        check(control->results[1].status==OcrStatus::success,"Cancelled stream restarts for a fresh request");
        check(control->results[1].identity.sequence_id==2,"Restart never reuses old response identity");
        check(control->stages.size()==2,"Restart request stage timing recorded");
        check(control->stages[1].restarted && control->stages[1].restart_start_us>=0 &&
            control->stages[1].restart_ready_us>=0,"Restart spawn timing recorded");
        check(control->startup.attempts==2,"Restart counted as second spawn");
    }
    if(mode=="success") {
        submit(scheduler,2);
        await([&] {scheduler.poll();std::lock_guard lock(control->mutex);return control->results.size()==2;});
        DWORD next=0;std::ifstream(pidfile)>>next;check(next==pid,"Warm process reused");
        std::lock_guard lock(control->mutex);check(control->results[1].text_utf8=="First line\nSecond line","Multiline exact output");
        check(control->startup.attempts==1,"Warm request reused the same process");
        check(control->stages.size()==2,"Warm request stage timing recorded");
        check(!control->stages[1].restarted && control->stages[1].restart_start_us==-1 &&
            control->stages[1].restart_ready_us==-1,"Warm request did not spawn");
        check(control->stages[1].write_us>=0 && control->stages[1].reply_wait_us>=0 &&
            control->stages[1].read_us>=0,"Warm request stages recorded");
    }
    scheduler.request_shutdown();await([&] {return scheduler.shutdown_complete();});
    check(scheduler.image_bytes_in_use()==0,"No retained images on shutdown");
    if(process) {check(WaitForSingleObject(process,3000)==WAIT_OBJECT_0,"Owned child terminated");CloseHandle(process);}
}
}
int main(int argc,char** argv) {
    if(argc!=2) return 2;
    const auto root=std::filesystem::temp_directory_path()/("local-ocr-test-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(root);
    try {
        const auto child=std::filesystem::absolute(argv[1]);
        run(child,root,"success",OcrStatus::success);run(child,root,"empty",OcrStatus::success);
        run(child,root,"wrong_id",OcrStatus::invalid_output);run(child,root,"invalid_utf8",OcrStatus::invalid_output);
        run(child,root,"bad_header",OcrStatus::output_limit);run(child,root,"oversize",OcrStatus::invalid_output);
        run(child,root,"backend_error",OcrStatus::process_failure);
        run(child,root,"hung_request",OcrStatus::timeout);run(child,root,"blocked_input",OcrStatus::timeout);
        run(child,root,"cancel",OcrStatus::cancelled,true);
        run(child,root,"cancel_once",OcrStatus::cancelled,true);
        std::filesystem::remove_all(root);
        std::cout<<"Local OCR pipe/lifetime tests passed; no real model or capture\n";return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
