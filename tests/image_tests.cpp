#include "Image.hpp"
#include <filesystem>
#include <cstdio>
#include <cstring>
#include <vector>
int wmain(int argc,wchar_t** argv) {
    hk::Targets t;std::string error;
    if(hk::Resolve({},0,t,error))return 1;
    if(argc<2 || !*argv[1]){std::puts("No local game path supplied; empty-image rejection passed.");return 0;}
    const auto file=CreateFileW(argv[1],GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return 1;
    const auto mapping=CreateFileMappingW(file,nullptr,PAGE_READONLY|SEC_IMAGE_NO_EXECUTE,0,0,nullptr);if(!mapping)return 1;
    auto base=static_cast<const std::byte*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));if(!base)return 1;
    const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    bool okay=hk::Resolve({base,nt->OptionalHeader.SizeOfImage},uintptr_t(base),t,error);
    std::printf("%s %s\n",okay?"PASS":"FAIL",error.c_str());
    if(okay) {
        const auto lookup=static_cast<const unsigned char*>(t.spellRow);
        const unsigned char spellTableLoad[]={0x48,0x8b,0x89,0x40,0x05,0x00,0x00};
        okay=std::memcmp(lookup,spellTableLoad,sizeof(spellTableLoad))==0;
        if(!okay)std::puts("FAIL lookup must use live SpellParam table +0x540, not another parameter table");
        const auto motion=static_cast<const unsigned char*>(t.attackMotion);
        okay=okay && motion[0]==0xeb && motion[1]==0x44;
        if(!okay)std::puts("FAIL native action lookup call must resolve to the pointer-returning wrapper");
        const auto rows=static_cast<const unsigned char*>(t.paramRow);
        const unsigned char rowTableLoad[]={0x4c,0x8b,0x59,0x10};
        okay=okay && std::memcmp(rows+5,rowTableLoad,sizeof(rowTableLoad))==0;
        if(!okay)std::puts("FAIL read-only ItemParam lookup must use its loaded row table");
        const auto gear=static_cast<const unsigned char*>(t.gearCommit);
        const unsigned char ownerLoad[]={0x48,0x8b,0x49,0x20};
        okay=okay && std::memcmp(gear+13,ownerLoad,sizeof(ownerLoad))==0;
        if(!okay)std::puts("FAIL animated selection must resolve to the event owning the character at +0x20");
        std::printf("pad=%zx map=%zx equip=%zx attack=%zx root=%zx\n",uintptr_t(t.pad)-uintptr_t(base),uintptr_t(t.map)-uintptr_t(base),uintptr_t(t.equip)-uintptr_t(base),uintptr_t(t.selectAttack)-uintptr_t(base),t.root-uintptr_t(base));
        std::vector<std::byte> copy(nt->OptionalHeader.SizeOfImage);
        // Copy committed readable regions only; PE gaps can be PAGE_NOACCESS.
        for(size_t off=0;off<copy.size();) {
            MEMORY_BASIC_INFORMATION info{};if(!VirtualQuery(base+off,&info,sizeof(info))){okay=false;break;}
            size_t count=std::min(copy.size()-off,info.RegionSize);
            if(info.State==MEM_COMMIT && !(info.Protect&(PAGE_NOACCESS|PAGE_GUARD)))std::memcpy(copy.data()+off,base+off,count);
            off+=count;
        }
        const auto attack=uintptr_t(t.selectAttack)-uintptr_t(base);
        std::memset(copy.data()+attack,0xcc,14); // Dedicated Actions owns this entry
        const auto grip=uintptr_t(t.setGrip)-uintptr_t(base);std::memset(copy.data()+grip,0xcc,14); // Call through a grip setter already hooked by another mod.
        const auto hudItem=uintptr_t(t.hudItem)-uintptr_t(base),hudSpell=uintptr_t(t.hudSpell)-uintptr_t(base);
        okay=okay && t.hudItemCaller>uintptr_t(base)+5 && copy[t.hudItemCaller-uintptr_t(base)-5]==std::byte{0xe8};
        std::memset(copy.data()+hudItem,0xcc,14);std::memset(copy.data()+hudSpell,0xcc,14);
        hk::Targets patched;
        okay=okay && hk::Resolve(copy,uintptr_t(copy.data()),patched,error);
        okay=okay && t.keyboardRoot>uintptr_t(base) && t.keyboardVtable>uintptr_t(base) &&
            patched.keyboardRoot-uintptr_t(copy.data())==t.keyboardRoot-uintptr_t(base) &&
            patched.keyboardVtable-uintptr_t(copy.data())==t.keyboardVtable-uintptr_t(base);
        if(!okay)std::printf("FAIL coexistence: %s\n",error.c_str());
        auto mutated=reinterpret_cast<IMAGE_NT_HEADERS64*>(copy.data()+dos->e_lfanew);
        mutated->FileHeader.TimeDateStamp^=0x12345678;mutated->OptionalHeader.MajorImageVersion=99;
        okay=okay && hk::Resolve(copy,uintptr_t(copy.data()),patched,error);
        if(!okay)std::printf("FAIL version-independent discovery: %s\n",error.c_str());
        const auto raw=uintptr_t(t.map)-uintptr_t(base);
        // Put another signature in the same executable section: ambiguity must reject.
        std::memcpy(copy.data()+raw+0x300,copy.data()+raw,40);
        okay=okay && !hk::Resolve(copy,uintptr_t(copy.data()),patched,error) && error.find("Ambiguous signature: raw command mapping")!=error.npos;
        if(okay)std::puts("PASS coexisting selector hook, modified version metadata, ambiguous signature refusal");
    }
    UnmapViewOfFile(base);CloseHandle(mapping);CloseHandle(file);return okay?0:1;
}
