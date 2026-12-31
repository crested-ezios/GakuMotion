// Exercise the real owner search and reuse paths against synthetic Unity objects.
#include "GkInjectionPolicy.hpp"
#include "GkExactMethod.hpp"
#include <cassert>
#include <chrono>
#include <climits>
#include <cstdio>
#include <string>

namespace mock {
using namespace GakuMotion::injection;
int current, active, count, getGo, getScene, loaded, name, findAll, byId, getId;
int photoType, liveType, sceneType, otherType, singleton, first, second, photo;
void* live=&first;
void* currentRoot=nullptr;
int searches=0, lookups=0, frame=1, scenes=3, instance=-405, ownerScene=94;
bool enabled=true, resident=true, stable=true, activePhoto=false, duplicate=false, pageOpen=false;
struct Array { char header[32]; void* item; } photos{}, lives{};
void* klass(void* obj){
    if(obj==&photo)return &photoType;
    if(obj==&ownerScene)return &sceneType;
    if(obj==&first || obj==&second)return &liveType;
    return &otherType;
}
void* invoke(const void* method,void* obj,void** args,void**){
    if(method==&current)return currentRoot;
    if(method==&getGo)return obj;
    if(method==&getScene)return &ownerScene;
    if(method==&loaded)return &resident;
    if(method==&active)return &enabled;
    if(method==&name)return &name;
    if(method==&count)return &scenes;
    if(method==&getId)return &instance;
    if(method==&byId){++lookups;return *static_cast<int*>(args[0])==instance ? live : nullptr;}
    if(method==&findAll){
        ++searches;
        assert(!*static_cast<bool*>(args[1]));
        if(args[0]==&photoType){photos.item=activePhoto ? &photo : nullptr;return &photos;}
        assert(args[0]==&liveType);
        lives.item=enabled && resident ? live : nullptr;return &lives;
    }
    return nullptr;
}
void* identity(void* p){return p;}
}
namespace StageLoader {
using Handle=void*;
using namespace mock;
GakuMotion::ExactMethodMetadata metadata;
void *goClass=&otherType,*componentClass=&otherType;
void *goScene=&getScene,*componentGo=&getGo,*sceneName=&name,*sceneLoaded=&loaded;
void *findAll=&mock::findAll,*instanceId=&getId,*findByInstanceId=&byId;
auto newHandle=+[](void* o,bool){return o;};
auto freeHandle=+[](void*){};
auto valueSize=+[](void*,uint32_t*){return sizeof(int);};
auto assignable=+[](void*,void*){return true;};
auto arrayLength=+[](void* o){return o==&photos ? int(photos.item!=nullptr) : duplicate?2:int(lives.item!=nullptr);};
void* Invoke(const void* m,void* o=nullptr,void** a=nullptr){return mock::invoke(m,o,a,nullptr);}
int ReadInt(const void* m,void* o){auto v=static_cast<int*>(Invoke(m,o));return v?*v:0;}
bool ReadBool(const void* m,void* o){auto v=static_cast<bool*>(Invoke(m,o));return v&&*v;}
}
struct {void* sceneClass=&mock::liveType;} g_liveApi;
struct {
    decltype(&mock::invoke) invoke=mock::invoke;
    decltype(&mock::klass) objectClass=mock::klass;
    void* InstanceField(void*,const char*,int){return mock::pageOpen?nullptr:&mock::photo;}
    void (*readField)(void*,void*,void*)=[](void*,void*,void* v){*static_cast<void**>(v)=nullptr;};
} g_faceRuntime;
struct {decltype(&mock::identity) unbox=mock::identity;} g_safeBones;
auto il2cpp_class_get_type=&mock::identity,il2cpp_type_get_object=&mock::identity;
void* g_gameAssembly{};
void* GetProcAddress(void*,const char*){return nullptr;}
void* FindClass(const char*,const char*,const char*){return nullptr;}
bool ProtectionOnUnityThread(){return true;}
bool g_activeSceneVerified=true;
int g_verifiedActiveSceneHandle=15;
auto g_faceUnityFrame=+[]{return mock::frame;};
std::string Il2CppStringToUtf8(void*){return mock::activePhoto?"Photography":"Live";}
namespace StageInterop { bool OwnsPhotographyBackground(){return false;} }
struct GakuStageStatusSnapshot {};
struct GakuStageServiceV1 { int apiVersion;size_t structSize;bool (*GetStatus)(GakuStageStatusSnapshot*); };
constexpr int kGakuStageApiVersion=1,GAKU_OK=0;
namespace GakuMotion::host {
struct {void* hostContext; int (*queryService)(void*,const char*,int,size_t,void*);} api{};
}
namespace GakuMotion::capture {
void *topScreenMetadata{},*costumeClass{};
bool IsPageStable(){return mock::stable;}
bool IsCurrentCostumePage(void*){return false;}
}
namespace GakuMotion::stage_load {
using namespace injection;
struct Receipt {void Observe(OwnerSnapshot){}} receipt;
template<class F> Context ResolvePreview(Receipt&,OwnerSnapshot o,const std::string& s,const std::string& n,F){
    return PreviewContext(n,s,o);
}
}
#include "GkSceneOwnerRuntime.hpp"

