#include <optional>
#include "../game/RoomEnvironment.hpp"
#pragma once

#include "Game.hpp"
#include "RoomEnvironment.hpp"
#include "ModelData.hpp"
#include "HumanModelData.hpp"
#include "DeveloperCodec.hpp"
#include "RenderContracts.hpp"
#include "SceneLightingResponse.hpp"
#include "LightingStateSnapshot.hpp"
#include "CoastalWaterSimulation.hpp"

#include <array>
#include <optional>
#include <filesystem>
#include <vector>
#include "../game/TvGifWall.hpp"

class DesktopRenderer {
public:
    static void drawBox(const Vec3& position, const Vec3& scale, float pitch, float yaw, float roll, float r, float g, float b, float a = 1.0f);
    static void drawBox(const Vec3& position, const Vec3& scale, const Quat& orientation, float r, float g, float b, float a=1.0f);
    bool setAssetRoot(const std::filesystem::path& root, const std::filesystem::path& materialPreview = {});
    void resize(int width, int height);
    void setTitlePointer(float x,float y,bool active) {
        titlePointerX_=x;
        titlePointerY_=y;
        titlePointerActive_=active;
    }
    void setHudVisible(bool visible);
    void setEnemyPoseSampling(int hz, bool trace);
    void setPhonePoseSampling(int hz, bool paper) { phonePoseHz_ = hz; paperPhone_ = paper; phonePoseSample_.reset(); }
    struct EnemyPoseObservation { int evaluations=0; std::size_t vertices=0; double skinMilliseconds=0.0; };
    const EnemyPoseObservation& lastEnemyPoseObservation() const { return enemyPoseObservation_; }
    void setAtmosphereProfile(render_contract::AtmosphereProfile profile);
    void setLightingControl(const render_contract::RuntimeLightingControl& control);
    render_contract::RuntimeLightingControl& lightingControl();
    const render_contract::RuntimeLightingControl& lightingControl() const;
    render_contract::RuntimeShadowControl& shadowControl() { return shadowControl_; }
    const render_contract::RuntimeShadowControl& shadowControl() const { return shadowControl_; }
    struct ShadowObservation { render_contract::ShadowQuality requested=render_contract::ShadowQuality::Off,effective=render_contract::ShadowQuality::Off;bool mappedRequested=false,mappedReady=false,directional=false,localFixture=false,supported=false;int sourceIndex=-1,resolution=0;Vec3 sourcePosition{};float strength=0.0f,coverage=0.0f,biasFactor=0.0f,biasUnits=0.0f;std::uint64_t projectionHash=0; };
    const ShadowObservation& lastShadowObservation() const { return shadowObservation_; }
    render_contract::SceneAtmosphere resolvedAtmosphere(const GameState& state) const;
    void draw(const GameState& state, const DeveloperCodecState* codec=nullptr) const;
    void enableLightingObservation() { lightingObservationEnabled_ = true; }
    const lighting_evidence::RendererLightingObservation& lastLightingObservation() const { return lightingObservation_; }

private:
    struct PhonePoseSample {
        std::array<int, 2> room;
        int frame;
        std::int64_t bucket;
        unsigned short meleeSequence;
        Vec3 offset;
        Quat tilt;
        Vec3 bodyScale;
        Vec3 screenScale;
        float screenOffset;
    };
    void preparePhonePose(const GameState& state, bool bypass) const;
    int phonePoseHz_ = 15;
    bool paperPhone_ = true;
    mutable bool lastPhoneGrounded_ = false;
    mutable float paperLandingTime_ = -1.0f;
    mutable std::optional<PhonePoseSample> phonePoseSample_;
    mutable Vec3 lastPhonePosition_;
    mutable PhoneTransformState framePhone_;
    mutable Vec3 framePhoneBodyScale_;
    mutable Vec3 framePhoneScreenScale_;

