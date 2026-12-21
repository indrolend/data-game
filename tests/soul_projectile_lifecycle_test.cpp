#include <cmath>
#include <cstdio>
#include <memory>

#include "Game.hpp"

struct SoulProjectileLifecycleAccess {
    static void bullets(Game& game, float dt) { game.updateBullets(dt); }
    static int melee(Game& game) { return game.applyMeleeHits(); }
};

namespace {

constexpr float kDt = 1.0f / 60.0f;

float speed(const Vec3& v) { return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z); }
bool near(float a,float b,float e=0.002f){return std::fabs(a-b)<=e;}

void isolate(Game& game) {
    game.reset();
    GameState& state=game.fixtureMutableState();
    state.roomClear=true;
    for(auto& target:state.targets)target.alive=false;
    for(auto& bullet:state.bullets)bullet=BulletState{};
    state.player.souls=0;
    state.player.storedSoulBrute.fill(false);
    state.player.storedSouls.fill(SoulRecord{});
    state.vacuum=VacuumState{};
    state.roomColliderCount=0;
    for(auto& collider:state.roomColliders)collider=RoomCollider{};
}

void box(Game& game,int index,Vec3 center,Vec3 size){
    auto& state=game.fixtureMutableState();state.roomColliderCount=std::max(state.roomColliderCount,index+1);
    auto& c=state.roomColliders[index];c.center=center;c.width=size.x;c.height=size.y;c.depth=size.z;
    c.minX=center.x-size.x*0.5f;c.maxX=center.x+size.x*0.5f;c.bottomY=center.y-size.y*0.5f;c.topY=center.y+size.y*0.5f;c.minZ=center.z-size.z*0.5f;c.maxZ=center.z+size.z*0.5f;
}

BulletState& soul(Game& game,std::uint64_t id=77) {
    BulletState& bullet=game.fixtureMutableState().bullets[0];
    bullet=BulletState{};bullet.alive=true;bullet.life=3.0f;
    bullet.soul={id,false,4};
    return bullet;
}

} // namespace

