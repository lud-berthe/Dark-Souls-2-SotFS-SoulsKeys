#include "Image.hpp"
#include <cstring>
#include <sstream>
#include <vector>
namespace hk {
bool Resolve(std::span<const std::byte> image,uintptr_t base,Targets& out,std::string& error) {
    out={};auto fail=[&](const std::string& s){error=s;return false;};
    if(image.size()<sizeof(IMAGE_DOS_HEADER))return fail("Truncated DOS header");
    IMAGE_DOS_HEADER dos{};std::memcpy(&dos,image.data(),sizeof(dos));
    if(dos.e_magic!=IMAGE_DOS_SIGNATURE || dos.e_lfanew<0 || size_t(dos.e_lfanew)>image.size() || image.size()-dos.e_lfanew<sizeof(IMAGE_NT_HEADERS64))return fail("Invalid PE header");
    IMAGE_NT_HEADERS64 nt{};std::memcpy(&nt,image.data()+dos.e_lfanew,sizeof(nt));
    if(nt.Signature!=IMAGE_NT_SIGNATURE || nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 || nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC || nt.OptionalHeader.SizeOfImage!=image.size())return fail("Expected a mapped x64 executable");
    const size_t sectionAt=size_t(dos.e_lfanew)+24+nt.FileHeader.SizeOfOptionalHeader;
    if(sectionAt>image.size() || nt.FileHeader.NumberOfSections>(image.size()-sectionAt)/sizeof(IMAGE_SECTION_HEADER))return fail("Invalid section table");
    std::vector<IMAGE_SECTION_HEADER> sections(nt.FileHeader.NumberOfSections);
    std::memcpy(sections.data(),image.data()+sectionAt,sections.size()*sizeof(IMAGE_SECTION_HEADER));
    for(auto s:sections)if(s.VirtualAddress>image.size() || s.Misc.VirtualSize>image.size()-s.VirtualAddress)return fail("Section outside image");
    auto executable=[&](size_t at,size_t count){for(auto s:sections)if((s.Characteristics&IMAGE_SCN_MEM_EXECUTE) && at>=s.VirtualAddress && at+count>=at && at+count<=size_t(s.VirtualAddress)+s.Misc.VirtualSize)return true;return false;};
    auto unique=[&](const char* name,const char* pattern,size_t back=0)->size_t {
        std::vector<int> bytes;std::istringstream in(pattern);std::string token;
        while(in>>token)bytes.push_back(token=="?"?-1:std::stoi(token,nullptr,16));
        size_t found=SIZE_MAX;
        for(auto s:sections)if(s.Characteristics&IMAGE_SCN_MEM_EXECUTE)for(size_t i=s.VirtualAddress;i+bytes.size()<=size_t(s.VirtualAddress)+s.Misc.VirtualSize;++i) {
            bool match=true;for(size_t j=0;j<bytes.size();++j)if(bytes[j]>=0 && image[i+j]!=std::byte(bytes[j])){match=false;break;}
            if(match){if(found!=SIZE_MAX){error=std::string("Ambiguous signature: ")+name;return SIZE_MAX;}found=i;}
        }
        if(found==SIZE_MAX || found<back || !executable(found-back,bytes.size()+back)){error=std::string("Missing or modified signature: ")+name;return SIZE_MAX;}
        return found-back;
    };
    const auto p=unique("player input update","48 89 5C 24 10 57 48 83 EC 40 48 8B 05 ? ? ? ? 0F 29 7C 24 20 F3 0F 10 3A 48 8B FA 48 8B D9 4C 8B 40 50 49 8B 40 10 48 39 41 10");if(p==SIZE_MAX)return false;
    const auto m=unique("raw command mapping","48 85 D2 0F 84 ? ? ? ? 48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 49 8B F0 48 8B FA 48 8B D9 4D 85 C0");if(m==SIZE_MAX)return false;
    const auto e=unique("equipment selection","48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 8B 02 48 8B F1 33 DB 89 41 10 8B 42 14 48 8D 7A 0C 89 81 08 05 00 00 48 8B 42 04 48 89 41 14");if(e==SIZE_MAX)return false;
    // Start beyond MinHook's entry patch so Dedicated Actions can own this function.
    const auto a=unique("native attack predicate","8B FA 48 8B 11 4C 8B F1 48 8B 8A B8 00 00 00 41 8B D8 8B 81 C0 04 00 00 48 0F BA E0 08",0x10);if(a==SIZE_MAX)return false;
    const auto c=unique("item parameter lookup","48 89 5C 24 08 57 48 83 EC 20 48 8B D9 48 8D 44 24 38 C7 44 24 38 50 97 31 00 81 FA 38 9B 31 00");if(c==SIZE_MAX)return false;
    const auto s=unique("spell parameter lookup","48 8B 89 40 05 00 00 48 83 B9 D8 00 00 00 00 74 0C 48 81 C1 C8 00 00 00 E9");if(s==SIZE_MAX)return false;
    const auto u=unique("native gameplay availability","40 53 48 83 EC 20 48 8B 01 48 8B D9 48 8B 90 B8 00 00 00 83 BA 5C 05 00 00 00");if(u==SIZE_MAX)return false;
    const auto r=unique("active spell refresh","40 53 48 83 EC 20 48 8B D9 0F BE 89 EF 59 02 00 83 F9 0D 0F 87 ? ? ? ? 48 0F BE C1");if(r==SIZE_MAX)return false;
    const auto g=unique("native weapon grip","48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9 48 85 C9 0F 84 ? ? ? ? 48 83 B9 78 03 00 00 00");if(g==SIZE_MAX)return false;
    const auto motionSite=unique("native weapon action lookup","40 0F B6 D5 48 8B CB 44 0F B6 C0 44 8B F8 E8 ? ? ? ? 48 8B D8 48 85 C0");if(motionSite==SIZE_MAX)return false;
    int32_t motionRel{};std::memcpy(&motionRel,image.data()+motionSite+15,4);
    const auto motion=int64_t(motionSite)+19+motionRel;
    if(motion<0 || !executable(size_t(motion),2))return fail("Invalid native weapon action lookup reference");
    const auto gearCommit=unique("animated weapon selection commit","40 57 41 56 41 57 48 83 EC 20 48 8B F9 48 8B 49 20 45 0F B6 F9 48 83 B9 78 03 00 00 00 45 8B F0");if(gearCommit==SIZE_MAX)return false;
    const auto setGrip=unique("native two-hand grip application","48 8B 01 8B DA 48 8B F1 FF 90 20 01 00 00 48 8B C8 4C 8B 00 41 FF 50 70 48 8B F8 83 FB 01",0xf);if(setGrip==SIZE_MAX)return false;
    // Resolve the shared UI/player guards from the native availability tail.
    // The earlier +0x55c action counter must not disable hotkey buffering.
    const auto queueSite=unique("gameplay queue availability","48 B8 00 00 00 00 00 00 02 00 48 85 82 C0 04 00 00 75 ? 48 8B 05 ? ? ? ? 48 8B 88 E0 22 00 00 E8 ? ? ? ? 84 C0 75 ? 48 8B 0B E8 ? ? ? ? 84 C0");if(queueSite==SIZE_MAX)return false;
    auto callTarget=[&](size_t call)->int64_t {
        if(!executable(call,5) || image[call]!=std::byte{0xe8})return -1;
        int32_t rel{};std::memcpy(&rel,image.data()+call+1,4);
        const auto result=int64_t(call)+5+rel;
        return result>=0 && executable(size_t(result),2)?result:-1;
    };
    const auto paramRow=callTarget(c+0x3b);
    if(paramRow<0)return fail("Invalid read-only item parameter lookup reference");
    const auto menu=callTarget(queueSite+33),control=callTarget(queueSite+45);
    if(menu<0 || control<0)return fail("Invalid gameplay queue guard reference");
    const auto hudItem=unique("HUD item data reader","48 8B 05 ? ? ? ? 4C 8B F2 4C 8B E9 48 8B A8 A8 00 00 00 48 85 ED",0x1e);if(hudItem==SIZE_MAX)return false;
    const auto hudItemSite=unique("HUD item data caller","48 8D 55 B7 E8 ? ? ? ? 48 8D 55 B7 48 8B CB 48 8D B3 88 01 00 00");if(hudItemSite==SIZE_MAX)return false;
    if(callTarget(hudItemSite+4)!=int64_t(hudItem))return fail("Invalid HUD item reader reference");
    const auto hudSpell=unique("HUD spell presentation","4C 8B BA 98 04 00 00 4C 8B F1 48 8D B9 48 01 00 00 4D 85 FF 75 ?",0x20);if(hudSpell==SIZE_MAX)return false;
    const auto hudCountSite=unique("HUD spell charge display","49 8B CF E8 ? ? ? ? 8B D3 49 8B CE 44 8B C0 E8 ? ? ? ? 48 8D 5D E8");if(hudCountSite==SIZE_MAX)return false;
    const auto hudSpellCount=callTarget(hudCountSite+16);if(hudSpellCount<0)return fail("Invalid HUD spell quantity reference");
    // These are structural checks of accessed fields, never a version/hash gate.
    // Read the same two guards as the native bit-7 item-press predicate.
    // Start after its entry so an existing entry hook can coexist.
    if(unique("native item input guards","48 0F BA E0 0C 72 ? 83 B9 98 05 00 00 00 75 ? 8B 82 28 01 00 00 C1 E8 07 83 E0 01 C3",0x10)==SIZE_MAX)return false;
    if(unique("item selection layout","8D 42 FF 88 91 EE 59 02 00 3C 08 77 0F")==SIZE_MAX ||
       unique("spell selection layout","88 91 EF 59 02 00 84 D2 7E 1F 44 0F B6 81 EC 59 02 00")==SIZE_MAX ||
       unique("spell selection persistence","4C 8B 74 24 28 4C 8B 7C 24 20 48 8B 8B 90 59 02 00 0F B6 83 EF 59 02 00 88 81 01 F0 00 00")==SIZE_MAX)return false;
    int32_t rel{};std::memcpy(&rel,image.data()+p+13,4);
    const auto root=int64_t(p)+17+rel;
    if(root<0 || uint64_t(root)+8>image.size())return fail("Invalid player manager reference");
    bool data=false;for(auto sec:sections)if((sec.Characteristics&IMAGE_SCN_MEM_WRITE) && uint64_t(root)>=sec.VirtualAddress && uint64_t(root)+8<=uint64_t(sec.VirtualAddress)+sec.Misc.VirtualSize)data=true;
    if(!data)return fail("Player manager is outside writable image data");
    // Read the game's existing DirectInput keyboard cache. No device is opened
    // and no extra input hook or Windows keyboard-state change is required.
    const auto keyboardSite=unique("physical keyboard registry","0F B6 B0 6C 01 00 00 C6 87 F1 01 00 00 00 48 8B 05 ? ? ? ? 48 85 C0 75 05 E8 ? ? ? ? 48 8D 48 08");if(keyboardSite==SIZE_MAX)return false;
    int32_t keyboardRel{};std::memcpy(&keyboardRel,image.data()+keyboardSite+17,4);
    const auto keyboardRoot=int64_t(keyboardSite)+21+keyboardRel;
    const auto keyboardCtor=unique("physical keyboard layout","48 8D 05 ? ? ? ? 48 89 06 48 89 9E E0 00 00 00 48 89 BE E8 00 00 00 C6 86 F0 01 00 00 00 C6 86 F1 01 00 00 00 48 8D 8E F0 00 00 00 33 D2 41 B8 00 01 00 00");if(keyboardCtor==SIZE_MAX)return false;
    int32_t tableRel{};std::memcpy(&tableRel,image.data()+keyboardCtor+3,4);
    const auto keyboardTable=int64_t(keyboardCtor)+7+tableRel;
    if(unique("physical keyboard state buffer","48 8B 8B E8 00 00 00 4C 8D 83 F0 00 00 00 BA 00 01 00 00 48 8B 01 FF 50 48")==SIZE_MAX)return false;
    bool keyboardData=false,keyboardType=false;
    for(auto sec:sections) {
        if(keyboardRoot>=0 && (sec.Characteristics&IMAGE_SCN_MEM_WRITE) && uint64_t(keyboardRoot)>=sec.VirtualAddress && uint64_t(keyboardRoot)+8<=uint64_t(sec.VirtualAddress)+sec.Misc.VirtualSize)keyboardData=true;
        if(keyboardTable>=0 && (sec.Characteristics&IMAGE_SCN_MEM_READ) && uint64_t(keyboardTable)>=sec.VirtualAddress && uint64_t(keyboardTable)+0x118<=uint64_t(sec.VirtualAddress)+sec.Misc.VirtualSize)keyboardType=true;
    }
    if(!keyboardData || !keyboardType)return fail("Invalid physical keyboard registry or type reference");
    out={base,base+size_t(root),reinterpret_cast<void*>(base+p),reinterpret_cast<void*>(base+m),reinterpret_cast<void*>(base+e),reinterpret_cast<void*>(base+a),reinterpret_cast<void*>(base+c),reinterpret_cast<void*>(base+s),reinterpret_cast<void*>(base+u),reinterpret_cast<void*>(base+r),reinterpret_cast<void*>(base+g),reinterpret_cast<void*>(base+size_t(motion)),reinterpret_cast<void*>(base+gearCommit),reinterpret_cast<void*>(base+size_t(menu)),reinterpret_cast<void*>(base+size_t(control)),reinterpret_cast<void*>(base+size_t(paramRow)),reinterpret_cast<void*>(base+setGrip)};
    out.hudItem=reinterpret_cast<void*>(base+hudItem);out.hudSpell=reinterpret_cast<void*>(base+hudSpell);
    out.hudSpellCount=reinterpret_cast<void*>(base+size_t(hudSpellCount));out.hudItemCaller=base+hudItemSite+9;
    out.keyboardRoot=base+size_t(keyboardRoot);out.keyboardVtable=base+size_t(keyboardTable);
    return true;
}
}
