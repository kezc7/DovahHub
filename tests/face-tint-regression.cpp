#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include <type_traits>

namespace logger {
    template<class... T> void info(const char*, const T&...) {}
    template<class... T> void warn(const char*, const T&...) {}
}
namespace RE {
    struct NiTexture : std::enable_shared_from_this<NiTexture> { virtual ~NiTexture()=default; };
    template<class T> struct NiPointer : std::shared_ptr<T> {
        using Base=std::shared_ptr<T>;
        using Base::Base;
        using Base::operator=;
        NiPointer()=default;
        NiPointer(const Base& value) : Base(value) {}
        void reset() { Base::reset(); }
        void reset(T* value) {
            // Match NiPointer's shared intrusive ownership, not a new owner.
            if constexpr(std::is_base_of_v<NiTexture,T>)
                Base::operator=(std::static_pointer_cast<T>(value->shared_from_this()));
            else Base::reset(value);
        }
    };
    struct Name { std::string value; const char* c_str() const { return value.c_str(); } };
    struct GPU { void* resourceView=this; };
    struct NiSourceTexture : NiTexture {
        Name name; GPU* rendererTexture=nullptr;
        NiSourceTexture(Name value,GPU* resource) : name(std::move(value)),rendererTexture(resource) {}
    };
    struct BSTextureSet {
        enum Texture : std::uint32_t { kDiffuse=0, kNormal=1, kMultilayer=6, kTotal=9 };
        std::array<std::string,kTotal> paths;
        virtual ~BSTextureSet()=default;
        const char* GetTexturePath(Texture slot) { return paths[slot].c_str(); }
        void SetTexturePath(Texture slot,const char* path) { paths[slot]=path; }
    };
    struct BSShaderTextureSet : BSTextureSet { static BSShaderTextureSet* Create() { return new BSShaderTextureSet; } };
    struct BSShaderMaterial { enum class Feature { kFaceGen, kFaceGenRGBTint, kHairTint }; };
    GPU gpu;
    bool failGPU=false;
    bool fallbackGPU=false;
    bool failLoad=false;
    bool failView=false;
    int textureLoads=0;
    struct BSShaderManager {
        static void GetTexture(const char* path,bool demand,NiPointer<NiTexture>& out,bool height) {
            CHECK(demand && !height); ++textureLoads;
            gpu.resourceView=failView ? nullptr : &gpu;
            if(!failLoad) out=std::make_shared<NiSourceTexture>(Name{fallbackGPU ? "purple fallback" : path},failGPU ? nullptr : &gpu);
        }
    };
    struct BSLightingShaderMaterialBase {
        BSShaderMaterial::Feature feature=BSShaderMaterial::Feature::kFaceGen;
        NiPointer<BSTextureSet> set=std::make_shared<BSTextureSet>();
        NiPointer<NiSourceTexture> diffuseTexture;
        NiPointer<NiSourceTexture> normalTexture;
        NiPointer<NiSourceTexture> rimSoftLightingTexture;
        NiPointer<NiSourceTexture> specularBackLightingTexture;
        std::uint32_t hashKey=42;
        int clearCount=0;
        virtual ~BSLightingShaderMaterialBase()=default;
        virtual BSLightingShaderMaterialBase* Create()=0;
        virtual void CopyMembers(BSLightingShaderMaterialBase*)=0;
        virtual void ClearTextures()=0;
        virtual void OnLoadTextureSet(int,BSTextureSet*)=0;
        BSShaderMaterial::Feature GetFeature() const { return feature; }
        NiPointer<BSTextureSet> GetTextureSet() const { return set; }
        void SetTextureSet(NiPointer<BSTextureSet> value) { set=value; }
    };
    struct BSLightingShaderMaterialFacegen : BSLightingShaderMaterialBase {
        NiPointer<NiSourceTexture> tintTexture;
        NiPointer<NiSourceTexture> detailTexture;
        NiPointer<NiSourceTexture> subsurfaceTexture;
        BSLightingShaderMaterialBase* Create() override { return new BSLightingShaderMaterialFacegen; }
        void CopyMembers(BSLightingShaderMaterialBase* value) override { *this=*static_cast<BSLightingShaderMaterialFacegen*>(value); }
        void ClearTextures() override {
            ++clearCount;
            diffuseTexture.reset(); normalTexture.reset(); rimSoftLightingTexture.reset(); specularBackLightingTexture.reset();
            tintTexture.reset(); detailTexture.reset(); subsurfaceTexture.reset();
        }
        void OnLoadTextureSet(int,BSTextureSet* value) override {
            if (diffuseTexture) return; // models the populated-resource early exit
            diffuseTexture=std::make_shared<NiSourceTexture>(NiSourceTexture{{value->paths[0]},&gpu});
            tintTexture=std::make_shared<NiSourceTexture>(NiSourceTexture{{fallbackGPU ? "purple fallback" : value->paths[6]},failGPU ? nullptr : &gpu});
            // Reproduction: empty optional NIF paths cannot restore the
            // engine's default detail/subsurface resources after clearing.
            if(!value->paths[3].empty()) detailTexture=std::make_shared<NiSourceTexture>(Name{value->paths[3]},&gpu);
            if(!value->paths[4].empty()) subsurfaceTexture=std::make_shared<NiSourceTexture>(Name{value->paths[4]},&gpu);
        }
    };
    struct Shader {
        BSLightingShaderMaterialBase* material=nullptr;
        BSLightingShaderMaterialBase* equivalent=nullptr;
        void SetMaterial(BSLightingShaderMaterialBase* next,bool) {
            // A copied stale hash can select the original cached material.
            if (next->hashKey==42) return;
            material=equivalent ? equivalent : next;
        }
    };
    struct BSGeometry { Shader shader; Shader* lightingShaderProp_cast() { return &shader; } };
    struct NiNode { std::vector<BSGeometry*> geometries; };
    namespace BSVisit {
        enum class BSVisitControl { kContinue };
        template<class F> void TraverseScenegraphGeometries(NiNode* node,F visit) { for(auto* geometry:node->geometries) visit(geometry); }
    }
}
template<class T> T netimmerse_cast(RE::NiTexture* texture) { return dynamic_cast<T>(texture); }
struct FaceGenKey { std::string plugin; std::uint32_t id; };
std::string FaceTintPath(const FaceGenKey& key) {
    std::ostringstream out; out<<"textures\\actors\\character\\FaceGenData\\FaceTint\\"<<key.plugin<<"\\"<<std::uppercase<<std::hex<<std::setw(8)<<std::setfill('0')<<key.id<<".dds"; return out.str();
}
std::set<std::string> files;
bool GameFileExists(const std::string& path) { return files.contains(path); }
#include "face-tint-production.inc"

