#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>
namespace RE {
struct NiMatrix3 {
    float entry[3][3]{{1,0,0},{0,1,0},{0,0,1}};
    NiMatrix3 Transpose() const { NiMatrix3 t; for(int r=0;r<3;r++)for(int c=0;c<3;c++)t.entry[r][c]=entry[c][r];return t; }
    NiMatrix3 operator*(const NiMatrix3& b) const { NiMatrix3 t;for(int r=0;r<3;r++)for(int c=0;c<3;c++){t.entry[r][c]=0;for(int k=0;k<3;k++)t.entry[r][c]+=entry[r][k]*b.entry[k][c];}return t; }
};
struct NiTransform { NiMatrix3 rotate; NiTransform operator*(const NiTransform& b) const { return {rotate*b.rotate}; } };
struct NiNode;
struct NiAVObject { NiTransform world; };
struct Bone { NiTransform skinToBone; };
struct SkinData { Bone* boneData=nullptr; std::uint32_t count=0; std::uint32_t GetBoneCount() const{return count;} };
template<class T> struct Ptr { T* p=nullptr; T* get() const{return p;} };
struct Skin { Ptr<SkinData> skinData; NiAVObject** bones=nullptr; };
struct BSGeometry { bool hidden=false; struct Data {Ptr<Skin> skinInstance;} data; bool GetAppCulled()const{return hidden;} Data& GetGeometryRuntimeData(){return data;} };
struct NiNode:NiAVObject { NiAVObject* head=nullptr; std::vector<BSGeometry*> shapes; };
// Named by declarations the production block carries along (the hair tint), never called here.
struct NiColor { float red=0, green=0, blue=0; };
struct Actor;
namespace BSVisit {
enum class BSVisitControl{kContinue,kStop};
template<class F> void TraverseScenegraphGeometries(NiNode* n,F f){for(auto* g:n->shapes)if(f(g)==BSVisitControl::kStop)break;}
}
}
RE::NiAVObject* FindHeadBone(RE::NiNode* n){return n->head;}
#include "family-facing-production.inc"
RE::NiMatrix3 yaw(float a){RE::NiMatrix3 m; m.entry[0][0]=m.entry[1][1]=std::cos(a);m.entry[0][1]=-std::sin(a);m.entry[1][0]=std::sin(a);return m;}
bool near(const RE::NiMatrix3& a,const RE::NiMatrix3& b){for(int r=0;r<3;r++)for(int c=0;c<3;c++)if(std::abs(a.entry[r][c]-b.entry[r][c])>0.0001f)return false;return true;}
int main(){
    RE::NiNode root; RE::NiAVObject head;root.head=&head;
    RE::Bone bone;RE::SkinData data{&bone,1};RE::NiAVObject* bones[]{&head};RE::Skin skin{{&data},bones};RE::BSGeometry shape;shape.data.skinInstance.p=&skin;root.shapes={&shape};
    // World heading, look turn and authored bone basis are independent.
    for(float heading:{0.f,1.5707963f,3.1415926f,-1.5707963f})for(float look:{0.f,.4f,-.7f}){
        const auto basis=yaw(.6f);bone.skinToBone.rotate=basis.Transpose();
        root.world.rotate=yaw(heading);head.world.rotate=root.world.rotate*yaw(look)*basis;
        const auto savedRoot=root.world.rotate,savedHead=head.world.rotate;
        auto result=PlayerHeadPortraitRotation(&root);
        CHECK(near(result*yaw(look),RE::NiMatrix3{}));
        CHECK(near(savedRoot,root.world.rotate)&&near(savedHead,head.world.rotate));
        // Reusing a previously placed copy must not accumulate rotation.
        root.world.rotate=yaw(-.8f);head.world.rotate=root.world.rotate*yaw(look)*basis;
        CHECK(near(result,PlayerHeadPortraitRotation(&root)));
    }
    root.head=nullptr;CHECK(near(PlayerHeadPortraitRotation(&root),RE::NiMatrix3{}));root.head=&head;
    shape.hidden=true;CHECK(near(PlayerHeadPortraitRotation(&root),RE::NiMatrix3{}));shape.hidden=false;
    skin.bones=nullptr;CHECK(near(PlayerHeadPortraitRotation(&root),RE::NiMatrix3{}));skin.bones=bones;
    data.boneData=nullptr;CHECK(near(PlayerHeadPortraitRotation(&root),RE::NiMatrix3{}));data.boneData=&bone;
    head.world.rotate.entry[0][0]=std::numeric_limits<float>::quiet_NaN();CHECK(near(PlayerHeadPortraitRotation(&root),RE::NiMatrix3{}));
    std::cout<<"PASS production player-head facing: headings, look turns, bind basis, cached placement, absent/hidden/invalid skin, no input writes\n";
}
