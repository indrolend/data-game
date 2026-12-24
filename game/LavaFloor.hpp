#pragma once
#include "RoomEnvironment.hpp"

namespace lava {
struct Patch { float x, z, width, depth; };

inline int count(int room) {
    return room <= 1 ? 0 : std::min(8, 3 + room / 3);
}

inline Patch patch(int seed, int room, int i) {
    const auto k = room_environment::roomKey(seed, room) + i * 977u;
    const auto u = room_environment::unit;
    return {
        (u(k+1)-0.5f)*19.0f,
        (u(k+2)-0.5f)*23.0f,
        1.5f+u(k+3)*2.5f,
        1.5f+u(k+4)*2.5f
    };
}


inline float radius(const Patch& p){
    return std::min(p.width,p.depth)*0.22f;
}

inline float signedDistance(const Patch& p,float x,float z){
    const float r=radius(p);
    const float qx=std::abs(x-p.x)-p.width*0.5f+r;
    const float qz=std::abs(z-p.z)-p.depth*0.5f+r;
    return std::hypot(std::max(qx,0.0f),std::max(qz,0.0f))
        +std::min(std::max(qx,qz),0.0f)-r;
}

inline float immersion(int seed,int room,float x,float z) {
    float depth=0.0f;
    for(int i=0;i<count(room);++i){
        const auto p=patch(seed,room,i);
        const float edge=-signedDistance(p,x,z);
        const float t=std::clamp(edge/0.45f,0.0f,1.0f);
        depth=std::max(depth,t*t*(3.0f-2.0f*t));
    }
    return depth;
}
inline bool contains(int seed,int room,float x,float z){
    return immersion(seed,room,x,z)>0.0f;
}
}
