#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>
namespace hk {
enum class Target { Off, Items, Spells };
struct Request { Target target{}; int slot{}; bool use{}; bool restoreSelection=false;int binding=-1;uint64_t press{};uint32_t command{};bool manualUse=false; };
struct Pose { int style=1; std::array<int,2> slot{}; bool operator==(const Pose&) const = default; };
constexpr int StyleGroup(int style) {return style==2 || style==3?3:style==5 || style==6?6:style;}
constexpr int CommandHand(uint32_t command) {return command==1 || command==4?1:command==2 || command==8?0:-1;}
struct Tool { int hand{}, slot{}, id{}; uint8_t schools{}; };
struct MemorizedSpell {int slot{},id{},uses{};};
int UniqueSpellSlot(std::span<const MemorizedSpell>,int);
struct Spell { int id{}, uses{}; uint8_t school{}; std::array<int,8> animations{}; };
struct Frame {
    uintptr_t player{}, inventory{};
    bool available{}, queueAvailable{}, foreground{}, alive{}, idle{},manualOverride{},quickUseHeld{};
    bool itemReady=true;
    std::array<bool,2> manualSelection{}; // native item/spell cycle presses
    Pose pose{};
    int animation{},animationAlt{},spellIndex{},itemIndex{};
    std::array<int,6> gear{};
    std::vector<Tool> tools;
};
struct Options { uint64_t doubleTapMs=280, prepareTimeoutMs=3000, startTimeoutMs=1500; int preferredHand=1; };
enum class GearAction { None, CycleLeft, CycleRight, StanceTap, StanceHold };
// All methods execute synchronously on the game's input thread.
struct Game {
    virtual ~Game() = default;
    virtual int ResolveSlot(Target,int)=0;
    virtual bool Select(Target,int)=0;
    virtual std::optional<Spell> ReadSpell(int)=0;
    virtual bool ChangeGear(GearAction,bool first=true,int slot=-1,int style=-1)=0; // destination committed by the native animation
    virtual bool Cast(int,uint32_t command=0)=0; // zero chooses a magic gesture; otherwise preserve this native command
    virtual void UseItem()=0;
    virtual void Report(const char*)=0;
};
enum class Phase { Idle, Next, Preparing, AwaitStart, Casting, PreparingItem, AwaitItem, UsingItem, Restore };
class Engine {
    Phase phase=Phase::Idle;
    uintptr_t player{},inventory{};
    Pose saved{},owned{},castingPose{};
    std::array<int,6> gear{};
    Spell spell{};
    std::optional<Request> nextRequest;
    std::optional<Request> activeRequest;
    struct Preview {uintptr_t player{},inventory{};Target target{};int slot{},binding=-1,before=-1,selected=-1;uint64_t when{};};
    std::optional<Preview> preview;
    std::array<int,2> originalSelection{-1,-1};
    std::array<int,2> ownedSelection{-1,-1};
    std::array<bool,2> restoreSelection{};
    std::array<bool,2> selectionOverridden{};
    int spellSlot{},itemSlot{},hand{},settled{},gearSettled{};
    uint64_t began{},gearBegan{};
    GearAction pending=GearAction::None;
    bool gearChanged{},gearStarted{};
    int gearAnimation{},gearDestination=-1,gearStyle=-1;
    void Cancel(Game&);
    void FinishUse();
    void ObserveSelections(const Frame&,Game&);
    void RestoreSelections(const Frame&,Game&);
    bool StartUse(const Request&,const Frame&,uint64_t,const Options&,Game&);
    void StartNext(const Frame&,uint64_t,const Options&,Game&);
    bool ObserveGear(const Frame&,Game&);
    bool MoveGear(const Pose&,const Frame&,uint64_t,const Options&,Game&);
public:
    Phase State() const { return phase; }
    const std::optional<Request>& ActiveUse() const { return activeRequest; }
    const std::optional<Request>& BufferedAction() const { return nextRequest; }
    void Update(const Frame&,std::optional<Request>,uint64_t,const Options&,Game&);
};
class Tap {
    int last=-1;
    uint64_t time{};
public:
    void Reset() {last=-1;time=0;}
    bool Press(int binding,uint64_t now,uint64_t window) {
        const bool twice=window>0 && last==binding && now>=time && now-time<=window;
        last=twice ? -1 : binding; time=now; return twice;
    }
};
class Edge {
    bool previous{},armed{};
public:
    bool Update(bool down,bool enabled) {
        if(!enabled) { previous=down;armed=false;return false; }
        if(!down) armed=true;
        const bool press=armed && down && !previous;
        previous=down;return press;
    }
};
}
