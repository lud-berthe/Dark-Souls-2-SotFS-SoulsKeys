#pragma once
#include "Engine.hpp"
#include <windows.h>
#include <filesystem>
#include <string>
namespace hk {
struct Key {unsigned code{};bool scan{};};
struct Binding {std::vector<Key> keys;Target target{};int slot{};bool useOnSinglePress=false,restorePreviousSelection=true;};
struct Config {bool enabled=true;Options options;std::vector<Binding> bindings;};
std::optional<Config> LoadConfig(const std::filesystem::path&,std::string&);
bool Foreground();
bool PhysicalKeyDown(Key,std::span<const uint8_t>,HKL);
std::vector<uint8_t> BindingStates(const Config&,std::span<const uint8_t>,HKL);
Request PressBinding(const Binding&,Tap&,int,uint64_t,uint64_t);
class Input {
    std::vector<Edge> edges;
    std::vector<uint64_t> presses;
    Tap tap;
    uint64_t last{},serial{};
public:
    std::optional<Request> Poll(const Config&,bool,uint64_t,std::span<const uint8_t>);
    std::optional<Request> Sample(const Config&,std::span<const uint8_t>,bool,uint64_t);
    bool Held(int binding,uint64_t press) const;
};
}
