#include "Config.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
using namespace hk;
#define REQUIRE(x) do{if(!(x)){std::printf("FAIL keyboard line %d: %s\n",__LINE__,#x);std::exit(1);}}while(false)
void TestKeyboard(const Config& config) {
    const auto original=GetKeyboardLayout(0);
    const int count=GetKeyboardLayoutList(0,nullptr);std::vector<HKL> existing(size_t(count),nullptr);
    GetKeyboardLayoutList(count,existing.data());
    for(const auto name:{L"00000409",L"0000040C"}) {
        const auto layout=LoadKeyboardLayoutW(name,KLF_NOTELLSHELL);REQUIRE(layout);
        REQUIRE(GetKeyboardLayout(0)==original); // no activation or user layout change
        const bool owned=std::find(existing.begin(),existing.end(),layout)==existing.end();
        const bool french=name[7]==L'C';
        constexpr unsigned numpad[]={DIK_NUMPAD1,DIK_NUMPAD2,DIK_NUMPAD3,DIK_NUMPAD4,DIK_NUMPAD5,DIK_NUMPAD6,DIK_NUMPAD7,DIK_NUMPAD8,DIK_NUMPAD9,DIK_NUMPAD0};
        // Lock bytes, including their unused low bits, cannot change shortcut
        // identity. The physical scan is the source for both default groups.
        for(unsigned locks=0;locks<4;++locks)for(size_t group=0;group<2;++group)for(size_t slot=0;slot<10;++slot) {
            std::array<uint8_t,256> raw{};
            raw[DIK_NUMLOCK]=(locks&1)?0x81:0;raw[DIK_CAPITAL]=(locks&2)?0x81:0;
            raw[group?numpad[slot]:slot+2]=0x80;
            const auto down=BindingStates(config,raw,layout);
            REQUIRE(down[group*10+slot]==1 && std::count(down.begin(),down.end(),uint8_t(1))==1);
            raw[group?numpad[slot]:slot+2]=1; // the toggle/recent bit is never a press
            const auto released=BindingStates(config,raw,layout);
            REQUIRE(std::count(released.begin(),released.end(),uint8_t(1))==0);
        }
        constexpr unsigned nav[]={DIK_END,DIK_DOWN,DIK_NEXT,DIK_LEFT,0,DIK_RIGHT,DIK_HOME,DIK_UP,DIK_PRIOR,DIK_INSERT};
        for(size_t slot=0;slot<10;++slot)if(nav[slot]) {
            std::array<uint8_t,256> raw{};raw[nav[slot]]=0x80;
            const auto down=BindingStates(config,raw,layout);
            REQUIRE(std::count(down.begin(),down.end(),uint8_t(1))==0);
        }
        for(unsigned locks=0;locks<4;++locks) {
            std::array<uint8_t,256> raw{};raw[DIK_NUMLOCK]=(locks&1)?0x80:0;raw[DIK_CAPITAL]=(locks&2)?0x80:0;
            raw[french?DIK_Q:DIK_A]=0x80;
            REQUIRE(PhysicalKeyDown(Key{'A',false},raw,layout));
            REQUIRE(!PhysicalKeyDown(Key{'Q',false},raw,layout));
            raw[french?DIK_Q:DIK_A]=0;raw[DIK_END]=0x80;
            REQUIRE(PhysicalKeyDown(Key{VK_END,false},raw,layout) && PhysicalKeyDown(Key{0x14f,true},raw,layout));
            REQUIRE(!PhysicalKeyDown(Key{VK_NUMPAD1,false},raw,layout) && !PhysicalKeyDown(Key{0x4f,true},raw,layout));
            raw[DIK_END]=0;raw[DIK_NUMPAD1]=0x80;
            REQUIRE(PhysicalKeyDown(Key{VK_NUMPAD1,false},raw,layout) && !PhysicalKeyDown(Key{VK_END,false},raw,layout));
        }
        for(unsigned modifier:{DIK_LSHIFT,DIK_RSHIFT,DIK_LCONTROL,DIK_RCONTROL,DIK_LMENU,DIK_RMENU}) {
            const unsigned vk=modifier==DIK_LSHIFT || modifier==DIK_RSHIFT?VK_SHIFT:modifier==DIK_LCONTROL || modifier==DIK_RCONTROL?VK_CONTROL:VK_MENU;
            Config chords;chords.bindings={Binding{{Key{VK_NUMPAD1,false}},Target::Items,0,false,true},Binding{{Key{vk,false},Key{VK_NUMPAD1,false}},Target::Spells,1,false,true}};
            Input input;std::array<uint8_t,256> raw{};
            REQUIRE(!input.Sample(chords,BindingStates(chords,raw,layout),true,100));
            raw[modifier]=raw[DIK_NUMPAD1]=0x80;
            const auto first=input.Sample(chords,BindingStates(chords,raw,layout),true,110);
            REQUIRE(first && first->binding==1 && !first->use);
            raw[DIK_NUMPAD1]=0;REQUIRE(!input.Sample(chords,BindingStates(chords,raw,layout),true,120));
            raw[DIK_NUMPAD1]=0x80;
            const auto use=input.Sample(chords,BindingStates(chords,raw,layout),true,130);
            REQUIRE(use && use->use && input.Held(use->binding,use->press));
            for(int i=0;i<4;++i) {
                raw[DIK_NUMLOCK]=(i&1)?0x80:0;raw[DIK_CAPITAL]=(i&2)?0x80:0;
                REQUIRE(!input.Sample(chords,BindingStates(chords,raw,layout),true,140+i*16));
                REQUIRE(input.Held(use->binding,use->press));
            }
            raw[DIK_NUMPAD1]=0;input.Sample(chords,BindingStates(chords,raw,layout),true,210);
            REQUIRE(!input.Held(use->binding,use->press));
            raw[DIK_NUMPAD1]=0x80;const auto next=input.Sample(chords,BindingStates(chords,raw,layout),true,220);
            REQUIRE(next && next->press!=use->press && !input.Held(use->binding,use->press));
            input.Sample(chords,BindingStates(chords,raw,layout),false,230);
            REQUIRE(!input.Held(next->binding,next->press));
        }
        REQUIRE(!PhysicalKeyDown(Key{VK_NUMPAD1,false},{},layout));
        if(owned)UnloadKeyboardLayout(layout);
        REQUIRE(GetKeyboardLayout(0)==original);
    }
    std::puts("PASS physical keyboard: QWERTY/AZERTY, lock independence, distinct navigation keys, chords, double press and held identity");
}
