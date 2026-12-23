// SPDX-License-Identifier: MIT
#include <cassert>
#include <cstdint>
#include <unordered_map>
#include <vector>
struct Object { int id; bool active=true; Object* parent=nullptr; };
struct Entry { uint64_t token; Object* actor; int instanceId; };
struct Registry {
    std::vector<Entry> entries;
    auto& Entries(){return entries;}
    int Epoch(){return 1;}
    Object* Resolve(uint64_t token,int){for(auto a:entries)if(a.token==token)return a.actor;return nullptr;}
};
struct Owner {bool Valid(){return true;}} g_sceneOwner;
bool g_activeSceneVerified=true, fail=false;
struct Host {void (*logInfo)(const char*,...)=nullptr;} g_hostContext;
namespace StudioRuntime {struct Context{bool allowed=true;}; Context Current(){return {};}}
namespace GakuMotion {
namespace VisualHandoff {bool Requested(){return false;}}
struct Core {
    Registry sceneActorRegistry;
    struct {bool live=false;} performancePanel;
    bool captureSuspended=false;
    struct Policy {int captureDepth=0; Policy Read(){return *this;}} injectionPolicy;
    struct {struct {Object* targetActor=nullptr;}controller;}player;
    uint64_t bound=0;
    bool HasMotionBinding(uint64_t t){return t==bound;}
    bool InjectionAllowed(){return true;}
};}
namespace StageLoader {
using Handle=Object*;
int instanceId=1,setActive=1,activeSelf=1,componentGo=1;
int ReadInt(int,Object* o){return o->id;}
Object* Invoke(int,Object* o){return o;}
int handles=0;
Handle newHandle(Object* o,bool){++handles;return o;}
void freeHandle(Handle){--handles;}
}
namespace CameraBridge {bool IsAlive(Object* o){return o!=nullptr;}}
Object* HelperGetComponentTransform(Object* o){return o;}
Object* g_getParentNative(Object* o){return o->parent;}
namespace ModelRendererMask {
auto Target(){return +[](Object* o){return o;};}
bool ReadBool(int,Object* o,bool& b){b=o->active;return true;}
bool WriteBool(int,int,Object* o,bool b){if(fail)return false;o->active=b;return true;}
}
#include "../src/plugin/GkHiddenRest.inl"
int main(){
    Object a{1},b{2},c{3,false};
    GakuMotion::Core core;
    core.sceneActorRegistry.entries={{1,&a,1},{2,&b,2},{3,&c,3}};
    core.player.controller.targetActor=&a;
    auto tick=[&]{HiddenRest::Sync(core,[](auto t){return t!=1;});};
    tick();tick();
    assert(a.active && !b.active && !c.active && StageLoader::handles==1);
    fail=true;
    assert(!HiddenRest::Wake(2) && StageLoader::handles==1);
    fail=false;
    assert(HiddenRest::Wake(2) && b.active && !c.active);
    tick();core.bound=2;tick();assert(b.active);
    core.bound=0;core.performancePanel.live=true;tick();assert(b.active);
    core.performancePanel.live=false;a.parent=&b;tick();assert(b.active);
    a.parent=nullptr;tick();assert(!b.active);
    core.captureSuspended=true;tick();assert(b.active);
    core.captureSuspended=false;tick();assert(HiddenRest::Wake(2,true) && !b.active);
    assert(StageLoader::handles==0);
}
