#include "companion/windows/local_ocr_provider.hpp"
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sstream>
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
}
int main(int argc,char** argv) {
    if(argc==2 && std::string(argv[1])=="--help") {
        std::cout<<"local_ocr_fixture_cli --run <absolute-python> <absolute-bootstrap> <absolute-config> <absolute-corpus-tsv>\n";return 0;
    }
    if(argc!=6 || std::string(argv[1])!="--run") {std::cerr<<"explicit_run_and_four_paths_required\n";return 2;}
    try {
        int n=0;auto raw=CommandLineToArgvW(GetCommandLineW(),&n);if(!raw) return 2;
        std::vector<std::wstring> args(raw,raw+n);LocalFree(raw);
        windows::LocalOcrOptions options{args[2],args[3],args[4]};
        for(int i=2;i<6;++i) if(!std::filesystem::path(args[i]).is_absolute()) throw std::runtime_error("absolute_paths_required");
        std::ifstream corpus{std::filesystem::path(args[5])};if(!corpus)throw std::runtime_error("corpus_missing");
        OcrScheduler scheduler([options] {return std::make_unique<windows::LocalOcrProvider>(options);});
        scheduler.configure(7,11,1);
        std::string line;std::uint64_t sequence=0;std::size_t exact=0,scored=0,failed=0;
        while(std::getline(corpus,line)) {
            if(!line.empty() && line.back()=='\r')line.pop_back();
            const auto split=line.find('\t');if(split==std::string::npos || sequence>=32)throw std::runtime_error("corpus_bound");
            const auto pgm=file(path_utf8(line.substr(0,split)));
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
            auto frame=Frame::copy({7,++sequence,started,width,height,width*4,PixelFormat::bgra8,ColorSpace::srgb_sdr,{}},pixels);
            scheduler.submit({RegionUpdate{0,11,{0,0,width,height},std::move(frame)}});
            std::optional<OcrCompletion> completion;
            while(!(completion=scheduler.poll())) {
                if(std::chrono::steady_clock::now()-started>std::chrono::seconds(40))throw std::runtime_error("fixture_watchdog");
                Sleep(5);
            }
            const auto& result=completion->result;
            const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
            const bool ok=result.status==OcrStatus::success;
            if(!ok)++failed;
            const auto reference=line.substr(split+1);int match=-1;
            if(reference!="-") {++scored;match=ok && normalized(result.text_utf8)==normalized(file(path_utf8(reference)));exact+=match;}
            std::cout<<"case="<<(sequence-1)<<" status="<<static_cast<int>(result.status)<<" exact="<<match
                <<" bytes="<<result.text_utf8.size()<<" elapsed_ms="<<elapsed<<std::endl;
        }
        scheduler.request_shutdown();
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(35);
        while(!scheduler.shutdown_complete()) {if(std::chrono::steady_clock::now()>until)throw std::runtime_error("shutdown_watchdog");Sleep(5);}
        std::cout<<"cases="<<sequence<<" scored="<<scored<<" exact="<<exact<<" failed="<<failed
            <<" retained_bytes="<<scheduler.image_bytes_in_use()<<" offline_only=1\n";
        return failed || exact!=scored?1:0;
    } catch(...) {std::cerr<<"local_ocr_fixture_failed\n";return 1;}
}