    static void drawFacetedRock(const room_environment::EnvironmentPropSpec& prop, int roomSeed, int roomIndex, int propIndex, float zOffset, const VisualColor& color, unsigned int texture=0, float textureWorldScale=1.0f);
    static void drawSlopeWedge(const SlopeSupport& slope, float zOffset, const VisualColor& color);
    static void drawTaperedSegment(const Vec3& start,const Vec3& end,float startRadius,float endRadius,const VisualColor& color,int sides=8);
    TvGifWall tvGifWall_;
    mutable int width_ = 1280;
    mutable int height_ = 720;
    unsigned int phoneModelList_ = 0;
    unsigned int phoneShadowList_ = 0;
    unsigned int commonTreeModelList_ = 0;
    unsigned int twistedTreeModelList_ = 0;
    unsigned int deadTreeModelList_ = 0;
    unsigned int pineTreeModelList_ = 0;
    unsigned int cityWindowBayModelList_ = 0;
    unsigned int cityWindowBaySmallModelList_ = 0;
    unsigned int cityDoorBayModelList_ = 0;
    unsigned int cityDoorWindowBayModelList_ = 0;
    unsigned int cityCorniceModelList_ = 0;
    unsigned int cityWallWindowBayModelList_ = 0;
    unsigned int cityWallDoorBayModelList_ = 0;
    unsigned int cityWallCornerModelList_ = 0;
    unsigned int cityCrownModelList_ = 0;
    HumanModelData humanModel_;
    mutable std::array<std::vector<float>, TARGET_COUNT> humanVerticesBySlot_;
    mutable std::array<bool, TARGET_COUNT> humanVerticesReady_{};
    struct EnemyPoseSample {
        std::uint64_t soulId = 0;
        std::int64_t bucket = -1;
        float animationTime = 0.0f;
        float attackTimer = 0.0f;
        float hitFlash = 0.0f;
        int attackVariant = 0;
    };
    mutable std::array<EnemyPoseSample, TARGET_COUNT> enemyPoseSamples_{};
    mutable std::int64_t enemyPoseBucket_ = 0;
    mutable int enemyPoseLastFrame_ = -1;
    mutable std::array<int, 2> enemyPoseRoom_{};
    int enemyPoseHz_ = 0;
    bool enemyPoseTrace_ = false;
    mutable EnemyPoseObservation enemyPoseObservation_{};
    mutable unsigned int datamoshTexture_ = 0;
    mutable unsigned int tvScreenTexture_ = 0;
    mutable unsigned int phoneDisplayTexture_ = 0;
    mutable unsigned int fieldGrassTexture_ = 0;
    mutable unsigned int soulGlassTexture_ = 0;
    mutable unsigned int plasterTexture_ = 0;
    unsigned int soulGlassModelList_ = 0;
    struct CityStreetTexture { unsigned int texture=0; int seed=0,room=0,tile=0,form=-1; };
    mutable std::array<CityStreetTexture,8> cityStreetTextures_{};
    mutable unsigned int barkTexture_ = 0;
    mutable unsigned int stoneTexture_ = 0;
    mutable unsigned int metalTexture_ = 0;
    mutable unsigned int sandTexture_ = 0;
    mutable unsigned int sterileTileTexture_ = 0;
    mutable unsigned int birdSpriteTexture_ = 0;
    mutable unsigned int foliageTexture_ = 0;
    mutable std::vector<unsigned char> phoneDisplayPixels_;
    mutable unsigned long long phoneDisplayCacheKey_ = 0;
    mutable bool phoneDisplayCacheValid_ = false;
    mutable bool phoneDisplayTextureAllocated_ = false;
    mutable bool datamoshFrameReady_ = false;
    mutable float datamoshProjection_[16]{};
    mutable float datamoshView_[16]{};

