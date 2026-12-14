#ifndef DOVAHHUB_PLAYER_OUTFIT_TEST
#include "pch.h"
#endif
#include "JsonRead.h"
#include "PlayerOutfitState.h"
#include "UiText.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace DovahHub::PlayerOutfits
{
    using Json=nlohmann::json;
    void AutomaticProgress::Request(int situation,std::uint64_t settings)
    {
        if(desiredSituation!=situation || desiredSettings!=settings) {
            desiredSituation=situation; desiredSettings=settings; attempts=0;
        }
        status=AutomaticStatus::Pending;
    }
    void AutomaticProgress::BeginAttempt()
    {
        status=AutomaticStatus::Applying; ++attempts;
    }
    void AutomaticProgress::Verify(){status=AutomaticStatus::Verifying;}
    void AutomaticProgress::Succeed()
    {
        appliedSituation=desiredSituation; appliedSettings=desiredSettings;
        status=AutomaticStatus::Succeeded; attempts=0;
    }
    void AutomaticProgress::Fail(){status=AutomaticStatus::Failed;}
    void AutomaticProgress::Cancel(){status=AutomaticStatus::Cancelled;}
    void AutomaticProgress::Disable(){desiredSituation=-1;desiredSettings=0;attempts=0;status=AutomaticStatus::Cancelled;}
    void AutomaticProgress::ResetAttempts(){attempts=0;}
    bool AutomaticProgress::Needs(int situation,std::uint64_t settings) const
    {
        return status!=AutomaticStatus::Succeeded || appliedSituation!=situation || appliedSettings!=settings;
    }
    bool AutomaticProgress::CanRetry(std::uint32_t limit) const{return attempts<limit;}
    Json PieceJson(const Piece& p)
    {
        return {{"form",p.form},{"enchantment",p.enchantment},{"uniqueOwner",p.uniqueOwner},{"unique",p.unique},
            {"health",p.health},{"name",p.name},{"unresolved",p.unresolved}};
    }
    bool Matches(const Piece& a,const Piece& b)
    {
        if(a.unresolved || b.unresolved || !a.form || a.form!=b.form || b.count<1) return false;
        if(a.unique) return a.unique==b.unique && a.uniqueOwner==b.uniqueOwner;
        return a.enchantment==b.enchantment && std::abs(a.health-b.health)<0.0001f && a.name==b.name;
    }
    int FindPiece(const Piece& wanted,const std::vector<Piece>& carried)
    {
        int found=-1;
        for(std::size_t i=0;i<carried.size();++i) if(Matches(wanted,carried[i])) {
            if(wanted.unique && (found>=0 || carried[i].count!=1)) return -2;
            if(found<0 || carried[i].worn) found=static_cast<int>(i);
        }
        return found;
    }
    Plan MakePlan(const std::vector<Piece>& wanted,const std::vector<Piece>& carried,bool keepProtected)
    {
        Plan plan;
        if(wanted.empty() || wanted.size()>kMaxPieces) {plan.error="Choose at least one armor or clothing piece.";return plan;}
        std::set<std::size_t> selected;
        std::uint32_t slots=0;
        for(const auto& piece:wanted) {
            const auto found=FindPiece(piece,carried);
            if(found<0) {plan.error=found==-2 ? Ui("Ambiguous item identity: {0}",piece.name) : Ui("Not carried or changed: {0}",piece.name);return plan;}
            const auto index=static_cast<std::size_t>(found);
            const auto& item=carried[index];
            if(!selected.insert(index).second || (slots & item.slots)) {plan.error="Outfit pieces compete for the same equipment slot.";return plan;}
            slots|=item.slots;
            if(item.blocked) {plan.error=Ui("The game does not allow using {0} in a preset.",item.name);return plan;}
            if(!item.worn) plan.equip.push_back(index);
        }
        for(std::size_t i=0;i<carried.size();++i) if(carried[i].worn && !selected.contains(i)) {
            if(carried[i].protectedPiece) {
                if(keepProtected) continue;
                plan.error=Ui("Cannot remove protected or quest equipment: {0}",carried[i].name);return plan;
            }
            plan.remove.push_back(i);
        }
        if(plan.remove.size()+plan.equip.size()>kMaxPieces*2)plan.error="Too many worn pieces to switch safely.";
        return plan;
    }
    std::string PutPreset(State& state,Preset p)
    {
        if(p.name.empty() || p.name.size()>160 || p.pieces.empty() || p.pieces.size()>kMaxPieces) return "Name the outfit and choose 1–64 pieces.";
        if(p.id) {
            const auto found=std::find_if(state.presets.begin(),state.presets.end(),[&](const auto& old){return old.id==p.id;});
            if(found==state.presets.end()) return "That player outfit no longer exists.";
            *found=std::move(p);return {};
        }
        if(state.presets.size()>=kMaxPresets || state.nextId==0 || state.nextId==UINT32_MAX) return "The player outfit library is full.";
        p.id=state.nextId++;state.presets.push_back(std::move(p));return {};
    }
    std::uint32_t AutoPreset(const State& state,int situation)
    {
        const auto exists=[&](std::uint32_t id){return id && std::any_of(state.presets.begin(),state.presets.end(),[&](const Preset& p){return p.id==id;});};
        if(situation>0 && situation<4 && exists(state.automatic.slots[situation])) return state.automatic.slots[situation];
        return exists(state.automatic.slots[0]) ? state.automatic.slots[0] : 0;
    }
    std::string Encode(const State& state)
    {
        Json out={{"nextId",state.nextId},{"presets",Json::array()}};
        for(const auto& p:state.presets){Json pieces=Json::array();for(const auto& item:p.pieces)pieces.push_back(PieceJson(item));out["presets"].push_back({{"id",p.id},{"name",p.name},{"pieces",pieces}});}
        Json remembered=Json::array();for(const auto& item:state.automatic.remembered)remembered.push_back(PieceJson(item));
        out["auto"]={{"enabled",state.automatic.enabled},{"slots",state.automatic.slots},{"remembered",std::move(remembered)},{"wearing",state.automatic.wearing}};
        return out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
    bool Decode(std::string_view text,State& state)
    {
        try {
            const auto json=Json::parse(text);
            if(!json.is_object() || !json.at("presets").is_array() || json.at("presets").size()>kMaxPresets) return false;
            State loaded;std::set<std::uint32_t> ids;
            const auto number=[](const Json& j,const char* key)->std::uint32_t {
                const auto& n=j.at(key);
                if(!n.is_number_unsigned() || n.get<std::uint64_t>()>UINT32_MAX) throw std::runtime_error("invalid number");
                return n.get<std::uint32_t>();
            };
            const auto piece=[&](const Json& item,Piece& x) {
                x.form=number(item,"form");x.enchantment=number(item,"enchantment");x.uniqueOwner=number(item,"uniqueOwner");
                const auto unique=number(item,"unique");if(unique>UINT16_MAX)return false;x.unique=static_cast<std::uint16_t>(unique);
                x.health=item.at("health").get<float>();x.name=item.at("name").get<std::string>();DovahHub::Utf8::CutTo(x.name,512);/* DHUB-245: recovered, not refused */x.unresolved=DovahHub::JsonRead::Value(item, "unresolved",false);
                return !((!x.form && !x.unresolved) || !std::isfinite(x.health) || x.health<=0);
            };
            loaded.nextId=number(json,"nextId");
            for(const auto& row:json.at("presets")) {
                Preset p;p.id=number(row,"id");p.name=row.at("name").get<std::string>();
                if(!p.id || p.id>=loaded.nextId || !ids.insert(p.id).second || p.name.empty() || p.name.size()>160 ||
                    !row.at("pieces").is_array() || row.at("pieces").empty() || row.at("pieces").size()>kMaxPieces) return false;
                for(const auto& item:row.at("pieces")) {
                    Piece x;if(!piece(item,x)) return false;
                    p.pieces.push_back(std::move(x));
                }
                loaded.presets.push_back(std::move(p));
            }
            if(!loaded.nextId)return false;
            if(json.contains("auto")) {
                const auto& a=json.at("auto");
                if(!a.is_object() || !a.at("enabled").is_boolean() || !a.at("slots").is_array() || a.at("slots").size()!=4 ||
                    !a.at("remembered").is_array() || a.at("remembered").size()>kMaxPieces || !a.at("wearing").is_boolean()) return false;
                loaded.automatic.enabled=a.at("enabled");loaded.automatic.wearing=a.at("wearing");
                for(std::size_t i=0;i<4;++i) {
                    const auto& n=a.at("slots")[i];
                    if(!n.is_number_unsigned() || n.get<std::uint64_t>()>UINT32_MAX) return false;
                    const auto id=n.get<std::uint32_t>();
                    loaded.automatic.slots[i]=ids.contains(id) ? id : 0;
                }
                for(const auto& item:a.at("remembered")) {Piece x;if(!piece(item,x)) return false;loaded.automatic.remembered.push_back(std::move(x));}
            }
            state=std::move(loaded);return true;
        } catch(const std::exception&) {return false;}
    }
}
