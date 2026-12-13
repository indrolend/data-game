#include <cassert>
#include <cstdio>
#include "gameplay/EnemyLocomotion.hpp"
#include "gameplay/PhysicalEnemyBody.hpp"

static void verifyCoupledRecovery(){
    using namespace gameplay;

    for(bool interrupt : {false,true}){
        EnemyLocomotionState locomotion{};
        PhysicalEnemyBodyState body{};
        body.initialized=true;
        body.fallen=true;
        body.bodyPitch=1.0f;

        EnemyLocomotionInput input{};
        PhysicalEnemyBodyInput physical{};
        input.dt=physical.dt=1.f/60.f;
        input.grounded=physical.grounded=true;

        bool available=false;
        auto terrain=[&](const Vec3& p){
            return EnemyFootSupport{p,{0,1,0},available};
        };

        int readyTick=-1, standTick=-1, removedTick=-1;

        for(int t=0;t<600;++t){
            if(t==180) available=true;
            if(interrupt && readyTick>=0 && removedTick<0){
                available=false;
                removedTick=t;
            }

            input.fallen=body.fallen;
            input.bodyPitch=body.bodyPitch;
            input.bodyRoll=body.bodyRoll;

            auto feet=updateEnemyLocomotion(locomotion,input,terrain);
            physical.supportRecoveryReady=feet.supportRecoveryReady;
            physical.leftFootContact=feet.leftContact;
            physical.rightFootContact=feet.rightContact;
            physical.supportNormal=feet.supportNormal;
            physical.desiredVelocity=feet.supportedDesiredVelocity;
            physical.desiredYaw=feet.desiredYaw;

            if(feet.supportRecoveryReady && readyTick<0) readyTick=t;

            auto result=updatePhysicalEnemyBody(body,physical,input.bodyYaw);
            physical.actualVelocity=result.velocity;
            input.bodyVelocity=result.velocity;
            input.bodyYaw=result.yaw;

            if(!available){
                assert(!feet.supportRecoveryReady);
                assert(body.fallen);
            }

            if(!body.fallen){
                standTick=t;
                break;
            }
        }

        assert(readyTick>=180);
        assert(interrupt ? standTick<0 : standTick>=readyTick);

        std::printf("interrupt=%d ready=%d removed=%d stood=%d PASS\n",
            interrupt,readyTick,removedTick,standTick);
    }
}

#include <cassert>
#include <cmath>
#include <cstdio>

#include "gameplay/EnemyLocomotion.hpp"

