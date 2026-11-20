#pragma once
#include <windows.h>
#include <cstddef>
#include <span>
#include <string>
namespace hk {
struct Targets {
    uintptr_t base{},root{};
    void *pad{},*map{},*equip{},*selectAttack{},*itemCache{},*spellRow{},*canUse{},*refreshSpell{},*grip{},*attackMotion{},*gearCommit{},*menuBlocked{},*playerControl{},*paramRow{},*setGrip{};
    void *hudItem{},*hudSpell{},*hudSpellCount{};
    uintptr_t hudItemCaller{};
    uintptr_t keyboardRoot{},keyboardVtable{};
};
bool Resolve(std::span<const std::byte>,uintptr_t,Targets&,std::string&);
}
