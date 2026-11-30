#include "RenderContracts.hpp"
#include "RoomLighting.hpp"
#include "FieldGrassTexture.hpp"
#include <cstdio>

int main(){
    using namespace render_contract;
    using namespace room_lighting;
    if(RuntimeLightingControl{}.reference!=AtmosphereProfile::ProgressiveCandidate){
        std::fputs("RENDER_CONTRACTS_FAIL runtime atmosphere default\n",stderr);return 1;
    }
    if(DesktopSceneLighting.sun.direction.x!=30.0f||DesktopSceneLighting.fog.density!=0.018f){
        std::fputs("RENDER_CONTRACTS_FAIL desktop profile\n",stderr);return 1;
    }
    constexpr auto glass=sceneMatte(VisualIdentity::TvMembrane,0.25f);
    static_assert(glass.opacity==0.25f&&glass.fog&&glass.shading==ShadingModel::ColorGraded);
    constexpr auto fx=unlit(VisualIdentity::ElectricCyan,0.5f);
    static_assert(!fx.fog&&fx.shading==ShadingModel::Unlit);
    static_assert(shadowQualityFor(0,false,true)==ShadowQuality::Off);
    static_assert(shadowQualityFor(0,true,true)==ShadowQuality::MappedLow);
    static_assert(shadowQualityFor(1,true,true)==ShadowQuality::MappedNormal);
    static_assert(shadowQualityFor(2,true,true)==ShadowQuality::MappedPretty);
    static_assert(shadowQualityFor(2,true,false)==ShadowQuality::Off);
    constexpr RuntimeShadowControl forcedOff{ShadowMode::Off};
    constexpr RuntimeShadowControl forcedLow{ShadowMode::MappedLow};
    constexpr RuntimeShadowControl forcedNormal{ShadowMode::MappedNormal};
    static_assert(resolveShadowQuality(forcedOff,2,true,true)==ShadowQuality::Off);
    static_assert(resolveShadowQuality(forcedLow,2,true,true)==ShadowQuality::MappedLow);
    static_assert(resolveShadowQuality(forcedNormal,0,false,false)==ShadowQuality::MappedNormal);
    static_assert(!allowsMappedSceneShadows(true,false,false,false,false,true));
    static_assert(!allowsMappedSceneShadows(false,false,false,false,false,false));
    static_assert(!allowsMappedSceneShadows(true,true,false,false,false,false));
    static_assert(!allowsMappedSceneShadows(true,false,true,false,false,false));
    static_assert(allowsMappedSceneShadows(true,false,false,false,false,false));
    static_assert(allowsMappedSceneShadows(true,false,false,true,false,true));
    static_assert(allowsMappedSceneShadows(true,false,false,false,true,true));
    static_assert(shadowMapResolution(ShadowQuality::MappedLow)==512);
    static_assert(shadowMapResolution(ShadowQuality::MappedNormal)==1024);
    static_assert(shadowMapResolution(ShadowQuality::MappedPretty)==2048);
    const auto fieldRig=roomLightRig(room_environment::RoomSetting::Field,room_environment::RoomForm::Open);
    const auto cityRig=roomLightRig(room_environment::RoomSetting::City,room_environment::RoomForm::Corridor);
    const auto sterileCorridorRig=roomLightRig(room_environment::RoomSetting::Sterile,room_environment::RoomForm::Corridor);
    const auto sterileChamberRig=roomLightRig(room_environment::RoomSetting::Sterile,room_environment::RoomForm::Chamber);
    if(fieldRig.primarySource!=PrimaryLightSource::OutdoorSun||fieldRig.localLightCount!=0||
        cityRig.primarySource!=PrimaryLightSource::UrbanSky||cityRig.localLightCount!=0||
        cityRig.sunDirection.x!=-28.0f||cityRig.sunDirection.y!=36.0f||cityRig.sunDirection.z!=42.0f||
        cityRig.fillDirection.x!=36.0f||cityRig.fillDirection.y!=22.0f||cityRig.fillDirection.z!=-18.0f||
        sterileCorridorRig.primarySource!=PrimaryLightSource::CeilingFixtures||sterileCorridorRig.localLightCount!=2||
        sterileChamberRig.localLightCount!=3||sterileChamberRig.localLights[1].localPosition.z!=0.0f||
        sterileChamberRig.localLights[0].intensity!=2.17f||sterileChamberRig.localLights[2].intensity!=1.8375f||
        !sterileCorridorRig.localLights[0].visibleFixture||sterileCorridorRig.localLights[0].radius<=0.0f||sterileCorridorRig.localLights[0].fixtureSize.x<=0.0f){
        std::fputs("RENDER_CONTRACTS_FAIL room light source rig\n",stderr);return 1;
    }
    const auto chamberShadow=primaryLocalShadowSource(sterileChamberRig,84.0f,76.0f);
    const auto farCorridorShadow=primaryLocalShadowSource(sterileCorridorRig,84.0f,76.0f);
    const auto nearCorridorShadow=primaryLocalShadowSource(sterileCorridorRig,84.0f,92.0f);
    if(!chamberShadow.enabled||chamberShadow.lightIndex!=1||chamberShadow.worldPosition.z!=84.0f||
       chamberShadow.coverage!=sterileChamberRig.localLights[1].radius||
       !farCorridorShadow.enabled||farCorridorShadow.lightIndex!=0||farCorridorShadow.worldPosition.z!=76.0f||
       !nearCorridorShadow.enabled||nearCorridorShadow.lightIndex!=1||nearCorridorShadow.worldPosition.z!=92.0f||
       nearCorridorShadow.coverage!=sterileCorridorRig.localLights[1].radius||
       primaryLocalShadowSource(fieldRig,84.0f,84.0f).enabled){
        std::fputs("RENDER_CONTRACTS_FAIL local fixture shadow source\n",stderr);return 1;
    }
    static_assert(FieldOpenGround.texture==TextureId::FieldGrass&&FieldOpenGround.textureWorldScale==6.4f);
    const auto fieldPixels=field_grass_texture::pixels(),fieldPixelsAgain=field_grass_texture::pixels();
    if(fieldPixels!=fieldPixelsAgain){std::fputs("RENDER_CONTRACTS_FAIL field texture determinism\n",stderr);return 1;}
    int minimumGreen=255,maximumGreen=0;
    for(std::size_t i=1;i<fieldPixels.size();i+=3){minimumGreen=std::min(minimumGreen,static_cast<int>(fieldPixels[i]));maximumGreen=std::max(maximumGreen,static_cast<int>(fieldPixels[i]));}
    if(field_grass_texture::Size<64||maximumGreen-minimumGreen<24){std::fprintf(stderr,"RENDER_CONTRACTS_FAIL field texture range %d\n",maximumGreen-minimumGreen);return 1;}
    static_assert(CityGround.texture==TextureId::CityAsphalt&&CityGround.textureWorldScale==3.2f);
    const auto unpowered=sceneAtmosphere(0.0f);
    const auto powered=sceneAtmosphere(1.0f);
    if(unpowered.background.r!=VisualIdentity::Background.r||unpowered.ambient.g!=DesktopSceneLighting.ambient.g||
        unpowered.sun.b!=DesktopSceneLighting.sun.color.b*DesktopSceneLighting.sun.intensity||
        unpowered.fill.g!=DesktopSceneLighting.fill.color.g*DesktopSceneLighting.fill.intensity||
        unpowered.fogDensity!=DesktopSceneLighting.fog.density){
        std::fputs("RENDER_CONTRACTS_FAIL accepted environment profile\n",stderr);return 1;
    }
    if(unpowered.phone.r!=0.0f||powered.phone.r!=0.12f||powered.phone.g!=0.74f||powered.phone.b!=0.92f){
        std::fputs("RENDER_CONTRACTS_FAIL phone light response\n",stderr);return 1;
    }
    const auto progressiveOpening=progressiveSceneAtmosphere(0.0f,1,0.0f);
    const auto progressiveDeep=progressiveSceneAtmosphere(10.0f,19,1.0f);
    const auto progressiveNight=progressiveSceneAtmosphere(DayCycleSeconds*0.55f,1,0.0f);
    const auto fixedDaySun=resolveSunState(0.0f,true),fixedNightSun=resolveSunState(DayCycleSeconds*0.55f,true);
    if(fixedDaySun.direction.x!=celestialSunDirection(0.0f).x||fixedDaySun.daylight!=celestialDaylight(0.0f)||fixedNightSun.castsDirectionalShadows){std::fputs("RENDER_CONTRACTS_FAIL resolved sun authority\n",stderr);return 1;}
    if(!(progressiveDeep.fogDensity>progressiveOpening.fogDensity&&progressiveDeep.fog.r>progressiveOpening.fog.r&&progressiveDeep.phone.b==1.32f)){
        std::fputs("RENDER_CONTRACTS_FAIL progressive candidate\n",stderr);return 1;
    }
    if(progressiveOpening.ambient.r<0.087f||progressiveOpening.ambient.g<0.062f||progressiveOpening.ambient.b<0.094f||
        progressiveOpening.fill.r<0.12f||progressiveDeep.fill.r<0.12f||
        progressiveNight.ambient.r<0.045f||progressiveNight.fill.b<0.20f||
        progressiveOpening.background.b<=progressiveNight.background.b||progressiveOpening.sun.r<=progressiveNight.sun.r||
        progressiveDeep.fogDensity>DesktopSceneLighting.fog.density){
        std::fputs("RENDER_CONTRACTS_FAIL progressive readability floor\n",stderr);return 1;
    }
    const auto fieldAtmosphere=settingAtmosphere(progressiveDeep,room_environment::RoomSetting::Field,AtmosphereProfile::ProgressiveCandidate);
    const auto cityAtmosphere=settingAtmosphere(progressiveDeep,room_environment::RoomSetting::City,AtmosphereProfile::ProgressiveCandidate);
    const auto sterileAtmosphere=settingAtmosphere(progressiveOpening,room_environment::RoomSetting::Sterile,AtmosphereProfile::ProgressiveCandidate);
    const auto coastalAtmosphere=settingAtmosphere(progressiveDeep,room_environment::RoomSetting::Coastal,AtmosphereProfile::ProgressiveCandidate);
    if(!(fieldAtmosphere.ambient.g>progressiveDeep.ambient.g&&fieldAtmosphere.ambient.r<progressiveDeep.ambient.r&&cityAtmosphere.ambient.b>progressiveDeep.ambient.b&&
        sterileAtmosphere.ambient.r==0.420f&&sterileAtmosphere.ambient.g==0.500f&&sterileAtmosphere.ambient.b==0.470f&&sterileAtmosphere.fogDensity==0.014f&&
        coastalAtmosphere.fog.b>progressiveDeep.fog.b)){
        std::fputs("RENDER_CONTRACTS_FAIL setting atmosphere identity\n",stderr);return 1;
    }
    const auto staticSterile=settingAtmosphere(unpowered,room_environment::RoomSetting::Sterile,AtmosphereProfile::ReadableStatic);
    const auto explicitSterile=settingAtmosphere(progressiveOpening,room_environment::RoomSetting::Sterile,AtmosphereProfile::ProgressiveCandidate,atmosphereChannelBit(AtmosphereChannel::Ambient));
    if(staticSterile.ambient.r!=0.420f||staticSterile.fogDensity!=0.014f||explicitSterile.ambient.r!=progressiveOpening.ambient.r){
        std::fputs("RENDER_CONTRACTS_FAIL sterile atmosphere identity and override\n",stderr);return 1;
    }
    const auto calmResponse=scene_lighting_response::resolve({0.0f,0.0f,9999.0f,0.0f,0.0f,false});
    const auto activeResponse=scene_lighting_response::resolve({1.0f,1.0f,0.0f,1.0f,1.0f,true});
    const auto fieldLighting=resolveSceneLighting(fieldAtmosphere,fieldRig,calmResponse,{1,2,3},{4,5,6},42.0f);
    const auto sterileLighting=resolveSceneLighting(sterileAtmosphere,sterileCorridorRig,activeResponse,{1,2,3},{4,5,6},42.0f);
    if(!fieldLighting.sun.enabled||!fieldLighting.fill.enabled||!fieldLighting.sun.directional||!fieldLighting.phone.enabled||
        fieldLighting.localLights[0].enabled||fieldLighting.shot.enabled||fieldLighting.exit.enabled||
        sterileLighting.sun.enabled||sterileLighting.fill.enabled||!sterileLighting.localLights[0].enabled||!sterileLighting.localLights[1].enabled||
        sterileLighting.localLights[2].enabled||!sterileLighting.shot.enabled||!sterileLighting.exit.enabled||
        sterileLighting.localLights[0].position.z!=34.0f||sterileLighting.localLights[0].constantAttenuation!=0.48f||
        sterileLighting.localLights[0].linearAttenuation!=0.035f||sterileLighting.localLights[0].quadraticAttenuation!=1.25f/(sterileCorridorRig.localLights[0].radius*sterileCorridorRig.localLights[0].radius)||
        sterileLighting.phone.position.x!=1.0f||sterileLighting.fog.density!=sterileAtmosphere.fogDensity){
        std::fputs("RENDER_CONTRACTS_FAIL resolved scene lighting\n",stderr);return 1;
    }
    RuntimeLightingControl control;control.reference=AtmosphereProfile::ProgressiveCandidate;
    setAtmosphereColorOverride(control,AtmosphereChannel::Fill,{0.16f,0.36f,0.52f});setAtmosphereFogDensityOverride(control,0.0125f);
    control.timeFixed=true;control.roomFixed=true;control.phoneFixed=true;control.fixedInputs={7.25f,6,0.45f};
    const auto manipulated=resolveSceneAtmosphere(control,{99.0f,19,1.0f});const auto fixed=effectiveAtmosphereInputs(control,{99.0f,19,1.0f});
    if(manipulated.fill.g!=0.36f||manipulated.fogDensity!=0.0125f||fixed.time!=7.25f||fixed.roomIndex!=6||fixed.phonePower!=0.45f){
        std::fputs("RENDER_CONTRACTS_FAIL runtime lighting control\n",stderr);return 1;
    }
    std::puts("RENDER_CONTRACTS_OK profiles=2 light_sources=3 sterile_fixture_rigs=2 resolved_lighting=AUTHORITATIVE shading_models=3 shadow_qualities=3 atmosphere=RUNTIME_BASELINE field_grass=TEXTURED city_ground=TEXTURED");
    return 0;
}
