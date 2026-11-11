#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include <array>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <set>
#include <vector>
#include <limits>
enum class Slot : std::uint32_t { kHead=1,kHair=2,kLongHair=4,kBody=8,kHands=16,kForearms=32,kFeet=64,kCalves=128,kCirclet=256,kNeck=512,kEars=1024 };
struct Slots {
 std::uint32_t bits;
 template<class... T> bool any(T... values) const {return (bits & (static_cast<std::uint32_t>(values)|...))!=0;}
 template<class... T> bool none(T... values) const {return !any(values...);}
};
#include "headgear-predicate.inc"
namespace logger {template<class... A>void info(A&&...){}}
namespace RE {
 enum SEXES {kMale,kFemale};
 namespace BIPED_MODEL {using BipedObjectSlot=::Slot;}
 struct TESObjectARMO;
 struct TESRace {TESObjectARMO* skin=nullptr;};
 struct Model {const char* path="";const char* GetModel() const{return path;}};
 struct TESObjectARMA {struct Data {Slots bipedObjectSlots{0};} bipedModelData;std::array<Model,2> bipedModels;bool IsValidRace(TESRace*) const{return true;}};
 struct TESForm {virtual ~TESForm()=default;template<class T>T* As(){return dynamic_cast<T*>(this);}};
 struct TESObjectARMO:TESForm {const char* name="";std::vector<TESObjectARMA*> armorAddons;bool helmetKeyword=false;const char* GetName() const{return name;}bool HasKeywordByEditorID(const char*)const{return helmetKeyword;}};
 struct Outfit {std::vector<TESForm*> outfitItems;};
 struct TESNPC {Outfit* defaultOutfit=nullptr;TESObjectARMO* skin=nullptr;SEXES GetSex() const{return SEXES::kFemale;}};
 struct Entry {bool worn=true;bool IsWorn() const{return worn;}};
 template<class T>using BSTSmartPointer=std::shared_ptr<T>;
 struct NiAVObject;
 struct BipedAnim {struct Part {TESForm* item=nullptr;std::shared_ptr<NiAVObject> partClone;};std::vector<Part> objects;};
 struct TESObjectCELL {bool interior=false;bool IsInteriorCell() const{return interior;}};
 inline TESNPC* seranaBase=nullptr;
 struct TESDataHandler {
  static TESDataHandler* GetSingleton(){static TESDataHandler data;return &data;}
  template<class T>T* LookupForm(std::uint32_t id,const char* file){return id==0x2B6C && std::string_view(file)=="Dawnguard.esm" ? seranaBase : nullptr;}
 };
 struct Actor {
  TESNPC npc;TESRace race;bool loaded=true;TESObjectCELL* cell=nullptr;BSTSmartPointer<BipedAnim> biped;
  std::uint32_t GetFormID() const{return 0x14;}TESObjectCELL* GetParentCell() const{return cell;}
  BSTSmartPointer<BipedAnim> GetBiped(bool) const{return biped;}
  std::vector<std::pair<TESForm*,std::pair<int,std::shared_ptr<Entry>>>> inventory;
  TESNPC* GetActorBase(){return &npc;}TESRace* GetRace(){return &race;}bool Is3DLoaded()const{return loaded;}
  const auto& GetInventory()const{return inventory;}
 };
 struct Named {const char* nameValue; struct Name {const char* value;const char* c_str() const{return value;}} name; explicit Named(const char* value):nameValue(value),name{value}{} };
 template<class T>using NiPointer=std::shared_ptr<T>;
 struct BSShaderMaterial {enum class Feature {kDefault,kHairTint,kFaceGenRGBTint};};
 struct Material {BSShaderMaterial::Feature feature;float materialAlpha=1;auto GetFeature() const{return feature;}};
 using BSLightingShaderMaterialBase=Material;
 struct Shader {Material* material;float alpha=1;};
 struct NiSkinPartition {
  struct Partition {std::uint16_t* bones=nullptr;float* weights=nullptr;std::uint8_t* bonePalette=nullptr;std::uint16_t vertices=0,numBones=0,bonesPerVertex=0;};
  std::vector<Partition> partitions;
 };
 struct NiSkinData {
  struct BoneVertData {std::uint16_t vert;float weight;};
  struct BoneData {BoneVertData* boneVertData=nullptr;std::uint16_t verts=0;};
  BoneData* boneData=nullptr;std::uint32_t bones=0;NiPointer<NiSkinPartition> skinPartition;
  std::uint32_t GetBoneCount() const{return bones;}
 };
 struct NiSkinInstance {NiPointer<NiSkinData> skinData;Named** bones=nullptr;NiPointer<NiSkinPartition> skinPartition;};
 struct BSGeometry {
  struct Data {NiPointer<NiSkinInstance> skinInstance;} data;
  Shader* shader=nullptr;bool culled=false;std::string name;
  Shader* lightingShaderProp_cast(){return shader;}
  Data& GetGeometryRuntimeData(){return data;}
  void SetAppCulled(bool value){culled=value;}
  bool GetAppCulled() const{return culled;}
 };
 struct NiAVObject {std::vector<BSGeometry*> shapes;bool culled=false;bool GetAppCulled() const{return culled;}};
 using NiNode=NiAVObject;
 namespace BSVisit {
  enum class BSVisitControl{kContinue,kStop};
  template<class F>void TraverseScenegraphGeometries(NiAVObject* root,F visit){for(auto* shape:root->shapes)if(visit(shape)==BSVisitControl::kStop)break;}
 }
}
std::set<std::string> availableModels;
bool GameFileExists(const std::string& path){return availableModels.contains(path);}
#include "headwear-production.inc"
#include "hair-models-production.inc"
#include "headgear-production.inc"
#include "head-attachment-production.inc"
#include "hood-hair-production.inc"
struct Shape {
 RE::Named head{"NPC Head [Head]"},pelvis{"NPC Pelvis [Pelv]"};
 std::array<RE::Named*,2> nodes{&head,&pelvis};
 std::array<RE::NiSkinData::BoneVertData,2> weights{{{0,1.f},{1,1.f}}};
 std::array<RE::NiSkinData::BoneData,2> data{};
 RE::Material material{RE::BSShaderMaterial::Feature::kDefault};RE::Shader shader{&material};RE::BSGeometry geometry;
 Shape(float h,float p,RE::BSShaderMaterial::Feature feature=RE::BSShaderMaterial::Feature::kDefault) {
  weights[0].weight=h;weights[1].weight=p;
  data[0]={&weights[0],1};data[1]={&weights[1],1};
  auto skin=std::make_shared<RE::NiSkinInstance>();skin->bones=nodes.data();skin->skinData=std::make_shared<RE::NiSkinData>();
  skin->skinData->bones=2;skin->skinData->boneData=data.data();geometry.data.skinInstance=skin;material.feature=feature;geometry.shader=&shader;
 }
};
int main(){
 const auto bits=[](Slot x){return static_cast<std::uint32_t>(x);};
 CHECK(RejectedHeadgear({bits(Slot::kNeck)},true));
 CHECK(RejectedHeadgear({bits(Slot::kBody)|bits(Slot::kForearms)|bits(Slot::kCalves)},true));
 CHECK(RejectedHeadgear({bits(Slot::kCirclet)},true));
 CHECK(RejectedHeadgear({bits(Slot::kHead)|bits(Slot::kHair)},false,true));
 CHECK(!RejectedHeadgear({bits(Slot::kHead)},false,false)); // ordinary hats retain existing behaviour
 CHECK(!RejectedHeadgear({bits(Slot::kHead)|bits(Slot::kHair)},true));
 CHECK(!RejectedHeadgear({bits(Slot::kLongHair)},true));
 CHECK(RejectedHeadgear({bits(Slot::kHair)},false));
 std::cout<<"PASS helmets, shoulder cowls and body outfits excluded; genuine head/hair-slot hoods remain eligible\n";
 RE::TESObjectARMA hoodAddon,helmetAddon;hoodAddon.bipedModelData.bipedObjectSlots.bits=bits(Slot::kHead);helmetAddon.bipedModelData.bipedObjectSlots.bits=bits(Slot::kHead);
 hoodAddon.bipedModels[1].path="clothes\\magehood.nif";helmetAddon.bipedModels[1].path="armor\\helmet.nif";
 RE::TESObjectARMO hoodArmor,helmetArmor;hoodArmor.name="Mage Hood";helmetArmor.name="Daedric Helmet";hoodArmor.armorAddons={&hoodAddon};helmetArmor.armorAddons={&helmetAddon};
 availableModels={"meshes\\clothes\\magehood.nif","meshes\\armor\\helmet.nif"};RE::Outfit defaultHood{{&hoodArmor}};
 RE::Actor actor;actor.npc.defaultOutfit=&defaultHood;actor.inventory.push_back({&helmetArmor,{1,std::make_shared<RE::Entry>()}});
 CHECK(HeadgearModelsFor(&actor).empty()); // ignored helmet must not fall back to an unworn hood
 actor.inventory[0].first=&hoodArmor;CHECK(HeadgearModelsFor(&actor).size()==1);
 helmetArmor.name="Unlabelled rigid headpiece";helmetAddon.bipedModels[1].path="armor\\rigid.nif";helmetArmor.helmetKeyword=true;availableModels.insert("meshes\\armor\\rigid.nif");actor.inventory[0].first=&helmetArmor;CHECK(HeadgearModelsFor(&actor).empty());
 helmetArmor.name="Chef Hat";helmetArmor.helmetKeyword=false;CHECK(HeadgearModelsFor(&actor).size()==1);
 helmetArmor.name="Daedric Helmet";helmetArmor.helmetKeyword=true;
 actor.inventory.clear();CHECK(HeadgearModelsFor(&actor).empty());
 actor.loaded=false;CHECK(HeadgearModelsFor(&actor).size()==1);
 actor.inventory.push_back({&helmetArmor,{1,std::make_shared<RE::Entry>()}});CHECK(HeadgearModelsFor(&actor).empty());
 CHECK(HeadgearModelsFor(nullptr).empty());
 {
  // Worn but not drawn on the loaded actor (a script keeps it equipped): not on the portrait.
  RE::Actor hooded;hooded.inventory.push_back({&hoodArmor,{1,std::make_shared<RE::Entry>()}});
  hooded.biped=std::make_shared<RE::BipedAnim>();
  CHECK(HeadgearModelsFor(&hooded).empty());
  auto clone=std::make_shared<RE::NiAVObject>();hooded.biped->objects.push_back({&hoodArmor,clone});
  CHECK(HeadgearModelsFor(&hooded).size()==1);
  clone->culled=true;CHECK(HeadgearModelsFor(&hooded).empty());
  // Serana's scripted vampire hood is off indoors, on outside.
  RE::TESObjectARMA vampireAddon;vampireAddon.bipedModelData.bipedObjectSlots.bits=bits(Slot::kHead);vampireAddon.bipedModels[1].path="DLC01\\Clothes\\Vampire\\Hood_1.nif";
  RE::TESObjectARMO vampireHood;vampireHood.name="Vampire Hood";vampireHood.armorAddons={&vampireAddon};
  availableModels.insert("meshes\\DLC01\\Clothes\\Vampire\\Hood_1.nif");
  RE::Actor serana;RE::seranaBase=&serana.npc;RE::TESObjectCELL inside{true},outside{false};
  serana.inventory.push_back({&vampireHood,{1,std::make_shared<RE::Entry>()}});
  serana.cell=&inside;CHECK(HeadgearModelsFor(&serana).empty());
  serana.cell=&outside;CHECK(HeadgearModelsFor(&serana).size()==1);
  RE::Actor vampire;vampire.cell=&inside;vampire.inventory=serana.inventory;CHECK(HeadgearModelsFor(&vampire).size()==1);
  RE::seranaBase=nullptr;
 }
 std::cout<<"PASS actual hood discovery: worn hood accepted, worn helmet excluded, loaded/known-worn state prevents phantom default hood\n";
 RE::TESObjectARMA seerAddon,wigAddon,circletAddon;
 // Installed Seer ARMA 0x3802: Hair + LongHair + Circlet + Ears, no Head.
 seerAddon.bipedModelData.bipedObjectSlots.bits=bits(Slot::kHair)|bits(Slot::kLongHair)|bits(Slot::kCirclet)|bits(Slot::kEars);
 seerAddon.bipedModels[1].path="Armor\\VeXtudo\\Ashlander Seer\\Helmet.nif";
 wigAddon.bipedModelData.bipedObjectSlots.bits=bits(Slot::kHair);wigAddon.bipedModels[1].path="hair\\customwig.nif";
 circletAddon.bipedModelData.bipedObjectSlots.bits=bits(Slot::kCirclet);circletAddon.bipedModels[1].path="jewelry\\circlet.nif";
 RE::TESObjectARMO seer,wig,circlet;
 seer.name="Ashlander Seer Helmet Covered with Goggles";seer.armorAddons={&seerAddon};
 wig.name="Custom Wig";wig.armorAddons={&wigAddon};circlet.name="Silver Circlet";circlet.armorAddons={&circletAddon};
 availableModels.insert("meshes\\Armor\\VeXtudo\\Ashlander Seer\\Helmet.nif");
 availableModels.insert("meshes\\hair\\customwig.nif");availableModels.insert("meshes\\jewelry\\circlet.nif");
 RE::Actor seerActor;seerActor.inventory={{&seer,{1,std::make_shared<RE::Entry>()}},{&wig,{1,std::make_shared<RE::Entry>()}},{&circlet,{1,std::make_shared<RE::Entry>()}}};
 CHECK(HeadgearModelsFor(&seerActor).empty());CHECK(HairModelsFor(&seerActor).size()==2);
 CHECK(ClassifyPortraitHeadwear(&seer,seerAddon.bipedModels[1].path)==PortraitHeadwear::Helmet);
 seer.name="Unlabelled Seer Headpiece";CHECK(HairModelsFor(&seerActor).size()==2); // model path alone
 seerAddon.bipedModels[1].path="armor\\rigid.nif";seer.helmetKeyword=true;CHECK(HairModelsFor(&seerActor).size()==2); // keyword alone
 seer.helmetKeyword=false;seer.name="ASHLANDER HELM";CHECK(HairModelsFor(&seerActor).size()==2); // case-insensitive name alone
 seerActor.inventory.clear();seerActor.npc.skin=&seer;CHECK(HairModelsFor(&seerActor).empty());
 seerActor.npc.skin=nullptr;seerActor.race.skin=&seer;CHECK(HairModelsFor(&seerActor).empty());
 seerActor.race.skin=nullptr;RE::Outfit defaultSeer{{&seer,&wig}};seerActor.npc.defaultOutfit=&defaultSeer;seerActor.loaded=false;
 CHECK(HairModelsFor(&seerActor).size()==1);
 seer.name="Cloth Hood";seer.helmetKeyword=true;seerAddon.bipedModels[1].path="clothes\\magehood.nif";
 CHECK(HeadgearModelsFor(&seerActor).size()==1 && HairModelsFor(&seerActor).size()==1); // hood stays only in hood path
 CHECK(HairModelsFor(nullptr).empty());
 CHECK(seerActor.npc.defaultOutfit==&defaultSeer && defaultSeer.outfitItems.size()==2 && seer.helmetKeyword);
 std::cout<<"PASS hair-slot Seer helmets excluded from worn/skin/race/default paths; wigs/circlets retained, hoods use hood path, equipment unchanged\n";
 Shape hair(1,0,RE::BSShaderMaterial::Feature::kHairTint),body(0,1,RE::BSShaderMaterial::Feature::kFaceGenRGBTint);
 RE::NiAVObject compound{{&hair.geometry,&body.geometry}};
 CHECK(CullHeadAttachmentBodies(&compound)==1 && !hair.geometry.culled && body.geometry.culled && HasHeadAttachmentGeometry(&compound));
 std::cout<<"PASS Neiva-style mixed wig retains hair while hiding its separate body/collision shape\n";
 Shape hood(1,1),skinBody(1,1,RE::BSShaderMaterial::Feature::kFaceGenRGBTint),unusedPelvis(1,0),weightedHair(1,1,RE::BSShaderMaterial::Feature::kHairTint);
 RE::NiAVObject shapes{{&hood.geometry,&skinBody.geometry,&unusedPelvis.geometry,&weightedHair.geometry}};
 CHECK(CullHeadAttachmentBodies(&shapes)==1 && !hood.geometry.culled && skinBody.geometry.culled && !unusedPelvis.geometry.culled && !weightedHair.geometry.culled);
 std::cout<<"PASS pelvis-weighted cloth hood retained; skin-tinted body hidden; unused bone entries and real weighted hair retained\n";
 Shape partitionBody(0,0);partitionBody.geometry.data.skinInstance->skinData->boneData=nullptr;
 auto partition=std::make_shared<RE::NiSkinPartition>();
 std::uint16_t bones[]={1};float weights[]={1.f};std::uint8_t palette[]={0};
 partition->partitions.push_back({bones,weights,palette,1,1,1});partitionBody.geometry.data.skinInstance->skinPartition=partition;
 RE::NiAVObject hardware{{&partitionBody.geometry}};CHECK(CullHeadAttachmentBodies(&hardware)==1);
 partitionBody.geometry.culled=false;palette[0]=5;CHECK(CullHeadAttachmentBodies(&hardware)==0);
 palette[0]=0;weights[0]=std::numeric_limits<float>::quiet_NaN();CHECK(CullHeadAttachmentBodies(&hardware)==0);
 std::cout<<"PASS partition-only weights, invalid palette index and nonfinite weights handled without guessing\n";
 RE::NiAVObject empty;CHECK(!HasHeadAttachmentGeometry(&empty));
 RE::NiAVObject rejected{{&body.geometry}};CHECK(!HasHeadAttachmentGeometry(&rejected));
 RE::BSGeometry noSkin;RE::NiAVObject missing{{&noSkin}};CHECK(CullHeadAttachmentBodies(&missing)==0);
 hair.material.materialAlpha=0;RE::NiAVObject transparent{{&hair.geometry}};CHECK(!HasHeadAttachmentGeometry(&transparent));
 hair.material.materialAlpha=1;hair.shader.alpha=0;CHECK(!HasHeadAttachmentGeometry(&transparent));
 std::cout<<"PASS rejected/empty attachments do not count as drawable; missing skin/shader is safe\n";
 Shape hepburn(1,0,RE::BSShaderMaterial::Feature::kHairTint),hepburnHL(1,0,RE::BSShaderMaterial::Feature::kHairTint),brows(1,0,RE::BSShaderMaterial::Feature::kHairTint),beard(1,0,RE::BSShaderMaterial::Feature::kHairTint),lashes(1,0,RE::BSShaderMaterial::Feature::kHairTint),face(1,0);
 hepburn.geometry.name="Soc_Hepburn";hepburnHL.geometry.name="Soc_HepburnHL";brows.geometry.name="Soc_DumitraBrows";
 beard.geometry.name="MaleBeard";lashes.geometry.name="Eyelashes";face.geometry.name="FemaleHead";
 RE::NiNode head{{&hepburn.geometry,&hepburnHL.geometry,&brows.geometry,&beard.geometry,&lashes.geometry,&face.geometry}};
 CHECK(HideFaceGenHairUnderHeadgear(&head)==2);
 CHECK(hepburn.geometry.culled && hepburnHL.geometry.culled && !brows.geometry.culled && !beard.geometry.culled && !lashes.geometry.culled && !face.geometry.culled);
 std::cout<<"PASS Dumitra custom hairstyle names hidden by shader; brows, lashes, facial hair and face remain\n";
 Shape ownHair(1,0,RE::BSShaderMaterial::Feature::kHairTint),hoodTrim(1,0,RE::BSShaderMaterial::Feature::kHairTint);
 ownHair.geometry.name="CS_Serana_Hair";hoodTrim.geometry.name="HoodFur";
 RE::NiNode hooded{{&ownHair.geometry,&hoodTrim.geometry}};
 CHECK(HideFaceGenHairUnderHeadgear(&hooded,{&hoodTrim.geometry})==1 && ownHair.geometry.culled && !hoodTrim.geometry.culled);
 std::cout<<"PASS the head's hair hides under a hood; the hood's own hair-tinted parts stay\n";
}