void Run(const FaceGenKey& key,const std::string& missing,bool existing=false,bool equivalent=false,bool gpuFail=false,
    RE::BSShaderMaterial::Feature feature=RE::BSShaderMaterial::Feature::kFaceGen)
{
    files={FaceTintPath(key),"diffuse.dds","normal.dds"};
    if(existing) files.insert(missing);
    RE::BSLightingShaderMaterialFacegen original;
    original.feature=feature;
    original.set->paths[0]="diffuse.dds"; original.set->paths[1]="normal.dds"; original.set->paths[6]=missing;
    original.diffuseTexture=std::make_shared<RE::NiSourceTexture>(RE::NiSourceTexture{{"diffuse.dds"},&RE::gpu});
    original.normalTexture=std::make_shared<RE::NiSourceTexture>(RE::Name{"normal.dds"},&RE::gpu);
    original.rimSoftLightingTexture=std::make_shared<RE::NiSourceTexture>(RE::Name{"runtime soft"},&RE::gpu);
    original.specularBackLightingTexture=std::make_shared<RE::NiSourceTexture>(RE::Name{"runtime specular"},&RE::gpu);
    original.detailTexture=std::make_shared<RE::NiSourceTexture>(RE::Name{"runtime default detail"},&RE::gpu);
    original.subsurfaceTexture=std::make_shared<RE::NiSourceTexture>(RE::Name{"runtime default subsurface"},&RE::gpu);
    original.tintTexture=std::make_shared<RE::NiSourceTexture>(RE::NiSourceTexture{{"purple fallback"},&RE::gpu});
    const auto oldTint=original.tintTexture;
    RE::BSLightingShaderMaterialFacegen cachedGood=original;
    cachedGood.tintTexture=std::make_shared<RE::NiSourceTexture>(RE::NiSourceTexture{{FaceTintPath(key)},&RE::gpu});
    RE::BSGeometry geometry; geometry.shader.material=&original;
    if(equivalent) geometry.shader.equivalent=&cachedGood;
    RE::NiNode node; node.geometries.push_back(&geometry);
    RE::failGPU=gpuFail;
    const int loadsBefore=RE::textureLoads;
    const auto changed=RepairMissingFaceTint(&node,key);
    const bool skip=existing || missing.empty() || feature!=RE::BSShaderMaterial::Feature::kFaceGen;
    const bool failed=gpuFail || RE::fallbackGPU || RE::failLoad || RE::failView;
    CHECK(changed==(!skip && !failed ? 1 : 0));
    CHECK(RE::textureLoads-loadsBefore==(skip ? 0 : 1));
    CHECK(original.tintTexture==oldTint && original.clearCount==0 && original.set->paths[6]==missing);
    if(skip || failed) CHECK(geometry.shader.material==&original);
    else {
        auto* result=static_cast<RE::BSLightingShaderMaterialFacegen*>(geometry.shader.material);
        CHECK(result!=&original && result->tintTexture!=oldTint);
        CHECK(result->tintTexture->name.value==(RE::fallbackGPU ? "purple fallback" : FaceTintPath(key)));
        CHECK(result->set->paths[0]=="diffuse.dds" && result->set->paths[1]=="normal.dds");
        CHECK(result->diffuseTexture==original.diffuseTexture && result->normalTexture==original.normalTexture);
        CHECK(result->rimSoftLightingTexture==original.rimSoftLightingTexture);
        CHECK(result->specularBackLightingTexture==original.specularBackLightingTexture);
        CHECK(result->detailTexture==original.detailTexture && result->subsurfaceTexture==original.subsurfaceTexture);
        CHECK(result->set->paths[3].empty() && result->set->paths[4].empty());
        if(!equivalent) { CHECK(result->clearCount==0 && result->hashKey==UINT32_MAX); delete result; }
    }
}
int main()
{
    {
        RE::BSLightingShaderMaterialFacegen previous;
        previous.set->paths[0]="diffuse.dds";
        previous.detailTexture=std::make_shared<RE::NiSourceTexture>(RE::Name{"runtime default detail"},&RE::gpu);
        previous.subsurfaceTexture=std::make_shared<RE::NiSourceTexture>(RE::Name{"runtime default subsurface"},&RE::gpu);
        previous.ClearTextures();
        previous.OnLoadTextureSet(0,previous.set.get());
        CHECK(!previous.detailTexture && !previous.subsurfaceTexture);
        std::cout<<"PASS reproduction model: whole-set reload loses runtime resources absent from NIF slots\n";
    }
    Run({"GORE.esp",0x4B0CA9},"textures\\Data\\SKSE\\Plugins\\CharGen\\\\Eden.dds");
    Run({"SocBoudiana.esp",0x804},"textures\\actors\\character\\FaceGenData\\FaceTint\\SocBoudiana\\00000804.dds");
    Run({"Skyrim.esm",0x13B9C},"Data\\SKSE\\Plugins\\CharGen\\\\MILFS_FraliaGM.dds");
    Run({"Skyrim.esm",0x13BC0},"Data\\SKSE\\Plugins\\CharGen\\\\COUGARS_LILLITH.dds");
    Run({"Skyrim.esm",0x1328A},"Data\\SKSE\\Plugins\\CharGen\\\\CougarINGE.dds");
    Run({"Dawnguard.esm",0x336E},"actors\\character\\FaceGenData\\FaceTint\\Dawnguard.esm\\0000336E.dds");
    std::cout<<"PASS reported tint paths including the crashing Dawnguard head; runtime face textures survive empty NIF slots\n";
    Run({"Test.esp",1},"valid-custom.dds",true);
    Run({"Test.esp",1},"");
    Run({"Test.esp",1},"missing.dds",false,false,false,RE::BSShaderMaterial::Feature::kFaceGenRGBTint);
    Run({"Test.esp",1},"missing.dds",false,false,false,RE::BSShaderMaterial::Feature::kHairTint);
    std::cout<<"PASS valid custom tints, empty slots, RGB faces and hair are unchanged\n";
    Run({"Test.esp",1},"missing.dds",false,true);
    Run({"Test.esp",1},"missing.dds",false,false,true);
    RE::fallbackGPU=true; Run({"Test.esp",1},"missing.dds"); RE::fallbackGPU=false;
    RE::failLoad=true; Run({"Test.esp",1},"missing.dds"); RE::failLoad=false;
    RE::failView=true; Run({"Test.esp",1},"missing.dds"); RE::failView=false;
    CHECK(RepairMissingFaceTint(nullptr,{"Test.esp",1})==0);
    RE::NiNode empty; files.clear(); CHECK(RepairMissingFaceTint(&empty,{"Test.esp",1})==0);
    std::cout<<"PASS equivalent material reuse; absent/wrong/invalid-GPU tint keeps original material; missing inputs guarded\n";
}
