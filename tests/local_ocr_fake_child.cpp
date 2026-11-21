#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
namespace {
bool write(const std::string& data) {
    std::size_t pos=0;DWORD count=0;
    while(pos<data.size()) {
        if(!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),data.data()+pos,static_cast<DWORD>(data.size()-pos),&count,nullptr) || !count) return false;
        pos+=count;
    }
    return true;
}
bool read(void* data,std::size_t size) {
    std::size_t pos=0;DWORD count=0;
    while(pos<size) {
        if(!ReadFile(GetStdHandle(STD_INPUT_HANDLE),static_cast<char*>(data)+pos,static_cast<DWORD>(size-pos),&count,nullptr)||!count) return false;
        pos+=count;
    }
    return true;
}
}
int main() {
    int count=0;auto raw=CommandLineToArgvW(GetCommandLineW(),&count);
    if(!raw) return 1;
    std::filesystem::path config;
    bool no_bytecode=false;
    std::wstring cache_flag;
    for(int i=1;i+1<count;++i) {
        const std::wstring flag=raw[i];
        if(flag==L"--config") config=raw[i+1];
        if(flag==L"-B") no_bytecode=true;
        if(flag==L"-X") cache_flag=raw[i+1];
    }
    LocalFree(raw);
    if(config.empty()) return 1;
    const auto prefix=config.parent_path()/L".local-ocr-unused-bytecode";
    if(!no_bytecode || cache_flag!=L"pycache_prefix="+prefix.native() ||
        std::filesystem::exists(prefix)) return 1;
    const auto mode=config.stem().string();
    auto pid=config;pid.replace_extension(".pid");std::ofstream(pid)<<GetCurrentProcessId();
    if(mode=="early_exit") return 0;
    if(!write("READY 1\n")) return 1;
    if(mode=="blocked_input") { Sleep(INFINITE);return 0; }
    while(true) {
        std::string line;char ch=0;
        while(read(&ch,1) && ch!='\n') { line+=ch;if(line.size()>96) return 2; }
        if(line.empty()) return 0;
        std::uint64_t id=0;std::size_t width=0,height=0,size=0;
        std::istringstream header(line);if(!(header>>id>>width>>height>>size) || size!=width*height || size>1920*1080) return 2;
        std::vector<char> pixels(size);if(!read(pixels.data(),size)) return 2;
        if(mode=="cancel_once") {
            auto marker=config;marker.replace_extension(".once");
            if(!std::filesystem::exists(marker)) {std::ofstream(marker)<<"fixture";Sleep(INFINITE);return 0;}
        }
        if(mode=="hung_request" || mode=="cancel") { Sleep(INFINITE);return 0; }
        if(mode=="bad_header") { write(std::string(100,'x')+"\n");continue; }
        if(mode=="oversize") { write(std::to_string(id)+" 0 16385\n");continue; }
        unsigned status=mode=="backend_error"?2:0;
        std::string text=mode=="empty" || status?"":"First line\nSecond line";
        if(mode=="invalid_utf8") text=std::string(1,static_cast<char>(255));
        if(mode=="wrong_id") ++id;
        if(!write(std::to_string(id)+" "+std::to_string(status)+" "+std::to_string(text.size())+"\n"+text)) return 0;
    }
}
