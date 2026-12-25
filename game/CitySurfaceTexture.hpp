#pragma once
#include <array>
#include <vector>
#include "CityStreetGrammar.hpp"

namespace city_surface_texture {
constexpr int Size=32;
inline std::array<unsigned char,Size*Size*3> pixels(){
    std::array<unsigned char,Size*Size*3> out{};
    for(int y=0;y<Size;++y)for(int x=0;x<Size;++x){
        unsigned int h=static_cast<unsigned int>(x*2246822519u+y*3266489917u+0x85ebca6bu);h=(h^(h>>15))*2246822519u;h^=h>>13;
        const int aggregate=static_cast<int>(h&15u)-7;
        const bool seam=(x==0||y==0),repair=((x+2*y+7)%29)==0;
        const int base=seam?53:(repair?68:62+aggregate/2),i=(y*Size+x)*3;
        out[i]=static_cast<unsigned char>(base);out[i+1]=static_cast<unsigned char>(base+3);out[i+2]=static_cast<unsigned char>(base+5);
    }
    return out;
}
constexpr int StreetSize=1024;
// Prepare the complete, flat street from the same deterministic plan as its
// remaining three-dimensional furniture. No surface detail raises the floor.
inline std::vector<unsigned char> streetPixels(const city_street::Plan& street,
                                                std::uint32_t key,float width,float depth){
    const auto asphalt=pixels();
    std::vector<unsigned char> out(StreetSize*StreetSize*3);
    const auto sample=[&](int x,int z,int channel){
        const int a=static_cast<int>(x*width*Size/(StreetSize*2.15f))%Size;
        const int b=static_cast<int>(z*depth*Size/(StreetSize*2.15f))%Size;
        return asphalt[(b*Size+a)*3+channel];
    };
    for(int z=0;z<StreetSize;++z)for(int x=0;x<StreetSize;++x)
        for(int c=0;c<3;++c)out[(z*StreetSize+x)*3+c]=sample(x,z,c);
    const auto paint=[&](float x,float z,float w,float d,int r,int g,int b,bool grain=false){
        const int x0=std::clamp(static_cast<int>(std::floor((x-w*.5f+width*.5f)*StreetSize/width)),0,StreetSize);
        const int x1=std::clamp(static_cast<int>(std::ceil((x+w*.5f+width*.5f)*StreetSize/width)),0,StreetSize);
        const int z0=std::clamp(static_cast<int>(std::floor((z-d*.5f+depth*.5f)*StreetSize/depth)),0,StreetSize);
        const int z1=std::clamp(static_cast<int>(std::ceil((z+d*.5f+depth*.5f)*StreetSize/depth)),0,StreetSize);
        for(int j=z0;j<z1;++j)for(int i=x0;i<x1;++i){
            const int n=grain?(static_cast<int>(sample(i,j,0))-62):0;
            const int at=(j*StreetSize+i)*3;
            out[at]=static_cast<unsigned char>(std::clamp(r+n,0,255));
            out[at+1]=static_cast<unsigned char>(std::clamp(g+n,0,255));
            out[at+2]=static_cast<unsigned char>(std::clamp(b+n,0,255));
        }
    };
    paint(0,0,street.roadHalfWidth*2,depth,52,55,58,true);
    for(float side:{-1.f,1.f}){
        const float walk=side*(street.roadHalfWidth+street.sidewalkWidth*.5f);
        paint(walk,0,street.sidewalkWidth,depth,111,112,105,true);
        for(float z=-depth*.5f+1.2f;z<depth*.5f;z+=1.2f)
            paint(walk,z,street.sidewalkWidth,.025f,81,82,79);
        paint(side*(street.roadHalfWidth-.12f),0,.16f,depth,24,27,29);
        paint(side*(street.roadHalfWidth+.055f),0,.11f,depth,147,145,135);
        paint(side*(street.roadHalfWidth+.115f),0,.035f,depth,87,86,81);
    }
    paint(0,street.intersectionCenter,width-.7f,street.intersectionWidth,50,53,55,true);
    for(int approach:{-1,1})for(int stripe=0;stripe<7;++stripe){
        const float x=-street.roadHalfWidth+.58f+stripe*(street.roadHalfWidth*2-1.16f)/6;
        const float z=street.intersectionCenter+approach*(street.intersectionWidth*.5f+.42f);
        paint(x,z,.34f,.68f,184,181,163,true);
    }
    for(int dash=0;dash<8;++dash){
        const float z=-17.5f+dash*5.f;
        if(std::abs(z-street.intersectionCenter)<street.intersectionWidth*.62f)continue;
        const float wear=.76f+.12f*room_environment::unit(key+static_cast<std::uint32_t>(dash)*13u);
        paint(0,z,.075f,1.75f,static_cast<int>(158*wear),static_cast<int>(128*wear),static_cast<int>(56*wear),true);
    }
    for(float side:{-1.f,1.f})for(int drain=0;drain<4;++drain){
        const float x=side*(street.roadHalfWidth-.16f),z=-14.5f+drain*9.7f+(side>0?1.6f:0.f);
        paint(x,z,.28f,.62f,18,22,23);
        for(int slot=0;slot<3;++slot)paint(x,z-.20f+slot*.20f,.19f,.035f,51,56,56);
    }
    return out;
}
}
