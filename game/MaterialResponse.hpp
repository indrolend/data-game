#pragma once

#include "RenderContracts.hpp"
#include "RoomEnvironment.hpp"
#include "VisualIdentity.hpp"

enum class ParticleMaterial : unsigned char { Impact, Flesh, Environment, Soul, Data, SignalResidue, Magma };
enum class SemanticSurface : unsigned char { Default, FieldGround, FieldVegetation, FieldLawn, FieldRock, CityAsphalt, SterilePanel, PhoneMetal, PhoneGlass, Organic };

namespace field_material_family {
inline constexpr float GroundTextureWorldScale=6.4f;
inline constexpr float RockTextureWorldScale=1.35f;
inline constexpr VisualColor GroundTint{1.0f,1.0f,1.0f};
inline constexpr VisualColor BladeRoot{0.20f,0.34f,0.20f};
inline constexpr VisualColor BladeTip{0.27f,0.43f,0.25f};
// Rock remains mineral-first. Field influence belongs at contacts and in
// localized growth, not as a green multiplier over the entire stone.
inline constexpr VisualColor RockTint{0.72f,0.74f,0.68f};
}

inline constexpr render_contract::MaterialDefinition semanticMaterial(
    SemanticSurface surface,VisualColor baseColor={1.0f,1.0f,1.0f},float opacity=1.0f){
    using render_contract::MaterialDefinition;
    using render_contract::ShadingModel;
    using render_contract::TextureId;
    switch(surface){
        case SemanticSurface::FieldGround:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::FieldGrass,field_material_family::GroundTextureWorldScale,{0.015f,0.020f,0.012f},2.0f,{}};
        case SemanticSurface::FieldVegetation:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::None,1.0f,{0.012f,0.016f,0.010f},2.0f,{}};
        case SemanticSurface::FieldLawn:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::FieldGrass,field_material_family::GroundTextureWorldScale,{0.015f,0.020f,0.012f},2.0f,{}};
        case SemanticSurface::FieldRock:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::None,field_material_family::RockTextureWorldScale,{0.035f,0.034f,0.030f},5.0f,{}};
        case SemanticSurface::CityAsphalt:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::CityAsphalt,render_contract::CityGround.textureWorldScale,{0.025f,0.030f,0.035f},4.0f,{}};
        case SemanticSurface::SterilePanel:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::None,1.0f,{0.16f,0.19f,0.21f},16.0f,{}};
        case SemanticSurface::PhoneMetal:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::None,1.0f,{0.38f,0.44f,0.48f},36.0f,{}};
        case SemanticSurface::PhoneGlass:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::None,1.0f,{0.12f,0.25f,0.30f},42.0f,{0.006f,0.018f,0.024f}};
        case SemanticSurface::Organic:return {baseColor,ShadingModel::NormalLit,opacity,true,TextureId::None,1.0f,{0.045f,0.030f,0.020f},6.0f,{}};
        case SemanticSurface::Default:return {baseColor,ShadingModel::ColorGraded,opacity,true,TextureId::None,1.0f,{0.0f,0.0f,0.0f},0.0f,{}};
    }
    return {};
}

inline constexpr VisualColor roomSubstrateColor(room_environment::RoomSetting setting) {
    using room_environment::RoomSetting;
    switch(setting) {
        case RoomSetting::Field: return {0.25f,0.45f,0.29f};
        case RoomSetting::City: return {0.43f,0.49f,0.53f};
        case RoomSetting::Sterile: return {0.62f,0.66f,0.69f};
        case RoomSetting::Coastal: return {0.54f,0.48f,0.36f};
    }
    return VisualIdentity::RoomObstacle;
}

inline VisualColor mixVisualColor(const VisualColor& from,const VisualColor& to,float amount) {
    const float t=visualSmooth01(clampf(amount,0.0f,1.0f));
    return {from.r+(to.r-from.r)*t,from.g+(to.g-from.g)*t,from.b+(to.b-from.b)*t};
}

inline float humanSubstrateAmount(float armor,float armorMax,bool slurpable) {
    if(slurpable||armorMax<=0.001f)return 1.0f;
    const float damage=1.0f-clampf(armor/armorMax,0.0f,1.0f);
    return visualSmooth01(clampf((damage-0.28f)/0.72f,0.0f,1.0f))*0.68f;
}

inline VisualColor humanDamageSurfaceColor(const VisualColor& base,
    room_environment::RoomSetting setting,float armor,float armorMax,bool slurpable,float hitFlash) {
    const float exposure=humanSubstrateAmount(armor,armorMax,slurpable);
    const VisualColor wound=mixVisualColor(VisualIdentity::ExposedSignal,VisualIdentity::DigitalBlood,exposure*0.62f);
    const VisualColor embedded=mixVisualColor(wound,roomSubstrateColor(setting),0.10f);
    VisualColor color=mixVisualColor(base,embedded,exposure);
    const float flash=clampf(hitFlash,0.0f,1.0f)*0.34f;
    return mixVisualColor(color,VisualIdentity::HitFlash,flash);
}

inline VisualColor enemyShellColor(bool brute,int attackVariant,int roomIndex) {
    const VisualColor base=brute?VisualIdentity::BruteEnemy:VisualIdentity::NormalEnemy;
    // Attack variants already affect real behavior. Give that difference a
    // quiet material bias; body, timing, and mass remain the primary cues.
    const float variant=clampf(static_cast<float>(attackVariant)/3.0f,0.0f,1.0f);
    const float escalation=clampf(static_cast<float>(std::max(0,roomIndex-1))/18.0f,0.0f,1.0f);
    const float pressure=(0.025f+variant*0.045f+escalation*0.035f)*(brute?1.22f:1.0f);
    return mixVisualColor(base,VisualIdentity::AttackPressure,pressure);
}

inline VisualColor particleMaterialColor(ParticleMaterial material,
    room_environment::RoomSetting setting,float remainingLife) {
    const VisualColor substrate=roomSubstrateColor(setting);
    switch(material) {
        case ParticleMaterial::Magma:
            return mixVisualColor({0.42f,0.025f,0.005f},
                                  {1.0f,0.72f,0.06f},remainingLife);
        case ParticleMaterial::Flesh: return VisualIdentity::LivingLeak;
        case ParticleMaterial::Environment:
            return mixVisualColor(VisualIdentity::DigitalBlood,substrate,1.0f-clampf(remainingLife,0.0f,1.0f));
        case ParticleMaterial::Soul: return mixVisualColor(VisualIdentity::LivingLeak,
            VisualIdentity::IngestibleMatter,0.78f+0.18f*(1.0f-clampf(remainingLife,0.0f,1.0f)));
        case ParticleMaterial::Data: return VisualIdentity::ComputedOutput;
        case ParticleMaterial::SignalResidue:
            return mixVisualColor(VisualIdentity::ElectricMagenta,VisualIdentity::ElectricCyan,
                0.20f+0.42f*(1.0f-clampf(remainingLife,0.0f,1.0f)));
        case ParticleMaterial::Impact: return mixVisualColor(VisualIdentity::DigitalBlood,VisualIdentity::HitFlash,0.72f);
    }
    return VisualIdentity::HitFlash;
}
