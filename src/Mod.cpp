#include "Native.hpp"
#include <MinHook.h>
#include <atomic>
#include <filesystem>
#include <mutex>
namespace hk {
namespace {
HMODULE self{};
std::filesystem::path logPath;
std::mutex logMutex;
std::atomic<bool> started{};
HANDLE instanceGuard{};
DWORD WINAPI Start(void*) {
    wchar_t path[32768]{};if(!GetModuleFileNameW(self,path,32768))return 0;
    const auto directory=std::filesystem::path(path).parent_path();logPath=directory/L"SoulKeys.log";
    // Keep the original guard to prevent activation beside a pre-rename build.
    const auto guard=L"Local\\ItemSpellHotkeysSotFS_"+std::to_wstring(GetCurrentProcessId());
    instanceGuard=CreateMutexW(nullptr,FALSE,guard.c_str());
    if(!instanceGuard || GetLastError()==ERROR_ALREADY_EXISTS){Log("Another loader variant is already present; this copy stays inactive.");return 0;}
    std::string error;auto settings=LoadConfig(directory/L"SoulKeys.ini",error);
    if(!settings){Log(error.c_str());return 0;}config=*settings;
    if(!config.enabled){Log("Disabled in INI.");return 0;}
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<=0){Log("Invalid host image.");return 0;}
    const auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    if(!Resolve({reinterpret_cast<const std::byte*>(base),nt->OptionalHeader.SizeOfImage},base,targets,error)){Log(error.c_str());return 0;}
    const auto init=MH_Initialize();if(init!=MH_OK && init!=MH_ERROR_ALREADY_INITIALIZED){Log("MinHook initialization failed.");return 0;}
    bool p=false,m=false,c=false,hi=false,hs=false;
    auto rollback=[&]{if(hs){MH_DisableHook(targets.hudSpell);MH_RemoveHook(targets.hudSpell);}if(hi){MH_DisableHook(targets.hudItem);MH_RemoveHook(targets.hudItem);}if(c){MH_DisableHook(targets.gearCommit);MH_RemoveHook(targets.gearCommit);}if(m){MH_DisableHook(targets.map);MH_RemoveHook(targets.map);}if(p){MH_DisableHook(targets.pad);MH_RemoveHook(targets.pad);}};
    p=MH_CreateHook(targets.pad,reinterpret_cast<void*>(&PadHook),reinterpret_cast<void**>(&originalPad))==MH_OK;
    if(p)m=MH_CreateHook(targets.map,reinterpret_cast<void*>(&MapHook),reinterpret_cast<void**>(&originalMap))==MH_OK;
    if(m)c=MH_CreateHook(targets.gearCommit,reinterpret_cast<void*>(&GearCommitHook),reinterpret_cast<void**>(&originalGearCommit))==MH_OK;
    if(c)hi=MH_CreateHook(targets.hudItem,reinterpret_cast<void*>(&HudItemHook),reinterpret_cast<void**>(&originalHudItem))==MH_OK;
    if(hi)hs=MH_CreateHook(targets.hudSpell,reinterpret_cast<void*>(&HudSpellHook),reinterpret_cast<void**>(&originalHudSpell))==MH_OK;
    if(!p || !m || !c || !hi || !hs){rollback();Log("Native hook conflict; initialization rolled back.");return 0;}
    HMODULE pin{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&PadHook),&pin)){rollback();Log("Could not pin module.");return 0;}
    if(MH_QueueEnableHook(targets.pad)!=MH_OK || MH_QueueEnableHook(targets.map)!=MH_OK || MH_QueueEnableHook(targets.gearCommit)!=MH_OK || MH_QueueEnableHook(targets.hudItem)!=MH_OK || MH_QueueEnableHook(targets.hudSpell)!=MH_OK || MH_ApplyQueued()!=MH_OK){rollback();Log("Hook activation failed.");return 0;}
    Log("Active: local input, scoped animation commit and two HUD data hooks; physical keyboard ignores Num Lock/Caps Lock; no executable version check.");return 0;
}
void Initialize(){if(!started.exchange(true)){auto thread=CreateThread(nullptr,0,Start,nullptr,0,nullptr);if(thread)CloseHandle(thread);}}
}
void Log(const char* msg) {
    std::lock_guard lock(logMutex);
    auto file=CreateFileW(logPath.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return;
    const std::string line="[SoulKeys " HOTKEYS_VERSION "] "+std::string(msg)+"\r\n";
    DWORD written{};WriteFile(file,line.data(),DWORD(line.size()),&written,nullptr);CloseHandle(file);
}
}
extern "C" __declspec(dllexport) void InitializeASI(){hk::Initialize();}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){hk::self=module;hk::Initialize();}
    return TRUE;
}
