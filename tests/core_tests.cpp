#include "Engine.hpp"
#include "Config.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
using namespace hk;
void TestKeyboard(const Config&);
#define CHECK(x) do{if(!(x)){std::printf("FAIL line %d: %s\n",__LINE__,#x);std::exit(1);}}while(false)
struct Fake:Game {
    Frame f;Spell spell{100,3,4,{200,201,202,203,204,205,206,207}};
    int selected=-1,uses{},acceptedUses{},casts{},gearFrames{},longStyle=6,dropped{},submissions{},destination=-1,destinationStyle=-1;
    bool toolReady=true,valid=true,acknowledge=true;
    bool delayedItemRefresh=false,itemRefreshed=true;
    GearAction action=GearAction::None;
    std::vector<GearAction> actions;
    std::vector<int> destinations;
    std::vector<int> destinationStyles;
    std::vector<const char*> reports;
    std::map<int,Spell> spells;
    std::vector<MemorizedSpell> memorized;
    std::vector<int> castSlots;
    std::vector<int> castHands;
    std::vector<uint32_t> castCommands;
    std::map<std::pair<Target,int>,bool> emptySlots;
    int ResolveSlot(Target target,int slot)override{if(emptySlots.contains({target,slot}))return -1;return target==Target::Spells && !memorized.empty()?UniqueSpellSlot(memorized,slot):slot;}
    bool Select(Target t,int slot)override{if(!valid)return false;selected=slot;if(t==Target::Spells)f.spellIndex=slot;else if(t==Target::Items){if(delayedItemRefresh && f.itemIndex!=slot)itemRefreshed=false;f.itemIndex=slot;}return true;}
    std::optional<Spell> ReadSpell(int slot)override{auto it=spells.find(slot);return it==spells.end()?spell:it->second;}
    bool ChangeGear(GearAction a,bool first=true,int slot=-1,int style=-1)override {
        if(a==GearAction::None)return true;
        if(!first && a==GearAction::StanceHold)return true;
        ++submissions;CHECK(action==GearAction::None);CHECK(f.idle);
        if(!acknowledge)return true;
        if(dropped>0){--dropped;return true;}
        action=a;destination=slot;destinationStyle=style;gearFrames=0;actions.push_back(a);destinations.push_back(slot);destinationStyles.push_back(style);return true;
    }
    void Advance() {
        itemRefreshed=true;
        if(action==GearAction::None || !acknowledge)return;
        ++gearFrames;f.idle=false;f.animation=gearFrames==1?80010:37;
        if(gearFrames==1 && (action==GearAction::CycleLeft || action==GearAction::CycleRight))f.pose.style=1;
        if(gearFrames==3) {
            if(action==GearAction::CycleLeft || action==GearAction::CycleRight) {
                CHECK(destination>=0 && destination<=2);f.pose.slot[action==GearAction::CycleLeft?0:1]=destination;
                if(destinationStyle>=0)f.pose.style=destinationStyle;
            } else f.pose.style=f.pose.style!=1?1:action==GearAction::StanceTap?3:longStyle;
        }
        if(gearFrames==7){f.idle=true;f.animation=0;action=GearAction::None;}
    }
    bool Cast(int hand,uint32_t command=0)override{CHECK(hand==0 || hand==1);CHECK(!command || CommandHand(command)==hand);CHECK(f.idle && action==GearAction::None);if(!toolReady)return false;++casts;castSlots.push_back(f.spellIndex);castHands.push_back(hand);castCommands.push_back(command);return true;}
    void UseItem()override{++uses;if(itemRefreshed)++acceptedUses;}
    void Report(const char* text)override{reports.push_back(text);}
    Fake(){f.player=1;f.inventory=2;f.available=f.queueAvailable=f.foreground=f.alive=f.idle=true;f.pose={3,{0,0}};f.gear={10,11,12,20,21,22};f.tools={{1,1,21,4}};}
};
struct Run {
    Fake g;Engine e;Options o;uint64_t now{};
    void Tick(std::optional<Request> r={}){g.Advance();e.Update(g.f,r,now,o,g);now+=16;}
    void Start(){Tick(Request{Target::Spells,0,true});}
    void Until(Phase phase){for(int i=0;e.State()!=phase && i<500;++i)Tick();CHECK(e.State()==phase);}
    void CastFinished(bool queued=false){g.f.animation=200;g.f.idle=false;Tick();CHECK(e.State()==Phase::Casting);g.f.animation=130;Tick();Tick();CHECK(e.State()==Phase::Casting);g.f.animation=201;Tick();g.f.animation=37;g.f.idle=true;Tick();Tick();CHECK(e.State()==(queued?Phase::Next:Phase::Restore));}
    void ItemFinished(bool queued=false){g.f.idle=false;Tick();CHECK(e.State()==Phase::UsingItem);g.f.idle=true;Tick();Tick();CHECK(e.State()==(queued?Phase::Next:Phase::Restore));}
};
int main(int argc,char** argv) {
    CHECK(argc==2);std::string error;auto c=LoadConfig(argv[1],error);CHECK(c);CHECK(c->bindings.size()==20);
    CHECK(c->bindings[0].keys[0].scan);CHECK(c->bindings[9].slot==9);CHECK(c->bindings[0].target==Target::Spells && c->bindings[10].target==Target::Items);
    TestKeyboard(*c);
    for(int i=0;i<10;++i){CHECK(c->bindings[i].keys.size()==1 && c->bindings[i].keys[0].scan && c->bindings[i].keys[0].code==unsigned(i+2));CHECK(!c->bindings[i].useOnSinglePress && c->bindings[i].restorePreviousSelection);CHECK(!c->bindings[10+i].keys[0].scan && c->bindings[10+i].keys[0].code==unsigned(VK_NUMPAD0+(i+1)%10));}
    const auto bad=std::filesystem::current_path()/"invalid-test.ini";
    {std::ofstream out(bad);out<<"[Numbers]\nTarget=spels\n";}CHECK(!LoadConfig(bad,error));
    {std::ofstream out(bad);out<<"[General]\nDoubleTapMs=-1\n";}CHECK(!LoadConfig(bad,error));
    {std::ofstream out(bad);out<<"[Numpad]\nKey1=SC002\n";}CHECK(!LoadConfig(bad,error));
    {std::ofstream out(bad);out<<"[General]\nStartTimeoutMs=0\nPrepareTimeoutMs=0\n[Numbers]\nTarget=off\n[Numpad]\nFirstSlot=5\n";}auto shifted=LoadConfig(bad,error);CHECK(shifted);CHECK(shifted->bindings.back().slot==13);std::filesystem::remove(bad);
    {std::ofstream out(bad);out<<"Enabled=true\nDoubleTapWindowMs=350\n[NumberRow]\nTarget=spells\nUseOnSinglePress=TRUE\nRestorePreviousSelection=0\n[Numpad]\nTarget=items\nUseOnSinglePress=false\nRestorePreviousSelection=1\n";}
    auto simple=LoadConfig(bad,error);CHECK(simple && simple->options.doubleTapMs==350 && simple->bindings[0].useOnSinglePress && !simple->bindings[0].restorePreviousSelection && !simple->bindings[10].useOnSinglePress && simple->bindings[10].restorePreviousSelection);
    {std::ofstream out(bad);out<<"Enabled=1\nDoubleTapMs=280\n[Numbers]\nTarget=spells\nQuickUseOnSingleTap=false\nReturnAfterQuickUSe=true\n[Numpad]\nTarget=items\nQuickUseOnSingleTap=true\nReturnAfterQuickUse=false\n";}
    auto aliases=LoadConfig(bad,error);CHECK(aliases && !aliases->bindings[0].useOnSinglePress && aliases->bindings[0].restorePreviousSelection && aliases->bindings[10].useOnSinglePress && !aliases->bindings[10].restorePreviousSelection);
    {std::ofstream out(bad);out<<"[NumberRow]\nUseOnSinglePress=maybe\n";}CHECK(!LoadConfig(bad,error));std::filesystem::remove(bad);
    {Tap t;auto first=PressBinding(c->bindings[0],t,0,100,280);CHECK(!first.use && first.restoreSelection && first.binding==0);auto twice=PressBinding(c->bindings[0],t,0,180,280);CHECK(twice.use && twice.restoreSelection);auto one=PressBinding(simple->bindings[0],t,0,200,0);CHECK(one.use && !one.restoreSelection);CHECK(PressBinding(simple->bindings[0],t,0,210,0).use);}
    // A long press belongs to the triggering edge (first in single mode,
    // second in double mode). Release/repress must never revive an old hold.
    for(auto target:{Target::Items,Target::Spells})for(bool single:{false,true}) {
        Config cfg;cfg.bindings={Binding{{Key{2,true}},target,0,single,true}};
        Input keys;std::array<uint8_t,1> down{};
        CHECK(!keys.Sample(cfg,down,true,100));down[0]=1;
        auto request=keys.Sample(cfg,down,true,110);CHECK(request && request->use==single);
        CHECK(!keys.Sample(cfg,down,true,120));
        if(!single){down[0]=0;CHECK(!keys.Sample(cfg,down,true,130));down[0]=1;request=keys.Sample(cfg,down,true,150);CHECK(request && request->use);}
        const auto first=*request;CHECK(keys.Held(first.binding,first.press));
        for(int i=0;i<100;++i)CHECK(!keys.Sample(cfg,down,true,160+i*16));
        CHECK(keys.Held(first.binding,first.press));
        down[0]=0;CHECK(!keys.Sample(cfg,down,true,1800));CHECK(!keys.Held(first.binding,first.press));
        down[0]=1;auto again=keys.Sample(cfg,down,true,1850);CHECK(again && again->press!=first.press);
        CHECK(!keys.Held(first.binding,first.press) && keys.Held(again->binding,again->press));
        CHECK(!keys.Held(-1,first.press) && !keys.Held(0,0));
        CHECK(!keys.Sample(cfg,down,false,1860));CHECK(!keys.Held(again->binding,again->press));
        CHECK(!keys.Sample(cfg,down,true,1870)); // focus regained with key down
        down[0]=0;CHECK(!keys.Sample(cfg,down,true,1880));down[0]=1;
        auto fresh=keys.Sample(cfg,down,true,1890);CHECK(fresh && fresh->use==single);
        cfg.enabled=false;CHECK(!keys.Sample(cfg,down,true,1900));CHECK(!keys.Held(fresh->binding,fresh->press));
    }
    Tap tap;CHECK(!tap.Press(1,100,280));CHECK(tap.Press(1,380,280));CHECK(!tap.Press(1,400,280));CHECK(!tap.Press(2,410,280));CHECK(!tap.Press(1,420,280));tap.Reset();CHECK(!tap.Press(1,430,280));
    tap.Reset();CHECK(!tap.Press(1,500,0));CHECK(!tap.Press(1,500,0));CHECK(!tap.Press(1,501,0));
    Edge edge;CHECK(!edge.Update(true,false));CHECK(!edge.Update(true,true));CHECK(!edge.Update(false,true));CHECK(edge.Update(true,true));CHECK(!edge.Update(true,true));
    Options o;
    // Model the captured failure: changing a selected item and issuing its
    // one-shot command in the same native update loses that command.
    {Run r;r.g.delayedItemRefresh=true;r.g.f.itemIndex=7;
     r.Tick(Request{Target::Items,0,true,true,0,1});CHECK(r.e.State()==Phase::PreparingItem && r.g.uses==0);
     r.Until(Phase::AwaitItem);CHECK(r.g.uses==1 && r.g.acceptedUses==1);
     r.g.f.idle=false;r.Tick(Request{Target::Items,1,true,true,1,2});r.ItemFinished(true);
     r.Tick();CHECK(r.e.State()==Phase::PreparingItem && r.g.uses==1 && r.g.f.itemIndex==1);
     r.g.f.available=false;r.Tick();CHECK(r.e.State()==Phase::PreparingItem && r.g.uses==1);
     r.g.f.available=true;r.g.f.itemReady=false;r.Tick();CHECK(r.g.uses==1);
     r.g.f.itemReady=true;r.Until(Phase::AwaitItem);CHECK(r.g.uses==2 && r.g.acceptedUses==2);
     r.ItemFinished();r.Until(Phase::Idle);CHECK(r.g.f.itemIndex==7);}
    // A double press already selected its item on the first edge; no extra
    // preparation is needed. A queued short use remains short after refreshing.
    {Run r;r.g.delayedItemRefresh=true;r.g.f.itemIndex=7;r.Tick(Request{Target::Items,0,false,true,0,1});
     r.Tick(Request{Target::Items,0,true,true,0,2});CHECK(r.e.State()==Phase::AwaitItem && r.g.acceptedUses==1);r.ItemFinished();r.Until(Phase::Idle);}
    for(bool manual:{false,true}){Run r;r.g.f.itemIndex=7;r.Tick(Request{Target::Items,0,true,true});
     CHECK(r.e.State()==Phase::PreparingItem);
     if(manual)r.g.f.itemIndex=2;else r.g.f.foreground=false;
     r.Tick();CHECK(r.e.State()==Phase::Restore && r.g.uses==0);r.g.f.foreground=true;r.Until(Phase::Idle);}
    // Native item permission can stay locked after general recovery. Preserve
    // the latest queued choice without selecting/emitting it through that lock.
    for(bool fromSpell:{false,true}) {
        Run r;r.g.f.itemIndex=7;const auto base=r.g.f.pose;
        if(fromSpell){r.Start();r.Until(Phase::AwaitStart);}else r.Tick(Request{Target::Items,0,true,true});
        r.Tick(Request{Target::Items,1,true,true});r.Tick(Request{Target::Items,2,true,true});
        r.g.f.itemReady=false;
        if(fromSpell)r.CastFinished(true);else r.ItemFinished(true);
        const auto selected=r.g.f.itemIndex;const auto used=r.g.uses;
        for(int i=0;i<30;++i){r.Tick();CHECK(r.e.State()==Phase::Next && r.g.f.itemIndex==selected && r.g.uses==used);}
        r.Tick(Request{Target::Items,3,true,true});CHECK(r.g.f.itemIndex==selected && r.g.uses==used);
        r.g.f.itemReady=true;r.Tick();CHECK(r.e.State()==Phase::PreparingItem && r.g.f.itemIndex==3 && r.g.uses==used);
        r.Until(Phase::AwaitItem);CHECK(r.g.uses==used+1);
        r.ItemFinished();r.Until(Phase::Idle);CHECK(r.g.f.itemIndex==7 && r.g.f.pose==base);
    }
    // The initial item also waits; menus clear a pending item rather than
    // reviving it later when item-specific permission returns.
    {Run r;r.g.f.itemIndex=7;r.g.f.itemReady=false;r.Tick(Request{Target::Items,2,true,true});
     CHECK(r.e.State()==Phase::Next && r.g.uses==0 && r.g.f.itemIndex==7);
     r.g.f.itemReady=true;r.Tick();CHECK(r.e.State()==Phase::PreparingItem && r.g.uses==0 && r.g.f.itemIndex==2);r.Until(Phase::AwaitItem);CHECK(r.g.uses==1);r.ItemFinished();r.Until(Phase::Idle);}
    {Run r;r.g.f.itemReady=false;r.Tick(Request{Target::Items,2,true});r.g.f.queueAvailable=false;r.Tick();
     r.g.f.queueAvailable=r.g.f.itemReady=true;r.Until(Phase::Idle);CHECK(r.g.uses==0);}
    // Some held items leave every normal action lock idle (or clear them
    // mid-use). Drive input + engine together: neither the timeout nor idle
    // frames may restore selection or execute the next request before release.
    for(bool single:{false,true})for(bool restore:{false,true})for(bool busyStartup:{false,true}) {
        Run r;r.g.f.itemIndex=7;const auto base=r.g.f.pose;
        Config cfg;cfg.bindings={Binding{{Key{2,true}},Target::Items,0,single,restore}};
        Input keys;std::array<uint8_t,1> down{};
        auto tick=[&] {
            auto request=keys.Sample(cfg,down,true,r.now);
            const auto& active=r.e.ActiveUse();
            r.g.f.quickUseHeld=active && keys.Held(active->binding,active->press);
            r.Tick(request);
        };
        tick();down[0]=1;tick();
        if(!single) {CHECK(r.e.State()==Phase::Idle);down[0]=0;tick();down[0]=1;tick();}
        if(r.e.State()==Phase::PreparingItem)tick();
        CHECK(r.e.State()==Phase::AwaitItem && r.g.uses==1);
        r.g.f.idle=!busyStartup;
        tick();CHECK(r.e.State()==Phase::UsingItem);
        r.g.f.idle=true;
        r.Tick(Request{Target::Spells,1,true});r.Tick(Request{Target::Items,2,true,restore});
        for(int i=0;i<200;++i) {
            tick();CHECK(r.e.State()==Phase::UsingItem && r.e.ActiveUse());
            CHECK(r.g.f.itemIndex==0 && r.g.uses==1 && r.g.casts==0 && r.g.f.pose==base);
        }
        // Release must still wait out native recovery before the queued item.
        down[0]=0;r.g.f.idle=false;tick();tick();CHECK(r.e.State()==Phase::UsingItem);
        r.g.f.idle=true;tick();CHECK(r.e.State()==Phase::UsingItem);tick();CHECK(r.e.State()==Phase::Next);
        tick();CHECK(r.e.State()==Phase::PreparingItem && r.g.uses==1 && r.g.f.itemIndex==2);
        tick();CHECK(r.e.State()==Phase::AwaitItem && r.g.uses==2);
        r.ItemFinished();r.Until(Phase::Idle);CHECK(r.g.f.itemIndex==(restore?7:2) && r.g.f.pose==base);
    }
    // A guard ends the hold even if a stale held snapshot remains true.
    for(bool menu:{false,true}) {
        Run r;r.g.f.itemIndex=7;r.Tick(Request{Target::Items,0,true,true,0,1});r.Until(Phase::AwaitItem);
        r.g.f.quickUseHeld=true;r.Tick();CHECK(r.e.State()==Phase::UsingItem);
        if(menu)r.g.f.queueAvailable=false;else r.g.f.foreground=false;
        r.Tick();r.Tick();CHECK(r.e.State()==Phase::Restore);
        r.g.f.queueAvailable=r.g.f.foreground=true;r.Until(Phase::Idle);CHECK(r.g.f.itemIndex==7);
    }
    // Keep the current press separate from a replaced next request. The same
    // binding can have several distinct press identities while a cast runs.
    {Run r;r.Tick(Request{Target::Spells,0,true,true,0,1});r.Until(Phase::AwaitStart);
     CHECK(r.e.ActiveUse() && r.e.ActiveUse()->press==1);
     r.Tick(Request{Target::Spells,1,true,true,1,2});r.Tick(Request{Target::Items,2,true,true,0,3});
     CHECK(r.e.ActiveUse()->press==1);r.CastFinished(true);CHECK(!r.e.ActiveUse());
     r.Until(Phase::AwaitItem);CHECK(r.e.ActiveUse() && r.e.ActiveUse()->press==3 && r.e.ActiveUse()->target==Target::Items);
     r.ItemFinished();CHECK(!r.e.ActiveUse());r.Until(Phase::Idle);CHECK(!r.e.ActiveUse());}
    // A charging startup may use an unlisted animation and lock input before
    // entering the spell animation. Its hold must outlive the startup timeout.
    {Run r;r.Tick(Request{Target::Spells,0,true,true,0,9});r.Until(Phase::AwaitStart);
     r.g.f.animation=777;r.g.f.idle=false;r.g.f.available=false;r.Tick();CHECK(r.e.State()==Phase::Casting);
     r.now+=10000;r.Tick();CHECK(r.e.State()==Phase::Casting && r.e.ActiveUse()->press==9);
     r.g.f.available=true;r.CastFinished();r.Until(Phase::Idle);CHECK(!r.e.ActiveUse());}
    {Run r;r.Tick(Request{Target::Spells,0,true,true,0,10});r.Until(Phase::AwaitStart);
     r.g.f.manualOverride=true;r.Tick();CHECK(r.e.State()==Phase::Idle && !r.e.ActiveUse());}
    {Fake g;Engine e;e.Update(g.f,Request{Target::Items,9,false},10,o,g);CHECK(g.selected==9 && g.uses==0);e.Update(g.f,Request{Target::Items,9,true},20,o,g);CHECK(g.uses==1);}
    // Selection restoration is independent of weapon restoration. With a
    // double press, the base spell is the one selected before the first press.
    {Run r;r.g.f.spellIndex=4;auto base=r.g.f.pose;r.Tick(Request{Target::Spells,0,false,true,0});CHECK(r.g.f.spellIndex==0);r.Tick(Request{Target::Spells,0,true,true,0});r.Until(Phase::AwaitStart);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==4 && r.g.f.pose==base);}
    {Run r;r.g.f.spellIndex=4;auto base=r.g.f.pose;r.Tick(Request{Target::Spells,0,true,true,0});r.Until(Phase::AwaitStart);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==4 && r.g.f.pose==base);}
    {Run r;r.g.f.spellIndex=4;auto base=r.g.f.pose;r.Tick(Request{Target::Spells,0,true,false,0});r.Until(Phase::AwaitStart);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==0 && r.g.f.pose==base);}
    {Run r;r.g.f.itemIndex=4;r.Tick(Request{Target::Items,0,false,true,10});r.Tick(Request{Target::Items,0,true,true,10});r.ItemFinished();r.Until(Phase::Idle);CHECK(r.g.f.itemIndex==4);}
    // The chain saves each original selection once, even with a replaced next
    // request or a different target. The last executed policy for a type wins.
    {Run r;r.g.f.spellIndex=4;r.g.f.itemIndex=7;r.Tick(Request{Target::Spells,0,false,true,0});r.Tick(Request{Target::Spells,0,true,true,0});r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true,true,1});r.Tick(Request{Target::Items,2,true,true,12});r.CastFinished(true);r.Until(Phase::AwaitItem);r.Tick(Request{Target::Spells,2,true,true,2});r.ItemFinished(true);r.Until(Phase::AwaitStart);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==4 && r.g.f.itemIndex==7);}
    for(bool last:{false,true}){Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,true,!last,0});r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true,last,1});r.CastFinished(true);r.Until(Phase::AwaitStart);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==(last?4:1));}
    // An expired preview or a manual intervening selection is not an old base.
    {Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,false,true,0});r.now+=300;r.Tick(Request{Target::Spells,0,true,true,0});r.Until(Phase::AwaitStart);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==0);}
    {Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,false,true,0});r.g.f.spellIndex=3;r.Tick(Request{Target::Spells,0,true,true,0});r.Until(Phase::AwaitStart);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==3);}
    {Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,true,true,0});r.Until(Phase::AwaitStart);r.g.f.manualOverride=true;r.Tick();CHECK(r.e.State()==Phase::Idle && r.g.f.spellIndex==0);}
    // Distinct spell order, duplicate copies, charge fallback, native gaps and
    // all native slots are data-driven. Item slot numbering never changes.
    {std::vector<MemorizedSpell> v={{0,100,0},{1,100,5},{2,200,3},{5,200,2},{7,300,0}};
     CHECK(UniqueSpellSlot(v,0)==1 && UniqueSpellSlot(v,1)==2 && UniqueSpellSlot(v,2)==7 && UniqueSpellSlot(v,3)==-1 && UniqueSpellSlot(v,-1)==-1);
     v[1].uses=0;CHECK(UniqueSpellSlot(v,0)==0);v.clear();for(int i=0;i<14;++i)v.push_back({i,100+i,1});CHECK(UniqueSpellSlot(v,13)==13);}
    {Run r;r.g.memorized={{0,100,3},{1,100,3},{2,200,3}};r.g.spells[2]={200,3,4,{200,201,202,203,204,205,206,207}};
     r.Tick(Request{Target::Spells,1,false});CHECK(r.g.selected==2);r.Tick(Request{Target::Items,1,false});CHECK(r.g.selected==1);
     r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true});r.CastFinished(true);r.Until(Phase::AwaitStart);CHECK(r.g.castSlots==std::vector<int>({0,2}));r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose.style==3);}
    // Real timing: the slot changes midway through the animation. No pose write
    // or casting is permitted before native recovery; return is animated too.
    {Run r;auto before=r.g.f.pose;r.Start();CHECK(r.e.State()==Phase::Preparing && r.g.f.pose==before && r.g.actions.empty());
     r.Until(Phase::AwaitStart);CHECK((r.g.casts==1 && r.g.f.pose==Pose{1,{0,1}}));CHECK(r.g.actions==std::vector<GearAction>({GearAction::CycleRight}));
     r.g.f.animation=200;r.g.f.idle=false;r.Tick();r.now+=100000;r.Tick();CHECK(r.e.State()==Phase::Casting && r.g.actions.size()==1);
     r.g.f.animation=201;r.Tick();r.g.f.animation=37;r.g.f.idle=true;r.Tick();r.Tick();CHECK(r.e.State()==Phase::Restore && r.g.f.pose!=before);
     r.Until(Phase::Idle);CHECK(r.g.f.pose==before && r.g.actions.size()==2);CHECK(r.g.actions.back()==GearAction::CycleRight && r.g.destinationStyles.back()==3);}
    {Run r;r.g.f.tools.clear();r.Start();r.Until(Phase::Idle);CHECK(!r.g.casts && r.g.actions.empty());}
    {Run r;r.g.spell.uses=0;r.Start();CHECK(r.g.actions.empty());}
    {Run r;r.Tick(Request{Target::Spells,0,false});CHECK(r.g.actions.empty() && r.g.selected==0);}
    // A native two-hand release can precede the weapon slot commit in the
    // same animation. It must neither cancel ownership nor allow early casting.
    {Run r;r.Start();r.Tick();CHECK(r.g.actions==std::vector<GearAction>{GearAction::CycleRight});r.Tick();CHECK(r.g.f.pose.style==1 && r.g.f.pose.slot[1]==0 && !r.g.casts);r.Tick();CHECK(!r.g.casts);r.Until(Phase::AwaitStart);CHECK(r.g.actions.size()==1 && r.g.casts==1);}
    // The final return applies both weapon and right two-hand grip midway
    // through a single full animation; it still waits for native recovery.
    {Run r;r.g.f.tools={{0,2,12,4}};auto base=r.g.f.pose;r.Start();r.Until(Phase::AwaitStart);r.CastFinished();r.Tick();CHECK(r.g.actions.size()==2 && r.g.destinationStyles.back()==3);r.Tick();r.Tick();r.Tick();CHECK(r.g.f.pose==base && !r.g.f.idle && r.e.State()==Phase::Restore);r.Until(Phase::Idle);CHECK(r.g.actions.size()==2 && r.g.f.pose==base);}
    // An initial edge can be dropped before the animation graph is ready.
    // Renew only until native startup, then let its full animation complete.
    {Run r;r.g.dropped=2;r.Start();r.Until(Phase::AwaitStart);CHECK(r.g.casts==1 && r.g.submissions==3 && r.g.actions.size()==1);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose.style==3);}
    // A rejected native command times out without an instant fallback.
    {Run r;r.g.acknowledge=false;r.Start();r.Tick();auto before=r.g.f.pose;r.now+=3001;r.Tick();CHECK(r.e.State()==Phase::Idle && r.g.f.pose==before && !r.g.casts);}
    {Run r;r.Start();r.Tick();r.g.f.manualOverride=true;r.Tick();CHECK(r.e.State()==Phase::Idle && r.g.actions.size()==1);}
    {Run r;r.Start();r.g.f.pose.slot[1]=2;r.Tick();CHECK(r.e.State()==Phase::Idle && r.g.actions.empty());}
    {Run r;r.Start();r.g.f.player=3;r.Tick();CHECK(r.e.State()==Phase::Idle && r.g.actions.empty());}
    {Run r;r.Start();r.g.f.alive=false;r.Tick();CHECK(r.e.State()==Phase::Idle && r.g.actions.empty());}
    // Expected native pose changes remain owned; a change to the other hand does not.
    {Run r;r.g.f.pose.style=1;r.Start();r.Tick();r.g.f.pose.slot[0]=2;r.Tick();CHECK(r.e.State()==Phase::Idle);}
    {Run r;auto before=r.g.f.pose;r.Start();r.Tick();r.g.f.foreground=false;r.Tick();CHECK(r.e.State()==Phase::Restore && !r.g.casts);r.g.f.foreground=true;r.Until(Phase::Idle);CHECK(r.g.f.pose==before);}
    {Run r;r.Start();r.Until(Phase::AwaitStart);r.g.f.available=false;r.CastFinished();CHECK(r.e.State()==Phase::Restore);r.g.f.available=true;r.Until(Phase::Idle);CHECK(r.g.f.pose.style==3);}
    // Long press restores left two-hand grip / native dual-wield posture.
    for(int style:{4,6}){Run r;r.g.f.pose={style,{1,2}};r.g.longStyle=style;r.g.f.tools={{0,2,12,4}};auto before=r.g.f.pose;r.Start();r.Until(Phase::AwaitStart);CHECK((r.g.f.pose==Pose{1,{2,2}}));r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose==before && r.g.actions.back()==(style==4?GearAction::StanceHold:GearAction::CycleLeft));}
    // Direct slot 1 -> 3 -> 1 uses one complete switch animation per direction.
    {Run r;r.g.f.pose.style=1;r.g.f.tools={{1,2,22,4}};r.Start();r.Until(Phase::AwaitStart);CHECK(r.g.actions.size()==1 && r.g.destinations==std::vector<int>{2});r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.actions.size()==2 && r.g.f.pose.slot[1]==0);CHECK(r.g.destinations==std::vector<int>({2,0}));}
    // Requests are also accepted during the initial tool-switch preparation.
    {Run r;auto base=r.g.f.pose;r.Start();r.Tick(Request{Target::Spells,1,true});r.Until(Phase::AwaitStart);r.CastFinished(true);r.Until(Phase::AwaitStart);CHECK(r.g.castSlots==std::vector<int>({0,1}) && r.g.actions.size()==1);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose==base);}
    // Recorded native action lock (+0x55c) must not clear or reject queued
    // hotkeys. Execution remains forbidden until the native lock is released.
    {Run r;auto base=r.g.f.pose;r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true});
     r.g.f.available=false;r.g.f.animation=200;r.g.f.idle=false;r.Tick();r.Tick(Request{Target::Spells,2,true});
     r.CastFinished(true);for(int i=0;i<5;++i)r.Tick();CHECK(r.e.State()==Phase::Next && r.g.casts==1 && r.g.actions.size()==1);
     r.g.f.available=true;r.Until(Phase::AwaitStart);CHECK(r.g.castSlots==std::vector<int>({0,2}) && r.g.actions.size()==1);
     r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose==base);}
    {Run r;r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true});r.g.f.available=false;r.g.f.queueAvailable=false;
     r.g.f.animation=200;r.g.f.idle=false;r.Tick(Request{Target::Spells,2,true});r.CastFinished();r.g.f.available=r.g.f.queueAvailable=true;r.Until(Phase::Idle);CHECK(r.g.casts==1 && r.g.f.pose.style==3);}
    // Same catalyst: only the latest buffered request runs, without reselecting
    // the active cast, and return
    // exactly once to the pose saved before the first spell.
    {Run r;auto base=r.g.f.pose;r.Start();r.Until(Phase::AwaitStart);r.g.f.animation=200;r.g.f.idle=false;r.Tick();
     r.Tick(Request{Target::Spells,1,false});CHECK(r.g.selected==0);
     r.Tick(Request{Target::Spells,1,true});r.Tick(Request{Target::Spells,2,true});CHECK(r.g.selected==0 && r.g.casts==1);
     r.CastFinished(true);r.Until(Phase::AwaitStart);CHECK(r.g.selected==2 && r.g.actions.size()==1);CHECK(r.g.castSlots==std::vector<int>({0,2}));
     r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose==base && r.g.actions.size()==2);}
    // A different school / hand goes directly to its tool. Both hands are
    // restored to the original loadout after the last request, not to tool one.
    {Run r;auto base=r.g.f.pose;r.g.f.tools.push_back({0,2,12,2});r.g.spells[1]={101,4,2,{200,201,202,203,204,205,206,207}};
     r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true});
     r.CastFinished(true);r.Until(Phase::AwaitStart);CHECK(r.g.actions.size()==2 && r.g.actions.back()==GearAction::CycleLeft && r.g.f.pose.slot[0]==2);r.Tick(Request{Target::Spells,0,true});
     r.CastFinished(true);r.Until(Phase::AwaitStart);CHECK(r.g.actions.size()==2 && r.g.castSlots==std::vector<int>({0,1,0}));
     r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose==base && r.g.actions.size()==4);}
    // Repeated input cannot accumulate a long sequence. Only the current use
    // and the final buffered choice execute, even after a hundred requests.
    {Run r;r.Start();r.Until(Phase::AwaitStart);r.g.f.animation=200;r.g.f.idle=false;r.Tick();
     for(int i=0;i<100;++i)r.Tick(Request{Target::Spells,i%4,true});
     r.CastFinished(true);r.Until(Phase::AwaitStart);CHECK(r.g.actions.size()==1 && r.g.castSlots==std::vector<int>({0,3}));
     r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.casts==2 && r.g.actions.size()==2 && r.g.f.pose.style==3);}
    // Parameters and remaining uses are re-read when the queued request starts.
    {Run r;r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true});r.Tick(Request{Target::Spells,2,true});r.Tick(Request{Target::Spells,3,true});
     r.g.spells[1]={101,0,4,{200}};r.g.spells[2]={102,3,16,{200}};
     r.CastFinished(true);r.Until(Phase::AwaitStart);CHECK(r.g.castSlots==std::vector<int>({0,3}) && r.g.actions.size()==1);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose.style==3);}
    // If the last choice becomes unavailable, do not revive an older replaced
    // request. The chain ends and restores the original weapon pose.
    for(bool noTool:{false,true}){Run r;r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true});r.Tick(Request{Target::Spells,2,true});
     r.g.spells[2]={102,noTool?3:0,uint8_t(noTool?16:4),{200}};r.CastFinished(true);r.Until(Phase::Idle);CHECK(r.g.casts==1 && r.g.f.pose.style==3);}
    // New requests before return starts suppress it. If a native return already
    // started, finish that animation but skip the remaining return steps.
    {Run r;r.Start();r.Until(Phase::AwaitStart);r.CastFinished();r.Tick(Request{Target::Spells,1,true});r.Until(Phase::AwaitStart);CHECK(r.g.actions.size()==1);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose.style==3);}
    {Run r;r.Start();r.Until(Phase::AwaitStart);r.CastFinished();r.Tick();r.Tick(Request{Target::Spells,1,true});r.Until(Phase::AwaitStart);CHECK(r.g.actions.size()==3 && r.g.actions.back()==GearAction::CycleRight);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose.style==3 && r.g.actions.size()==4);}
    // Items participate in mixed chains, with one native use and an observed
    // action recovery before selecting the next spell or item.
    {Run r;auto base=r.g.f.pose;r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Items,3,true});
     r.CastFinished(true);r.Until(Phase::AwaitItem);CHECK(r.g.uses==1 && r.g.selected==3 && r.g.actions.size()==1);r.Tick(Request{Target::Spells,1,true});
     r.ItemFinished(true);r.Until(Phase::AwaitStart);CHECK(r.g.casts==2 && r.g.actions.size()==1);r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose==base);}
    {Run r;auto base=r.g.f.pose;r.Tick(Request{Target::Items,0,true});CHECK(r.e.State()==Phase::AwaitItem && r.g.uses==1);r.g.f.idle=false;r.Tick(Request{Target::Spells,0,true});
     r.ItemFinished(true);r.Until(Phase::AwaitStart);r.Tick(Request{Target::Items,1,true});r.CastFinished(true);r.Until(Phase::AwaitItem);CHECK(r.g.uses==2);r.ItemFinished();r.Until(Phase::Idle);CHECK(r.g.f.pose==base);}
    // A refused item is never emitted a second time by the queue.
    {Run r;r.Tick(Request{Target::Items,0,true});r.Tick(Request{Target::Spells,0,true});r.now+=1600;r.Tick();r.Until(Phase::AwaitStart);CHECK(r.g.uses==1 && r.g.casts==1);r.CastFinished();r.Until(Phase::Idle);}
    // Cancellation discards pending requests and never restores stale equipment.
    for(int reason=0;reason<4;++reason){Run r;r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true});
     if(reason==0)r.g.f.manualOverride=true;else if(reason==1)r.g.f.alive=false;else if(reason==2)r.g.f.player=3;else r.g.f.inventory=7;
     r.Tick();CHECK(r.e.State()==Phase::Idle);r.g.f.manualOverride=false;r.g.f.alive=true;for(int i=0;i<10;++i)r.Tick();CHECK(r.g.casts==1 && r.g.actions.size()==1);}
    {Run r;r.Start();r.Until(Phase::AwaitStart);r.Tick(Request{Target::Spells,1,true});r.g.f.foreground=false;r.CastFinished();r.g.f.foreground=true;r.Until(Phase::Idle);CHECK(r.g.casts==1 && r.g.f.pose.style==3);}
    // A selection-only request shares the one pending slot, remains deferred
    // during the current action and survives the final weapon/selection return.
    for(auto usingTarget:{Target::Items,Target::Spells})for(auto selecting:{Target::Items,Target::Spells}) {
        Run r;r.g.f.itemIndex=7;r.g.f.spellIndex=4;const auto base=r.g.f.pose;
        r.Tick(Request{usingTarget,0,true,true});r.Until(usingTarget==Target::Items?Phase::AwaitItem:Phase::AwaitStart);
        r.g.f.idle=false;if(usingTarget==Target::Spells)r.g.f.animation=200;r.Tick();
        const int currentItem=r.g.f.itemIndex,currentSpell=r.g.f.spellIndex;
        r.Tick(Request{selecting,1,true,true});r.Tick(Request{selecting,2,false,true});
        CHECK(r.g.f.itemIndex==currentItem && r.g.f.spellIndex==currentSpell);
        if(usingTarget==Target::Items)r.ItemFinished(true);else r.CastFinished(true);
        if(selecting==Target::Items)r.g.f.itemReady=false; // selection needs no item-use permission
        r.Until(Phase::Idle);
        CHECK(r.g.f.itemIndex==(selecting==Target::Items?2:7) && r.g.f.spellIndex==(selecting==Target::Spells?2:4));
        CHECK(r.g.uses==(usingTarget==Target::Items?1:0) && r.g.casts==(usingTarget==Target::Spells?1:0) && r.g.f.pose==base);
    }
    // A second press upgrades the pending selection to quick use; it must not
    // mark the intermediate first press as a manual selection override.
    {Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,true,true});r.Until(Phase::AwaitStart);
     Tap tap;auto select=PressBinding(c->bindings[1],tap,1,r.now,280);CHECK(!select.use);r.Tick(select);
     auto use=PressBinding(c->bindings[1],tap,1,r.now,280);CHECK(use.use);r.Tick(use);
     r.CastFinished(true);r.Until(Phase::AwaitStart);r.CastFinished();r.Until(Phase::Idle);
     CHECK(r.g.casts==2 && r.g.f.spellIndex==4);}
    // A select can wait behind an ordinary native action without a quick use,
    // and a buffered first selection retains the baseline for its double press.
    for(auto target:{Target::Items,Target::Spells}) {
        Run r;r.g.f.itemIndex=7;r.g.f.spellIndex=4;r.g.f.available=r.g.f.idle=false;
        r.Tick(Request{target,1,false,true});r.Tick(Request{target,2,false,true});
        CHECK(r.e.State()==Phase::Next && r.g.f.itemIndex==7 && r.g.f.spellIndex==4);
        r.g.f.idle=true;r.Tick();CHECK(r.e.State()==Phase::Next);
        r.g.f.available=true;r.Until(Phase::Idle);
        CHECK((target==Target::Items?r.g.f.itemIndex:r.g.f.spellIndex)==2 && r.g.uses==0 && r.g.casts==0 && r.g.actions.empty());
        r.Tick(Request{target,2,true,true});r.Until(target==Target::Items?Phase::AwaitItem:Phase::AwaitStart);
        if(target==Target::Items)r.ItemFinished();else r.CastFinished();r.Until(Phase::Idle);
        CHECK(r.g.f.itemIndex==7 && r.g.f.spellIndex==4);
    }
    // Manual cycling disables only that type's return, even in a mixed chain;
    // both original weapon slots and their original two-hand grip still return.
    for(auto target:{Target::Items,Target::Spells}) {
        Run r;r.g.f.itemIndex=7;r.g.f.spellIndex=4;const auto base=r.g.f.pose;
        r.Tick(Request{Target::Spells,0,true,true});r.Until(Phase::AwaitStart);r.Tick(Request{Target::Items,0,true,true});
        r.CastFinished(true);r.Until(Phase::AwaitItem);r.g.f.idle=false;r.Tick();
        if(target==Target::Items)r.g.f.itemIndex=3;else r.g.f.spellIndex=3;r.Tick();
        r.ItemFinished();r.Until(Phase::Idle);
        CHECK(r.g.f.itemIndex==(target==Target::Items?3:7) && r.g.f.spellIndex==(target==Target::Spells?3:4) && r.g.f.pose==base);
    }
    // A later automatic use cannot re-enable a return that manual input
    // cancelled earlier in the same chain. Holding the deselected use also ends.
    for(auto target:{Target::Items,Target::Spells}) {
        Run r;r.g.f.itemIndex=7;r.g.f.spellIndex=4;
        r.Tick(Request{target,0,true,true,0,1});r.Until(target==Target::Items?Phase::AwaitItem:Phase::AwaitStart);
        r.g.f.idle=false;if(target==Target::Spells)r.g.f.animation=200;r.Tick();
        if(target==Target::Items)r.g.f.itemIndex=3;else r.g.f.spellIndex=3;
        r.g.f.quickUseHeld=true;r.Tick();CHECK(!r.e.ActiveUse());r.g.f.quickUseHeld=false;
        r.Tick(Request{target,1,true,true});
        if(target==Target::Items)r.ItemFinished(true);else r.CastFinished(true);
        r.Until(target==Target::Items?Phase::AwaitItem:Phase::AwaitStart);
        if(target==Target::Items)r.ItemFinished();else r.CastFinished();r.Until(Phase::Idle);
        CHECK((target==Target::Items?r.g.f.itemIndex:r.g.f.spellIndex)==1);
    }
    // Manual choices also take precedence before startup and during the final
    // animated return. A pending startup must never cast a new manual spell.
    for(bool beforeStartup:{false,true}) {
        Run r;r.g.f.spellIndex=4;const auto base=r.g.f.pose;r.Tick(Request{Target::Spells,0,true,true});
        if(beforeStartup)r.Until(Phase::AwaitStart);
        else {r.Until(Phase::AwaitStart);r.CastFinished();r.Tick();}
        const int casts=r.g.casts;r.g.f.spellIndex=3;r.Tick();r.Until(Phase::Idle);
        CHECK(r.g.f.spellIndex==3 && r.g.casts==casts && r.g.f.pose==base);
    }
    {Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,true,true});r.Until(Phase::AwaitStart);
     r.Tick(Request{Target::Items,2,false,true});r.g.f.foreground=false;r.CastFinished();
     r.g.f.foreground=true;r.Until(Phase::Idle);CHECK(r.g.f.itemIndex==0 && r.g.f.spellIndex==4 && r.g.uses==0);}
    {Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,true,true});r.Until(Phase::AwaitStart);
     r.Tick(Request{Target::Spells,2,false,true});r.CastFinished(true);r.g.valid=false;r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==0);}
    // The native cycle commits after this hook. Its press must prevent a
    // same-update automatic return even while the captured index is unchanged.
    for(auto target:{Target::Items,Target::Spells}) {
        Run r;r.g.f.itemIndex=7;r.g.f.spellIndex=4;
        r.Tick(Request{target,0,true,true});r.Until(target==Target::Items?Phase::AwaitItem:Phase::AwaitStart);
        if(target==Target::Items)r.ItemFinished();else r.CastFinished();
        r.g.f.manualSelection[target==Target::Items?0:1]=true;r.Tick();
        CHECK((target==Target::Items?r.g.f.itemIndex:r.g.f.spellIndex)==0);
        r.g.f.manualSelection={};
        if(target==Target::Items)r.g.f.itemIndex=3;else r.g.f.spellIndex=3;
        r.Until(Phase::Idle);CHECK((target==Target::Items?r.g.f.itemIndex:r.g.f.spellIndex)==3);
    }
    {Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,true,true});r.Until(Phase::AwaitStart);
     r.g.f.manualSelection[1]=true;r.Tick();CHECK(!r.e.ActiveUse());r.g.f.manualSelection={};r.g.f.spellIndex=3;
     r.Until(Phase::Idle);CHECK(r.g.casts==1 && r.g.f.spellIndex==3);}
    // Presentation sees the pending action immediately while native selection
    // remains owned by the running use; manual input removes an older preview.
    {Run r;r.g.f.spellIndex=4;r.Tick(Request{Target::Spells,0,true,true});r.Until(Phase::AwaitStart);
     r.Tick(Request{Target::Spells,2,false,true});CHECK(r.e.BufferedAction() && !r.e.BufferedAction()->use && r.e.BufferedAction()->slot==2 && r.g.f.spellIndex==0);
     r.g.f.available=false;r.Tick(Request{Target::Items,3,true,true});CHECK(r.e.BufferedAction() && r.e.BufferedAction()->target==Target::Items && r.e.BufferedAction()->slot==3);
     r.g.f.manualSelection[0]=true;r.Tick();CHECK(!r.e.BufferedAction());r.g.f.manualSelection={};r.g.f.available=true;
     r.CastFinished();r.Until(Phase::Idle);CHECK(!r.e.BufferedAction() && r.g.uses==0 && r.g.f.spellIndex==4);}
    // Confirming a pending HUD choice with the standard use command waits for
    // the current native action, then keeps that manual selection at chain end.
    for(auto target:{Target::Items,Target::Spells})for(bool quickUseFirst:{false,true}) {
        Run r;r.g.delayedItemRefresh=true;r.g.f.itemIndex=7;r.g.f.spellIndex=4;const auto base=r.g.f.pose;
        if(target==Target::Spells)r.g.f.tools={{1,0,20,4}};
        if(quickUseFirst){r.Tick(Request{target,0,true,true});r.Until(target==Target::Items?Phase::AwaitItem:Phase::AwaitStart);}
        r.g.f.idle=r.g.f.available=false;if(quickUseFirst && target==Target::Spells)r.g.f.animation=200;
        r.Tick(Request{target,1,false,true});CHECK(r.e.BufferedAction() && !r.e.BufferedAction()->use);
        const int previousSelection=target==Target::Items?r.g.f.itemIndex:r.g.f.spellIndex;
        Request manual=*r.e.BufferedAction();manual.use=true;manual.restoreSelection=false;manual.binding=-1;manual.press=123;manual.command=target==Target::Items?0x80:1;manual.manualUse=true;
        const int uses=r.g.uses,casts=r.g.casts;r.Tick(manual);
        CHECK(r.e.BufferedAction()->manualUse && r.g.uses==uses && r.g.casts==casts);
        CHECK((target==Target::Items?r.g.f.itemIndex:r.g.f.spellIndex)==previousSelection);
        r.g.f.available=true;
        if(quickUseFirst){if(target==Target::Items)r.ItemFinished(true);else r.CastFinished(true);}
        else r.g.f.idle=true;
        r.Until(target==Target::Items?Phase::AwaitItem:Phase::AwaitStart);
        CHECK(r.e.ActiveUse() && r.e.ActiveUse()->command==manual.command && r.e.ActiveUse()->press==123);
        CHECK((target==Target::Items?r.g.f.itemIndex:r.g.f.spellIndex)==1);
        // A later quick use must not re-enable the cancelled selection return.
        r.Tick(Request{target,2,true,true});
        if(target==Target::Items)r.ItemFinished(true);else r.CastFinished(true);
        r.Until(target==Target::Items?Phase::AwaitItem:Phase::AwaitStart);
        if(target==Target::Items)r.ItemFinished();else r.CastFinished();r.Until(Phase::Idle);
        CHECK((target==Target::Items?r.g.f.itemIndex:r.g.f.spellIndex)==2 && r.g.f.pose==base);
        CHECK(target!=Target::Items || r.g.acceptedUses==r.g.uses);
    }
    // A manual spell confirmation preserves the originating hand and light or
    // strong gesture, even when the opposite hand is the configured preference.
    for(uint32_t command:{1u,2u,4u,8u})for(bool twoHand:{false,true}) {
        Run r;const int side=CommandHand(command);r.o.preferredHand=1-side;
        r.g.f.pose={twoHand?(side==1?3:6):1,{0,0}};const auto base=r.g.f.pose;
        r.g.f.tools={{0,0,10,4},{1,0,20,4}};r.g.f.idle=r.g.f.available=false;
        r.Tick(Request{Target::Spells,1,false,true});
        r.Tick(Request{Target::Spells,1,true,false,-1,123,command,true});
        CHECK(r.g.casts==0);r.g.f.idle=r.g.f.available=true;r.Until(Phase::AwaitStart);
        CHECK(r.g.castHands==std::vector<int>{side} && r.g.castCommands==std::vector<uint32_t>{command});
        CHECK(r.g.actions.empty() && r.g.f.pose==base);
        r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.f.spellIndex==1 && r.g.f.pose==base);
    }
    // Native confirmation never borrows another hand or a sheathed tool if the
    // requested hand's active tool cannot cast the newly selected spell.
    for(int side:{0,1}) {
        Run r;r.g.f.pose.style=1;r.g.f.tools={{1-side,0,20,4},{side,1,21,4},{side,0,10,2}};
        r.Tick(Request{Target::Spells,1,true,false,-1,123,side==1?1u:2u,true});r.Until(Phase::Idle);
        CHECK(r.g.casts==0 && r.g.actions.empty() && r.g.f.spellIndex==1);
    }
    for(int style:{2,5}) {
        Run r;const int side=StyleGroup(style)==3?1:0;r.g.f.pose={style,{0,0}};r.g.f.tools={{side,0,10,4}};
        r.Tick(Request{Target::Spells,1,true,false,-1,123,side==1?1u:2u,true});r.Until(Phase::AwaitStart);
        r.g.f.pose.style=StyleGroup(style);r.g.f.idle=false;r.g.f.animation=200;r.Tick();
        CHECK(r.e.State()==Phase::Casting && r.e.ActiveUse());
        r.CastFinished();r.Until(Phase::Idle);CHECK(r.g.actions.empty() && r.g.f.pose.style==StyleGroup(style));
    }
    // Invalid incoming selections/usages cannot replace the valid pending
    // action or its immediate preview, including across item/spell groups.
    for(auto target:{Target::Items,Target::Spells})for(auto invalid:{Target::Items,Target::Spells})for(bool use:{false,true}) {
        Run r;r.g.f.available=r.g.f.idle=false;r.Tick(Request{target,1,false,true});
        r.g.emptySlots[{invalid,2}]=true;r.Tick(Request{invalid,2,use,true});
        CHECK(r.e.BufferedAction() && r.e.BufferedAction()->target==target && r.e.BufferedAction()->slot==1 && !r.e.BufferedAction()->use);
        r.g.f.available=r.g.f.idle=true;r.Until(Phase::Idle);CHECK(r.g.selected==1 && r.g.uses==0 && r.g.casts==0);
    }
    std::puts("PASS shared buffer, native confirmation hand/gesture, empty-slot rejection, action locks and restoration");
}
