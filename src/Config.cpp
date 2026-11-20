#include "Config.hpp"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>
namespace hk {
static std::string Trim(std::string s) {
    const auto a=s.find_first_not_of(" \t\r\n");if(a==s.npos)return {};
    s=s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return char(std::tolower(c));});return s;
}
static bool Number(const std::string& s,uint64_t& n,int base=10) {
    auto [p,e]=std::from_chars(s.data(),s.data()+s.size(),n,base);return e==std::errc{} && p==s.data()+s.size();
}
static bool Boolean(const std::string& s,bool& value) {
    if(s=="true" || s=="1"){value=true;return true;}
    if(s=="false" || s=="0"){value=false;return true;}
    return false;
}
static std::optional<Key> ParseKey(std::string s) {
    s=Trim(s);uint64_t n{};
    if(s.starts_with("sc") && Number(s.substr(2),n,16) && n>0 && n<=0x1ff) return Key{unsigned(n),true};
    if(s.starts_with("vk") && Number(s.substr(2),n,16) && n>0 && n<=255) return Key{unsigned(n),false};
    if(s.size()==1 && std::isalnum(static_cast<unsigned char>(s[0]))) return Key{unsigned(std::toupper(s[0])),false};
    if(s.starts_with("numpad") && s.size()==7 && std::isdigit(s[6])) return Key{unsigned(VK_NUMPAD0+s[6]-'0'),false};
    static const std::map<std::string,unsigned> names={{"ctrl",VK_CONTROL},{"shift",VK_SHIFT},{"alt",VK_MENU},{"space",VK_SPACE},{"tab",VK_TAB},{"insert",VK_INSERT},{"delete",VK_DELETE},{"home",VK_HOME},{"end",VK_END}};
    if(auto i=names.find(s);i!=names.end())return Key{i->second,false};
    if(s.starts_with('f') && Number(s.substr(1),n) && n>=1 && n<=24)return Key{unsigned(VK_F1+n-1),false};
    return {};
}
std::optional<Config> LoadConfig(const std::filesystem::path& path,std::string& error) {
    Config c;std::map<std::string,std::map<std::string,std::string>> ini;
    std::ifstream in(path);if(!in){error="Cannot read configuration file.";return {};}
    std::string line,section="general";int lineNo=0;
    while(std::getline(in,line)) {
        ++lineNo;if(lineNo==1 && line.starts_with("\xef\xbb\xbf"))line.erase(0,3);
        line=Trim(line.substr(0,line.find_first_of(";#")));if(line.empty())continue;
        if(line.front()=='[' && line.back()==']'){section=line.substr(1,line.size()-2);if(section=="numbers")section="numberrow";continue;}
        auto at=line.find('=');if(at==line.npos || section.empty()){error="Invalid INI line "+std::to_string(lineNo);return {};}
        auto k=Trim(line.substr(0,at));
        if(k=="doubletapms")k="doubletapwindowms";
        if(k=="quickuseonsingletap")k="useonsinglepress";
        if(k=="returnafterquickuse")k="restorepreviousselection";
        if(ini[section].contains(k)){error="Duplicate INI key: "+k;return {};}
        ini[section][k]=Trim(line.substr(at+1));
    }
    const std::map<std::string,std::vector<std::string>> allowed={
        {"general",{"enabled","doubletapwindowms","preparetimeoutms","starttimeoutms","preferredhand"}},
        {"numberrow",{"target","useonsinglepress","restorepreviousselection","firstslot","key1","key2","key3","key4","key5","key6","key7","key8","key9","key0"}},
        {"numpad",{"target","useonsinglepress","restorepreviousselection","firstslot","key1","key2","key3","key4","key5","key6","key7","key8","key9","key0"}}};
    for(auto& [sec,entries]:ini)for(auto& [k,v]:entries) {
        auto a=allowed.find(sec);
        if(a==allowed.end() || std::find(a->second.begin(),a->second.end(),k)==a->second.end()){error="Unknown setting: ["+sec+"] "+k;return {};}
    }
    auto get=[&](const std::string& sec,const std::string& k,const std::string& d){return ini[sec].contains(k)?ini[sec][k]:d;};
    auto number=[&](const char* k,uint64_t& value){return Number(get("general",k,std::to_string(value)),value);};
    if(!Boolean(get("general","enabled","1"),c.enabled)){error="Enabled must be true/false or 1/0.";return {};}
    if(!number("doubletapwindowms",c.options.doubleTapMs) || !number("preparetimeoutms",c.options.prepareTimeoutMs) || !number("starttimeoutms",c.options.startTimeoutMs)){error="Invalid timing value.";return {};}
    auto hand=get("general","preferredhand","right");if(hand!="left" && hand!="right"){error="PreferredHand must be left or right.";return {};}
    c.options.preferredHand=hand=="right"?1:0;
    for(const std::string sec:{"numberrow","numpad"}) {
        auto t=get(sec,"target",sec=="numberrow"?"spells":"items");
        Target target=t=="items"?Target::Items:t=="spells"?Target::Spells:Target::Off;
        if(t!="items" && t!="spells" && t!="off"){error="Target must be items, spells or off.";return {};}
        bool single=false,restore=true;
        if(!Boolean(get(sec,"useonsinglepress","false"),single) || !Boolean(get(sec,"restorepreviousselection","true"),restore)){error="UseOnSinglePress and RestorePreviousSelection must be true/false or 1/0.";return {};}
        uint64_t first{};if(!Number(get(sec,"firstslot","1"),first)||first<1||first>14){error="FirstSlot is outside the native slot array (1..14).";return {};}
        for(int i=0;i<10;++i) {
            const int digit=(i+1)%10;
            char scan[16];sprintf_s(scan,"SC%03X",i+2);
            auto value=get(sec,"key"+std::to_string(digit),sec=="numberrow"?scan:"numpad"+std::to_string(digit));
            if(value=="none" || target==Target::Off)continue;
            Binding b{{},target,int(first)+i-1,single,restore};std::istringstream parts(value);std::string part;
            while(std::getline(parts,part,'+')) {auto k=ParseKey(part);if(!k){error="Invalid key: "+part;return {};}b.keys.push_back(*k);}
            if(b.keys.empty()){error="Empty binding.";return {};}
            for(const auto& prev:c.bindings) {
                auto norm=[](const Binding& v){std::vector<unsigned> n;for(auto k:v.keys)n.push_back(k.code|(k.scan?0x10000:0));std::sort(n.begin(),n.end());return n;};
                if(norm(prev)==norm(b)){error="Duplicate hotkey: "+value;return {};}
            }
            c.bindings.push_back(b);
        }
    }
    return c;
}
Request PressBinding(const Binding& binding,Tap& tap,int identity,uint64_t now,uint64_t window) {
    const bool use=binding.useOnSinglePress || tap.Press(identity,now,window);
    if(binding.useOnSinglePress)tap.Reset();
    return {binding.target,binding.slot,use,binding.restorePreviousSelection,identity};
}
bool Foreground(){DWORD pid{};const auto hwnd=GetForegroundWindow();return hwnd && GetWindowThreadProcessId(hwnd,&pid) && pid==GetCurrentProcessId();}
bool PhysicalKeyDown(Key key,std::span<const uint8_t> keyboard,HKL layout) {
    if(keyboard.size()!=256)return false;
    auto down=[&](unsigned scan){return scan<keyboard.size() && (keyboard[scan]&0x80)!=0;};
    // SC1xx is the extended Windows scan notation; DirectInput uses bit 7.
    if(key.scan)return key.code && key.code<=0x1ff && down((key.code&0x100)?(key.code&0x7f)|0x80:key.code);
    // These physical keys must never be aliases for the navigation cluster.
    constexpr unsigned numpad[]={DIK_NUMPAD0,DIK_NUMPAD1,DIK_NUMPAD2,DIK_NUMPAD3,DIK_NUMPAD4,DIK_NUMPAD5,DIK_NUMPAD6,DIK_NUMPAD7,DIK_NUMPAD8,DIK_NUMPAD9};
    if(key.code>=VK_NUMPAD0 && key.code<=VK_NUMPAD9)return down(numpad[key.code-VK_NUMPAD0]);
    switch(key.code) {
    case VK_SHIFT:return down(DIK_LSHIFT)||down(DIK_RSHIFT);
    case VK_CONTROL:return down(DIK_LCONTROL)||down(DIK_RCONTROL);
    case VK_MENU:return down(DIK_LMENU)||down(DIK_RMENU);
    case VK_RETURN:return down(DIK_RETURN)||down(DIK_NUMPADENTER);
    case VK_NUMLOCK:return down(DIK_NUMLOCK);
    case VK_PAUSE:return down(DIK_PAUSE);
    case VK_SNAPSHOT:return down(DIK_SYSRQ);
    case VK_DECIMAL:return down(DIK_DECIMAL);
    case VK_CLEAR:return down(DIK_NUMPAD5);
    case VK_HOME:return down(DIK_HOME);
    case VK_UP:return down(DIK_UP);
    case VK_PRIOR:return down(DIK_PRIOR);
    case VK_LEFT:return down(DIK_LEFT);
    case VK_RIGHT:return down(DIK_RIGHT);
    case VK_END:return down(DIK_END);
    case VK_DOWN:return down(DIK_DOWN);
    case VK_NEXT:return down(DIK_NEXT);
    case VK_INSERT:return down(DIK_INSERT);
    case VK_DELETE:return down(DIK_DELETE);
    default:break;
    }
    const auto scan=MapVirtualKeyExW(key.code,MAPVK_VK_TO_VSC_EX,layout);
    if(!scan)return false;
    return down((scan&0xff00)==0xe000?(scan&0x7f)|0x80:scan);
}
std::vector<uint8_t> BindingStates(const Config& c,std::span<const uint8_t> keyboard,HKL layout) {
    std::vector<uint8_t> states(c.bindings.size());
    for(size_t i=0;i<c.bindings.size();++i) {
        bool held=true;
        for(auto key:c.bindings[i].keys) {
            const bool mouse=!key.scan && (key.code==VK_LBUTTON || key.code==VK_RBUTTON || key.code==VK_MBUTTON || key.code==VK_XBUTTON1 || key.code==VK_XBUTTON2);
            held=held && (mouse?(GetAsyncKeyState(int(key.code))&0x8000)!=0:PhysicalKeyDown(key,keyboard,layout));
        }
        states[i]=uint8_t(held);
    }
    return states;
}
std::optional<Request> Input::Poll(const Config& c,bool queueAvailable,uint64_t now,std::span<const uint8_t> keyboard) {
    const bool active=c.enabled && queueAvailable && Foreground() && last && now-last<250;
    last=now;
    const auto layout=GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(),nullptr));
    const auto states=BindingStates(c,keyboard,layout);
    return Sample(c,states,active,now);
}
std::optional<Request> Input::Sample(const Config& c,std::span<const uint8_t> states,bool active,uint64_t now) {
    if(edges.size()!=c.bindings.size()){edges.assign(c.bindings.size(),{});presses.assign(c.bindings.size(),0);tap.Reset();}
    active=active && c.enabled;
    if(!active)tap.Reset();
    size_t specificity=0;int identity=-1;
    for(size_t i=0;i<c.bindings.size();++i) {
        const bool down=i<states.size() && states[i]!=0;
        if(!active || !down)presses[i]=0;
        if(edges[i].Update(down,active)) {
            presses[i]=++serial;
            if(c.bindings[i].keys.size()>specificity){specificity=c.bindings[i].keys.size();identity=int(i);}
        }
    }
    std::optional<Request> result;
    if(identity>=0) {
        result=PressBinding(c.bindings[size_t(identity)],tap,identity,now,c.options.doubleTapMs);
        result->press=presses[size_t(identity)];
    }
    return result;
}
bool Input::Held(int binding,uint64_t press) const {
    return press && binding>=0 && size_t(binding)<presses.size() && presses[size_t(binding)]==press;
}
}
