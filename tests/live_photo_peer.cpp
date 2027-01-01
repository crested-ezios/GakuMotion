// Compile twice as mock plugins, then as the host. No Unity or headset required.
#include <windows.h>
#include <cassert>
#include <string>
#ifdef MOCK_PLUGIN
#include "../src/LivePhotoPeer.hpp"
using namespace LivePhotoPeer;
static void original(void* s, void*) { *static_cast<std::string*>(s) += 'N'; }
static void around(void* s, void* m, Next next) {
    auto& trace = *static_cast<std::string*>(s);
#ifdef VRIFY_LIVE_PHOTO
    trace += 'V'; next(s,m); trace += 'v';
#else
    trace += 'M'; if (!m) next(s,m); trace += 'm';
#endif
}
static void inner(void* s, void* m) {
#ifdef VRIFY_LIVE_PHOTO
    dispatch(s,m,original);
#else
    around(s,m,original);
#endif
}
extern "C" __declspec(dllexport) bool test(int action, void* arg) {
    switch (action) {
    case 0: reset(); return true;
    case 1: case 2: return connect(arg, around, [=] { return action == 1; });
    case 3: return available();
    default:
#ifdef VRIFY_LIVE_PHOTO
        around(arg, action == 5 ? arg : nullptr, inner);
#else
        dispatch(arg, action == 5 ? arg : nullptr, inner);
#endif
        return true;
    }
}
#else
int main() {
    using Test = bool (*)(int, void*);
    auto load = [](const wchar_t* name) {
        auto module = LoadLibraryW(name);
        assert(module);
        return reinterpret_cast<Test>(GetProcAddress(module,"test"));
    };
    auto motion = load(L"GakuMotion.dll"), vr = load(L"GakuVRify.dll");
    assert(motion && vr);
    int target{}, other{};
    for (auto first : {motion, vr}) {
        auto second = first == motion ? vr : motion;
        assert(!first(2,&target));
        assert(first(1,&target));
        std::string trace;
        first(4,&trace);
        assert(trace == (first == motion ? "MNm" : "VNv"));
        assert(!second(2,&other));
        assert(second(2,&target));
        assert(first(3,nullptr) && second(3,nullptr));
        trace.clear();
        first(4,&trace); first(4,&trace); first(5,&trace);
        assert(trace == "VMNmvVMNmvVMmv");
        second(0,nullptr);
        trace.clear(); first(4,&trace);
        assert(trace == (first == motion ? "MNm" : "VNv"));
        assert(second(2,&target));
        first(0,nullptr);
        assert(!second(3,nullptr));
        second(0,nullptr);
    }
}
#endif