int main(){
    using namespace SceneOwnerRuntime;
    using namespace mock;
    ready=true;photoClass=&photoType;sceneClass=&sceneType;currentPresenter=&current;
    handleTarget=identity;activeInHierarchy=&active;loadedSceneCount=&count;
    className=classNamespace=+[](void*)->const char*{return "presenter";};
    const char* bg="env_3d_live_test";
    auto read=[&]{return Read(bg,false,true);};
    auto start=read();
    assert(start.owner.Valid()&&start.livePresenter==&first&&start.context==Context::Unknown);
    for(int i=0;i<600;++i){
        ++frame;
        for(int callback=0;callback<3;++callback){
            auto sample=read();
            assert(sample.owner.SameOwner(start.owner)&&sample.livePresenter==&first&&sample.context==Context::Unknown);
        }
    }
    assert(searches==2&&lookups==1800);
    puts("600 frames / 1801 reads: 2 global searches; 1800 verified ID lookups");
    ++g_verifiedActiveSceneHandle;read();assert(searches==4);
    ++scenes;read();assert(searches==6);
    stable=false;read();assert(searches==8);
    live=&second;
    auto changed=read();assert(changed.livePresenter==&second&&searches==10&&!changed.owner.SameOwner(start.owner));
    ++ownerScene;read();assert(searches==12);
    ++instance;read();assert(searches==14);
    enabled=false;assert(!read().owner.Valid()&&!liveLookup.instance);
    ++frame;enabled=true;assert(read().owner.Valid());
    resident=false;assert(!read().owner.Valid()&&!liveLookup.instance);
    ++frame;resident=true;assert(read().owner.Valid());
    duplicate=true;
    assert(!Read(bg,true,true).owner.Valid()&&!liveLookup.instance);
    ++frame;duplicate=false;auto viewing=read();
    assert(LiveTakeoverContext(viewing.owner,viewing.owner.presenterIdentity,ownerScene,true,true,true,true)==Context::Live);
    assert(LiveTakeoverContext(viewing.owner,start.owner.presenterIdentity,ownerScene,true,true,true,true)==Context::Unknown);
    auto before=searches;
    assert(Read(bg,false,false).livePresenter==&second&&!liveLookup.instance&&searches==before+2);
    assert(read().owner.Valid());
    currentRoot=&singleton;
    assert(!read().livePresenter&&!liveLookup.instance);
    currentRoot=nullptr;++frame;assert(read().livePresenter);
    activePhoto=true;++scenes;
    assert(!read().livePresenter&&!liveLookup.instance);
    assert(Read("Photography").context==Context::Photography);
    pageOpen=true;assert(Read("Photography").context==Context::Unknown);
    pageOpen=false;assert(Read("Photography").context==Context::Photography);
    activePhoto=false;assert(Read("Live",false,true).livePresenter&&liveLookup.instance);
    StageLoader::findByInstanceId=nullptr;
    assert(Read("Live",false,true).livePresenter&&!liveLookup.instance);
    StageLoader::findByInstanceId=&byId;
    assert(Read("Live",false,true).livePresenter&&liveLookup.instance);
    Shutdown();assert(!liveLookup.instance&&!photoRoot&&!typeHandle&&!liveTypeHandle);
    puts("Live owner, takeover boundaries, unload, replacement, missing API and Photo checks passed");
}
