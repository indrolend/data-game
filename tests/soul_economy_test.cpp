#include <cmath>
#include <cstdio>
#include <memory>

#include "Game.hpp"
#include "SoulEconomy.hpp"

namespace {

constexpr float kDt = 1.0f / 60.0f;

bool near(float a, float b, float epsilon = 0.0005f) {
    return std::fabs(a - b) <= epsilon;
}

void prepare(Game& game, int souls, float battery) {
    game.reset();
    GameState& state = game.fixtureMutableState();
    state.player.souls = souls;
    state.player.battery = battery;
    state.player.grounded = true;
    state.player.vel = {};
    state.player.jumpVel = 0.0f;
    state.progression.run.batteryRegenLock = 0.0f;
    state.progression.run.headshotRegenTax = 0.0f;
    state.progression.run.headshotRechargeBoost = 0.0f;
    state.secretTv.signal = 0;
    for (auto& target : state.targets) target.alive = false;
}

}  // namespace

int main() {
    bool ok = true;
    const auto idleDemand=soul_economy::batteryDemand({});
    soul_economy::BatteryDemandInput combinedInput;
    combinedInput.forward=1.0f;
    combinedInput.sprint=true;
    combinedInput.grounded=false;
    combinedInput.vacuumActive=true;
    combinedInput.vacuumPower=0.20f;
    const auto combinedDemand=soul_economy::batteryDemand(combinedInput);
    soul_economy::BatteryDemandInput presentationOnlyInput;
    presentationOnlyInput.meleeActive=true;
    const auto presentationOnlyDemand=soul_economy::batteryDemand(presentationOnlyInput);
    ok &= !idleDemand.active && near(idleDemand.drainPerSecond,0.0f);
    ok &= combinedDemand.active && near(combinedDemand.drainPerSecond,
        soul_economy::BATTERY_SPRINT_DRAIN+soul_economy::BATTERY_AIR_DRAIN+
        soul_economy::BATTERY_VACUUM_DRAIN*0.35f);
    ok &= presentationOnlyDemand.active && near(presentationOnlyDemand.drainPerSecond,0.0f);
    const float empty = soul_economy::passiveRegenMultiplier(0);
    const float moderate = soul_economy::passiveRegenMultiplier(PHONE_CAPACITY / 2);
    const float full = soul_economy::passiveRegenMultiplier(PHONE_CAPACITY);
    ok &= near(empty, 1.0f);
    ok &= empty > moderate && moderate > full && full > 0.0f;

    Game emptyIdle;
    Game moderateIdle;
    Game fullIdle;
    prepare(emptyIdle, 0, 20.0f);
    prepare(moderateIdle, PHONE_CAPACITY / 2, 20.0f);
    prepare(fullIdle, PHONE_CAPACITY, 20.0f);
    emptyIdle.update(kDt);
    moderateIdle.update(kDt);
    fullIdle.update(kDt);
    const float emptyGain = emptyIdle.state().player.battery - 20.0f;
    const float moderateGain = moderateIdle.state().player.battery - 20.0f;
    const float fullGain = fullIdle.state().player.battery - 20.0f;
    ok &= emptyGain > moderateGain && moderateGain > fullGain;
    ok &= near(moderateGain / emptyGain, moderate, 0.002f);
    ok &= near(fullGain / emptyGain, full, 0.002f);

    Game emptySprint;
    Game fullSprint;
    prepare(emptySprint, 0, 80.0f);
    prepare(fullSprint, PHONE_CAPACITY, 80.0f);
    emptySprint.setTouchControls(0.0f, 1.0f, 0.0f, 0.0f, false, true, false, false, false, false);
    fullSprint.setTouchControls(0.0f, 1.0f, 0.0f, 0.0f, false, true, false, false, false, false);
    emptySprint.update(kDt);
    fullSprint.update(kDt);
    const float emptyCost = 80.0f - emptySprint.state().player.battery;
    const float fullCost = 80.0f - fullSprint.state().player.battery;
    ok &= near(emptyCost, fullCost);
    ok &= near(emptySprint.state().player.pos.x, fullSprint.state().player.pos.x);
    ok &= near(emptySprint.state().player.pos.z, fullSprint.state().player.pos.z);
    ok &= near(emptySprint.state().player.vel.x, fullSprint.state().player.vel.x);
    ok &= near(emptySprint.state().player.vel.z, fullSprint.state().player.vel.z);

    Game firedSoul;
    prepare(firedSoul, PHONE_CAPACITY / 2, 80.0f);
    firedSoul.setTouchControls(0.0f, 0.0f, 0.0f, 0.0f, false, false, false, false, true, false);
    firedSoul.update(kDt);
    ok &= firedSoul.state().player.souls == PHONE_CAPACITY / 2 - 1;
    GameState& afterShot = firedSoul.fixtureMutableState();
    afterShot.input = {};
    afterShot.player.battery = 20.0f;
    afterShot.progression.run.batteryRegenLock = 0.0f;
    afterShot.energy.dischargeTimer = 0.0f;
    for (auto& pending : afterShot.pendingShots) pending.active = false;
    firedSoul.update(kDt);
    const float postShotGain = firedSoul.state().player.battery - 20.0f;
    ok &= postShotGain > moderateGain;
    ok &= near(postShotGain / emptyGain,
        soul_economy::passiveRegenMultiplier(PHONE_CAPACITY / 2 - 1), 0.002f);

    auto functionGame=std::make_unique<Game>();
    functionGame->reset();
    auto& functionState=functionGame->fixtureMutableState();
    for(auto& target:functionState.targets)target=TargetState{};
    functionState.player.pos={0,0.08f,0};functionState.player.battery=20;
    const auto check=[&](bool condition,const char* name){
        if(!condition)std::fprintf(stderr,"FUNCTION_CONTRACT_FAIL %s\n",name);
        ok &= condition;
    };
    const auto pickup=[&](FunctionId id){
        auto& flower=functionGame->fixtureMutableState().flowers[0];
        flower=FlowerPowerupState{};flower.active=true;flower.function=id;
        flower.pos=functionGame->state().player.pos;flower.baseY=flower.pos.y;
        functionGame->update(kDt);
    };
    check(!functionGame->invokeSacrifice(),"locked_invocation");
    pickup(FunctionId::None);
    check(functionState.energy.flowerStacks==1&&functionState.progression.run.sacrificeLevel==0,"ordinary_pickup");
    pickup(FunctionId::Sacrifice);
    check(functionState.progression.run.sacrificeLevel==1&&functionState.energy.flowerStacks==1,"function_pickup");
    check(!functionGame->invokeSacrifice(),"empty_inventory");
    check(functionGame->debugSpawnStoredSoul(),"stored_soul_fixture");
    functionState.player.battery=100;
    check(!functionGame->invokeSacrifice()&&functionState.player.souls==1,"full_battery_no_loss");
    functionState.player.battery=20;
    check(functionGame->invokeSacrifice()&&functionState.player.souls==0&&near(functionState.player.battery,40),"level_one_conversion");
    pickup(FunctionId::Sacrifice);
    check(functionState.progression.run.sacrificeLevel==2,"duplicate_acquisition");
    for(int i=0;i<12;++i)pickup(FunctionId::Sacrifice);
    check(functionState.progression.run.sacrificeLevel==10,"level_cap");
    check(functionGame->debugSpawnStoredSoul(),"second_stored_soul");
    functionState.player.battery=10;
    const float supplemental=functionState.energy.supplementalValue;
    check(functionGame->invokeSacrifice()&&near(functionState.player.battery,75)&&functionState.player.souls==0&&near(functionState.energy.supplementalValue,supplemental),"level_ten_conversion");
    // Restore the actual run-owned function inventory from a checkpoint.
    auto checkpoint=std::make_unique<Game::Checkpoint>(functionGame->captureCheckpoint());
    functionGame->reset();
    check(functionGame->state().progression.run.sacrificeLevel==0,"reset_ownership");
    functionGame->restoreCheckpoint(*checkpoint);
    check(functionGame->state().progression.run.sacrificeLevel==10&&
          near(functionGame->state().player.battery,75),"checkpoint_function_ownership");
    auto& advance=functionGame->fixtureMutableState();
    advance.progression.run.functionDropSerial=17;
    advance.roomClear=true;advance.player.pos={0,PHONE_MODEL_HEIGHT*.5f,-20.8f};
    advance.player.vel={0,0,-20};advance.player.grounded=true;
    const auto normalLifetime=advance.progression.permanent.lifetimeRoomsCleared;
    for(int i=0;i<8&&functionGame->state().roomIndex==1;++i){
        functionGame->setTouchControls(0,1,0,0,false,false,false,false,false,false);
        functionGame->update(kDt);
    }
    check(functionGame->state().roomIndex>1&&
          functionGame->state().progression.run.sacrificeLevel==10&&
          functionGame->state().progression.run.functionDropSerial==17,"function_survives_room_transition");
    check(functionGame->state().progression.permanent.lifetimeRoomsCleared==normalLifetime+1,
          "normal_room_reward_preserved");
    check(!functionGame->invokeSacrifice(),"upgrade_menu_blocks_invocation");

    // Drive the ordinary melee-to-flower path. Changing only the function
    // serial can affect flower kind but must not consume another RNG value.
    bool sawFunction=false,sawOrdinary=false,sawDifferentKind=false;
    const auto bruteFixture=[](Game& game,unsigned seed,unsigned serial){
        game.reset();
        auto& state=game.fixtureMutableState();
        for(auto& target:state.targets)target=TargetState{};
        for(auto& request:state.respawnQueue)request=HumanRespawnRequest{};
        state.cinematic=CinematicState{};
        state.player.pos={0,.08f,0};state.player.grounded=true;
        state.camera.yaw=0;state.camera.pitch=0;state.camera.forward={0,0,-1};
        auto& target=state.targets[0];target=TargetState{};
        target.alive=true;target.brute=true;target.armor=.10f;target.health=1;
        target.attackCooldown=999;target.pos=state.player.pos+Vec3{0,0,-.75f};
        target.walkTarget=target.pos;
        state.flowerRandomState=seed;
        state.progression.run.functionDropSerial=serial;
        game.setTouchControls(0,0,0,0,false,false,false,true,false,false);
        game.update(kDt);
        game.setTouchControls(0,0,0,0,false,false,false,false,false,false);
        game.update(kDt);
    };
    auto dropA=std::make_unique<Game>();
    auto dropB=std::make_unique<Game>();
    for(unsigned seed=1;seed<=128&&!(sawFunction&&sawOrdinary&&sawDifferentKind);++seed){
        bruteFixture(*dropA,seed,0);bruteFixture(*dropB,seed,1);
        const auto& a=dropA->state();const auto& b=dropB->state();
        check(a.targets[0].slurpable&&b.targets[0].slurpable,"brute_defeated");
        check(a.flowerRandomState==b.flowerRandomState,"function_assignment_rng_isolation");
        check(a.flowers[0].active==b.flowers[0].active,"same_drop_decision");
        if(!a.flowers[0].active)continue;
        check(near(a.flowers[0].pos.x,b.flowers[0].pos.x)&&near(a.flowers[0].pos.z,b.flowers[0].pos.z),
              "same_flower_position");
        const auto kind=a.flowers[0].function;
        sawDifferentKind|=kind!=b.flowers[0].function;
        sawFunction|=kind==FunctionId::Sacrifice;sawOrdinary|=kind==FunctionId::None;
        auto& state=dropA->fixtureMutableState();
        state.player.pos=state.flowers[0].pos;state.player.vel={};
        dropA->update(kDt);
        check(!dropA->state().flowers[0].active,"generated_flower_picked_up");
        check(kind==FunctionId::Sacrifice?dropA->state().progression.run.sacrificeLevel==1:
              dropA->state().energy.flowerStacks==1,"generated_flower_effect");
    }
    check(sawFunction&&sawOrdinary&&sawDifferentKind,"both_drop_kinds_and_serial_counterfactual");

    auto lab=std::make_unique<Game>();
    lab->debugStartTraversalLab();
    auto& labState=lab->fixtureMutableState();
    const auto lifetime=labState.progression.permanent.lifetimeRoomsCleared;
    const auto revision=labState.progression.permanent.revision;
    labState.player.pos={0,PHONE_MODEL_HEIGHT*.5f,-20.8f};
    labState.player.vel={0,0,-20};labState.player.grounded=true;
    for(int i=0;i<8&&lab->state().roomIndex==1;++i){
        lab->setTouchControls(0,1,0,0,false,false,false,false,false,false);
        lab->update(kDt);
    }
    check(lab->state().roomIndex>1,"lab_crossed_door");
    check(lab->state().testRun,"test_mode_retained_after_door");
    check(lab->state().progression.permanent.lifetimeRoomsCleared==lifetime&&
          lab->state().progression.permanent.revision==revision,"lab_no_permanent_reward");
    lab->reset();check(!lab->state().testRun,"reset_returns_normal_rules");

    if (!ok) {
        std::fprintf(stderr,
            "SOUL_ECONOMY_FAILED multipliers=%.4f/%.4f/%.4f regen=%.4f/%.4f/%.4f post_shot=%.4f costs=%.4f/%.4f\n",
            empty, moderate, full, emptyGain, moderateGain, fullGain, postShotGain, emptyCost, fullCost);
        return 1;
    }
    std::printf(
        "SOUL_ECONOMY_OK multipliers=%.4f/%.4f/%.4f regen=%.4f/%.4f/%.4f post_shot=%.4f costs=%.4f/%.4f movement=MATCH\n",
        empty, moderate, full, emptyGain, moderateGain, fullGain, postShotGain, emptyCost, fullCost);
    return 0;
}
