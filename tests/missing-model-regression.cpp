#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>
namespace RE {
template<class T>using NiPointer=std::shared_ptr<T>;
struct NiTransform {};
struct NiNode;
struct NiAVObject {
 std::string name;NiTransform world;bool culled=false;
 virtual ~NiAVObject()=default;
 virtual NiNode* AsNode(){return nullptr;}
 virtual const void* GetRTTI()const{return reinterpret_cast<const void*>(1);}
 void SetAppCulled(bool v){culled=v;}
};
struct NiNode:NiAVObject {
 std::vector<NiPointer<NiAVObject>> children;
 NiNode* AsNode()override{return this;}
 auto& GetChildren(){return children;}
};
using BSFadeNode=NiNode;
struct BSShaderProperty {BSFadeNode* fadeNode=nullptr;};
struct NiSkinData {std::uint32_t count=0;std::uint32_t GetBoneCount()const{return count;}};
struct NiSkinInstance {NiPointer<NiSkinData> skinData;NiAVObject* rootParent=nullptr;NiAVObject** bones=nullptr;const NiTransform** boneWorldTransforms=nullptr;};
struct BSGeometry:NiAVObject {
 struct Data {NiPointer<BSShaderProperty> shaderProperty;NiPointer<NiSkinInstance> skinInstance;} data;
 auto& GetGeometryRuntimeData(){return data;}
};
struct BSFlattenedBoneTree:NiNode {
 struct Bone {NiTransform world;};
 struct Data {Bone* boneEntries=nullptr;std::uint32_t numBones=0;} data;
 auto& GetRuntimeData(){return data;}
};
namespace BSVisit {
enum class BSVisitControl{kContinue,kStop};
template<class F>void TraverseScenegraphObjects(NiAVObject* root,F visit){
 if(!root || visit(root)==BSVisitControl::kStop)return;
 if(auto* node=root->AsNode())for(auto& c:node->children)TraverseScenegraphObjects(c.get(),visit);
}
template<class F>void TraverseScenegraphGeometries(NiAVObject* root,F visit){
 TraverseScenegraphObjects(root,[&](NiAVObject* o){if(auto* g=dynamic_cast<BSGeometry*>(o))return visit(g);return BSVisitControl::kContinue;});
}
}
struct TESObjectARMO {std::uint32_t id=0;std::uint32_t GetFormID()const{return id;}};
struct TESNPC {TESObjectARMO* skin=nullptr;};
struct RACE_DATA {enum class Flag{kFaceGenHead};};
struct TESRace {
 struct Data {struct Flags {bool face=false;bool any(RACE_DATA::Flag)const{return face;}} flags;} data;
 TESObjectARMO* skin=nullptr;
};
struct Actor {TESNPC* base=nullptr;TESRace* race=nullptr;TESNPC* GetActorBase(){return base;}TESRace* GetRace(){return race;}std::uint32_t GetFormID()const{return 10;}};
}
template<class T,class U>T netimmerse_cast(U* value){return dynamic_cast<T>(value);}
namespace logger {template<class... T>void info(const char*,T...) {}}
#include "missing-head-production.inc"
namespace DovahHub {
#include "creature-skins-production.inc"
std::vector<RE::TESObjectARMO*> tried;
RE::TESObjectARMO* successful=nullptr;
RE::NiPointer<RE::NiNode> LoadCreatureSkin(RE::Actor*,RE::TESObjectARMO* skin){
 tried.push_back(skin);return skin==successful ? std::make_shared<RE::NiNode>() : nullptr;
}
#include "creature-fallback-production.inc"
}
struct Scene {
 RE::NiNode root;
 std::shared_ptr<RE::NiNode> face=std::make_shared<RE::NiNode>();
 std::shared_ptr<RE::BSGeometry> head=std::make_shared<RE::BSGeometry>(),hair=std::make_shared<RE::BSGeometry>(),armor=std::make_shared<RE::BSGeometry>();
 Scene(){root.name="root";face->name="face";head->name="head";hair->name="hair";armor->name="armor";
  face->children={head,hair};root.children={face,armor};
  for(auto* g:{head.get(),hair.get(),armor.get()})g->data.shaderProperty=std::make_shared<RE::BSShaderProperty>();
 }
};
int main(){
 RE::TESObjectARMO humanoid{1},beast{2};RE::TESNPC npc{&humanoid};RE::TESRace race;race.skin=&beast;RE::Actor actor{&npc,&race};
 using namespace DovahHub;
 successful=&beast;CHECK(LoadCreaturePreview(&actor));CHECK((tried==std::vector<RE::TESObjectARMO*>{&humanoid,&beast}));
 tried.clear();successful=&humanoid;CHECK(LoadCreaturePreview(&actor));CHECK(tried.size()==1);
 tried.clear();race.skin=&humanoid;successful=nullptr;CHECK(!LoadCreaturePreview(&actor));CHECK(tried.size()==1);
 tried.clear();npc.skin=nullptr;race.skin=nullptr;CHECK(!LoadCreaturePreview(&actor));CHECK(tried.empty());
 race.skin=&beast;successful=&beast;CHECK(LoadCreaturePreview(&actor));
 tried.clear();race.data.flags.face=true;CHECK(!LoadCreaturePreview(&actor));CHECK(tried.empty());
 CHECK(!LoadCreaturePreview(nullptr));
 Scene live,copy;
 CHECK(PrivateFaceInCopy(&live.root,&copy.root,live.face.get())==copy.face.get());
 copy.head->data.shaderProperty=live.head->data.shaderProperty;
 CHECK(!PrivateFaceInCopy(&live.root,&copy.root,live.face.get()));CHECK(!live.head->culled);
 copy.head->data.shaderProperty=std::make_shared<RE::BSShaderProperty>();
 copy.root.children.push_back(live.armor);
 CHECK(!PrivateFaceInCopy(&live.root,&copy.root,live.face.get()));copy.root.children.pop_back();
 RE::NiNode absent;CHECK(!PrivateFaceInCopy(&live.root,&copy.root,&absent));
 copy.face->name="different";CHECK(!PrivateFaceInCopy(&live.root,&copy.root,live.face.get()));copy.face->name="face";
 CHECK(FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));
 auto sourceSkin=std::make_shared<RE::NiSkinInstance>();auto skin=std::make_shared<RE::NiSkinInstance>();
 sourceSkin->skinData=skin->skinData=std::make_shared<RE::NiSkinData>();skin->skinData->count=1;
 std::array<RE::NiAVObject*,1> sourceBones{live.face.get()},copyBones{copy.face.get()};
 std::array<const RE::NiTransform*,1> sourceTransforms{&live.face->world},copyTransforms{&copy.face->world};
 sourceSkin->bones=sourceBones.data();sourceSkin->boneWorldTransforms=sourceTransforms.data();sourceSkin->rootParent=&live.root;
 skin->bones=copyBones.data();skin->boneWorldTransforms=copyTransforms.data();skin->rootParent=&copy.root;
 live.head->data.skinInstance=sourceSkin;copy.head->data.skinInstance=skin;
 CHECK(FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));
 copy.head->data.skinInstance=sourceSkin;CHECK(!FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));copy.head->data.skinInstance=skin;
 skin->bones=sourceBones.data();CHECK(!FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));skin->bones=copyBones.data();
 skin->boneWorldTransforms=sourceTransforms.data();CHECK(!FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));skin->boneWorldTransforms=copyTransforms.data();
 copyBones[0]=live.face.get();CHECK(!FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));copyBones[0]=copy.face.get();
 copyTransforms[0]=&live.face->world;CHECK(!FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));copyTransforms[0]=&copy.face->world;
 skin->rootParent=&live.root;CHECK(!FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));skin->rootParent=&copy.root;
 copy.head->data.shaderProperty->fadeNode=&live.root;CHECK(!FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));copy.head->data.shaderProperty->fadeNode=&copy.root;
 auto tree=std::make_shared<RE::BSFlattenedBoneTree>();RE::BSFlattenedBoneTree::Bone flatBone;tree->data={&flatBone,1};copy.root.children.push_back(tree);
 copyTransforms[0]=&flatBone.world;CHECK(FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));
 auto sourceTree=std::make_shared<RE::BSFlattenedBoneTree>();sourceTree->data={&flatBone,1};live.root.children.push_back(sourceTree);
 CHECK(!FaceSkinIsPrivate(&live.root,&copy.root,copy.face.get()));live.root.children.pop_back();
 copy.head->culled=copy.hair->culled=copy.face->culled=true;
 CHECK(KeepOnlyFaceGeometry(&copy.root,copy.face.get()));CHECK(!copy.head->culled && !copy.hair->culled && !copy.face->culled && copy.armor->culled);
 CHECK(!live.head->culled && !live.armor->culled && sourceBones[0]==live.face.get() && sourceTransforms[0]==&live.face->world);
 RE::NiNode empty;copy.armor->culled=false;CHECK(!KeepOnlyFaceGeometry(&copy.root,&empty));CHECK(!copy.armor->culled);
 std::cout<<"PASS transformed-race skin fallback, exact face isolation, private shaders/skin links, flattened bones and source immutability\n";
}
