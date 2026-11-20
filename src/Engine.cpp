#include "Engine.hpp"
#include <algorithm>
namespace hk {
int UniqueSpellSlot(std::span<const MemorizedSpell> entries,int ordinal) {
    if(ordinal<0)return -1;
    std::vector<int> seen;
    int chosen=-1,chosenId=-1;
    for(const auto& entry:entries) {
        if(entry.id<0)continue;
        if(std::find(seen.begin(),seen.end(),entry.id)==seen.end()) {
            seen.push_back(entry.id);
            if(int(seen.size())-1==ordinal) {
                chosen=entry.slot;chosenId=entry.id;
                if(entry.uses>0)return chosen;
            }
        } else if(entry.id==chosenId && entry.uses>0)return entry.slot;
    }
    return chosen;
}
static bool Expired(uint64_t now,uint64_t start,uint64_t duration) { return duration && now-start>=duration; }
static bool CastingAnimation(const Spell& s,int anim) {
    return anim>0 && std::find(s.animations.begin(),s.animations.end(),anim)!=s.animations.end();
}
void Engine::Cancel(Game& g) {
    g.ChangeGear(GearAction::None);pending=GearAction::None;nextRequest.reset();activeRequest.reset();preview.reset();restoreSelection={};selectionOverridden={};phase=Phase::Idle;
}
bool Engine::ObserveGear(const Frame& f,Game& g) {
    if(f.pose==owned)return true;
    if(f.pose.slot==owned.slot && StyleGroup(f.pose.style)==StyleGroup(owned.style)){owned=f.pose;return true;}
    bool expected=false;
    const bool weaponStep=pending==GearAction::CycleLeft || pending==GearAction::CycleRight;
    if(weaponStep) {
        const int side=pending==GearAction::CycleLeft?0:1;
        // Native weapon switching can leave a two-hand grip before the slot
        // commits. Own that intermediate posture, but do not call it complete.
        expected=f.pose.slot[1-side]==owned.slot[1-side] &&
            (f.pose.slot[side]==owned.slot[side] || f.pose.slot[side]==gearDestination);
    } else if(pending==GearAction::StanceTap || pending==GearAction::StanceHold)
        expected=f.pose.slot==owned.slot;
    if(!expected) {
        g.Report("Quick-use chain cancelled: equipment was changed manually.");Cancel(g);return false;
    }
    owned=f.pose;gearChanged=weaponStep?f.pose.slot[pending==GearAction::CycleLeft?0:1]==gearDestination:true;gearSettled=0;
    // A native long press has completed its job once the pose changes.
    if(pending==GearAction::StanceHold)g.ChangeGear(GearAction::None);
    return true;
}
bool Engine::MoveGear(const Pose& target,const Frame& f,uint64_t now,const Options& o,Game& g) {
    if(pending!=GearAction::None) {
        if(Expired(now,gearBegan,o.prepareTimeoutMs)) {
            g.Report("Native equipment animation did not complete; no instant equipment change was applied.");Cancel(g);return false;
        }
        if(gearChanged || !f.idle || f.animation!=gearAnimation)gearStarted=true;
        if(pending==GearAction::StanceHold && !gearChanged)g.ChangeGear(pending,false);
        else if(!gearStarted)g.ChangeGear(pending,false,gearDestination,gearStyle);

        // The active slot changes in the middle of the native animation. Wait
        // for recovery as well; never cancel that animation with a cast/return.
        if(gearChanged && f.idle) {
            if(++gearSettled>=2) {pending=GearAction::None;gearSettled=0;began=now;}
        } else gearSettled=0;
        return false;
    }
    if(!f.idle)return false;
    GearAction next=GearAction::None;
    int cycleHand=-1;
    if(f.pose.slot!=target.slot) {
        cycleHand=f.pose.slot[0]!=target.slot[0]?0:1;
        next=cycleHand==0?GearAction::CycleLeft:GearAction::CycleRight;
    } else if(StyleGroup(f.pose.style)!=StyleGroup(target.style)) {
        if(f.pose.style!=1 || target.style==1)next=GearAction::StanceTap;
        else next=StyleGroup(target.style)==3?GearAction::StanceTap:GearAction::StanceHold;
    } else return true;
    const int destination=cycleHand>=0?target.slot[cycleHand]:-1;
    // Apply the saved two-hand grip at the final weapon animation commit.
    // Other changed hands must already be back before the base grip is restored.
    const bool twoHand=target.style==2 || target.style==3 || target.style==5 || target.style==6;
    const int style=phase==Phase::Restore && cycleHand>=0 && twoHand &&
        f.pose.slot[1-cycleHand]==target.slot[1-cycleHand]?target.style:-1;
    if(g.ChangeGear(next,true,destination,style)) {
        gearDestination=destination;gearStyle=style;
        pending=next;gearChanged=gearStarted=false;gearAnimation=f.animation;gearSettled=0;gearBegan=now;
    }
    return false;
}
static int SelectionIndex(const Frame& f,Target target){return target==Target::Items?f.itemIndex:f.spellIndex;}
void Engine::ObserveSelections(const Frame& f,Game& g) {
    for(int i=0;i<2;++i) {
        const auto target=i==0?Target::Items:Target::Spells;
        const int selected=SelectionIndex(f,target);
        if(selected==ownedSelection[i] && !f.manualSelection[i])continue;
        ownedSelection[i]=selected;
        if(!selectionOverridden[i])g.Report(i==0?"Item selection changed manually; selection return disabled for this chain.":"Spell selection changed manually; selection return disabled for this chain.");
        selectionOverridden[i]=true;
        if(nextRequest && nextRequest->target==target)nextRequest.reset();
        // Do not keep holding the command of an item/spell that was deselected.
        if(activeRequest && activeRequest->target==target &&
           (phase==Phase::Casting || phase==Phase::AwaitItem || phase==Phase::UsingItem))activeRequest.reset();
    }
}
void Engine::RestoreSelections(const Frame& f,Game& g) {
    for(int i=0;i<2;++i)if(restoreSelection[i] && !selectionOverridden[i] && originalSelection[i]>=0) {
        const auto target=i==0?Target::Items:Target::Spells;
        if(SelectionIndex(f,target)!=originalSelection[i] && !g.Select(target,originalSelection[i]))
            g.Report("Previous selection is no longer available; its slot was left unchanged.");
    }
}
void Engine::FinishUse() {
    activeRequest.reset();settled=0;phase=nextRequest?Phase::Next:Phase::Restore;
}
bool Engine::StartUse(const Request& request,const Frame& f,uint64_t now,const Options& o,Game& g) {
    // Select and read parameters only when this request is about to execute. An
    // buffered spell must not replace the one whose animation is still active.
    const int slot=g.ResolveSlot(request.target,request.slot);
    const bool changedItem=request.target==Target::Items && f.itemIndex!=slot;
    if(slot<0 || !g.Select(request.target,slot))return false;
    ownedSelection[request.target==Target::Items?0:1]=slot;
    restoreSelection[request.target==Target::Items?0:1]=request.restoreSelection;
    if(request.manualUse)selectionOverridden[request.target==Target::Items?0:1]=true;
    began=now;settled=0;
    if(request.target==Target::Items) {
        activeRequest=request;itemSlot=slot;
        // A buffered/single-press request can select a different item here.
        // Let one native update refresh that selection before its one-shot use.
        if(changedItem)phase=Phase::PreparingItem;
        else {g.UseItem();phase=Phase::AwaitItem;}
        return true;
    }
    if(request.target!=Target::Spells)return false;
    auto s=g.ReadSpell(slot);
    if(!s || s->uses<=0 || !s->school){g.Report("Spell unavailable or out of uses.");return false;}
    const int manualHand=request.manualUse?CommandHand(request.command):-1;
    if(request.manualUse && manualHand<0)return false;
    const Tool* best=nullptr;int score=-1;
    for(const auto& t:f.tools)if(t.schools&s->school) {
        if(request.manualUse && (t.hand!=manualHand || t.slot!=f.pose.slot[t.hand]))continue;
        const int n=(t.slot==f.pose.slot[t.hand]?4:0)+(t.hand==o.preferredHand?2:0);
        if(n>score){best=&t;score=n;}
    }
    if(!best){g.Report("No compatible casting tool in the six equipped weapon slots.");return false;}
    activeRequest=request;spell=*s;spellSlot=slot;hand=best->hand;castingPose=f.pose;
    if(!request.manualUse){castingPose.slot[hand]=best->slot;castingPose.style=1;}
    phase=Phase::Preparing;return true;
}
void Engine::StartNext(const Frame& f,uint64_t now,const Options& o,Game& g) {
    if(nextRequest) {
        // A selection-only request finishes after the normal weapon return,
        // where it can remain selected without being undone by restoration.
        if(!nextRequest->use){phase=Phase::Restore;return;}
        // General recovery can precede the native item-use permission. Keep
        // the request replaceable and its selection deferred until both allow it.
        if(nextRequest->target==Target::Items && !f.itemReady)return;
        const auto request=*nextRequest;nextRequest.reset();
        if(StartUse(request,f,now,o,g))return;
        g.Report("Buffered quick use skipped: its equipped slot is unavailable.");
    }
    phase=Phase::Restore;
}
void Engine::Update(const Frame& f,std::optional<Request> r,uint64_t now,const Options& o,Game& g) {
    // An empty hotkey must not replace a valid pending choice.
    if(r && (r->target==Target::Off || g.ResolveSlot(r->target,r->slot)<0))r.reset();
    if(phase!=Phase::Idle) {
        if(f.player!=player || f.inventory!=inventory || !f.alive){Cancel(g);return;}
        if(f.manualOverride || f.gear!=gear) {
            g.Report("Quick-use chain cancelled: equipment was changed manually.");Cancel(g);return;
        }
        if(!ObserveGear(f,g))return;
        ObserveSelections(f,g);
    }
    const bool enabled=f.queueAvailable && f.foreground && f.alive;
    if(phase!=Phase::Idle && enabled && r && r->target!=Target::Off) {
        const bool replaced=nextRequest.has_value();nextRequest=*r;
        g.Report(replaced?"Buffered action replaced by the latest request.":r->use?"Next quick use buffered; the initial weapon pose stays saved.":"Next selection buffered; it will remain selected after the chain.");
    }
    const bool observing=phase==Phase::AwaitStart || phase==Phase::Casting || phase==Phase::AwaitItem || phase==Phase::UsingItem;
    if(!enabled) {
        preview.reset();nextRequest.reset();
        if(!observing) {
            g.ChangeGear(GearAction::None);
            if(phase==Phase::Preparing || phase==Phase::PreparingItem || phase==Phase::Next)phase=Phase::Restore;
            return;
        }
    }
    // A native action lock is not a menu/focus loss. Keep receiving requests
    // and retain the next request, but do not execute a new action through that lock.
    if(!f.available && !observing && phase!=Phase::Idle)return;
    if(phase==Phase::Restore) {
        if(nextRequest && nextRequest->use) {
            // A return animation already started must finish normally. Do not
            // begin another return step before executing the next quick use.
            if(pending!=GearAction::None){MoveGear(saved,f,now,o,g);return;}
            if(f.idle){phase=Phase::Next;StartNext(f,now,o,g);}
            return;
        }
        if(MoveGear(saved,f,now,o,g)) {
            std::optional<Preview> selectedPreview;
            if(nextRequest) {
                const auto request=*nextRequest;nextRequest.reset();
                const int slot=g.ResolveSlot(request.target,request.slot);
                const int before=SelectionIndex(f,request.target);
                if(slot>=0 && g.Select(request.target,slot)) {
                    const int index=request.target==Target::Items?0:1;
                    ownedSelection[index]=slot;selectionOverridden[index]=true;
                    if(request.restoreSelection)selectedPreview=Preview{f.player,f.inventory,request.target,request.slot,request.binding,before,slot,now};
                } else g.Report("Buffered selection skipped: its equipped slot is unavailable.");
            }
            RestoreSelections(f,g);
            g.Report("Quick-use chain finished; the initial weapon pose is restored.");Cancel(g);
            preview=selectedPreview;
        }
        return;
    }
    if(phase==Phase::Next) {
        if(f.idle)StartNext(f,now,o,g);
        return;
    }
    if(phase==Phase::Preparing) {
        if(f.spellIndex!=spellSlot || f.manualSelection[1]) {
            g.Report("Automatic cast cancelled: selected spell changed.");g.ChangeGear(GearAction::None);nextRequest.reset();phase=Phase::Restore;return;
        }
        if(!MoveGear(castingPose,f,now,o,g))return;
        if(Expired(now,began,o.prepareTimeoutMs)) {
            g.Report("Cast preparation timed out.");FinishUse();return;
        }
        if(g.Cast(hand,activeRequest && activeRequest->manualUse?activeRequest->command:0)){phase=Phase::AwaitStart;began=now;settled=0;}
        return;
    }
    if(phase==Phase::AwaitStart) {
        if(f.spellIndex!=spellSlot || f.manualSelection[1]) {
            activeRequest.reset();
            if(CastingAnimation(spell,f.animation) || CastingAnimation(spell,f.animationAlt) || !f.idle){phase=Phase::Casting;settled=0;}
            else FinishUse();
            return;
        }
        // Charged/channelled actions may lock input before entering a listed
        // SpellParam animation. Stop renewing press edges once startup engages.
        if(CastingAnimation(spell,f.animation) || CastingAnimation(spell,f.animationAlt) || !f.idle){phase=Phase::Casting;settled=0;return;}
        if(Expired(now,began,o.startTimeoutMs)){g.Report("The game did not start the requested spell.");FinishUse();}
        return;
    }
    if(phase==Phase::Casting) {
        if(CastingAnimation(spell,f.animation) || CastingAnimation(spell,f.animationAlt) || !f.idle)settled=0;
        else if(++settled>=2)FinishUse();
        return;
    }
    if(phase==Phase::PreparingItem) {
        if(f.itemIndex!=itemSlot || f.manualSelection[0]) {
            g.Report("Automatic item use cancelled: selected item changed.");nextRequest.reset();activeRequest.reset();phase=Phase::Restore;return;
        }
        if(f.idle && f.itemReady){g.UseItem();phase=Phase::AwaitItem;began=now;settled=0;}
        return;
    }
    if(phase==Phase::AwaitItem) {
        // Item animations do not share the selected SpellParam animation list.
        // Some held items never set those locks. Keep their selection and
        // command owned until release, without repeating the initial use.
        if(!f.idle || (enabled && activeRequest && f.quickUseHeld)){phase=Phase::UsingItem;settled=0;return;}
        if(Expired(now,began,o.startTimeoutMs)){g.Report("No item action startup was observed.");FinishUse();}
        return;
    }
    if(phase==Phase::UsingItem) {
        if(!f.idle || (enabled && activeRequest && f.quickUseHeld))settled=0;
        else if(++settled>=2)FinishUse();
        return;
    }
    if(!r || !enabled)return;
    if(!r->use && f.available && f.idle) {
        preview.reset();
        if(f.available) {
            const int slot=g.ResolveSlot(r->target,r->slot);
            const int before=SelectionIndex(f,r->target);
            if(slot>=0 && g.Select(r->target,slot) && r->restoreSelection)
                preview=Preview{f.player,f.inventory,r->target,r->slot,r->binding,before,slot,now};
        }
        return;
    }
    if(r->target==Target::Off)return;
    // Save the base loadout once for the entire chain, including requests added
    // while preparing, using an item, casting, or finishing a return animation.
    originalSelection=ownedSelection={f.itemIndex,f.spellIndex};restoreSelection={};selectionOverridden={};
    if(preview && preview->player==f.player && preview->inventory==f.inventory &&
       preview->target==r->target && preview->slot==r->slot && preview->binding==r->binding &&
       now>=preview->when && now-preview->when<=o.doubleTapMs && SelectionIndex(f,r->target)==preview->selected)
        originalSelection[r->target==Target::Items?0:1]=preview->before;
    preview.reset();
    player=f.player;inventory=f.inventory;saved=owned=f.pose;gear=f.gear;
    pending=GearAction::None;nextRequest=*r;phase=Phase::Next;
    if(f.idle && f.available)StartNext(f,now,o,g);
}
}