    mutable int datamoshWidth_ = 0;
    mutable int datamoshHeight_ = 0;
    float titlePointerX_=0.0f,titlePointerY_=0.0f;
    bool titlePointerActive_=false;
    bool hudVisible_ = true;
    render_contract::RuntimeLightingControl lightingControl_{};
    render_contract::RuntimeShadowControl shadowControl_{};
    mutable ShadowObservation shadowObservation_{};
    bool lightingObservationEnabled_ = false;
    mutable lighting_evidence::RendererLightingObservation lightingObservation_{};
    mutable unsigned int shadowFramebuffer_ = 0;
    mutable unsigned int shadowDepthTexture_ = 0;
    mutable int shadowMapSize_ = 0;
    mutable bool shadowSupportChecked_ = false;
    mutable bool shadowMapSupported_ = false;
    mutable room_environment::RoomGeometryCapacityPlan frameRoomGeometry_{};
    mutable world::finite_ground::Footprint frameGroundFootprint_{};
    mutable room_environment::RoomEnvironmentPlan roomPlan_{};
    mutable std::optional<std::array<int, 3>> roomPlanKey_;
    mutable bool shadowGeometryPass_ = false;
    mutable bool shadowReceiverPass_ = false;
    mutable float shadowProjection_[16]{};
    mutable float shadowView_[16]{};
    mutable std::uint64_t shadowProjectionHash_ = 0;
    mutable coastal_water::Simulation coastalWaterSimulation_{};
    mutable float coastalWaterTime_ = -1.0f;
    mutable int coastalWaterSeed_ = 0;
    mutable int coastalWaterRoom_ = -1;
    mutable Vec3 coastalWaterPreviousPlayer_{};

    void drawRoomTile(const GameState& state, const room_environment::RoomEnvironmentPlan& plan, int tileIndex, const scene_lighting_response::Response& lightingResponse) const;
    bool ensureShadowMap(int size) const;
    bool renderShadowDepth(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,const scene_lighting_response::Response& response,const Vec3& sunDirection,render_contract::ShadowQuality quality) const;
    bool renderLocalShadowDepth(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,const scene_lighting_response::Response& response,const room_lighting::LocalShadowSource& source,render_contract::ShadowQuality quality) const;
    void drawShadowGeometry(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,const scene_lighting_response::Response& response,render_contract::ShadowQuality quality, const Vec3* doorwayEye=nullptr) const;
    void drawLocalShadowReceivers(const GameState& state) const;
    void applyMappedShadow(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,const scene_lighting_response::Response& response,render_contract::ShadowQuality quality,float strength,const Vec3* doorwayEye) const;
    void drawShadowDepthMap() const;
    void updateCoastalWater(const GameState& state, const room_environment::RoomEnvironmentPlan& plan) const;
    void drawFieldGrass(float halfWidth, float minZ, float maxZ, float y, bool worldAligned = false) const;
    void drawCityGround(const GameState& state,int tileIndex,room_environment::RoomForm form,bool finite) const;
    static void drawTexturedBox(unsigned int texture,const Vec3& position,const Vec3& scale,float pitch,float yaw,float roll,const VisualColor& tint,float textureWorldScale,float texturePhase=0.0f);
    void drawBirdFlocks(const GameState& state, int tileIndex, room_environment::RoomSetting setting) const;
    void drawFoliageCards(const Vec3& center,const Vec3& size,float yaw,const VisualColor& tint,unsigned int seed) const;
    void drawFieldBackdrop(const GameState& state,int tileIndex) const;
    void drawCityStreet(const GameState& state,int tileIndex,room_environment::RoomForm form,bool finite) const;
    static Vec3 applyCamera(const GameState& state, float aspect);
    static void drawStaticModel(unsigned int list, const Vec3& position, const Vec3& scale, const Quat& orientation);
    void drawHumanModel(const TargetState& target, float time, room_environment::RoomSetting setting, std::size_t slot, bool shadow = false) const;
    static void drawEnemyReactionBillboard(const GameState& state,const TargetState& target);
    static void drawSoulFlesh(const TargetState& target,const Vec3& center);
    void drawSecretTvScreen(const GameState& state, float phoneProximity) const;
    void drawPhoneDisplayTexture(const GameState& state, const DeveloperCodecState* codec) const;
    void drawHud(const GameState& state) const;
    void drawDeveloperCodec(const DeveloperCodecState& codec) const;
    void drawDoorDataMosh(const GameState& state) const;
};