int main() {
    verifyCoupledRecovery();
    {
        gameplay::EnemyLocomotionState recovery{};
        gameplay::EnemyLocomotionInput input{};
        input.dt = 1.0f / 60.0f;
        input.grounded = true;
        input.fallen = true;
        bool available = false;
        auto terrain = [&](const Vec3& p) {
            return gameplay::EnemyFootSupport{p, {0,1,0}, available};
        };

        for (int t=0; t<120; ++t) {
            auto o=gameplay::updateEnemyLocomotion(recovery,input,terrain);
            assert(!o.supportRecoveryReady);
            assert(o.leftContact == 0 && o.rightContact == 0);
        }

        available=true;
        bool ready=false;
        for (int t=0; t<120; ++t)
            ready=gameplay::updateEnemyLocomotion(recovery,input,terrain).supportRecoveryReady;
        assert(ready);

        available=false;
        auto lost=gameplay::updateEnemyLocomotion(recovery,input,terrain);
        assert(!lost.supportRecoveryReady);
        assert(lost.leftContact == 0 && lost.rightContact == 0);
    }

    using namespace gameplay;
    EnemyLocomotionState locomotion{};
    EnemyLocomotionInput input{};
    input.bodyPosition = {2.0f, 0.0f, 3.0f};
    input.bodyYaw = 0.0f;
    input.individuality = 0.25f;

    const auto flatSupport = [](const Vec3& candidate) {
        return EnemyFootSupport{{candidate.x, 0.0f, candidate.z}, {0.0f, 1.0f, 0.0f}, true};
    };
    initializeEnemyLocomotion(locomotion, input, flatSupport);
    assert(locomotion.initialized);
    assert(locomotion.left.planted && locomotion.right.planted);
    const Vec3 originalLeft = locomotion.left.plantPosition;
    const Vec3 originalRight = locomotion.right.plantPosition;

    // Root motion alone is not allowed to regenerate planted feet.
    input.bodyPosition = {4.0f, 0.0f, -1.0f};
    const auto output = enemyLocomotionOutput(locomotion);
    assert(std::abs(output.leftFootPosition.x - originalLeft.x) < 0.00001f);
    assert(std::abs(output.leftFootPosition.z - originalLeft.z) < 0.00001f);
    assert(std::abs(output.rightFootPosition.x - originalRight.x) < 0.00001f);
    assert(std::abs(output.rightFootPosition.z - originalRight.z) < 0.00001f);
    assert(std::abs(output.leftLoad + output.rightLoad - 1.0f) < 0.00001f);

    const auto centeredSupport = enemySupportRegion(
        originalLeft, 0.5f, 1.0f, originalRight, 0.5f, 1.0f,
        (originalLeft + originalRight) * 0.5f);
    assert(centeredSupport.state == EnemySupportState::Double);
    assert(centeredSupport.distance < 0.00001f);
    const auto leftOnlySupport = enemySupportRegion(
        originalLeft, 1.0f, 1.0f, originalRight, 0.0f, 0.0f, originalLeft);
    assert(leftOnlySupport.state == EnemySupportState::Left);

    EnemyLocomotionState walker{};
    input.bodyPosition = {0.0f, 0.0f, 0.0f};
    input.bodyVelocity = {};
    input.desiredTravelDirection = {0.0f, 0.0f, -1.0f};
    input.desiredSpeed = 2.0f;
    input.desiredYaw = 0.0f;
    input.dt = 1.0f / 60.0f;
    initializeEnemyLocomotion(walker, input, flatSupport);
    const Vec3 stancePlant = walker.right.plantPosition;
    bool sawSwing = false;
    bool sawNewPlant = false;
    for (int frame = 0; frame < 90; ++frame) {
        const auto step = updateEnemyLocomotion(walker, input, flatSupport);
        if (walker.swingFoot == 0 && !walker.left.planted) {
            sawSwing = true;
            assert(std::abs(step.rightFootPosition.x - stancePlant.x) < 0.00001f);
            assert(std::abs(step.rightFootPosition.z - stancePlant.z) < 0.00001f);
        }
        if (sawSwing && walker.swingFoot < 0 && walker.left.planted
            && walker.left.plantPosition.z < -0.10f) {
            sawNewPlant = true;
            break;
        }
    }
    assert(sawSwing);
    assert(sawNewPlant);
    assert(walker.physicalGaitPhase > 3.0f);

    // Intended forward momentum must not be mistaken for a shove. Normal
    // travel should stay out of emergency crouch/corrective-step behavior.
    EnemyLocomotionState cruising{};
    input.bodyPosition = {};
    input.bodyVelocity = {0.0f, 0.0f, -1.25f};
    input.desiredTravelDirection = {0.0f, 0.0f, -1.0f};
    input.desiredSpeed = 2.0f;
    input.constrainTrajectory = true;
    initializeEnemyLocomotion(cruising, input, flatSupport);
    float maximumCruiseUrgency = 0.0f;
    float supportedCruiseSpeed = 0.0f;
    for (int frame = 0; frame < 30; ++frame) {
        const auto cruise = updateEnemyLocomotion(cruising, input, flatSupport);
        maximumCruiseUrgency = std::max(maximumCruiseUrgency, cruise.recoveryUrgency);
        supportedCruiseSpeed = std::max(
            supportedCruiseSpeed, horizontalLength(cruise.supportedDesiredVelocity));
    }
    assert(maximumCruiseUrgency < 0.05f);
    assert(supportedCruiseSpeed > 0.82f);
    assert(supportedCruiseSpeed < 1.02f);

    // An instantaneous lateral target change must not become an instantaneous
    // sideways root request. The feet first brake and rotate a feasible travel
    // trajectory over multiple supported frames.
    EnemyLocomotionState turning{};
    input.bodyPosition = {};
    input.bodyVelocity = {0.0f, 0.0f, -0.85f};
    input.bodyYaw = 0.0f;
    input.desiredTravelDirection = {1.0f, 0.0f, 0.0f};
    input.desiredSpeed = 2.0f;
    input.desiredYaw = -1.57079632679f;
    initializeEnemyLocomotion(turning, input, flatSupport);
    const auto firstTurn = updateEnemyLocomotion(turning, input, flatSupport);
    assert(firstTurn.supportedDesiredVelocity.x > 0.0f);
    assert(firstTurn.supportedDesiredVelocity.x < 0.08f);
    assert(horizontalLength(firstTurn.supportedDesiredVelocity) < 0.20f);
    for (int frame = 0; frame < 90; ++frame)
        updateEnemyLocomotion(turning, input, flatSupport);
    assert(turning.feasibleTravelDirection.x > 0.80f);

    // A route commitment supplied by collision handling survives the direct
    // navigation request long enough for the feet to execute the turn.
    EnemyLocomotionState routed{};
    input.constrainTrajectory = false;
    input.bodyPosition = {};
    input.bodyVelocity = {};
    input.desiredTravelDirection = {0.0f, 0.0f, -1.0f};
    input.desiredSpeed = 1.0f;
    initializeEnemyLocomotion(routed, input, flatSupport);
    routed.committedTravelDirection = {1.0f, 0.0f, 0.0f};
    routed.directionalCommitmentTimer = 0.30f;
    const auto routedOutput = updateEnemyLocomotion(routed, input, flatSupport);
    assert(routed.committedTravelDirection.x > 0.99f);
    assert(routedOutput.supportedDesiredVelocity.x > 0.1f);
    assert(std::abs(routedOutput.supportedDesiredVelocity.z) < 0.01f);

    std::puts("ENEMY_LOCOMOTION_OK planted_feet=WORLD_SPACE step=UNLOAD_SWING_CONTACT_LOAD obstacle=INTENTION");
    return 0;
}
