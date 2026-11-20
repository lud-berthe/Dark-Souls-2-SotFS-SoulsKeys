#pragma once
#include "Config.hpp"
#include "Image.hpp"
namespace hk {
using PadUpdate=void(*)(void*,void*);
using GearCommit=void(*)(void*,int,int,bool);
using MapInput=void(*)(void*,void*,void*);
using HudItemRead=bool(*)(uintptr_t,void*);
using HudSpellUpdate=void(*)(uintptr_t,uintptr_t);
extern PadUpdate originalPad;
extern MapInput originalMap;
extern GearCommit originalGearCommit;
extern HudItemRead originalHudItem;
extern HudSpellUpdate originalHudSpell;
bool HudItemHook(uintptr_t,void*);
void HudSpellHook(uintptr_t,uintptr_t);
void GearCommitHook(void*,int,int,bool);
extern Targets targets;
extern Config config;
void PadHook(void*,void*);
void MapHook(void*,void*,void*);
void Log(const char*);
}
