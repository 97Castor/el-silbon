// world.exe ElSilbon.asi <scene> <seed> [frames.csv]: see world.cpp, which is the ViceHook.dll beside this program
#include <windows.h>

int wmain(int count, wchar_t** words) {
    auto run = reinterpret_cast<int (*)(int, wchar_t**)>(GetProcAddress(LoadLibraryA("ViceHook.dll"), "world_run"));
    return run ? run(count, words) : 2;
}
