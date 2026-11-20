#include <cstdio>
#include <exception>
namespace hk {void TestNative();void Log(const char*){}}
int main(){try{hk::TestNative();std::puts("PASS native memory adapter, slot indices, parameter lookup, hand routing, magic-only predicate and release");return 0;}catch(const std::exception& e){std::printf("FAIL %s\n",e.what());return 1;}}
