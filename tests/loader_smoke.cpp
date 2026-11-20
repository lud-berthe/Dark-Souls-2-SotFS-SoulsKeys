#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <cstdio>
int wmain(int argc,wchar_t** argv) {
    if(argc!=2)return 1;
    const auto source=std::filesystem::absolute(argv[1]);
    const auto folder=source.parent_path()/(L"smoke-"+source.extension().wstring().substr(1));
    std::filesystem::create_directories(folder);
    auto module=folder/source.filename(),log=folder/L"SoulKeys.log";
    std::filesystem::copy_file(source,module,std::filesystem::copy_options::overwrite_existing);
    std::filesystem::copy_file(std::filesystem::path(TEST_CONFIG),folder/L"SoulKeys.ini",std::filesystem::copy_options::overwrite_existing);
    std::filesystem::remove(log);
    auto handle=LoadLibraryW(module.c_str());if(!handle)return 1;
    auto init=reinterpret_cast<void(*)()>(GetProcAddress(handle,"InitializeASI"));if(!init)return 1;init();init();
    for(int i=0;i<200;++i){std::ifstream in(log);std::string text((std::istreambuf_iterator<char>(in)),{});if(text.find("[SoulKeys ")!=text.npos && text.find("Missing or modified signature: player input update")!=text.npos){std::puts("PASS bootstrap, export, repeated initialization and unmatched-host refusal");return 0;}Sleep(10);}
    std::puts("FAIL bootstrap did not report refusal");return 1;
}
