#include "Native.hpp"
#include <cstring>
#include <cstdio>
#include <mutex>
#include <intrin.h>
namespace hk {
PadUpdate originalPad{};MapInput originalMap{};GearCommit originalGearCommit{};Targets targets{};Config config{};
HudItemRead originalHudItem{};HudSpellUpdate originalHudSpell{};
namespace {
template<class T> T Read(uintptr_t p,size_t offset=0) {return *reinterpret_cast<T*>(p+offset);}
template<class T> void Write(uintptr_t p,size_t offset,T value){*reinterpret_cast<T*>(p+offset)=value;}
template<class R,class... A> R Virtual(uintptr_t p,size_t offset,A... a) {return reinterpret_cast<R(*)(uintptr_t,A...)>(Read<uintptr_t>(Read<uintptr_t>(p),offset))(p,a...);}
uintptr_t Local() {auto manager=Read<uintptr_t>(targets.root);if(!manager)return 0;auto players=Read<uintptr_t>(manager,0x50);return players?Read<uintptr_t>(players,0x10):0;}
thread_local uintptr_t activePad{};
static Engine engine;
static Input input;
static uintptr_t localPad{};
void AbortNativeTransaction();
class NativePresses {
    std::array<uint64_t,8> presses{},captured{};
    uint64_t serial{};
public:
    uint32_t Sample(uint32_t pressed,uint32_t held,bool enabled) {
        uint32_t suppressed=0;
        for(unsigned i=0;i<8;++i) {
            const auto bit=1u<<i;if(!(bit&0x8f))continue;
            if(pressed&bit){presses[i]=enabled?++serial:0;captured[i]=0;}
            if(captured[i])suppressed|=bit;
            if(!enabled || !((pressed|held)&bit))presses[i]=0;
            // Suppress the release as well: it belongs to the captured input.
            if(!((pressed|held)&bit))captured[i]=0;
        }
        return suppressed;
    }
    uint64_t Capture(uint32_t command) {
        for(unsigned i=0;i<8;++i)if(command==(1u<<i)){captured[i]=presses[i];return presses[i];}
        return 0;
    }
    bool Held(const Request& request) const {
        for(unsigned i=0;i<8;++i)if(request.command==(1u<<i))return request.press && presses[i]==request.press;
        return false;
    }
};
static NativePresses nativePresses;
static uintptr_t pulseOwner{};
static uint32_t releaseNext{};
static uintptr_t castHoldOwner{};
static uint32_t castHold{};
static uintptr_t itemHoldOwner{};
static bool itemHold{};
static uintptr_t gearHoldOwner{};
static bool gearHold{};
struct PendingHud {uintptr_t player{},inventory{},equip{};Target target{};int slot{},id{};};
std::mutex hudMutex;
PendingHud pendingHud;
void SetHudPreview(const PendingHud& value) {std::lock_guard lock(hudMutex);pendingHud=value;}
bool ReadHudPreview(Target target,PendingHud& value,uintptr_t& record) {
    {std::lock_guard lock(hudMutex);value=pendingHud;}
    if(!value.player || value.target!=target || value.player!=Local() || Read<int>(value.player,0x168)<=0)return false;
    auto manager=Read<uintptr_t>(targets.root);auto inv=Read<uintptr_t>(manager,0xa8);
    for(int i=0;inv && i<3;++i)inv=Read<uintptr_t>(inv,0x10);
    if(inv!=value.inventory)return false;
    auto ctrl=Read<uintptr_t>(value.player,0x378);
    if(!ctrl || Read<uintptr_t>(ctrl,0x28)!=value.equip)return false;
    const int count=target==Target::Items?10:Read<uint8_t>(inv,0x259ec);
    if(value.slot<0 || value.slot>=count || (target==Target::Spells && value.slot>=14))return false;
    auto list=Virtual<uintptr_t>(inv,0x48,target==Target::Items?4:5);
    record=list?Read<uintptr_t>(list,size_t(value.slot)*8):0;
    return record && Read<int>(record,0x14)==value.id;
}
bool ProjectHudItem(uintptr_t context,void* output,uintptr_t caller) {
    if(caller!=targets.hudItemCaller)return false;
    PendingHud value;uintptr_t record{};
    if(!ReadHudPreview(Target::Items,value,record))return false;
    const auto manager=Read<uintptr_t>(targets.root);
    if(Read<uintptr_t>(manager,0xd0)!=value.player)return false;
    // A native single-record FeItemData, used only by the HUD's item reader.
    // No inventory index, persistent selection or combat cache is changed.
    std::array<uintptr_t,9> data{};data[1]=data[3]=record;data[6]=context;
    std::memcpy(output,data.data(),sizeof(data));return true;
}
bool ProjectHudItemProtected(uintptr_t context,void* output,uintptr_t caller) noexcept {
    __try{return ProjectHudItem(context,output,caller);}
    __except(EXCEPTION_EXECUTE_HANDLER){SetHudPreview({});return false;}
}
struct HudProxy {uintptr_t* table{};uintptr_t value{};};
uintptr_t HudProxyValue(uintptr_t self) {return reinterpret_cast<HudProxy*>(self)->value;}
bool DrawHudSpellPreview(uintptr_t hud,uintptr_t player,bool& called) {
    PendingHud value;uintptr_t record{};
    if(!ReadHudPreview(Target::Spells,value,record) || player!=value.player)return false;
    // Give the original spell-HUD routine a private, read-only equipment view.
    // Its existing getters use owner->virtual118->virtual68 for this view.
    std::array<std::byte,0x640> equipment;
    std::memcpy(equipment.data(),reinterpret_cast<void*>(value.equip),equipment.size());
    const auto shadow=reinterpret_cast<uintptr_t>(equipment.data());int slot=value.slot;
    if(!Read<uintptr_t>(shadow,0x430+size_t(slot)*0x10)) {
        auto cache=Read<uintptr_t>(value.inventory,0x20);auto table=cache?Read<uintptr_t>(cache):0;
        auto item=table?reinterpret_cast<uintptr_t(*)(uintptr_t,int)>(targets.paramRow)(table,value.id):0;
        if(!item)return false;
        slot=-1;
        for(int i=0;i<14;++i)if(Read<uintptr_t>(shadow,0x430+size_t(i)*0x10) && Read<int>(shadow,0x428+size_t(i)*0x10)==Read<int>(item,0x24)){slot=i;break;}
        if(slot<0)return false;
    }
    Write<int>(shadow,0x508,slot);
    std::array<uintptr_t,0x120/8> ownerTable{};ownerTable[0x118/8]=reinterpret_cast<uintptr_t>(&HudProxyValue);
    std::array<uintptr_t,0x70/8> assemblyTable{};assemblyTable[0x68/8]=reinterpret_cast<uintptr_t>(&HudProxyValue);
    HudProxy assembly{assemblyTable.data(),shadow},owner{ownerTable.data(),reinterpret_cast<uintptr_t>(&assembly)};
    const uintptr_t magicOwner=reinterpret_cast<uintptr_t>(&owner);
    std::array<std::byte,0x4a0> character;
    std::memcpy(character.data(),reinterpret_cast<void*>(player),character.size());
    Write(reinterpret_cast<uintptr_t>(character.data()),0x498,reinterpret_cast<uintptr_t>(&magicOwner));
    called=true;originalHudSpell(hud,reinterpret_cast<uintptr_t>(character.data()));
    // The native quantity getter reads the live selected inventory record.
    // Replace only its HUD output with the buffered physical copy's uses.
    if(Read<int>(hud,0x148)==6)
        reinterpret_cast<void(*)(uintptr_t,int,int)>(targets.hudSpellCount)(hud,Read<int>(hud,0x14c),Read<uint8_t>(record,0x20));
    return true;
}
bool DrawHudSpellProtected(uintptr_t hud,uintptr_t player,bool& called) noexcept {
    __try{return DrawHudSpellPreview(hud,player,called);}
    __except(EXCEPTION_EXECUTE_HANDLER){SetHudPreview({});return false;}
}
constexpr uint32_t GearMask=(1u<<8)|(1u<<10)|(1u<<11);
struct GearDestination {
    uintptr_t owner{},inventory{},equip{};
    Pose before{};
    std::array<int,6> gear{};
    int hand{},slot{},restoreStyle=-1;
    uint64_t serial{},began{};
};
std::mutex destinationMutex;
GearDestination destination;
void ClearDestination() {
    std::lock_guard lock(destinationMutex);destination.owner=0;++destination.serial;
}
void ArmDestination(uintptr_t player,uintptr_t inventory,uintptr_t equip,int hand,int slot,int style=-1) {
    GearDestination next;next.owner=player;next.inventory=inventory;next.equip=equip;next.hand=hand;next.slot=slot;next.restoreStyle=style;next.began=GetTickCount64();
    next.before={Read<int>(equip,0x10),{Read<int>(equip,0x14),Read<int>(equip,0x18)}};
    for(int i=0;i<6;++i)next.gear[i]=Read<int>(equip,0x50+i*0x48);
    std::lock_guard lock(destinationMutex);next.serial=destination.serial+1;destination=next;
}
int AnimationDestination(uintptr_t context,int hand,int nativeSlot,GearDestination* accepted) {
    GearDestination request;
    {std::lock_guard lock(destinationMutex);request=destination;}
    if(!request.owner || hand!=request.hand || Read<uintptr_t>(context,0x20)!=request.owner)return nativeSlot;
    bool valid=request.owner==Local() && Read<int>(request.owner,0x168)>0;
    auto ctrl=Read<uintptr_t>(request.owner,0x378);
    valid=valid && ctrl && Read<uintptr_t>(ctrl,0x28)==request.equip;
    auto manager=Read<uintptr_t>(targets.root);
    auto inventory=Read<uintptr_t>(manager,0xa8);
    if(inventory)inventory=Read<uintptr_t>(inventory,0x10);
    if(inventory)inventory=Read<uintptr_t>(inventory,0x10);
    if(inventory)inventory=Read<uintptr_t>(inventory,0x10);
    valid=valid && inventory==request.inventory;
    const Pose pose{Read<int>(request.equip,0x10),{Read<int>(request.equip,0x14),Read<int>(request.equip,0x18)}};
    // The native switch may release a two-hand grip before committing its slot.
    valid=valid && pose.slot==request.before.slot;
    for(int i=0;i<6;++i)valid=valid && Read<int>(request.equip,0x50+i*0x48)==request.gear[i];
    if(config.options.prepareTimeoutMs && GetTickCount64()-request.began>=config.options.prepareTimeoutMs)valid=false;
    // Never hold the mutex while accessing game memory or calling game code.
    {std::lock_guard lock(destinationMutex);
     if(destination.serial!=request.serial || destination.owner!=request.owner)return nativeSlot;
     destination.owner=0;++destination.serial;}
    if(!valid){Log("Animated weapon destination discarded: its owner or equipment changed.");return nativeSlot;}
    char note[128];sprintf_s(note,"Animation commits direct weapon destination: hand=%s slot=%d.",hand==0?"left":"right",request.slot+1);Log(note);
    if(accepted)*accepted=request;
    return request.slot;
}
int AnimationDestinationProtected(uintptr_t context,int hand,int slot,GearDestination* accepted) noexcept {
    __try{return AnimationDestination(context,hand,slot,accepted);}
    __except(EXCEPTION_EXECUTE_HANDLER){ClearDestination();Log("Animated weapon destination became unavailable.");return slot;}
}
void RestoreCommittedGrip(const GearDestination& request) {
    const int style=request.restoreStyle;
    if(style!=2 && style!=3 && style!=5 && style!=6)return;
    if(request.owner!=Local() || Read<int>(request.owner,0x168)<=0)return;
    auto ctrl=Read<uintptr_t>(request.owner,0x378);
    if(!ctrl || Read<uintptr_t>(ctrl,0x28)!=request.equip)return;
    auto slots=request.before.slot;slots[request.hand]=request.slot;
    if(Read<int>(request.equip,0x14)!=slots[0] || Read<int>(request.equip,0x18)!=slots[1])return;
    for(int i=0;i<6;++i)if(Read<int>(request.equip,0x50+i*0x48)!=request.gear[i])return;
    {std::lock_guard lock(destinationMutex);
     if(destination.owner || destination.serial!=request.serial+1)return;}
    // This setter is normally used by native stance handling. Invoke it at the
    // weapon animation's existing commit, after all original weapon side effects.
    // It updates the native assembly/dirty state without starting a second clip.
    reinterpret_cast<void(*)(uintptr_t,int)>(targets.setGrip)(request.owner,StyleGroup(style)==3?1:0);
    Log("Two-hand grip applied inside the weapon return animation.");
}
void RestoreCommittedGripProtected(const GearDestination& request) noexcept {
    __try {RestoreCommittedGrip(request);}
    __except(EXCEPTION_EXECUTE_HANDLER){Log("Combined grip restoration became unavailable; normal native recovery remains active.");}
}
bool MagicCommand(uintptr_t player,uintptr_t equip,uintptr_t pad,int hand,int press,bool requireOneHand=true) {
    if(hand<0 || hand>1 || (requireOneHand && Read<int>(equip,0x10)!=1))return false;
    const int slot=Read<int>(equip,hand==0?0x14:0x18);
    if(slot<0 || slot>2)return false;
    const auto category=Read<uintptr_t>(equip,0x60+(hand*3+slot)*0x48);
    if(!category)return false;
    const int action=reinterpret_cast<int(*)(uintptr_t,int,int)>(targets.selectAttack)(Read<uintptr_t>(pad,0x98),hand,press);
    const int grip=reinterpret_cast<int(*)(uintptr_t,int)>(targets.grip)(player,hand);
    if(action<=0 || action>255 || grip<0 || grip>255)return false;
    const auto row=reinterpret_cast<uintptr_t(*)(uintptr_t,uint8_t,uint8_t)>(targets.attackMotion)(category,uint8_t(action),uint8_t(grip));
    if(!row)return false;
    const auto type=Read<uint8_t>(row,4);
    return type>=8 && type<=12;
}
void MaintainCastHold(const Frame& frame,uintptr_t raw,uintptr_t equip,uintptr_t pad,Phase phase,bool renew=true,bool userHeld=false) {
    if(!castHold)return;
    if(castHoldOwner==frame.player) {
        if(phase==Phase::AwaitStart && frame.available && frame.foreground && frame.alive) {
            if(!renew)return; // Cast already emitted the initial edge this update.
            const int hand=(castHold&5)?1:0,press=(castHold&3)?1:2;
            const auto pressed=Read<uint32_t>(raw,0x128),held=Read<uint32_t>(raw,0x12c);
            // A held input becomes native press=3/4, which does not request a
            // new spell. Renew the edge while startup is pending, and stop at
            // its first observed animation/lock. Revalidate every edge after a gear
            // transition; never turn a retry into an ordinary attack.
            if(!((pressed|held)&15) && MagicCommand(frame.player,equip,pad,hand,press,false)) {
                Write(raw,0x128,pressed|castHold);Write(raw,0x12c,held|castHold);
                return;
            }
        }
        if(phase==Phase::Casting && userHeld && frame.queueAvailable && frame.foreground && frame.alive) {
            const auto pressed=Read<uint32_t>(raw,0x128),held=Read<uint32_t>(raw,0x12c);
            if(!((pressed|held)&(15u&~castHold))) {
                // A genuine long press continues only the accepted command;
                // it never emits another press edge or renews a finished action.
                Write(raw,0x12c,held|castHold);return;
            }
        }
        Write(raw,0x130,Read<uint32_t>(raw,0x130)|(castHold&~Read<uint32_t>(raw,0x12c)));
    }
    castHold=0;castHoldOwner=0;
}
void MaintainItemHold(const Frame& frame,uintptr_t raw,Phase phase,bool initial,bool userHeld) {
    if(!itemHold)return;
    if(itemHoldOwner==frame.player) {
        if((phase==Phase::AwaitItem || phase==Phase::UsingItem) && frame.queueAvailable && frame.foreground && frame.alive) {
            if(initial)return;
            if(userHeld){Write(raw,0x12c,Read<uint32_t>(raw,0x12c)|(1u<<7));return;}
        }
        Write(raw,0x130,Read<uint32_t>(raw,0x130)|((1u<<7)&~Read<uint32_t>(raw,0x12c)));
    }
    itemHold=false;itemHoldOwner=0;
}
struct Native final:Game {
    uintptr_t pad{},raw{},player{},inv{},equip{};
    bool itemStarted{};
    Frame frame;
    bool Capture(uintptr_t p,uintptr_t r) {
        frame=Frame{};
        pad=p;raw=r;player=Read<uintptr_t>(p,0x10);
        if(!player || player!=Local() || Read<uintptr_t>(p,0x20)!=r)return false;
        auto manager=Read<uintptr_t>(targets.root);
        auto publicInv=Read<uintptr_t>(manager,0xa8);if(!publicInv)return false;
        publicInv=Read<uintptr_t>(publicInv,0x10);if(!publicInv)return false;
        auto bag=Read<uintptr_t>(publicInv,0x10);if(!bag)return false;
        inv=Read<uintptr_t>(bag,0x10);if(!inv)return false;
        auto asmCtrl=Read<uintptr_t>(player,0x378);if(!asmCtrl)return false;
        equip=Read<uintptr_t>(asmCtrl,0x28);if(!equip)return false;
        auto status=Read<uintptr_t>(player,0xb8);
        if(!status)return false;
        frame.player=player;frame.inventory=inv;frame.foreground=Foreground();
        // Execution availability includes temporary animation action locks.
        const auto canUse=reinterpret_cast<bool(*)(uintptr_t)>(targets.canUse);
        frame.available=canUse(Read<uintptr_t>(p,0xa0));
        // Buffer during the +0x55c native action lock, but retain the same menu,
        // player-control and global input guards. No native flags are modified.
        const auto menu=Read<uintptr_t>(manager,0x22e0);
        frame.queueAvailable=!(Read<uint64_t>(status,0x4c0)&(1ull<<49)) && menu &&
            !reinterpret_cast<bool(*)(uintptr_t)>(targets.menuBlocked)(menu) &&
            reinterpret_cast<bool(*)(uintptr_t)>(targets.playerControl)(player);
        frame.alive=Read<int>(player,0x168)>0;
        // The native item-press predicate has its own guards, separate from
        // general availability and animation recovery. Do not lose a queued
        // one-shot item command while these guards still reject it.
        frame.itemReady=!(Read<uint64_t>(status,0x4c8)&(1ull<<12)) && Read<int>(status,0x598)==0;
        frame.pose={Read<int>(equip,0x10),{Read<int>(equip,0x14),Read<int>(equip,0x18)}};
        if(frame.pose.style<0 || frame.pose.style>6 || frame.pose.slot[0]<0 || frame.pose.slot[0]>2 || frame.pose.slot[1]<0 || frame.pose.slot[1]>2)return false;
        // C0+0/+1c are remembered attack IDs, not the animation currently playing.
        auto anim=Read<uintptr_t>(player,0xf8);
        if(anim)anim=Read<uintptr_t>(anim,0x38);
        if(anim)anim=Read<uintptr_t>(anim,0x78);
        if(anim)anim=Read<uintptr_t>(anim,0x20);
        if(anim)frame.animation=Read<int>(anim,0x10);
        frame.spellIndex=Read<int8_t>(inv,0x259ef);frame.itemIndex=Read<int8_t>(inv,0x259ee);
        const auto pressed=Read<uint32_t>(raw,0x128);
        frame.manualSelection={(pressed&(1u<<13))!=0,(pressed&(1u<<12))!=0};
        frame.manualOverride=((Read<uint32_t>(raw,0x128)|Read<uint32_t>(raw,0x12c)|Read<uint32_t>(raw,0x130))&GearMask)!=0;
        // Native input-lock counters remain set across spell startup, intermediate
        // transitions and release. A transient animation ID is not a return to idle.
        frame.idle=!(Read<uint64_t>(status,0x4c0)&(1ull<<8));
        for(size_t off=0x4d0;off<=0x4dc;off+=4)frame.idle=frame.idle && Read<int>(status,off)==0;
        for(int hand=0;hand<2;++hand)for(int slot=0;slot<3;++slot) {
            const int index=hand*3+slot;
            const auto data=equip+0x50+index*0x48;
            frame.gear[index]=Read<int>(data);
            auto type=Read<uintptr_t>(data,0x18); // live WeaponTypeParam
            if(frame.gear[index]<0 || !type)continue;
            uint8_t mask=0;for(int school=0;school<4;++school)if(Read<uint8_t>(type,school))mask|=uint8_t(1u<<school);
            if(Read<uint8_t>(type,0x53))mask|=16;
            if(mask)frame.tools.push_back({hand,slot,frame.gear[index],mask});
        }
        return true;
    }
    uintptr_t Record(Target target,int slot) {
        const int count=target==Target::Items?10:Read<uint8_t>(inv,0x259ec);
        if(slot<0 || slot>=count || (target!=Target::Items && slot>=14))return 0;
        auto list=Virtual<uintptr_t>(inv,0x48,target==Target::Items?4:5);
        return list?Read<uintptr_t>(list,size_t(slot)*8):0;
    }
    int ResolveSlot(Target target,int ordinal) override {
        if(target!=Target::Spells)return target==Target::Items && Record(target,ordinal)?ordinal:-1;
        auto cache=Read<uintptr_t>(inv,0x20);if(!cache)return -1;
        auto table=Read<uintptr_t>(cache);if(!table)return -1;
        std::vector<MemorizedSpell> entries;
        const int count=Read<uint8_t>(inv,0x259ec);
        for(int slot=0;slot<count && slot<14;++slot) {
            auto record=Record(Target::Spells,slot);if(!record)continue;
            // Read the loaded ItemParam table without changing the active item
            // cache while another buffered spell is still being cast.
            const auto item=reinterpret_cast<uintptr_t(*)(uintptr_t,int)>(targets.paramRow)(table,Read<int>(record,0x14));
            if(item)entries.push_back({slot,Read<int>(item,0x24),Read<uint8_t>(record,0x20)});
        }
        return UniqueSpellSlot(entries,ordinal);
    }
    bool Select(Target t,int slot) override {
        if(t==Target::Off || !Record(t,slot))return false;
        auto saved=Read<uintptr_t>(inv,0x25990);if(!saved)return false;
        // Exact index, including empty gaps and duplicate memorized spell entries.
        // Native cycling coalesces equal spells, so it cannot implement slot selection.
        Write<uint8_t>(inv,t==Target::Items?0x259ee:0x259ef,uint8_t(slot));
        // The index alone does not change the active spell. Native refresh sets
        // inventory+0x259ea (record handle) and refreshes the loaded spell cache.
        if(t==Target::Spells) {
            reinterpret_cast<void(*)(uintptr_t)>(targets.refreshSpell)(inv);
            // ChrAsm also owns an active spell index at +0x508. Inventory-only
            // changes update the charge counter but leave the old spell active.
            int equippedSlot=slot;
            // Vanilla leaves duplicate copies of a memorized spell without a
            // second ChrAsm row. Keep the exact inventory entry but use its alias.
            if(!Read<uintptr_t>(equip,0x430+size_t(slot)*0x10)) {
                auto cache=Read<uintptr_t>(inv,0x20);
                auto item=cache?Read<uintptr_t>(cache,0x38):0;
                if(item)for(int i=0;i<14;++i)if(Read<uintptr_t>(equip,0x430+size_t(i)*0x10) && Read<int>(equip,0x428+size_t(i)*0x10)==Read<int>(item,0x24)){equippedSlot=i;break;}
            }
            ApplySelection(frame.pose,equippedSlot);
        }
        Write<uint8_t>(saved,t==Target::Items?0xf000:0xf001,uint8_t(slot));
        return true;
    }
    std::optional<Spell> ReadSpell(int slot) override {
        auto record=Record(Target::Spells,slot);if(!record)return {};
        auto cache=Read<uintptr_t>(inv,0x20);if(!cache)return {};
        reinterpret_cast<void(*)(uintptr_t,int)>(targets.itemCache)(cache,Read<int>(record,0x14));
        auto item=Read<uintptr_t>(cache,0x38);if(!item)return {};
        auto manager=Read<uintptr_t>(targets.root),params=Read<uintptr_t>(manager,0x18);if(!params)return {};
        auto row=reinterpret_cast<uintptr_t(*)(uintptr_t,int)>(targets.spellRow)(params,Read<int>(item,0x24));if(!row)return {};
        Spell s;s.id=Read<int>(record,0x14);s.uses=Read<uint8_t>(record,0x20);
        auto category=Read<int>(row);if(category>=0 && category<5)s.school=uint8_t(1u<<category);
        constexpr size_t anims[]={0x1c,0x20,0x30,0x34,0x44,0x48,0x58,0x5c};
        for(size_t i=0;i<s.animations.size();++i)s.animations[i]=Read<int>(row,anims[i]);
        return s;
    }
    void ApplySelection(const Pose& pose,int spellSlot) {
        struct Selection {int style,left,right,ammoLeft,ammoRight,spellSlot;};
        Selection selection{pose.style,pose.slot[0],pose.slot[1],Read<int>(equip,0x200),Read<int>(equip,0x248),spellSlot};
        reinterpret_cast<void(*)(uintptr_t,const Selection*)>(targets.equip)(equip,&selection);
    }
    bool ChangeGear(GearAction action,bool first=true,int slot=-1,int style=-1) override {
        if(action==GearAction::None) {
            ClearDestination();
            if(gearHold && gearHoldOwner==player)
                Write(raw,0x130,Read<uint32_t>(raw,0x130)|((1u<<8)&~Read<uint32_t>(raw,0x12c)));
            gearHold=false;gearHoldOwner=0;return true;
        }
        const auto pressed=Read<uint32_t>(raw,0x128),held=Read<uint32_t>(raw,0x12c);
        if((pressed|held)&(GearMask|15))return false;
        uint32_t bit=1u<<8;
        if(action==GearAction::CycleLeft)bit=1u<<11;
        if(action==GearAction::CycleRight)bit=1u<<10;
        if(!first && action==GearAction::StanceHold && (!gearHold || gearHoldOwner!=player))return false;
        // Keep a complete release between gear edges. A short stance tap needs
        // that release to distinguish it from the native long-press command.
        const bool edge=first || action!=GearAction::StanceHold;
        if(edge && (Read<uint32_t>(raw,0x130)&bit))return false;
        if(action==GearAction::CycleLeft || action==GearAction::CycleRight) {
            if(slot<0 || slot>2)return false;
            if(first)ArmDestination(player,inv,equip,action==GearAction::CycleLeft?0:1,slot,style);
        }
        if(edge)Write(raw,0x128,pressed|bit);
        Write(raw,0x12c,held|bit);
        if(action==GearAction::StanceHold){gearHold=true;gearHoldOwner=player;}
        else {pulseOwner=player;releaseNext|=bit;}
        if(first)Log(action==GearAction::CycleLeft?"Native left weapon cycle requested.":action==GearAction::CycleRight?"Native right weapon cycle requested.":action==GearAction::StanceTap?"Native stance tap requested.":"Native stance hold requested.");
        return true;
    }
    bool Cast(int hand,uint32_t command=0) override {
        if(hand<0 || hand>1)return false;
        const int slot=Read<int>(equip,hand==0?0x14:0x18);
        uint32_t bit=0;
        if(command) {
            if(CommandHand(command)!=hand || !MagicCommand(player,equip,pad,hand,(command&3)?1:2,false))return false;
            bit=command;
        } else {
            if(Read<int>(equip,0x10)!=1)return false;
            for(int press=1;press<=2 && !bit;++press)
                if(MagicCommand(player,equip,pad,hand,press))bit=1u<<((press==1?0:2)+(hand==0?1:0));
        }
        if(!bit)return false;
        const auto pressed=Read<uint32_t>(raw,0x128),held=Read<uint32_t>(raw,0x12c);
        if((pressed|held)&0xf)return false; // do not replace the player's attack
        Write(raw,0x128,pressed|bit);Write(raw,0x12c,held|bit);
        castHoldOwner=player;castHold=bit;
        char note[128];sprintf_s(note,"Spell command emitted: hand=%s weaponSlot=%d spellSlot=%d; renewing until startup.",hand==0?"left":"right",slot+1,frame.spellIndex+1);Log(note);
        return true;
    }
    void UseItem() override {
        Write(raw,0x128,Read<uint32_t>(raw,0x128)|(1u<<7));Write(raw,0x12c,Read<uint32_t>(raw,0x12c)|(1u<<7));itemHoldOwner=player;itemHold=itemStarted=true;
        char note[96];sprintf_s(note,"Item command emitted: itemSlot=%d.",int(Read<int8_t>(inv,0x259ee))+1);Log(note);
    }
    void Report(const char* msg) override {Log(msg);}
};
void PublishHudPreview(Native& game,const std::optional<Request>& request) {
    PendingHud value;
    if(request && game.frame.queueAvailable && game.frame.foreground && game.frame.alive) {
        const int slot=game.ResolveSlot(request->target,request->slot);
        const auto record=slot>=0?game.Record(request->target,slot):0;
        if(record)value={game.player,game.inv,game.equip,request->target,slot,Read<int>(record,0x14)};
    }
    SetHudPreview(value);
}
uint32_t RedirectStandardUse(Native& game,std::optional<Request>& request,NativePresses& presses) {
    if(request && game.ResolveSlot(request->target,request->slot)<0)request.reset();
    const auto choice=request?request:engine.BufferedAction();
    if(!choice || !config.enabled || !game.frame.queueAvailable || !game.frame.foreground || !game.frame.alive || game.frame.manualOverride)return 0;
    if(game.frame.manualSelection[choice->target==Target::Items?0:1])return 0;
    if(game.ResolveSlot(choice->target,choice->slot)<0)return 0;
    const auto pressed=Read<uint32_t>(game.raw,0x128);uint32_t command=0;
    if(choice->target==Target::Items)command=pressed&(1u<<7);
    else if(choice->target==Target::Spells)for(int i=0;i<4 && !command;++i) {
        const auto bit=1u<<i;
        if((pressed&bit) && MagicCommand(game.player,game.equip,game.pad,i%2==0?1:0,i<2?1:2,false))command=bit;
    }
    if(!command)return 0;
    const auto press=presses.Capture(command);if(!press)return 0;
    request=*choice;request->use=true;request->restoreSelection=false;
    request->binding=-1;request->press=press;request->command=command;request->manualUse=true;
    Log("Standard use redirected to the displayed buffered choice.");return command;
}
void SuppressCapturedUse(uintptr_t raw,uint32_t mask) {
    if(!mask)return;
    for(size_t offset:{0x128,0x12c,0x130})Write(raw,offset,Read<uint32_t>(raw,offset)&~mask);
}
bool UserHolding(const Request& request) {return request.command?nativePresses.Held(request):input.Held(request.binding,request.press);}
bool ReadKeyboard(std::array<uint8_t,256>& state) {
    state={};
    if(!targets.keyboardRoot || !targets.keyboardVtable)return false;
    const auto manager=Read<uintptr_t>(targets.keyboardRoot);if(!manager)return false;
    const auto first=Read<uintptr_t>(manager,0x60),end=Read<uintptr_t>(manager,0x68);
    if(!first || end<first || (end-first)%sizeof(uintptr_t))return false;
    bool found=false;
    for(auto at=first;at<end;at+=sizeof(uintptr_t)) {
        const auto device=Read<uintptr_t>(at);
        if(!device || Read<uintptr_t>(device)!=targets.keyboardVtable || !Read<uintptr_t>(device,0xe8))continue;
        for(size_t i=0;i<state.size();++i)state[i]|=Read<uint8_t>(device,0xf0+i)&0x80;
        found=true;
    }
    return found;
}
void Tick(uintptr_t pad,uintptr_t raw) {
    // Mapping can also run for another command view inside the local update.
    const auto localRaw=Read<uintptr_t>(pad,0x20);if(localRaw && localRaw!=raw)return;
    Native game;
    if(!game.Capture(pad,raw)){AbortNativeTransaction();return;}
    if(releaseNext && pulseOwner==game.player)Write(raw,0x130,Read<uint32_t>(raw,0x130)|(releaseNext&~Read<uint32_t>(raw,0x12c)));
    releaseNext=0;pulseOwner=0;
    const auto now=GetTickCount64();
    const bool inputEnabled=config.enabled && game.frame.queueAvailable && game.frame.foreground && game.frame.alive;
    auto suppressed=nativePresses.Sample(Read<uint32_t>(raw,0x128),Read<uint32_t>(raw,0x12c),inputEnabled);
    std::array<uint8_t,256> keyboard{};ReadKeyboard(keyboard);
    auto request=input.Poll(config,game.frame.queueAvailable,now,keyboard);
    suppressed|=RedirectStandardUse(game,request,nativePresses);
    SuppressCapturedUse(raw,suppressed);
    const auto& current=engine.ActiveUse();
    game.frame.quickUseHeld=current && UserHolding(*current);
    const auto before=engine.State();
    engine.Update(game.frame,request,now,config.options,game);
    PublishHudPreview(game,engine.BufferedAction());
    if(before==Phase::AwaitStart && engine.State()==Phase::Casting)Log("Spell startup observed in native animation/input locks.");
    if(before==Phase::AwaitItem && engine.State()==Phase::UsingItem)Log(game.frame.idle?"Item transaction kept active by its held hotkey.":"Item startup observed in native input locks.");
    const auto& active=engine.ActiveUse();
    const bool userHeld=active && UserHolding(*active);
    MaintainCastHold(game.frame,raw,game.equip,pad,engine.State(),before==Phase::AwaitStart,userHeld);
    MaintainItemHold(game.frame,raw,engine.State(),game.itemStarted,userHeld);
}
bool IsLocalPad(uintptr_t p) noexcept {
    __try {const auto player=Local();return player && p && Read<uintptr_t>(p,0x10)==player;} __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool LostLocalPad(uintptr_t p) noexcept {
    __try {return !Local() || (localPad && p==localPad);} __except(EXCEPTION_EXECUTE_HANDLER){return true;}
}
void AbortNativeTransaction() {
    const bool pending=engine.State()!=Phase::Idle || castHold || itemHold || gearHold || releaseNext;
    input=Input{};localPad=0;
    nativePresses=NativePresses{};
    SetHudPreview({});
    castHold=0;castHoldOwner=0;itemHold=false;itemHoldOwner=0;releaseNext=0;gearHold=false;gearHoldOwner=0;
    ClearDestination();engine=Engine{};
    if(pending)Log("Input transaction aborted: a native structure became unavailable.");
}
void TickProtected(uintptr_t pad,uintptr_t raw) noexcept {
    __try {Tick(pad,raw);} __except(EXCEPTION_EXECUTE_HANDLER) {AbortNativeTransaction();}
}
}
bool HudItemHook(uintptr_t context,void* output) {
    const auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const bool result=originalHudItem(context,output);
    return ProjectHudItemProtected(context,output,caller) || result;
}
void HudSpellHook(uintptr_t hud,uintptr_t player) {
    bool called=false;
    if(!DrawHudSpellProtected(hud,player,called) && !called)originalHudSpell(hud,player);
}
void PadHook(void* pad,void* dt) {
    const auto previous=activePad;
    const auto current=reinterpret_cast<uintptr_t>(pad);
    activePad=IsLocalPad(current)?current:0;
    if(activePad)localPad=activePad;
    else if(LostLocalPad(current))AbortNativeTransaction();
    originalPad(pad,dt);
    if(activePad && !IsLocalPad(activePad))AbortNativeTransaction();
    activePad=previous;
}
void GearCommitHook(void* context,int hand,int slot,bool force) {
    GearDestination accepted;
    const int selected=AnimationDestinationProtected(reinterpret_cast<uintptr_t>(context),hand,slot,&accepted);
    originalGearCommit(context,hand,selected,force);
    if(accepted.owner && accepted.restoreStyle>=0)RestoreCommittedGripProtected(accepted);
}
void MapHook(void* raw,void* device,void* bindings) {
    originalMap(raw,device,bindings);
    if(activePad)TickProtected(activePad,reinterpret_cast<uintptr_t>(raw));
}
}

#ifdef HK_NATIVE_TESTS
#include <stdexcept>
namespace hk {
namespace {
struct NativeFixture {
    std::vector<std::byte> manager{0x2300},players{0x40},player{0x4a0},public0{0x30},public1{0x30},bag{0x30},inv{0x25a00},saved{0xf010},asmCtrl{0x60},equip{0x640},pad{0x190},raw{0x150},status{0x800},behavior{0x100},cache{0x90},item{0x100},row{0x100},params{0x600},record{0x28},type{0x90},category{0x100},motionLight{0x40},motionHeavy{0x40},animCtrl{0x80},animA{0x100},animB{0x60},activeAnim{0x60},tae{0x40},otherTae{0x40},itemOther{0x100},recordOther{0x28},recordCopy{0x28},itemTable{0x20};
    uintptr_t root{};std::array<uintptr_t,24> vt{};std::array<uintptr_t,14> items{},spells{};
    std::array<int,6> selection{};int lightAction=1,heavyAction=3,cacheId=-1,rowId=-1,refreshes{},commits{},committedHand=-1,committedSlot=-1;bool committedForce{},blockedMenu{},controlAllowed=true,applyCommit{},cancelDuringCommit{},dieDuringCommit{};
    int gripApplies{},appliedGripHand=-1,leftGripStyle=6;
    int hudSpellCalls{},hudViewedSlot=-1,hudQuantity=-1,hudQuantityCalls{};
};
NativeFixture* fixture{};
uintptr_t Ptr(std::vector<std::byte>& v){return uintptr_t(v.data());}
bool CanUseStub(uintptr_t){return !fixture->blockedMenu && fixture->controlAllowed && Read<int>(Ptr(fixture->status),0x55c)==0 && !(Read<uint64_t>(Ptr(fixture->status),0x4c0)&(1ull<<49));}
bool MenuBlockedStub(uintptr_t){return fixture->blockedMenu;}
bool PlayerControlStub(uintptr_t player){return player==Ptr(fixture->player) && fixture->controlAllowed;}
uintptr_t ListStub(uintptr_t,int category){return uintptr_t((category==4?fixture->items:fixture->spells).data());}
uintptr_t ParamStub(uintptr_t table,int id){if(table!=Ptr(fixture->itemTable))throw std::runtime_error("wrong ItemParam table");return id==4242 || id==4244?Ptr(fixture->item):id==4243?Ptr(fixture->itemOther):0;}
void CacheStub(uintptr_t cache,int id){fixture->cacheId=id;Write(cache,0x38,Ptr(fixture->item));}
uintptr_t SpellStub(uintptr_t,int id){fixture->rowId=id;return Ptr(fixture->row);}
int AttackStub(uintptr_t,int,int press){return press==1?fixture->lightAction:fixture->heavyAction;}
int GripStub(uintptr_t,int hand){return hand==0?6:2;}
uintptr_t MotionStub(uintptr_t category,uint8_t action,uint8_t){if(category!=Ptr(fixture->category))throw std::runtime_error("incorrect action category pointer");return action==1?Ptr(fixture->motionLight):action==3?Ptr(fixture->motionHeavy):0;}
void EquipStub(uintptr_t equip,const int* selection){std::copy_n(selection,6,fixture->selection.begin());for(int i=0;i<3;++i)Write<int>(equip,0x10+i*4,selection[i]);Write<int>(equip,0x508,selection[5]);}
void CommitStub(void* context,int hand,int slot,bool force){
    ++fixture->commits;fixture->committedHand=hand;fixture->committedSlot=slot;fixture->committedForce=force;
    if(fixture->applyCommit && Read<uintptr_t>(reinterpret_cast<uintptr_t>(context),0x20)==Ptr(fixture->player)) {
        Write<int>(Ptr(fixture->equip),0x14+hand*4,slot);
        if(fixture->cancelDuringCommit)ClearDestination();
        if(fixture->dieDuringCommit)Write<int>(Ptr(fixture->player),0x168,0);
    }
}
void ApplyGripStub(uintptr_t player,int hand){
    if(player!=Ptr(fixture->player) || Read<int>(Ptr(fixture->equip),0x14+fixture->committedHand*4)!=fixture->committedSlot)throw std::runtime_error("grip applied before native weapon commit");
    ++fixture->gripApplies;fixture->appliedGripHand=hand;Write<int>(Ptr(fixture->equip),0x10,hand==1?3:fixture->leftGripStyle);
}
void RefreshStub(uintptr_t inv){++fixture->refreshes;auto slot=Read<uint8_t>(inv,0x259ef);auto rec=fixture->spells.at(slot);Write<uint16_t>(inv,0x259ea,Read<uint16_t>(rec,0x1c));}
void HudSpellStub(uintptr_t hud,uintptr_t player) {
    ++fixture->hudSpellCalls;
    if(player==0x9999){fixture->hudViewedSlot=-1;return;}
    uintptr_t equip=Ptr(fixture->equip);
    if(player!=Ptr(fixture->player)) {
        const auto magic=Read<uintptr_t>(player,0x498);
        const auto assembly=Virtual<uintptr_t>(Read<uintptr_t>(magic),0x118);
        equip=Virtual<uintptr_t>(assembly,0x68);
        if(equip==Ptr(fixture->equip))throw std::runtime_error("HUD preview must use a private equipment view");
    }
    fixture->hudViewedSlot=Read<int>(equip,0x508);
    Write<int>(hud,0x148,6);Write<int>(hud,0x14c,777);
}
void HudQuantityStub(uintptr_t,int icon,int uses) {
    if(icon!=777)throw std::runtime_error("wrong HUD spell icon");
    ++fixture->hudQuantityCalls;fixture->hudQuantity=uses;
}
void Require(bool value,const char* label){if(!value)throw std::runtime_error(label);}
void TestKeyboardRead() {
    const auto previous=targets;
    std::vector<std::byte> manager(0x80),list(0x20),a(0x200),b(0x200),other(0x200);
    uintptr_t root=Ptr(manager);targets.keyboardRoot=uintptr_t(&root);targets.keyboardVtable=0x12345678;
    Write(Ptr(manager),0x60,Ptr(list));Write(Ptr(manager),0x68,Ptr(list)+0x20);
    Write(Ptr(list),0,Ptr(other));Write(Ptr(list),8,Ptr(a));Write(Ptr(list),16,Ptr(b));Write<uintptr_t>(Ptr(list),24,0);
    Write<uintptr_t>(Ptr(other),0,0x87654321);Write<uintptr_t>(Ptr(other),0xe8,1);Write<uint8_t>(Ptr(other),0xf2,0x80);
    for(auto device:{Ptr(a),Ptr(b)}){Write(device,0,targets.keyboardVtable);Write<uintptr_t>(device,0xe8,1);}
    Write<uint8_t>(Ptr(a),0xf0+0x4f,0x81);Write<uint8_t>(Ptr(b),0xf0+0xcf,0x80);
    const auto originalA=a,originalB=b,originalOther=other;
    std::array<uint8_t,256> state{};
    Require(ReadKeyboard(state) && state[0x4f]==0x80 && state[0xcf]==0x80 && state[2]==0,"keyboard cache merges live keyboards only, preserving keypad/navigation scan identity");
    Require(a==originalA && b==originalB && other==originalOther,"physical keyboard cache is read without modifying input devices");
    Write<uintptr_t>(Ptr(b),0xe8,0);Require(ReadKeyboard(state) && state[0x4f]==0x80 && state[0xcf]==0,"a disconnected keyboard cannot retain a held key");
    Write<uintptr_t>(Ptr(a),0xe8,0);Require(!ReadKeyboard(state) && std::all_of(state.begin(),state.end(),[](uint8_t key){return !key;}),"no live keyboard clears all held data");
    root=0;state.fill(0xff);Require(!ReadKeyboard(state) && state[0x4f]==0,"missing input manager does not reuse a previous snapshot");root=Ptr(manager);
    for(auto end:{Ptr(list)-8,Ptr(list)+1,Ptr(list)}) {
        Write(Ptr(manager),0x68,end);Require(!ReadKeyboard(state),"invalid or empty keyboard registry is ignored");
    }
    targets=previous;
}
void TestAuditRegressions(NativeFixture& f,Native& g) {
    const auto oldFrame=g.frame;const auto inventory=f.inv,saved=f.saved,equipment=f.equip,player=f.player,pad=f.pad,players=f.players;
    const auto oldPad=originalPad;
    auto clearRaw=[&]{for(size_t off:{0x128,0x12c,0x130})Write<uint32_t>(Ptr(f.raw),off,0);};
    auto restoreMemory=[&] {
        std::memcpy(f.inv.data(),inventory.data(),inventory.size());std::memcpy(f.saved.data(),saved.data(),saved.size());
        std::memcpy(f.equip.data(),equipment.data(),equipment.size());std::memcpy(f.player.data(),player.data(),player.size());
        std::memcpy(f.pad.data(),pad.data(),pad.size());std::memcpy(f.players.data(),players.data(),players.size());
        Write(Ptr(f.bag),0x10,Ptr(f.inv));g.frame=oldFrame;
        g.frame.foreground=g.frame.queueAvailable=g.frame.alive=true;g.frame.manualOverride=false;g.frame.manualSelection={};
    };
    auto queue=[&] {
        AbortNativeTransaction();restoreMemory();clearRaw();g.frame.available=g.frame.idle=false;g.frame.itemIndex=0;
        Write<uint8_t>(Ptr(f.inv),0x259ee,0);f.items[1]=Ptr(f.recordOther);
        engine.Update(g.frame,Request{Target::Items,1,true,true},100,config.options,g);PublishHudPreview(g,engine.BufferedAction());
        Require(engine.BufferedAction().has_value(),"audit fixture has a real pending action");
    };
    // Empty incoming choices neither swallow E nor replace a valid preview.
    queue();engine=Engine{};f.items[0]=0;
    for(auto target:{Target::Items,Target::Spells}) {
        clearRaw();NativePresses keys;keys.Sample(0x80,0x80,true);
        Write<uint32_t>(Ptr(f.raw),0x128,0x80);Write<uint32_t>(Ptr(f.raw),0x12c,0x80);
        std::optional<Request> empty=Request{target,target==Target::Items?0:99,false,true};
        Require(RedirectStandardUse(g,empty,keys)==0 && !empty && Read<uint32_t>(Ptr(f.raw),0x128)==0x80,"empty or out-of-range choices leave standard use native");
    }
    queue();f.items[0]=0;
    engine.Update(g.frame,Request{Target::Items,0,false,true},116,config.options,g);
    Require(engine.BufferedAction() && engine.BufferedAction()->slot==1,"empty input does not replace a valid pending action");
    NativePresses keys;keys.Sample(0x80,0x80,true);Write<uint32_t>(Ptr(f.raw),0x128,0x80);
    std::optional<Request> empty=Request{Target::Items,0,false,true};
    Require(RedirectStandardUse(g,empty,keys)==0x80 && empty && empty->slot==1 && empty->manualUse,"E still confirms the valid preview when an invalid hotkey arrives in the same update");
    f.items[1]=0;keys=NativePresses{};keys.Sample(0x80,0x80,true);empty.reset();
    Require(RedirectStandardUse(g,empty,keys)==0 && !empty,"a pending slot removed since its preview cannot consume E");
    // All normal capture failures invalidate the transaction without writing
    // through missing structures. Reusing the same addresses cannot revive it.
    for(int reason=0;reason<7;++reason) {
        queue();localPad=Ptr(f.pad);
        ArmDestination(g.player,g.inv,g.equip,1,2,3);
        castHold=1;castHoldOwner=itemHoldOwner=gearHoldOwner=pulseOwner=g.player;
        itemHold=gearHold=true;releaseNext=0x400;
        nativePresses.Sample(0x80,0x80,true);const auto press=nativePresses.Capture(0x80);
        Config cfg;cfg.bindings={Binding{{Key{2,true}},Target::Items,1,true,true}};
        std::array<uint8_t,1> down{};input.Sample(cfg,down,true,100);down[0]=1;auto key=input.Sample(cfg,down,true,116);
        Require(key && input.Held(key->binding,key->press),"held hotkey fixture");
        if(reason==0)Write<uintptr_t>(Ptr(f.bag),0x10,0);
        if(reason==1)Write<uintptr_t>(Ptr(f.player),0x378,0);
        if(reason==2)Write<uintptr_t>(Ptr(f.player),0xb8,0);
        if(reason==3)Write<int>(Ptr(f.equip),0x10,7);
        if(reason==4)Write<uintptr_t>(Ptr(f.players),0x10,0);
        if(reason==5)Write<uintptr_t>(Ptr(f.pad),0x10,0);
        if(reason==6)Write<uintptr_t>(Ptr(f.pad),0x20,0);
        Tick(Ptr(f.pad),Ptr(f.raw));
        Require(engine.State()==Phase::Idle && !engine.BufferedAction() && !engine.ActiveUse() && !pendingHud.player && !destination.owner,"failed capture clears action, HUD and native destination");
        Require(!castHold && !itemHold && !gearHold && !releaseNext && !localPad && !input.Held(key->binding,key->press) && !nativePresses.Held(Request{Target::Items,1,true,false,-1,press,0x80}),"failed capture clears every held source and synthetic input owner");
        restoreMemory();g.frame.available=g.frame.idle=true;engine.Update(g.frame,{},132,config.options,g);
        Require(engine.State()==Phase::Idle && Read<uint32_t>(Ptr(f.raw),0x128)==0,"same-address recovery never replays the old action");
    }
    originalPad=+[](void*,void*){};
    queue();localPad=Ptr(f.pad);
    Tick(Ptr(f.pad),Ptr(f.otherTae));Require(engine.BufferedAction().has_value(),"unrelated mapping calls do not cancel local input");
    std::vector<std::byte> remotePad(0x190);Write<uintptr_t>(Ptr(remotePad),0x10,0x9999);
    PadHook(remotePad.data(),nullptr);Require(engine.BufferedAction().has_value() && localPad==Ptr(f.pad),"remote pad updates never clear the local buffer");
    for(int reason=0;reason<3;++reason) {
        queue();localPad=Ptr(f.pad);originalPad=+[](void*,void*){};
        if(reason==0)Write<uintptr_t>(Ptr(f.players),0x10,0);
        if(reason==1)Write<uintptr_t>(Ptr(f.pad),0x10,0);
        if(reason==2)originalPad=+[](void*,void*){Write<uintptr_t>(Ptr(fixture->players),0x10,0);};
        PadHook(f.pad.data(),nullptr);
        Require(engine.State()==Phase::Idle && !engine.BufferedAction() && !pendingHud.player,"loss of the local pad before or during its update clears the transaction");
    }
    AbortNativeTransaction();restoreMemory();clearRaw();originalPad=oldPad;
    // Preserve exact physical gestures, including two-hand casts and strong
    // magic when a light magic gesture also exists. Never fall back to attacks.
    Write<uint8_t>(Ptr(f.motionLight),4,12);Write<uint8_t>(Ptr(f.motionHeavy),4,12);
    for(int style:{1,2,3,5,6})for(uint32_t command:{1u,2u,4u,8u}) {
        clearRaw();Write<int>(Ptr(f.equip),0x10,style);
        Require(g.Cast(CommandHand(command),command) && Read<uint32_t>(Ptr(f.raw),0x128)==command,"manual incantation preserves its hand and light/strong gesture");
        clearRaw();MaintainCastHold(g.frame,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::AwaitStart,true,true);
        Require(Read<uint32_t>(Ptr(f.raw),0x128)==command,"two-hand manual startup renews the same gesture only");
        clearRaw();MaintainCastHold(g.frame,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::Casting,true,true);
        Require(Read<uint32_t>(Ptr(f.raw),0x128)==0 && Read<uint32_t>(Ptr(f.raw),0x12c)==command,"manual channel keeps only the exact held gesture");
        clearRaw();MaintainCastHold(g.frame,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::Casting,true,false);
        Require(Read<uint32_t>(Ptr(f.raw),0x130)==command && !castHold,"manual command release remains exact");
    }
    clearRaw();Write<int>(Ptr(f.equip),0x10,1);Write<uint8_t>(Ptr(f.motionHeavy),4,2);
    Require(!g.Cast(1,4) && !g.Cast(1,2) && Read<uint32_t>(Ptr(f.raw),0x128)==0,"changed nonmagical gesture or mismatched hand is refused without a fallback");
    Write<uint8_t>(Ptr(f.motionHeavy),4,12);
    // Both representations of each native two-hand family use the same side.
    for(int style:{2,3,5,6})for(int side:{0,1}) {
        f.applyCommit=true;clearRaw();ClearDestination();
        Write<int>(Ptr(f.equip),0x10,1);Write<int>(Ptr(f.equip),0x14,2);Write<int>(Ptr(f.equip),0x18,2);
        const auto applied=f.gripApplies;ArmDestination(g.player,g.inv,g.equip,side,0,style);
        GearCommitHook(f.tae.data(),side,1,false);
        Require(f.gripApplies==applied+1 && f.appliedGripHand==(StyleGroup(style)==3?1:0) && Read<int>(Ptr(f.equip),0x10)==StyleGroup(style),"combined return groups styles 2/3 right and 5/6 left consistently");
    }
    f.applyCommit=false;AbortNativeTransaction();restoreMemory();clearRaw();g.frame=oldFrame;
}
}
void TestNative() {
    TestKeyboardRead();
    NativeFixture f;fixture=&f;auto old=targets;auto oldCommit=originalGearCommit;originalGearCommit=&CommitStub;
    f.root=Ptr(f.manager);targets.root=uintptr_t(&f.root);
    targets.canUse=reinterpret_cast<void*>(&CanUseStub);targets.itemCache=reinterpret_cast<void*>(&CacheStub);targets.spellRow=reinterpret_cast<void*>(&SpellStub);targets.selectAttack=reinterpret_cast<void*>(&AttackStub);targets.equip=reinterpret_cast<void*>(&EquipStub);
    targets.setGrip=reinterpret_cast<void*>(&ApplyGripStub);targets.refreshSpell=reinterpret_cast<void*>(&RefreshStub);targets.paramRow=reinterpret_cast<void*>(&ParamStub);
    targets.menuBlocked=reinterpret_cast<void*>(&MenuBlockedStub);targets.playerControl=reinterpret_cast<void*>(&PlayerControlStub);
    Write(f.root,0x22e0,Ptr(f.cache));
    targets.grip=reinterpret_cast<void*>(&GripStub);targets.attackMotion=reinterpret_cast<void*>(&MotionStub);
    Write(f.root,0x50,Ptr(f.players));Write(Ptr(f.players),0x10,Ptr(f.player));
    Write(f.root,0xa8,Ptr(f.public0));Write(Ptr(f.public0),0x10,Ptr(f.public1));Write(Ptr(f.public1),0x10,Ptr(f.bag));Write(Ptr(f.bag),0x10,Ptr(f.inv));
    Write(f.root,0x18,Ptr(f.params));
    Write(Ptr(f.player),0x378,Ptr(f.asmCtrl));Write(Ptr(f.asmCtrl),0x28,Ptr(f.equip));
    Write(Ptr(f.player),0xb8,Ptr(f.status));Write(Ptr(f.player),0xc0,Ptr(f.behavior));Write<int>(Ptr(f.player),0x168,100);
    Write(Ptr(f.player),0xf8,Ptr(f.animCtrl));Write(Ptr(f.animCtrl),0x38,Ptr(f.animA));Write(Ptr(f.animA),0x78,Ptr(f.animB));Write(Ptr(f.animB),0x20,Ptr(f.activeAnim));Write<int>(Ptr(f.activeAnim),0x10,201);
    Write<int>(Ptr(f.behavior),0,999999);Write<int>(Ptr(f.behavior),0x1c,888888);
    Write(Ptr(f.pad),0x10,Ptr(f.player));Write(Ptr(f.pad),0x20,Ptr(f.raw));Write(Ptr(f.pad),0xa0,Ptr(f.cache));Write(Ptr(f.pad),0x98,Ptr(f.cache));
    Write<int>(Ptr(f.equip),0x10,3);Write<int>(Ptr(f.equip),0x14,0);Write<int>(Ptr(f.equip),0x18,0);
    for(int i=0;i<6;++i){Write<int>(Ptr(f.equip),0x50+i*0x48,10+i);Write(Ptr(f.equip),0x60+i*0x48,Ptr(f.category));}
    Write<uint8_t>(Ptr(f.motionLight),4,12);Write<uint8_t>(Ptr(f.motionHeavy),4,2);
    Write(Ptr(f.equip),0x68+4*0x48,Ptr(f.type));Write<uint8_t>(Ptr(f.type),2,1);
    Write<int>(Ptr(f.equip),0x200,111);Write<int>(Ptr(f.equip),0x248,222);Write<int>(Ptr(f.equip),0x508,333);
    Write(Ptr(f.inv),0,uintptr_t(f.vt.data()));f.vt[0x48/8]=uintptr_t(&ListStub);
    Write(Ptr(f.inv),0x25990,Ptr(f.saved));Write<uint8_t>(Ptr(f.inv),0x259ec,14);Write(Ptr(f.inv),0x20,Ptr(f.cache));
    f.items[9]=Ptr(f.record);f.spells[13]=Ptr(f.record);Write<int>(Ptr(f.record),0x14,4242);Write<uint8_t>(Ptr(f.record),0x20,7);Write<uint16_t>(Ptr(f.record),0x1c,378);
    Write(Ptr(f.cache),0,Ptr(f.itemTable));
    Write<int>(Ptr(f.item),0x18,-1);Write<int>(Ptr(f.item),0x24,101);Write<int>(Ptr(f.row),0,2);
    Write<int>(Ptr(f.equip),0x428+13*0x10,101);Write(Ptr(f.equip),0x430+13*0x10,Ptr(f.row));
    const size_t animations[]={0x1c,0x20,0x30,0x34,0x44,0x48,0x58,0x5c};for(int i=0;i<8;++i)Write<int>(Ptr(f.row),animations[i],200+i);
    Native g;Require(g.Capture(Ptr(f.pad),Ptr(f.raw)),"native player/inventory chain");
    Require(g.frame.alive && g.frame.pose.style==3,"native HP/pose");
    Write<uint8_t>(Ptr(f.inv),0x259ee,6);Write<uint8_t>(Ptr(f.inv),0x259ef,4);Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && g.frame.itemIndex==6 && g.frame.spellIndex==4,"capture physical item and spell selection before quick use");Write<uint8_t>(Ptr(f.inv),0x259ee,0);Write<uint8_t>(Ptr(f.inv),0x259ef,0);Require(g.Capture(Ptr(f.pad),Ptr(f.raw)),"restore selected slots fixture");
    Require(g.frame.available && g.frame.queueAvailable,"gameplay is available for execution and buffering");
    Write<uint32_t>(Ptr(f.raw),0x128,1u<<13);
    Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && g.frame.manualSelection[0] && !g.frame.manualSelection[1] && !g.frame.manualOverride,"native item-cycle press is observed before its index changes");
    Write<uint32_t>(Ptr(f.raw),0x128,1u<<12);
    Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && !g.frame.manualSelection[0] && g.frame.manualSelection[1],"native spell-cycle press identifies its own selection type");
    Write<uint32_t>(Ptr(f.raw),0x128,0);
    Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && !g.frame.manualSelection[0] && !g.frame.manualSelection[1],"selection-cycle edges do not persist");
    Write<int>(Ptr(f.status),0x598,1);
    Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && g.frame.available && g.frame.queueAvailable && g.frame.idle && !g.frame.itemReady,"item counter rejects a command despite general recovery");
    Write<int>(Ptr(f.status),0x598,0);Write<uint64_t>(Ptr(f.status),0x4c8,1ull<<12);
    Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && g.frame.available && g.frame.idle && !g.frame.itemReady,"native item-disable flag is independent of animation recovery");
    Write<uint64_t>(Ptr(f.status),0x4c8,1ull<<11);
    Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && g.frame.itemReady,"unrelated status flag does not block item commands");
    Write<uint64_t>(Ptr(f.status),0x4c8,0);
    Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && g.frame.itemReady,"item permission returns without writing game guards");
    // Recorded spell transition: +0x55c becomes 1 mid-cast while UI stays in game.
    Write<int>(Ptr(f.status),0x55c,1);Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && !g.frame.available && g.frame.queueAvailable,"native spell lock blocks execution but permits queued hotkeys");
    f.blockedMenu=true;Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && !g.frame.queueAvailable,"menus still block the queue during a spell lock");f.blockedMenu=false;
    f.controlAllowed=false;Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && !g.frame.queueAvailable,"loss of player control still blocks the queue");f.controlAllowed=true;
    Write<uint64_t>(Ptr(f.status),0x4c0,1ull<<49);Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && !g.frame.queueAvailable,"global native input disable still blocks the queue");Write<uint64_t>(Ptr(f.status),0x4c0,0);Write<int>(Ptr(f.status),0x55c,0);Require(g.Capture(Ptr(f.pad),Ptr(f.raw)),"restore gameplay guards fixture");
    Require(g.frame.animation==201 && g.frame.animationAlt==0,"observe active animation instead of remembered attack IDs");
    for(size_t off=0x4d0;off<=0x4dc;off+=4){Write<int>(Ptr(f.status),off,1);Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && !g.frame.idle,"native input lock covers casting transitions");Write<int>(Ptr(f.status),off,0);}
    Write<uintptr_t>(Ptr(f.animB),0x20,0);Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && g.frame.animation==0,"inactive animation slot is valid");Write(Ptr(f.animB),0x20,Ptr(f.activeAnim));Require(g.Capture(Ptr(f.pad),Ptr(f.raw)),"restore active animation fixture");
    Require(g.frame.tools.size()==1 && g.frame.tools[0].hand==1 && g.frame.tools[0].slot==1 && g.frame.tools[0].schools==4,"six slot tool lookup");
    Require(g.Select(Target::Items,9),"select quick slot ten");Require(Read<uint8_t>(Ptr(f.inv),0x259ee)==9 && Read<uint8_t>(Ptr(f.saved),0xf000)==9,"item index and persistence");
    Require(!g.Select(Target::Items,0),"empty slot must not fall through");Require(!g.Select(Target::Items,10),"native item bound");
    Require(g.Select(Target::Spells,13),"select native spell slot fourteen");Require(Read<uint8_t>(Ptr(f.inv),0x259ef)==13 && Read<uint8_t>(Ptr(f.saved),0xf001)==13,"spell index and persistence");
    Require(f.refreshes==1 && Read<uint16_t>(Ptr(f.inv),0x259ea)==378,"single tap refreshes active spell handle");
    Require(f.selection==std::array<int,6>{3,0,0,111,222,13} && Read<int>(Ptr(f.equip),0x508)==13,"single tap synchronizes equipment spell selection while preserving weapon pose");
    auto spell=g.ReadSpell(13);Require(spell && spell->school==4 && spell->uses==7 && spell->animations[7]==207 && f.cacheId==4242 && f.rowId==101,"live spell parameter lookup");
    f.spells[7]=Ptr(f.record);Require(g.Select(Target::Spells,7),"select duplicate memorized entry");Require(Read<uint8_t>(Ptr(f.inv),0x259ef)==7 && Read<int>(Ptr(f.equip),0x508)==13,"duplicate retains exact inventory index and uses populated native spell alias");Require(g.Select(Target::Spells,13),"restore selected spell fixture");
    // Fireball, Fireball, Firestorm: spell hotkey 2 addresses physical slot 3.
    Write<int>(Ptr(f.recordOther),0x14,4243);Write<uint8_t>(Ptr(f.recordOther),0x20,3);Write<int>(Ptr(f.itemOther),0x24,202);
    Write<int>(Ptr(f.recordCopy),0x14,4244);Write<uint8_t>(Ptr(f.recordCopy),0x20,5);
    f.spells[0]=Ptr(f.record);f.spells[1]=Ptr(f.recordCopy);f.spells[2]=Ptr(f.recordOther);
    const auto activeCache=Read<uintptr_t>(Ptr(f.cache),0x38);const auto cacheId=f.cacheId;
    Require(g.ResolveSlot(Target::Spells,0)==0 && g.ResolveSlot(Target::Spells,1)==2 && g.ResolveSlot(Target::Spells,2)==-1,"duplicate SpellParam identities share a single logical shortcut");
    Require(Read<uintptr_t>(Ptr(f.cache),0x38)==activeCache && f.cacheId==cacheId,"spell enumeration leaves the active item cache unchanged");
    Write<uint8_t>(Ptr(f.record),0x20,0);Require(g.ResolveSlot(Target::Spells,0)==1,"an exhausted copy uses another charged copy of the same spell");Write<uint8_t>(Ptr(f.recordCopy),0x20,0);Require(g.ResolveSlot(Target::Spells,0)==0,"an entirely exhausted spell stays selectable");
    Write<uint8_t>(Ptr(f.record),0x20,7);Write<uint8_t>(Ptr(f.recordCopy),0x20,5);
    f.items[0]=f.items[1]=Ptr(f.record);Require(g.ResolveSlot(Target::Items,0)==0 && g.ResolveSlot(Target::Items,1)==1 && g.Select(Target::Items,1) && Read<uint8_t>(Ptr(f.inv),0x259ee)==1,"duplicate items retain independent physical shortcuts");
    f.spells[0]=f.spells[1]=f.spells[2]=0;f.items[0]=f.items[1]=0;
    const auto selectionBefore=f.selection;
    Require(g.ChangeGear(GearAction::CycleRight,true,2),"native animated right switch command");
    Require(Read<uint32_t>(Ptr(f.raw),0x128)==0x400 && Read<uint32_t>(Ptr(f.raw),0x12c)==0x400 && Read<int>(Ptr(f.equip),0x18)==0 && f.selection==selectionBefore,"weapon switch emits input and does not write the weapon slot");
    Write(Ptr(f.tae),0x20,Ptr(f.player));Write<uintptr_t>(Ptr(f.otherTae),0x20,12345);
    GearCommitHook(f.otherTae.data(),1,1,false);Require(f.committedSlot==1 && !f.committedForce,"remote animation keeps its native destination and flags");
    GearCommitHook(f.tae.data(),0,1,true);Require(f.committedHand==0 && f.committedSlot==1 && f.committedForce,"other hand keeps its destination and force flag");
    GearCommitHook(f.tae.data(),1,1,false);Require(f.committedSlot==2 && !f.committedForce,"the local animation commits the exact requested slot");
    Require(Read<int>(Ptr(f.equip),0x18)==0,"the hook only changes a native argument; it never writes the pose");
    GearCommitHook(f.tae.data(),1,1,true);Require(f.committedSlot==1 && f.committedForce,"destination consumed once; subsequent native commits untouched");
    ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),1,2);Write<int>(Ptr(f.equip),0x10,1);GearCommitHook(f.tae.data(),1,1,false);Require(f.committedSlot==2,"native two-hand release before commit preserves the requested weapon destination");Write<int>(Ptr(f.equip),0x10,3);
    ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),1,0);GearCommitHook(f.tae.data(),1,2,false);Require(f.committedSlot==0,"return animation also selects its exact destination");
    ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),1,2);ClearDestination();GearCommitHook(f.tae.data(),1,1,false);Require(f.committedSlot==1,"cancelled destination cannot redirect a later manual change");
    ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),1,2);Write<int>(Ptr(f.equip),0x50,999);GearCommitHook(f.tae.data(),1,1,false);Require(f.committedSlot==1,"equipment edits invalidate a queued destination");Write<int>(Ptr(f.equip),0x50,10);
    ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),1,2);Write<int>(Ptr(f.player),0x168,0);GearCommitHook(f.tae.data(),1,1,false);Require(f.committedSlot==1,"death invalidates a queued destination");Write<int>(Ptr(f.player),0x168,100);
    // A left-hand tool can return while the original RIGHT-hand sword regains
    // its two-hand grip, in this same native animation event.
    f.applyCommit=true;Write<int>(Ptr(f.equip),0x10,1);Write<int>(Ptr(f.equip),0x14,2);Write<int>(Ptr(f.equip),0x18,0);
    Write<int>(Ptr(f.status),0x4d8,1);Write<int>(Ptr(f.activeAnim),0x10,80010);
    ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),0,0,3);
    Require(f.gripApplies==0 && Read<int>(Ptr(f.equip),0x10)==1,"arming a combined return does not change the grip early");
    GearCommitHook(f.tae.data(),0,1,false);Require(f.gripApplies==1 && f.appliedGripHand==1 && Read<int>(Ptr(f.equip),0x14)==0 && Read<int>(Ptr(f.equip),0x10)==3,"right two-hand grip follows the native left weapon commit");
    Require(Read<int>(Ptr(f.status),0x4d8)==1 && Read<int>(Ptr(f.activeAnim),0x10)==80010,"combined return preserves the running animation and input lock");
    GearCommitHook(f.tae.data(),0,1,false);Require(f.gripApplies==1,"combined grip is applied once only");
    Write<int>(Ptr(f.equip),0x10,1);Write<int>(Ptr(f.equip),0x14,2);
    ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),0,0,6);GearCommitHook(f.tae.data(),0,1,true);Require(f.gripApplies==2 && f.appliedGripHand==0 && Read<int>(Ptr(f.equip),0x10)==6 && f.committedForce,"left two-hand grip uses the native setter and preserves commit flags");
    Write<int>(Ptr(f.equip),0x10,1);Write<int>(Ptr(f.equip),0x14,2);f.cancelDuringCommit=true;
    ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),0,0,3);GearCommitHook(f.tae.data(),0,1,false);Require(f.gripApplies==2 && Read<int>(Ptr(f.equip),0x10)==1,"cancellation during commit prevents a stale grip restore");f.cancelDuringCommit=false;
    Write<int>(Ptr(f.equip),0x14,2);f.dieDuringCommit=true;ArmDestination(Ptr(f.player),Ptr(f.inv),Ptr(f.equip),0,0,3);GearCommitHook(f.tae.data(),0,1,false);Require(f.gripApplies==2,"death during commit prevents a stale grip restore");f.dieDuringCommit=false;Write<int>(Ptr(f.player),0x168,100);
    f.applyCommit=false;Write<int>(Ptr(f.equip),0x10,3);Write<int>(Ptr(f.equip),0x14,0);Write<int>(Ptr(f.equip),0x18,0);Write<int>(Ptr(f.status),0x4d8,0);Write<int>(Ptr(f.activeAnim),0x10,201);
    Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);Tick(Ptr(f.pad),Ptr(f.raw));Require(Read<uint32_t>(Ptr(f.raw),0x130)==0x400,"right switch native release");Require(!g.ChangeGear(GearAction::CycleRight,false,2),"retry keeps the native release frame intact");Require(Read<uint32_t>(Ptr(f.raw),0x128)==0,"no gear pressure overlaps its release");Write<uint32_t>(Ptr(f.raw),0x130,0);
    Require(g.ChangeGear(GearAction::CycleRight,false,2),"renew a lost cycle edge after release");Require(Read<uint32_t>(Ptr(f.raw),0x128)==0x400,"renewed edge still uses native cycle input");Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);releaseNext=0;
    Require(g.ChangeGear(GearAction::CycleLeft,true,1),"native animated left switch command");Require(Read<uint32_t>(Ptr(f.raw),0x128)==0x800,"left switch input bit");
    Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);releaseNext=0;
    Require(g.ChangeGear(GearAction::StanceHold),"begin native long stance press");Require(Read<uint32_t>(Ptr(f.raw),0x128)==0x100,"stance input bit");
    Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);Require(g.ChangeGear(GearAction::StanceHold,false),"continue native hold");Require(Read<uint32_t>(Ptr(f.raw),0x128)==0 && Read<uint32_t>(Ptr(f.raw),0x12c)==0x100,"long stance has no repeated press");
    Write<uint32_t>(Ptr(f.raw),0x12c,0);g.ChangeGear(GearAction::None);Require(Read<uint32_t>(Ptr(f.raw),0x130)==0x100 && !gearHold,"long stance releases on native pose change");Write<uint32_t>(Ptr(f.raw),0x130,0);
    Write<uint32_t>(Ptr(f.raw),0x128,0x100);Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && g.frame.manualOverride,"physical stance change cancels ownership");Require(!g.ChangeGear(GearAction::CycleRight,true,2),"physical gear input takes precedence");Write<uint32_t>(Ptr(f.raw),0x128,0);
    Write<int>(Ptr(f.equip),0x10,1);Write<int>(Ptr(f.equip),0x14,2);Write<int>(Ptr(f.equip),0x18,1);g.frame.foreground=true;
    g.frame.foreground=true;Require(g.Cast(1),"begin held cast command");Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);
    MaintainCastHold(g.frame,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::AwaitStart);Require(Read<uint32_t>(Ptr(f.raw),0x128)==1 && Read<uint32_t>(Ptr(f.raw),0x12c)==1 && Read<uint32_t>(Ptr(f.raw),0x130)==0,"renew a dropped startup request while the motion remains magical");
    Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);MaintainCastHold(g.frame,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::Casting);Require(Read<uint32_t>(Ptr(f.raw),0x130)==1 && !castHold,"release after startup, before an automatic repeat");Write<uint32_t>(Ptr(f.raw),0x130,0);
    Require(g.Cast(1),"start retry validation fixture");Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);Write<uint8_t>(Ptr(f.motionLight),4,2);
    MaintainCastHold(g.frame,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::AwaitStart);Require(Read<uint32_t>(Ptr(f.raw),0x128)==0 && !castHold,"a changed nonmagical motion cancels retry without attacking");Write<uint8_t>(Ptr(f.motionLight),4,12);Write<uint32_t>(Ptr(f.raw),0x130,0);
    Write<int>(Ptr(f.equip),0x10,1);Require(g.Cast(1),"native magic action");Require(Read<uint32_t>(Ptr(f.raw),0x128)==1 && Read<uint32_t>(Ptr(f.raw),0x12c)==1 && Read<uint32_t>(Ptr(f.raw),0x130)==0,"right light attack press and hold, without premature release");
    Tick(Ptr(f.pad),Ptr(f.raw)); // physical held bit prevents a synthetic release
    Require(Read<uint32_t>(Ptr(f.raw),0x130)==0,"preserve physical held attack");
    Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);f.lightAction=f.heavyAction=9;Require(!g.Cast(1),"never fall back to jump attack");Require(Read<uint32_t>(Ptr(f.raw),0x128)==0,"rejected action has no pulse");
    f.lightAction=1;f.heavyAction=3;Write<uint8_t>(Ptr(f.motionLight),4,2);Write<uint8_t>(Ptr(f.motionHeavy),4,12);Require(g.Cast(0),"native hybrid strong casting");Require(Read<uint32_t>(Ptr(f.raw),0x128)==8,"left strong attack bit");
    Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);Tick(Ptr(f.pad),Ptr(f.raw));Require(Read<uint32_t>(Ptr(f.raw),0x130)==8,"one-frame synthetic release");
    auto clearRaw=[&]{for(size_t offset:{0x128,0x12c,0x130})Write<uint32_t>(Ptr(f.raw),offset,0);};
    // Long casts retain only held, including under the temporary native action
    // lock. Cover light/strong magic in either hand and release exactly once.
    for(int side=0;side<2;++side)for(bool strong:{false,true}) {
        clearRaw();Write<uint8_t>(Ptr(f.motionLight),4,strong?2:12);Write<uint8_t>(Ptr(f.motionHeavy),4,12);
        Require(g.Cast(side),"start long-cast fixture");const uint32_t bit=1u<<((strong?2:0)+(side==0?1:0));
        MaintainCastHold(g.frame,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::AwaitStart,false,true);
        Require(Read<uint32_t>(Ptr(f.raw),0x128)==bit && Read<uint32_t>(Ptr(f.raw),0x12c)==bit,"initial cast edge survives maintenance");
        auto holding=g.frame;holding.available=false;
        for(int i=0;i<100;++i) {
            clearRaw();MaintainCastHold(holding,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::Casting,true,true);
            Require(Read<uint32_t>(Ptr(f.raw),0x128)==0 && Read<uint32_t>(Ptr(f.raw),0x12c)==bit && Read<uint32_t>(Ptr(f.raw),0x130)==0,"long cast holds without repeated presses or release through soft lock");
        }
        clearRaw();MaintainCastHold(holding,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::Casting,true,false);
        Require(!castHold && Read<uint32_t>(Ptr(f.raw),0x130)==bit,"key release ends a long cast");
        clearRaw();MaintainCastHold(holding,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),Phase::Casting,true,true);
        Require(Read<uint32_t>(Ptr(f.raw),0x12c)==0 && Read<uint32_t>(Ptr(f.raw),0x130)==0,"later press cannot revive a released cast");
    }
    Write<uint8_t>(Ptr(f.motionLight),4,12);
    for(int reason=0;reason<7;++reason) {
        clearRaw();Require(g.Cast(1),"cast cancellation fixture");clearRaw();auto stopped=g.frame;auto phase=Phase::Casting;
        if(reason==0)stopped.foreground=false;else if(reason==1)stopped.queueAvailable=false;else if(reason==2)stopped.alive=false;
        else if(reason==3)phase=Phase::Restore;else if(reason==4)phase=Phase::Idle;else if(reason==5)stopped.player=0;
        else Write<uint32_t>(Ptr(f.raw),0x128,2); // physical attack in the other hand
        MaintainCastHold(stopped,Ptr(f.raw),Ptr(f.equip),Ptr(f.pad),phase,true,true);
        Require(!castHold && Read<uint32_t>(Ptr(f.raw),0x12c)==0,"cast hold stops on guards, completion, ownership or manual input");
        Require(Read<uint32_t>(Ptr(f.raw),0x130)==(reason==5?0u:1u),"cast release never touches another player");
    }
    clearRaw();
    // Literal frame observed when E was pressed: pressed=0x80, held=0x80,
    // released=0. On release the same bit moves to +0x130.
    Write<uint32_t>(Ptr(f.raw),0x130,0);g.UseItem();Require(Read<uint32_t>(Ptr(f.raw),0x128)==0x80 && Read<uint32_t>(Ptr(f.raw),0x12c)==0x80 && Read<uint32_t>(Ptr(f.raw),0x130)==0,"item pulse matches observed E frame, without dodge/backstep");
    Require(g.Capture(Ptr(f.pad),Ptr(f.raw)) && !g.frame.manualOverride,"item input is not a manual weapon or stance change");
    Write<uint32_t>(Ptr(f.raw),0x128,0);Write<uint32_t>(Ptr(f.raw),0x12c,0);Tick(Ptr(f.pad),Ptr(f.raw));Require(Read<uint32_t>(Ptr(f.raw),0x130)==0x80,"item pulse releases only item command");
    g.frame.foreground=true;clearRaw();g.UseItem();MaintainItemHold(g.frame,Ptr(f.raw),Phase::AwaitItem,true,false);
    Require(Read<uint32_t>(Ptr(f.raw),0x128)==0x80 && Read<uint32_t>(Ptr(f.raw),0x130)==0,"tap keeps its initial item frame even after release during preparation");
    auto holdingItem=g.frame;holdingItem.available=false;
    for(int i=0;i<100;++i) {
        clearRaw();MaintainItemHold(holdingItem,Ptr(f.raw),i==0?Phase::AwaitItem:Phase::UsingItem,false,true);
        Require(Read<uint32_t>(Ptr(f.raw),0x128)==0 && Read<uint32_t>(Ptr(f.raw),0x12c)==0x80 && Read<uint32_t>(Ptr(f.raw),0x130)==0,"long item use continues held only through soft lock");
    }
    clearRaw();MaintainItemHold(holdingItem,Ptr(f.raw),Phase::UsingItem,false,false);
    Require(!itemHold && Read<uint32_t>(Ptr(f.raw),0x130)==0x80,"key release ends long item use");
    clearRaw();MaintainItemHold(holdingItem,Ptr(f.raw),Phase::UsingItem,false,true);
    Require(Read<uint32_t>(Ptr(f.raw),0x12c)==0 && Read<uint32_t>(Ptr(f.raw),0x130)==0,"later item press cannot revive old hold");
    for(int reason=0;reason<6;++reason) {
        clearRaw();g.UseItem();clearRaw();auto stopped=g.frame;auto phase=Phase::UsingItem;
        if(reason==0)stopped.foreground=false;else if(reason==1)stopped.queueAvailable=false;else if(reason==2)stopped.alive=false;
        else if(reason==3)phase=Phase::Restore;else if(reason==4)stopped.player=0;else Write<uint32_t>(Ptr(f.raw),0x12c,0x80);
        MaintainItemHold(stopped,Ptr(f.raw),phase,false,reason!=5);
        Require(!itemHold && Read<uint32_t>(Ptr(f.raw),0x130)==(reason==4 || reason==5?0u:0x80u),"item hold respects guards, owner and physical held command");
    }
    // Standard use must confirm the displayed pending choice, without sending
    // the same command to the old selection still playing its animation.
    g.frame.foreground=g.frame.queueAvailable=g.frame.alive=true;
    g.frame.manualSelection={};g.frame.manualOverride=false;
    f.items[1]=Ptr(f.recordOther);f.spells[2]=Ptr(f.recordOther);
    for(auto target:{Target::Items,Target::Spells})for(unsigned i=0;i<4;++i) {
        clearRaw();NativePresses keys;
        Write<uint8_t>(Ptr(f.motionLight),4,12);Write<uint8_t>(Ptr(f.motionHeavy),4,12);
        Write<int>(Ptr(f.equip),0x10,3); // vanilla casting can also start two-handed
        const uint32_t bit=target==Target::Items?0x80:1u<<i;
        const uint32_t unrelated=1u<<6;
        std::optional<Request> choice=Request{target,1,false,true,1,42};
        const auto inventoryBefore=f.inv,equipmentBefore=f.equip;
        Write<uint32_t>(Ptr(f.raw),0x128,bit|unrelated);Write<uint32_t>(Ptr(f.raw),0x12c,bit|unrelated);
        Require(keys.Sample(bit|unrelated,bit|unrelated,true)==0,"uncaptured standard commands remain native");
        auto mask=RedirectStandardUse(g,choice,keys);
        Require(mask==bit && choice->use && choice->manualUse && !choice->restoreSelection && choice->slot==1 && choice->command==bit,"standard command confirms the pending choice with manual selection priority");
        Require(f.inv==inventoryBefore && f.equip==equipmentBefore,"confirmation defers combat selection until recovery");
        const auto first=*choice;Require(keys.Held(first),"native held source follows the confirming press");
        SuppressCapturedUse(Ptr(f.raw),mask);
        Require(Read<uint32_t>(Ptr(f.raw),0x128)==unrelated && Read<uint32_t>(Ptr(f.raw),0x12c)==unrelated,"old selection never receives the captured press or hold; other input survives");
        for(int frame=0;frame<100;++frame) {
            clearRaw();Write<uint32_t>(Ptr(f.raw),0x12c,bit|unrelated);
            mask=keys.Sample(0,bit|unrelated,true);SuppressCapturedUse(Ptr(f.raw),mask);
            Require(mask==bit && keys.Held(first) && Read<uint32_t>(Ptr(f.raw),0x12c)==unrelated,"long confirmation remains held without leaking into the old action");
        }
        clearRaw();Write<uint32_t>(Ptr(f.raw),0x130,bit|unrelated);
        mask=keys.Sample(0,0,true);SuppressCapturedUse(Ptr(f.raw),mask);
        Require(!keys.Held(first) && Read<uint32_t>(Ptr(f.raw),0x130)==unrelated && keys.Sample(0,0,true)==0,"captured release is consumed exactly once");
        keys.Sample(bit,bit,true);const auto next=keys.Capture(bit);
        Require(next && next!=first.press && !keys.Held(first),"a later native press cannot revive the earlier queued hold");
        Require(keys.Sample(0,bit,false)==bit && !keys.Held(Request{target,1,true,false,-1,next,bit}),"focus or gameplay loss ends held ownership");
        Require(keys.Sample(0,bit,true)==bit && !keys.Held(first),"focus regain does not turn a held captured input into a new action");
    }
    for(int reason=0;reason<9;++reason) {
        clearRaw();NativePresses keys;auto frameBefore=g.frame;
        std::optional<Request> choice=Request{Target::Items,1,false,true};uint32_t bit=0x80;
        if(reason==0)choice.reset();
        if(reason==1)bit=1; // attacking must not confirm an item
        if(reason==2)choice->target=Target::Spells; // item use must not confirm magic
        if(reason==3){choice->target=Target::Spells;bit=1;Write<uint8_t>(Ptr(f.motionLight),4,2);}
        if(reason==4)g.frame.foreground=false;
        if(reason==5)g.frame.queueAvailable=false;
        if(reason==6)g.frame.alive=false;
        if(reason==7)g.frame.manualSelection[0]=true;
        if(reason==8)g.frame.manualOverride=true;
        Write<uint32_t>(Ptr(f.raw),0x128,bit);Write<uint32_t>(Ptr(f.raw),0x12c,bit);keys.Sample(bit,bit,true);
        Require(RedirectStandardUse(g,choice,keys)==0 && Read<uint32_t>(Ptr(f.raw),0x128)==bit,"ordinary attacks/use, invalid contexts and newer manual changes stay native");
        g.frame=frameBefore;
    }
    // Reproduce select 2 during a vanilla item animation, then E on a later
    // update with no new hotkey request: the existing buffer is the source.
    clearRaw();
    {
        const auto oldEngine=engine;const auto oldFrame=g.frame;const auto oldInventory=f.inv,oldSaved=f.saved;
        engine=Engine{};g.frame.available=g.frame.idle=false;g.frame.itemIndex=0;
        Write<uint8_t>(Ptr(f.inv),0x259ee,0);
        engine.Update(g.frame,Request{Target::Items,9,false,true},100,config.options,g);
        Require(engine.BufferedAction() && !engine.BufferedAction()->use,"vanilla action defers the new item selection");
        NativePresses keys;keys.Sample(0x80,0x80,true);Write<uint32_t>(Ptr(f.raw),0x128,0x80);Write<uint32_t>(Ptr(f.raw),0x12c,0x80);
        std::optional<Request> confirmation;
        SuppressCapturedUse(Ptr(f.raw),RedirectStandardUse(g,confirmation,keys));
        Require(confirmation && confirmation->slot==9 && confirmation->use,"E confirms an existing displayed buffer without another hotkey");
        engine.Update(g.frame,confirmation,116,config.options,g);
        Require(Read<uint8_t>(Ptr(f.inv),0x259ee)==0 && Read<uint32_t>(Ptr(f.raw),0x128)==0,"E neither repeats the old item nor selects through its active animation");
        g.frame.available=g.frame.idle=true;engine.Update(g.frame,{},132,config.options,g);
        Require(engine.State()==Phase::PreparingItem && Read<uint8_t>(Ptr(f.inv),0x259ee)==9 && Read<uint32_t>(Ptr(f.raw),0x128)==0,"recovery first selects the confirmed item without a same-update use");
        g.frame.itemIndex=9;engine.Update(g.frame,{},148,config.options,g);
        Require(engine.State()==Phase::AwaitItem && Read<uint32_t>(Ptr(f.raw),0x128)==0x80,"the following native update emits exactly the confirmed item use");
        engine=oldEngine;g.frame=oldFrame;f.inv=oldInventory;f.saved=oldSaved;itemHold=false;itemHoldOwner=0;
    }
    clearRaw();Write<uint8_t>(Ptr(f.motionLight),4,12);Write<uint8_t>(Ptr(f.motionHeavy),4,2);Write<int>(Ptr(f.equip),0x10,1);
    // HUD projection uses the pending physical record without selecting it or
    // mutating live inventory, equipment, persistent selection or quantities.
    auto oldHudSpell=originalHudSpell;originalHudSpell=&HudSpellStub;targets.hudSpellCount=reinterpret_cast<void*>(&HudQuantityStub);targets.hudItemCaller=0x1234;
    std::vector<std::byte> hud(0x800);std::array<uintptr_t,9> itemDisplay{};
    Write(f.root,0xd0,Ptr(f.player));g.frame.foreground=g.frame.queueAvailable=g.frame.alive=true;
    f.items[1]=Ptr(f.recordOther);Write<int>(Ptr(f.recordOther),0x14,4243);Write<uint8_t>(Ptr(f.recordOther),0x20,5);
    f.spells.fill(0);f.spells[0]=Ptr(f.record);f.spells[1]=Ptr(f.recordCopy);f.spells[2]=Ptr(f.recordOther);
    Write<int>(Ptr(f.recordCopy),0x14,4244);Write<uint8_t>(Ptr(f.recordCopy),0x20,3);
    Write<int>(Ptr(f.itemOther),0x24,202);
    Write<int>(Ptr(f.equip),0x428,101);Write(Ptr(f.equip),0x430,Ptr(f.row));
    Write<uintptr_t>(Ptr(f.equip),0x440,0);
    Write<int>(Ptr(f.equip),0x448,202);Write(Ptr(f.equip),0x450,Ptr(f.row));
    Write<int>(Ptr(f.equip),0x508,0);Write<uint8_t>(Ptr(f.inv),0x259ee,0);Write<uint8_t>(Ptr(f.inv),0x259ef,0);
    const auto originalInventory=f.inv,originalEquipment=f.equip,originalSaved=f.saved;
    for(bool use:{false,true}) {
        PublishHudPreview(g,Request{Target::Items,1,use});
        Require(ProjectHudItem(0x5678,itemDisplay.data(),0x1234),"buffered selection and use both project into the item HUD");
        Require(itemDisplay[1]==Ptr(f.recordOther) && itemDisplay[3]==Ptr(f.recordOther) && itemDisplay[6]==0x5678,"HUD item descriptor preserves its native record and presentation owner");
        itemDisplay.fill(99);Require(!ProjectHudItem(0x5678,itemDisplay.data(),0x4321) && itemDisplay[1]==99,"item projection excludes other callers and menus");
        PublishHudPreview(g,Request{Target::Spells,1,use});HudSpellHook(Ptr(hud),Ptr(f.player));
        Require(f.hudViewedSlot==2 && f.hudQuantity==5,"spell HUD shows the buffered unique spell and its own quantity");
        Require(f.inv==originalInventory && f.equip==originalEquipment && f.saved==originalSaved,"HUD projection never changes live combat selection or equipment");
    }
    Write<uint8_t>(Ptr(f.record),0x20,0);Write<int>(Ptr(f.equip),0x508,2);
    PublishHudPreview(g,Request{Target::Spells,0,false});HudSpellHook(Ptr(hud),Ptr(f.player));
    Require(f.hudViewedSlot==0 && f.hudQuantity==3 && Read<int>(Ptr(f.equip),0x508)==2,"charged duplicate uses populated presentation alias but its own physical count");
    const int quantityCalls=f.hudQuantityCalls;
    HudSpellHook(Ptr(hud),0x9999);Require(f.hudQuantityCalls==quantityCalls,"spell HUD excludes another presented character");
    g.frame.foreground=false;PublishHudPreview(g,Request{Target::Spells,1,true});HudSpellHook(Ptr(hud),Ptr(f.player));
    Require(f.hudViewedSlot==2 && f.hudQuantityCalls==quantityCalls,"focus loss clears the projected spell and restores native display");g.frame.foreground=true;
    PublishHudPreview(g,Request{Target::Items,1,false});Write(f.root,0xd0,uintptr_t(0x9999));
    Require(!ProjectHudItem(0x5678,itemDisplay.data(),0x1234),"item HUD excludes a different viewed character");Write(f.root,0xd0,Ptr(f.player));
    Write<int>(Ptr(f.player),0x168,0);Require(!ProjectHudItem(0x5678,itemDisplay.data(),0x1234),"death invalidates the projected record");Write<int>(Ptr(f.player),0x168,100);
    PublishHudPreview(g,{});Require(!ProjectHudItem(0x5678,itemDisplay.data(),0x1234),"buffer completion clears the HUD projection");
    TestAuditRegressions(f,g);
    originalHudSpell=oldHudSpell;SetHudPreview({});
    releaseNext=0;pulseOwner=0;castHold=0;castHoldOwner=0;itemHold=false;itemHoldOwner=0;gearHold=false;gearHoldOwner=0;ClearDestination();originalGearCommit=oldCommit;targets=old;fixture=nullptr;
}
}
#endif