int main(){
    bool ok=true;
    auto wallStorage=std::make_unique<Game>();Game& wall=*wallStorage;isolate(wall);auto& wb=soul(wall);wb.pos={14.70f,2.0f,0};wb.vel={12,0,0};
    SoulProjectileLifecycleAccess::bullets(wall,kDt);
    ok&=wb.alive&&!wb.dropped&&wb.vel.x<0&&speed(wb.vel)<12.1f&&speed(wb.vel)>8.0f&&wb.soul.id==77;

    auto ceilingStorage=std::make_unique<Game>();Game& ceiling=*ceilingStorage;isolate(ceiling);auto& cb=soul(ceiling);cb.pos={0,7.9f,0};cb.vel={0,12,0};
    SoulProjectileLifecycleAccess::bullets(ceiling,kDt);
    ok&=cb.vel.y<0&&cb.alive&&cb.soul.id==77;

    auto floorStorage=std::make_unique<Game>();Game& floor=*floorStorage;isolate(floor);auto& fb=soul(floor);fb.pos={0,0.20f,0};fb.vel={0,-8,0};
    SoulProjectileLifecycleAccess::bullets(floor,kDt);
    ok&=fb.alive&&fb.dropped&&near(speed(fb.vel),0.0f)&&fb.soul.id==77;


    for (const float y : {0.05f, -0.05f}) {
        auto contact = std::make_unique<Game>();
        isolate(*contact);
        auto& cube = soul(*contact, 915);
        cube.pos = {0.0f, y, 0.0f};
        cube.vel = {0.0f, -4.0f, 0.0f};
        SoulProjectileLifecycleAccess::bullets(*contact, kDt);

        const bool passed = cube.alive && cube.soul.id == 915 &&
            (y > 0.0f
                ? cube.dropped && cube.pos.y > y && near(speed(cube.vel), 0.0f)
                : !cube.dropped && cube.pos.y < y);

        std::printf("SOUL_CONTACT %s %s y=%.3f dropped=%d\n",
            y > 0.0f ? "shallow" : "underneath",
            passed ? "PASS" : "FAIL", cube.pos.y, cube.dropped);
        ok &= passed;
    }

    auto abyss = std::make_unique<Game>();
    isolate(*abyss);
    auto& fallen = soul(*abyss, 911);
    fallen.pos = {13.5f, 0.34f, 0.0f};
    fallen.vel = {0.0f,-4.0f,0.0f};
    for (int frame=0;frame<12;++frame) SoulProjectileLifecycleAccess::bullets(*abyss,kDt);
    ok &= fallen.alive && !fallen.dropped && fallen.pos.y<0.0f && fallen.soul.id==911;
    for (int frame=0;frame<180;++frame) SoulProjectileLifecycleAccess::bullets(*abyss,kDt);
    ok &= fallen.alive && fallen.dropped && near(fallen.pos.x,0.0f) &&
        fallen.pos.y>0.08f && fallen.soul.id==911;

    auto shelf = std::make_unique<Game>();
    isolate(*shelf);
    box(*shelf,0,{0.0f,0.75f,0.0f},{2.0f,1.5f,2.0f});
    auto& landed=soul(*shelf,912);
    landed.pos={0.0f,1.8f,0.0f};
    landed.vel={0.0f,-8.0f,0.0f};
    SoulProjectileLifecycleAccess::bullets(*shelf,kDt);
    const float shelfContact=landed.pos.y;
    SoulProjectileLifecycleAccess::bullets(*shelf,kDt);
    ok &= landed.dropped && shelfContact>1.5f && near(landed.pos.y,shelfContact) &&
        landed.soul.id==912;

    auto raisedEnemy = std::make_unique<Game>();
    isolate(*raisedEnemy);
    auto& target = raisedEnemy->fixtureMutableState().targets[0];
    target.alive=true;target.health=1.0f;target.armor=2.0f;target.pos={0.0f,3.0f,0.0f};
    auto& highShot=soul(*raisedEnemy,913);
    highShot.pos={-0.4f,3.57f,0.0f};highShot.vel={12.0f,0.0f,0.0f};
    SoulProjectileLifecycleAccess::bullets(*raisedEnemy,kDt);
    ok &= target.armor<2.0f;
    const float armorAfterHighShot=target.armor;
    auto& lowShot=soul(*raisedEnemy,914);
    lowShot.pos={-0.4f,0.65f,0.0f};lowShot.vel={12.0f,0.0f,0.0f};
    SoulProjectileLifecycleAccess::bullets(*raisedEnemy,kDt);
    ok &= target.armor==armorAfterHighShot;

    auto meleeStorage=std::make_unique<Game>();Game& melee=*meleeStorage;isolate(melee);auto& mb=soul(melee);mb.pos={0,0.45f,-1.0f};mb.vel={0,0,1};
    auto& ms=melee.fixtureMutableState();ms.player.pos={0,0.08f,0};ms.phoneTransform.position={0,0.45f,0};
    ms.camera.forward=normalized(Vec3{0,0.25f,-1});
    ms.meleeVisual=MeleeVisualState{};ms.meleeVisual.direction={0,0,-1};ms.meleeVisual.range=2.0f;ms.meleeVisual.hitRadius=0.6f;
    const int meleeHits=SoulProjectileLifecycleAccess::melee(melee);
    ok&=meleeHits==1&&mb.vel.z<0&&mb.vel.y>0&&speed(mb.vel)>22.0f&&speed(mb.vel)<26.0f&&mb.contactCooldown>0;

    auto lungeStorage=std::make_unique<Game>();Game& lunge=*lungeStorage;isolate(lunge);auto& lb=soul(lunge);lb.pos={0,0.45f,-0.2f};lb.vel={0,0,1};
    auto& ls=lunge.fixtureMutableState();ls.player.pos={0,0.08f,0};ls.phoneTransform.position={0,0.45f,-0.4f};
    ls.camera.forward=normalized(Vec3{0,0.35f,-1});
    ls.meleeVisual=MeleeVisualState{};ls.meleeVisual.direction={0,0,-1};ls.meleeVisual.locomotionLunge=true;
    ls.meleeVisual.contactPositionValid=true;ls.meleeVisual.previousContactPosition={0,0.45f,0.2f};
    const int lungeHits=SoulProjectileLifecycleAccess::melee(lunge);
    ok&=lungeHits==1&&lb.vel.z<0&&lb.vel.y>0&&speed(lb.vel)>33.0f&&ls.hud.criticalHitPulse>0.9f;

    auto forgivingStorage=std::make_unique<Game>();Game& forgiving=*forgivingStorage;isolate(forgiving);auto& forgivingBullet=soul(forgiving,992);forgivingBullet.pos={0.88f,0.45f,-1.0f};forgivingBullet.vel={0,0,1};
    auto& forgivingState=forgiving.fixtureMutableState();forgivingState.player.pos={0,0.08f,0};forgivingState.phoneTransform.position={0,0.45f,0};forgivingState.camera.forward={0,0,-1};
    forgivingState.meleeVisual=MeleeVisualState{};forgivingState.meleeVisual.direction={0,0,-1};forgivingState.meleeVisual.range=2.0f;forgivingState.meleeVisual.hitRadius=0.6f;
    ok&=SoulProjectileLifecycleAccess::melee(forgiving)==1&&forgivingBullet.vel.z<0;

    auto flightStorage=std::make_unique<Game>();Game& flight=*flightStorage;isolate(flight);auto& flightBullet=soul(flight,993);flightBullet.pos={0,0.95f,0};flightBullet.vel={0,2.0f,-25.0f};
    int airborneFrames=0;while(airborneFrames<180&&flightBullet.alive&&!flightBullet.dropped){SoulProjectileLifecycleAccess::bullets(flight,kDt);++airborneFrames;}
    ok&=flightBullet.dropped&&airborneFrames>=45;

    auto recoveryStorage=std::make_unique<Game>();Game& recovery=*recoveryStorage;isolate(recovery);auto& rb=soul(recovery,991);rb.pos={0,1.0f,0.35f};rb.dropped=true;
    auto& rs=recovery.fixtureMutableState();rs.vacuum.active=true;rs.phoneTransform.vacuumPullPoint={0,1.0f,0};rs.phoneTransform.screenNormal={0,0,1};
    SoulProjectileLifecycleAccess::bullets(recovery,kDt);
    ok&=!rb.alive&&rs.player.souls==1&&rs.player.storedSouls[0].id==991&&rs.player.storedSouls[0].originRoom==4;

    auto replayAStorage=std::make_unique<Game>();Game& replayA=*replayAStorage;auto replayBStorage=std::make_unique<Game>();Game& replayB=*replayBStorage;isolate(replayA);isolate(replayB);
    auto& a=soul(replayA,1234);auto& b=soul(replayB,1234);a.pos=b.pos={14.7f,2.0f,0};a.vel=b.vel={9,3,-2};
    for(int i=0;i<90;++i){SoulProjectileLifecycleAccess::bullets(replayA,kDt);SoulProjectileLifecycleAccess::bullets(replayB,kDt);}
    ok&=a.alive==b.alive&&a.dropped==b.dropped&&a.soul.id==b.soul.id&&near(a.pos.x,b.pos.x)&&near(a.pos.y,b.pos.y)&&near(a.pos.z,b.pos.z)&&near(a.vel.x,b.vel.x)&&near(a.vel.y,b.vel.y)&&near(a.vel.z,b.vel.z);

    auto xFaceStorage=std::make_unique<Game>();Game& xFace=*xFaceStorage;isolate(xFace);box(xFace,0,{0,1,0},{2,2,2});auto& xb=soul(xFace,481);xb.pos={-2,1,0};xb.vel={90,0,0};SoulProjectileLifecycleAccess::bullets(xFace,1.0f/30.0f);
    ok&=xb.alive&&!xb.dropped&&xb.vel.x<0&&xb.soul.id==481;
    const float xAfter=xb.pos.x;for(int i=0;i<4;++i)SoulProjectileLifecycleAccess::bullets(xFace,kDt);
    ok&=xb.vel.x<0&&xb.pos.x<xAfter;

    auto zFaceStorage=std::make_unique<Game>();Game& zFace=*zFaceStorage;isolate(zFace);box(zFace,0,{0,1,0},{2,2,2});auto& zb=soul(zFace,482);zb.pos={0,1,-2};zb.vel={0,0,90};SoulProjectileLifecycleAccess::bullets(zFace,1.0f/30.0f);
    ok&=zb.alive&&!zb.dropped&&zb.vel.z<0&&zb.soul.id==482;

    auto topStorage=std::make_unique<Game>();Game& top=*topStorage;isolate(top);box(top,0,{0,1,0},{2,2,2});auto& tb=soul(top,483);tb.pos={0,3,0};tb.vel={0,-90,0};SoulProjectileLifecycleAccess::bullets(top,1.0f/30.0f);
    ok&=tb.alive&&tb.dropped&&tb.soul.id==483&&near(speed(tb.vel),0.0f);

    auto playgroundStorage=std::make_unique<Game>();Game& playground=*playgroundStorage;playground.debugStartRoomInspector();playground.debugStepRoomInspector(1,false);
    for(int attempt=0;attempt<64&&room_environment::roomPlan(playground.state().roomSeed,playground.state().roomIndex).traversalIntent!=room_environment::RoomTraversalIntent::Playground;++attempt)playground.debugStepRoomInspector(0,true);
    auto& ps=playground.fixtureMutableState();for(auto& target:ps.targets)target.alive=false;for(auto& bullet:ps.bullets)bullet=BulletState{};
    const auto playgroundPlan=room_environment::roomPlan(ps.roomSeed,ps.roomIndex);const int playgroundCollider=playgroundPlan.obstacleCount;const RoomCollider& platform=ps.roomColliders[playgroundCollider];
    auto& pb=soul(playground,484);pb.pos={platform.minX-1.0f,platform.center.y,platform.center.z};pb.vel={90,0,0};SoulProjectileLifecycleAccess::bullets(playground,1.0f/30.0f);
    ok&=playgroundPlan.setting==room_environment::RoomSetting::City&&playgroundPlan.form==room_environment::RoomForm::Corridor&&playgroundPlan.traversalIntent==room_environment::RoomTraversalIntent::Playground&&
        playgroundCollider<ps.roomColliderCount&&pb.alive&&!pb.dropped&&pb.vel.x<0&&pb.soul.id==484;

    if(!ok){std::fprintf(stderr,"SOUL_PROJECTILE_LIFECYCLE_FAILED wall=%.2f ceiling=%.2f melee=%.2f lunge=%.2f recovered=%d replay=%llu/%llu\n",wb.vel.x,cb.vel.y,speed(mb.vel),speed(lb.vel),rs.player.souls,static_cast<unsigned long long>(a.soul.id),static_cast<unsigned long long>(b.soul.id));return 1;}
    std::printf("SOUL_PROJECTILE_LIFECYCLE_OK wall=REFLECT ceiling=REFLECT floor=DROP melee=%.2f lunge=%.2f recovery_id=%llu deterministic=MATCH\n",speed(mb.vel),speed(lb.vel),static_cast<unsigned long long>(rs.player.storedSouls[0].id));
    std::printf("SOUL_ROOM_COLLISION_OK X_FACE Z_FACE TOP_DROP PLAYGROUND NO_TUNNEL NO_REHIT IDENTITY DETERMINISM\n");
    return 0;
}
