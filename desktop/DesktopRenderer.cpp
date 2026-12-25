#include "../game/LavaFloor.hpp"
#include <cstdlib>
#include "DesktopRenderer.hpp"
#include "DeveloperPhoneMenu.hpp"
#include "HumanVisual.hpp"
#include "RoomEnvironment.hpp"
#include "RoomLighting.hpp"
#include "PhoneDisplayLayout.hpp"
#include "PhoneStencilReveal.hpp"
#include "GameplayPhoneModel.hpp"
#include "CityFacadeGrammar.hpp"
#include "CityStreetGrammar.hpp"
#include "RenderContracts.hpp"
#include "MaterialResponse.hpp"
#include "FieldIsland.hpp"
#include "CitySurfaceTexture.hpp"
#include "FacetedRock.hpp"
#include "CoastalWater.hpp"
#include "CoastalWaterSimulation.hpp"
#include "MarkerPillarGeometry.hpp"
#include "world/RoomGeometry.hpp"
#include "gameplay/MaterialUnlocks.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>
#elif defined(__APPLE__)
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_TEXTURE_COMPARE_MODE 0x884C
#define GL_COMPARE_R_TO_TEXTURE 0x884E
#define GL_TEXTURE_COMPARE_FUNC 0x884D
#define GL_DEPTH_TEXTURE_MODE 0x884B
#define GL_TEXTURE1 0x84C1
#define GL_TEXTURE0 0x84C0
#define GL_COMBINE 0x8570
#define GL_COMBINE_ALPHA 0x8572
#define GL_COMBINE_RGB 0x8571
#define GL_INTERPOLATE 0x8575
#define GL_CONSTANT 0x8576
#define GL_SOURCE0_RGB 0x8580
#define GL_SOURCE1_RGB 0x8581
#define GL_SOURCE2_RGB 0x8582
#define GL_OPERAND0_RGB 0x8590
#define GL_OPERAND1_RGB 0x8591
#define GL_OPERAND2_RGB 0x8592
#define GL_SOURCE0_ALPHA 0x8588
#define GL_OPERAND0_ALPHA 0x8598
#define GL_PREVIOUS 0x8578
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER 0x812D
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif

using GenFramebuffersProc=void (APIENTRY*)(GLsizei,GLuint*);
using BindFramebufferProc=void (APIENTRY*)(GLenum,GLuint);
using FramebufferTexture2DProc=void (APIENTRY*)(GLenum,GLenum,GLenum,GLuint,GLint);
using CheckFramebufferStatusProc=GLenum (APIENTRY*)(GLenum);
using DeleteFramebuffersProc=void (APIENTRY*)(GLsizei,const GLuint*);
using ActiveTextureProc=void (APIENTRY*)(GLenum);
GenFramebuffersProc shadowGenFramebuffers=nullptr;
BindFramebufferProc shadowBindFramebuffer=nullptr;
FramebufferTexture2DProc shadowFramebufferTexture2D=nullptr;
CheckFramebufferStatusProc shadowCheckFramebufferStatus=nullptr;
DeleteFramebuffersProc shadowDeleteFramebuffers=nullptr;
ActiveTextureProc shadowActiveTexture=nullptr;

template<typename T>T loadGlProc(const char* core,const char* extension=nullptr){
    auto address=glfwGetProcAddress(core);if(!address&&extension)address=glfwGetProcAddress(extension);return reinterpret_cast<T>(address);
}


struct ExperimentalPbr {
    GLuint program=0;
    GLuint tile=0,metal=0;
    GLuint tileNormal=0,tileOrm=0;
    GLuint metalNormal=0,metalOrm=0;
    struct Material {
        GLuint albedo=0,normal=0,orm=0;
    };
    Material additional[5];

    GLint enabledLights=-1;
    bool attempted=false;
};
ExperimentalPbr pbr;
GLuint magmaTexture=0;
GLuint cityFacadeBakedTexture=0;

const char* pbrVertex=R"GLSL(
#version 120
varying vec3 positionEye;
varying vec3 normalEye;
varying vec2 uv;
varying vec4 tint;

void main(){
    positionEye=(gl_ModelViewMatrix*gl_Vertex).xyz;
    normalEye=normalize(gl_NormalMatrix*gl_Normal);
    uv=(gl_TextureMatrix[0]*gl_MultiTexCoord0).xy;
    tint=gl_Color;
    gl_ClipVertex=gl_ModelViewMatrix*gl_Vertex;
    gl_Position=ftransform();
}
)GLSL";

const char* pbrFragment=R"GLSL(
#version 120
uniform sampler2D albedoMap;
uniform sampler2D normalMap;
uniform sampler2D ormMap;
uniform int lights[8];
uniform int fogEnabled;
uniform int fogMode;

varying vec3 positionEye;
varying vec3 normalEye;
varying vec2 uv;
varying vec4 tint;

const float PI=3.14159265;

vec3 surfaceNormal(){
    vec3 n=normalize(normalEye);
    vec3 px=dFdx(positionEye);
    vec3 py=dFdy(positionEye);
    vec2 tx=dFdx(uv);
    vec2 ty=dFdy(uv);

    float det=tx.x*ty.y-tx.y*ty.x;
    if(abs(det)<0.00000001)return n;

    vec3 t=(px*ty.y-py*tx.y)/det;
    vec3 b=(py*tx.x-px*ty.x)/det;
    t=normalize(t-n*dot(n,t));
    b=normalize(b-n*dot(n,b)-t*dot(t,b));

    vec3 sampled=texture2D(normalMap,uv).xyz*2.0-1.0;
    return normalize(mat3(t,b,n)*sampled);
}

float distributionGGX(float nh,float roughness){
    float a=roughness*roughness;
    float a2=a*a;
    float d=nh*nh*(a2-1.0)+1.0;
    return a2/max(PI*d*d,0.00001);
}

float geometrySchlick(float nv,float roughness){
    float r=roughness+1.0;
    float k=r*r/8.0;
    return nv/max(nv*(1.0-k)+k,0.00001);
}

vec3 fresnel(float hv,vec3 f0){
    return f0+(1.0-f0)*pow(1.0-hv,5.0);
}

void main(){
    vec3 base=pow(
        max(texture2D(albedoMap,uv).rgb*tint.rgb,vec3(0.0)),
        vec3(2.2)
    );

    vec3 orm=texture2D(ormMap,uv).rgb;
    float ao=orm.r;
    float roughness=clamp(orm.g,0.06,1.0);
    float metallic=orm.b;

    vec3 n=surfaceNormal();
    vec3 v=normalize(-positionEye);
    float nv=max(dot(n,v),0.0001);
    vec3 f0=mix(vec3(0.04),base,metallic);

    vec3 result=base*(1.0-metallic)*ao*
        gl_LightModel.ambient.rgb;

    for(int i=0;i<8;++i){
        if(lights[i]==0)continue;

        vec4 lp=gl_LightSource[i].position;
        vec3 delta=lp.xyz-positionEye*lp.w;
        float distanceToLight=length(delta);
        vec3 l=normalize(delta);
        vec3 h=normalize(v+l);

        float nl=max(dot(n,l),0.0);
        float nh=max(dot(n,h),0.0);
        float hv=max(dot(h,v),0.0);

        float attenuation=1.0;
        if(lp.w!=0.0){
            attenuation=1.0/max(
                gl_LightSource[i].constantAttenuation+
                gl_LightSource[i].linearAttenuation*
                    distanceToLight+
                gl_LightSource[i].quadraticAttenuation*
                    distanceToLight*distanceToLight,
                0.001
            );
        }

        vec3 f=fresnel(hv,f0);
        float d=distributionGGX(nh,roughness);
        float g=geometrySchlick(nv,roughness)*
                geometrySchlick(nl,roughness);

        vec3 specular=d*g*f/max(4.0*nv*nl,0.001);
        vec3 diffuse=(1.0-f)*(1.0-metallic)*base/PI;

        result+=(diffuse+specular)*
            gl_LightSource[i].diffuse.rgb*
            nl*attenuation;
    }

    result+=gl_FrontMaterial.emission.rgb;
    result=pow(max(result,vec3(0.0)),vec3(1.0/2.2));


if(fogEnabled!=0){
        float z=abs(positionEye.z);
        float d=gl_Fog.density*z;
        float fog=fogMode==2048?exp(-d):
            (fogMode==2049?exp(-d*d):
            (gl_Fog.end-z)*gl_Fog.scale);
        result=mix(gl_Fog.color.rgb,result,clamp(fog,0.0,1.0));
    }

    gl_FragColor=vec4(result,tint.a);
}
)GLSL";

#if defined(__APPLE__) || defined(_WIN32)
#ifdef _WIN32
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_MAX_TEXTURE_IMAGE_UNITS
#define GL_MAX_TEXTURE_IMAGE_UNITS 0x8872
#endif
#ifndef GL_SHADING_LANGUAGE_VERSION
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C
#endif
#ifndef GL_TEXTURE2
#define GL_TEXTURE2 0x84C2
#endif
static GLuint (APIENTRY *pbr_glCreateShader)(GLenum)=nullptr;
static void (APIENTRY *pbr_glShaderSource)(GLuint,GLsizei,const char* const*,const GLint*)=nullptr;
static void (APIENTRY *pbr_glCompileShader)(GLuint)=nullptr;
static void (APIENTRY *pbr_glGetShaderiv)(GLuint,GLenum,GLint*)=nullptr;
static void (APIENTRY *pbr_glGetShaderInfoLog)(GLuint,GLsizei,GLsizei*,char*)=nullptr;
static void (APIENTRY *pbr_glDeleteShader)(GLuint)=nullptr;
static GLuint (APIENTRY *pbr_glCreateProgram)()=nullptr;
static void (APIENTRY *pbr_glAttachShader)(GLuint,GLuint)=nullptr;
static void (APIENTRY *pbr_glLinkProgram)(GLuint)=nullptr;
static void (APIENTRY *pbr_glGetProgramiv)(GLuint,GLenum,GLint*)=nullptr;
static void (APIENTRY *pbr_glGetProgramInfoLog)(GLuint,GLsizei,GLsizei*,char*)=nullptr;
static void (APIENTRY *pbr_glDeleteProgram)(GLuint)=nullptr;
static GLint (APIENTRY *pbr_glGetUniformLocation)(GLuint,const char*)=nullptr;
static void (APIENTRY *pbr_glUseProgram)(GLuint)=nullptr;
static void (APIENTRY *pbr_glUniform1i)(GLint,GLint)=nullptr;
static void (APIENTRY *pbr_glUniform1iv)(GLint,GLsizei,const GLint*)=nullptr;
static void (APIENTRY *pbr_glActiveTexture)(GLenum)=nullptr;
bool loadPbrFunctions(){
    pbr_glCreateShader=loadGlProc<decltype(pbr_glCreateShader)>("glCreateShader");
    pbr_glShaderSource=loadGlProc<decltype(pbr_glShaderSource)>("glShaderSource");
    pbr_glCompileShader=loadGlProc<decltype(pbr_glCompileShader)>("glCompileShader");
    pbr_glGetShaderiv=loadGlProc<decltype(pbr_glGetShaderiv)>("glGetShaderiv");
    pbr_glGetShaderInfoLog=loadGlProc<decltype(pbr_glGetShaderInfoLog)>("glGetShaderInfoLog");
    pbr_glDeleteShader=loadGlProc<decltype(pbr_glDeleteShader)>("glDeleteShader");
    pbr_glCreateProgram=loadGlProc<decltype(pbr_glCreateProgram)>("glCreateProgram");
    pbr_glAttachShader=loadGlProc<decltype(pbr_glAttachShader)>("glAttachShader");
    pbr_glLinkProgram=loadGlProc<decltype(pbr_glLinkProgram)>("glLinkProgram");
    pbr_glGetProgramiv=loadGlProc<decltype(pbr_glGetProgramiv)>("glGetProgramiv");
    pbr_glGetProgramInfoLog=loadGlProc<decltype(pbr_glGetProgramInfoLog)>("glGetProgramInfoLog");
    pbr_glDeleteProgram=loadGlProc<decltype(pbr_glDeleteProgram)>("glDeleteProgram");
    pbr_glGetUniformLocation=loadGlProc<decltype(pbr_glGetUniformLocation)>("glGetUniformLocation");
    pbr_glUseProgram=loadGlProc<decltype(pbr_glUseProgram)>("glUseProgram");
    pbr_glUniform1i=loadGlProc<decltype(pbr_glUniform1i)>("glUniform1i");
    pbr_glUniform1iv=loadGlProc<decltype(pbr_glUniform1iv)>("glUniform1iv");
    pbr_glActiveTexture=loadGlProc<decltype(pbr_glActiveTexture)>("glActiveTexture");
    return pbr_glCreateShader && pbr_glShaderSource && pbr_glCompileShader && pbr_glGetShaderiv && pbr_glGetShaderInfoLog && pbr_glDeleteShader && pbr_glCreateProgram && pbr_glAttachShader && pbr_glLinkProgram && pbr_glGetProgramiv && pbr_glGetProgramInfoLog && pbr_glDeleteProgram && pbr_glGetUniformLocation && pbr_glUseProgram && pbr_glUniform1i && pbr_glUniform1iv && pbr_glActiveTexture;
}
#define glCreateShader pbr_glCreateShader
#define glShaderSource pbr_glShaderSource
#define glCompileShader pbr_glCompileShader
#define glGetShaderiv pbr_glGetShaderiv
#define glGetShaderInfoLog pbr_glGetShaderInfoLog
#define glDeleteShader pbr_glDeleteShader
#define glCreateProgram pbr_glCreateProgram
#define glAttachShader pbr_glAttachShader
#define glLinkProgram pbr_glLinkProgram
#define glGetProgramiv pbr_glGetProgramiv
#define glGetProgramInfoLog pbr_glGetProgramInfoLog
#define glDeleteProgram pbr_glDeleteProgram
#define glGetUniformLocation pbr_glGetUniformLocation
#define glUseProgram pbr_glUseProgram
#define glUniform1i pbr_glUniform1i
#define glUniform1iv pbr_glUniform1iv
#define glActiveTexture pbr_glActiveTexture
#endif
GLuint compilePbrStage(GLenum type,const char* source){
    GLuint shader=glCreateShader(type);
    glShaderSource(shader,1,&source,nullptr);
    glCompileShader(shader);

    GLint ok=0;
    glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok){
        char log[4096]={};
        glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
        std::fprintf(stderr,"PBR shader error: %s\n",log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool initializePbr(){
    if(pbr.attempted)return pbr.program!=0;
    pbr.attempted=true;
#ifdef _WIN32
    if(!loadPbrFunctions()){
        std::fprintf(stderr,"PBR OpenGL function resolution failed\n");
        return false;
    }
#endif

    GLint units=0;
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,&units);
    if(units<3){
        std::fprintf(stderr,"PBR requires three texture units\n");
        return false;
    }

    GLuint vs=compilePbrStage(GL_VERTEX_SHADER,pbrVertex);
    GLuint fs=compilePbrStage(GL_FRAGMENT_SHADER,pbrFragment);
    if(!vs||!fs){
        if(vs)glDeleteShader(vs);
        if(fs)glDeleteShader(fs);
        return false;
    }

    GLuint program=glCreateProgram();
    glAttachShader(program,vs);
    glAttachShader(program,fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok=0;
    glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(!ok){
        char log[4096]={};
        glGetProgramInfoLog(program,sizeof(log),nullptr,log);
        std::fprintf(stderr,"PBR link error: %s\n",log);
        glDeleteProgram(program);
        return false;
    }

    pbr.program=program;
    pbr.enabledLights=glGetUniformLocation(program,"lights[0]");

    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program,"albedoMap"),0);
    glUniform1i(glGetUniformLocation(program,"normalMap"),1);
    glUniform1i(glGetUniformLocation(program,"ormMap"),2);
    glUseProgram(0);

    std::printf("PBR_READY GLSL=%s texture_units=%d\n",
        reinterpret_cast<const char*>(
            glGetString(GL_SHADING_LANGUAGE_VERSION)),units);
    return true;
}

bool beginPbr(GLuint texture){
    if(std::getenv("DB_DISABLE_PBR"))return false;
    if(!glIsEnabled(GL_LIGHTING))return false;

    GLuint normal=0,orm=0;
    if(texture==pbr.tile){
        normal=pbr.tileNormal;orm=pbr.tileOrm;
    }else if(texture==pbr.metal){
        normal=pbr.metalNormal;orm=pbr.metalOrm;
    }

    for(const auto& material:pbr.additional){
        if(texture==material.albedo){
            normal=material.normal;
            orm=material.orm;
            break;
        }
    }
    if(!normal||!orm)return false;
    if(!initializePbr())return false;

    // Do not replace projective shadow or inherited-image passes.
    glActiveTexture(GL_TEXTURE1);
    const bool occupied=glIsEnabled(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE0);
    if(occupied)return false;

    glPushAttrib(GL_TEXTURE_BIT|GL_ENABLE_BIT);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,normal);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D,orm);
    glActiveTexture(GL_TEXTURE0);

    glUseProgram(pbr.program);

    GLint lights[8]={};
    for(int i=0;i<8;++i)
        lights[i]=glIsEnabled(GL_LIGHT0+i)?1:0;

    glUniform1iv(pbr.enabledLights,8,lights);
    GLint fogMode=GL_EXP;
    glGetIntegerv(GL_FOG_MODE,&fogMode);
    glUniform1i(
        glGetUniformLocation(pbr.program,"fogMode"),
        fogMode);

    glUniform1i(
        glGetUniformLocation(pbr.program,"fogEnabled"),
        glIsEnabled(GL_FOG)?1:0);

    return true;
}

void endPbr(bool active){
    if(!active)return;
    glUseProgram(0);
    glPopAttrib();
    glActiveTexture(GL_TEXTURE0);
}
#ifdef _WIN32
#undef glCreateShader
#undef glShaderSource
#undef glCompileShader
#undef glGetShaderiv
#undef glGetShaderInfoLog
#undef glDeleteShader
#undef glCreateProgram
#undef glAttachShader
#undef glLinkProgram
#undef glGetProgramiv
#undef glGetProgramInfoLog
#undef glDeleteProgram
#undef glGetUniformLocation
#undef glUseProgram
#undef glUniform1i
#undef glUniform1iv
#undef glActiveTexture
#endif
#else
bool beginPbr(GLuint){return false;}
void endPbr(bool){}
#endif

void multiplyMatrix(const float* a,const float* b,float* out){
    for(int column=0;column<4;++column)for(int row=0;row<4;++row){float value=0;for(int k=0;k<4;++k)value+=a[k*4+row]*b[column*4+k];out[column*4+row]=value;}
}

void invertRigidMatrix(const float* matrix,float* out){
    out[0]=matrix[0];out[1]=matrix[4];out[2]=matrix[8];out[3]=0;
    out[4]=matrix[1];out[5]=matrix[5];out[6]=matrix[9];out[7]=0;
    out[8]=matrix[2];out[9]=matrix[6];out[10]=matrix[10];out[11]=0;
    out[12]=-(out[0]*matrix[12]+out[4]*matrix[13]+out[8]*matrix[14]);
    out[13]=-(out[1]*matrix[12]+out[5]*matrix[13]+out[9]*matrix[14]);
    out[14]=-(out[2]*matrix[12]+out[6]*matrix[13]+out[10]*matrix[14]);out[15]=1;
}
float displayedFps=60.0f;
int fpsFrames=0;
auto fpsWindowStart=std::chrono::steady_clock::now();
constexpr float ROOM_WIDTH = world::RoomWidth;
constexpr float ROOM_DEPTH = world::RoomDepth;
constexpr int ROOM_VISUAL_HORIZON = 2;
constexpr float NaturalDoorPostHalfWidth=world::DoorwayHalfWidth+.12f;
constexpr float NaturalDoorHeaderY=world::DoorwayLintelY+.12f;

// Intersect the view cones of aligned, equal-sized apertures. For each edge,
// one of the nearest and furthest seams provides the tighter ray constraint.
class DoorwayView {
public:
    DoorwayView(const Vec3& eye, int currentTile, bool enabled)
        : eye_(eye), currentTile_(currentTile), enabled_(enabled) {}

    void select(int offset) {
        if (!enabled_ || offset == offset_) return;
        clear();
        if (offset == 0) return;
        const float direction = offset < 0 ? -1.0f : 1.0f;
        const float nearSeam = (currentTile_ + direction * 0.5f) * ROOM_DEPTH;
        const float farSeam = nearSeam + (std::abs(offset) - 1) * direction * ROOM_DEPTH;
        const float farDistance = (farSeam - eye_.z) * direction;
        if (farDistance <= 0.05f) return;
        // A trailing third-person camera can remain across the first seam
        // after the player advances. Only clip through seams in front of it.
        const float nearDistance = (nearSeam - eye_.z) * direction;
        const float nearest = nearDistance > 0.05f ? nearDistance : farDistance;
        constexpr float halfWidth=world::DoorwayHalfWidth;
        constexpr float bottom = world::GroundSurfaceY - 0.001f;
        constexpr float top=world::DoorwayLintelY;
        edge(GL_CLIP_PLANE0, true, 1.0f, -halfWidth, nearest, farDistance, direction);
        edge(GL_CLIP_PLANE1, true, -1.0f, halfWidth, nearest, farDistance, direction);
        edge(GL_CLIP_PLANE2, false, 1.0f, bottom, nearest, farDistance, direction);
        edge(GL_CLIP_PLANE3, false, -1.0f, top, nearest, farDistance, direction);
        offset_ = offset;
    }

    void clear() {
        if (offset_ == 0) return;
        for (GLenum plane = GL_CLIP_PLANE0; plane <= GL_CLIP_PLANE3; ++plane)
            glDisable(plane);
        offset_ = 0;
    }

    ~DoorwayView() { clear(); }

private:
    void edge(GLenum plane, bool horizontal, float inward, float boundary,
              float nearest, float furthest, float direction) const {
        const double eyeAxis = horizontal ? eye_.x : eye_.y;
        const double delta = inward * (boundary - eyeAxis);
        const double z = -direction * delta / (delta > 0.0 ? nearest : furthest);
        const GLdouble equation[] = {horizontal ? inward : 0.0,
            horizontal ? 0.0 : inward, z, -inward * eyeAxis - z * eye_.z};
        glClipPlane(plane, equation);
        glEnable(plane);
    }

    Vec3 eye_;
    int currentTile_;
    bool enabled_;
    int offset_ = 0;
};

constexpr float ROOM_WALL_HEIGHT = world::RoomWallHeight;
constexpr float PI = 3.14159265358979323846f;
constexpr float PHONE_DISPLAY_INSET_X = 0.94f;
constexpr float PHONE_DISPLAY_INSET_Y = 0.96f;
constexpr float PHONE_DISPLAY_PLANE_OFFSET = 0.00115f;

struct MenuFontAtlas {
    std::vector<unsigned char> bytes;
    stbtt_fontinfo info{};
    bool cpuReady = false;

    bool load(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        if (bytes.empty()) return false;
        cpuReady = stbtt_InitFont(&info, bytes.data(), stbtt_GetFontOffsetForIndex(bytes.data(), 0)) != 0;
        return cpuReady;
    }
};

MenuFontAtlas menuRegularFont;
MenuFontAtlas menuSemiboldFont;
MenuFontAtlas menuVariantFonts[6];
constexpr const char* menuVariantFiles[]={
    "SourceSans3-500.ttf",
    "SourceSans3-700.ttf",
    "SourceSans3-800.ttf",
    "SourceSans3-400It.ttf",
    "SourceSans3-500It.ttf",
    "SourceSans3-600It.ttf"
};

std::uint64_t menuTypographyEpoch(){
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count()/80;
}

std::uint32_t typographyMix(std::uint32_t x){
    x^=x>>16;x*=0x7feb352du;
    x^=x>>15;x*=0x846ca68bu;
    return x^(x>>16);
}

const MenuFontAtlas& fluctuatingMenuFont(
    std::uint32_t seed,std::uint64_t epoch,unsigned probability){
    for(unsigned back=0;back<128;++back){
        const auto h=typographyMix(
            seed^static_cast<std::uint32_t>(epoch-back)*0x9e3779b9u);
        if(h%100u<probability){
            const unsigned variant=(h>>16)&7u;
            if(variant==0)return menuRegularFont;
            if(variant==1)return menuSemiboldFont;
            return menuVariantFonts[variant-2];
        }
    }
    return menuSemiboldFont;
}

void hashPhoneDisplayValue(std::uint64_t& hash, std::uint64_t value) {
    hash ^= value;
    hash *= 1099511628211ull;
}

void hashPhoneDisplayString(std::uint64_t& hash, const std::string& value) {
    for (unsigned char c : value) hashPhoneDisplayValue(hash, c);
    hashPhoneDisplayValue(hash, 0xffu);
}

void hashPhoneDisplayFloat(std::uint64_t& hash, float value, float scale) {
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::lround(value * scale)));
}

Vec3 gradedSceneColor(float r,float g,float b) {
    const float luma=r*0.2126f+g*0.7152f+b*0.0722f;
    r=luma+(r-luma)*1.10f;g=luma+(g-luma)*1.10f;b=luma+(b-luma)*1.10f;
    return {clampf((r-0.5f)*1.06f+0.5f,0.0f,1.0f),clampf((g-0.5f)*1.06f+0.5f,0.0f,1.0f),clampf((b-0.5f)*1.06f+0.5f,0.0f,1.0f)};
}
Vec3 mix3(const Vec3& a,const Vec3& b,float t){const float u=clampf(t,0.0f,1.0f);return {a.x+(b.x-a.x)*u,a.y+(b.y-a.y)*u,a.z+(b.z-a.z)*u};}
void gradedColor(float r,float g,float b,float a=1.0f){const Vec3 color=gradedSceneColor(r,g,b);glColor4f(color.x,color.y,color.z,a);}

void applyMaterial(const render_contract::MaterialDefinition& material){
    const GLfloat specular[]={material.specular.r,material.specular.g,material.specular.b,1.0f};
    const GLfloat emission[]={material.emission.r,material.emission.g,material.emission.b,1.0f};
    if(material.shading==render_contract::ShadingModel::Unlit)glDisable(GL_LIGHTING);else glEnable(GL_LIGHTING);
    if(material.fog)glEnable(GL_FOG);else glDisable(GL_FOG);
    glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,specular);
    glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,material.shininess);
    glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,emission);
    gradedColor(material.baseColor.r,material.baseColor.g,material.baseColor.b,material.opacity);
}

void applyLight(GLenum slot,const room_lighting::ResolvedLight& light){
    if(!light.enabled){glDisable(slot);return;}
    const GLfloat diffuse[]={light.diffuse.r,light.diffuse.g,light.diffuse.b,1.0f};
    const GLfloat position[]={light.position.x,light.position.y,light.position.z,light.directional?0.0f:1.0f};
    glEnable(slot);glLightfv(slot,GL_DIFFUSE,diffuse);glLightfv(slot,GL_POSITION,position);
    glLightf(slot,GL_CONSTANT_ATTENUATION,light.constantAttenuation);
    glLightf(slot,GL_LINEAR_ATTENUATION,light.linearAttenuation);
    glLightf(slot,GL_QUADRATIC_ATTENUATION,light.quadraticAttenuation);
}

class ScopedMaterial {
public:
    explicit ScopedMaterial(const render_contract::MaterialDefinition& material,bool active=true):active_(active){if(active_)applyMaterial(material);}
    ~ScopedMaterial(){if(active_)applyMaterial(semanticMaterial(SemanticSurface::Default));}
    ScopedMaterial(const ScopedMaterial&)=delete;
    ScopedMaterial& operator=(const ScopedMaterial&)=delete;
private:
    bool active_=false;
};

Vec3 cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
void perspective(float fovyDegrees, float aspect, float nearPlane, float farPlane) {
    const float top = nearPlane * std::tan(fovyDegrees * PI / 360.0f);
    const float right = top * aspect;
    glFrustum(-right, right, -top, top, nearPlane, farPlane);
}
void lookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
    const Vec3 forward = normalized(center - eye);
    const Vec3 side = normalized(cross3(forward, up));
    const Vec3 correctedUp = cross3(side, forward);
    const float matrix[16] = {
        side.x, correctedUp.x, -forward.x, 0,
        side.y, correctedUp.y, -forward.y, 0,
        side.z, correctedUp.z, -forward.z, 0,
        -dot3(side, eye), -dot3(correctedUp, eye), dot3(forward, eye), 1
    };
    glMultMatrixf(matrix);
}
void cube(bool drawTop = true) {
    glBegin(GL_QUADS);
    glNormal3f(0,0,1);
    glVertex3f(-.5f,-.5f,.5f); glVertex3f(.5f,-.5f,.5f); glVertex3f(.5f,.5f,.5f); glVertex3f(-.5f,.5f,.5f);
    glNormal3f(0,0,-1);
    glVertex3f(.5f,-.5f,-.5f); glVertex3f(-.5f,-.5f,-.5f); glVertex3f(-.5f,.5f,-.5f); glVertex3f(.5f,.5f,-.5f);
    glNormal3f(-1,0,0);
    glVertex3f(-.5f,-.5f,-.5f); glVertex3f(-.5f,-.5f,.5f); glVertex3f(-.5f,.5f,.5f); glVertex3f(-.5f,.5f,-.5f);
    glNormal3f(1,0,0);
    glVertex3f(.5f,-.5f,.5f); glVertex3f(.5f,-.5f,-.5f); glVertex3f(.5f,.5f,-.5f); glVertex3f(.5f,.5f,.5f);
    if (drawTop) {
        glNormal3f(0,1,0);
        glVertex3f(-.5f,.5f,.5f); glVertex3f(.5f,.5f,.5f); glVertex3f(.5f,.5f,-.5f); glVertex3f(-.5f,.5f,-.5f);
    }
    glNormal3f(0,-1,0);
    glVertex3f(-.5f,-.5f,-.5f); glVertex3f(.5f,-.5f,-.5f); glVertex3f(.5f,-.5f,.5f); glVertex3f(-.5f,-.5f,.5f);
    glEnd();
}

bool usesFieldIsland(const GameState& state) {
    return room_environment::hasFiniteGround(room_environment::roomBoundary(state.roomSeed,state.roomIndex),
        state.rallyLab || state.traversalLab || state.slopeLab);
}

Quat quaternionFromEulerXYZ(float x,float y,float z) {
    const float c1=std::cos(x*0.5f),c2=std::cos(y*0.5f),c3=std::cos(z*0.5f),s1=std::sin(x*0.5f),s2=std::sin(y*0.5f),s3=std::sin(z*0.5f);
    return {s1*c2*c3+c1*s2*s3,c1*s2*c3-s1*c2*s3,c1*c2*s3+s1*s2*c3,c1*c2*c3-s1*s2*s3};
}

static unsigned int televisionModelList=0;
static unsigned int televisionTexture=0;
static unsigned int televisionScreenTexture=0;
static StaticModelData televisionScreen;
// Native television.dbmesh: verified contiguous authored screen triangles.
static constexpr std::uint32_t TvScreenStart=1649u*3u;
static constexpr std::uint32_t TvScreenCount=512u*3u;

unsigned int compileStaticModel(const StaticModelData& model, bool shadow = false, bool inheritColor = false) {
    if (!model.valid()) return 0;
    const GLuint list=glGenLists(1);
    if (!list) return 0;
    glNewList(list,GL_COMPILE);
    const bool authored=!shadow&&!inheritColor&&model.batches.front().authoredMaterial;
    if(authored)glPushAttrib(GL_LIGHTING_BIT);
    for(const StaticModelBatch& batch:model.batches) {
        // Shadow display lists are drawn inside one renderer-owned blended pass.
        // Do not let source-material alpha toggle that pass off partway through
        // a multi-batch model, which would make subsequent shadow batches opaque.
        const bool translucent=!shadow&&batch.color[3]<0.995f;if(translucent){glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);}
        if(shadow) glColor4f(0.012f,0.018f,0.022f,0.28f); else if(!inheritColor) gradedColor(batch.color[0],batch.color[1],batch.color[2],batch.color[3]);
        if(authored&&batch.authoredMaterial){
            // Approximate authored dielectric/metal response in the existing
            // compatibility lighting pass, with no additional draw calls.
            GLfloat specular[4]{};
            for(int channel=0;channel<3;++channel)
                specular[channel]=0.04f*(1-batch.metallic)+batch.color[channel]*batch.metallic;
            specular[3]=1;
            const GLfloat emission[]={batch.emission[0],batch.emission[1],batch.emission[2],1};
            glMaterialfv(GL_FRONT_AND_BACK,GL_SPECULAR,specular);
            glMaterialf(GL_FRONT_AND_BACK,GL_SHININESS,clampf(2.0f/std::max(.015625f,batch.roughness*batch.roughness)-2.0f,0,128));
            glMaterialfv(GL_FRONT_AND_BACK,GL_EMISSION,emission);
        }
        glBegin(GL_TRIANGLES);
        for(std::uint32_t i=batch.start;i+2<batch.start+batch.count;i+=3) {
            const std::size_t a=static_cast<std::size_t>(i)*3u;
            const std::size_t b=a+3u;
            const std::size_t c=a+6u;
            const Vec3 va{model.vertices[a],model.vertices[a+1],model.vertices[a+2]};
            const Vec3 vb{model.vertices[b],model.vertices[b+1],model.vertices[b+2]};
            const Vec3 vc{model.vertices[c],model.vertices[c+1],model.vertices[c+2]};
            Vec3 normal{};
            const bool storedNormal=model.normals.size()==model.vertices.size();
            if(storedNormal)normal={model.normals[a],model.normals[a+1],model.normals[a+2]};
            const bool validStoredNormal=storedNormal&&std::isfinite(normal.x)&&std::isfinite(normal.y)&&std::isfinite(normal.z)&&lengthSq(normal)>0.5f;
            if(validStoredNormal)normal=normal*(1.0f/std::sqrt(lengthSq(normal)));
            else triangle_geometry::faceNormal(va,vb,vc,normal);
            glNormal3f(normal.x,normal.y,normal.z);
            if(model.uvs.size()==model.vertices.size()/3u*2u){
                for(std::uint32_t j=i;j<i+3;++j){
                    const std::size_t p=static_cast<std::size_t>(j)*3u;
                    const std::size_t uv=static_cast<std::size_t>(j)*2u;
                    glNormal3f(model.normals[p],model.normals[p+1],model.normals[p+2]);
                    glTexCoord2f(model.uvs[uv],model.uvs[uv+1]);
                    glVertex3f(model.vertices[p],model.vertices[p+1],model.vertices[p+2]);
                }
            }else{
                glVertex3f(va.x,va.y,va.z);
                glVertex3f(vb.x,vb.y,vb.z);
                glVertex3f(vc.x,vc.y,vc.z);
            }
        }
        glEnd();
        if(translucent){glDepthMask(GL_TRUE);glDisable(GL_BLEND);}
    }
    if(authored)glPopAttrib();
    glEndList();
    return list;
}

}

bool DesktopRenderer::setAssetRoot(const std::filesystem::path& root, const std::filesystem::path& materialPreview) {
    tvGifWall_.load(root.parent_path()/"tv-gifs");
    const std::filesystem::path fontRoot = root.parent_path() / "fonts";
    const bool menuRegularLoaded = menuRegularFont.load(fontRoot / "SourceSans3-Regular.ttf");
    const bool menuSemiboldLoaded = menuSemiboldFont.load(fontRoot / "SourceSans3-Semibold.ttf");
    if(!menuRegularLoaded || !menuSemiboldLoaded){
        std::fprintf(stderr,"REQUIRED_FONT_FAILED\n");
        return false;
    }
    bool birdSpriteLoaded=false;
    {
        constexpr int width=1024,height=256;
        std::ifstream input(root/"visual-humor-v-birds.rgba",std::ios::binary);
        std::vector<unsigned char> pixels(std::istreambuf_iterator<char>(input),{});
        if(pixels.size()==static_cast<std::size_t>(width*height*4)){
            glGenTextures(1,&birdSpriteTexture_);glBindTexture(GL_TEXTURE_2D,birdSpriteTexture_);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
            birdSpriteLoaded=true;
        }
    }
    if(!birdSpriteLoaded || !birdSpriteTexture_){
        std::fprintf(stderr,"REQUIRED_TEXTURE_FAILED visual-humor-v-birds.rgba\n");
        return false;
    }
    const auto loadPhotoMaterial=[&](const std::filesystem::path& path,unsigned int& texture){
        constexpr int size=512;
        std::ifstream input(path,std::ios::binary);
        std::vector<unsigned char> pixels(std::istreambuf_iterator<char>(input),{});
        const bool rgba=path.extension()==".rgba";
        const std::size_t channels=rgba?4u:3u;
        const GLenum format=rgba?GL_RGBA:GL_RGB;
        const std::size_t baseBytes=size*size*channels;
        const std::size_t mipBytes=(size*size*4u-1u)/3u*channels;
        const bool mipmapped=pixels.size()==mipBytes;
        if(pixels.size()!=baseBytes&&!mipmapped){
            std::fprintf(stderr,"MATERIAL_MAP_ERROR path=%s bytes=%zu\n",path.string().c_str(),pixels.size());
            return false;
        }
        glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,mipmapped?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        std::size_t offset=0;
        for(int width=size,level=0;;width/=2,++level){
            // RGB rows below four pixels require byte alignment.
            glPixelStorei(GL_UNPACK_ALIGNMENT,1);
            glTexImage2D(GL_TEXTURE_2D,level,format,width,width,0,format,GL_UNSIGNED_BYTE,pixels.data()+offset);
            offset+=static_cast<std::size_t>(width)*width*channels;
            if(!mipmapped||width==1)break;
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT,4);
        return true;
    };
    const auto materialRoot=root/"materials";
    // The GLSL implementation below is currently compiled only on macOS.
    // Other platforms must use the prepared compatibility material, including
    // its baked AO and mip chain, rather than uploading unused PBR maps.
#if defined(__APPLE__) || defined(_WIN32)
    const bool usePbr=!std::getenv("DB_DISABLE_PBR") && materialPreview.empty();
#else
    const bool usePbr=false;
#endif
    std::printf("MATERIAL_PATH effective=%s\n",usePbr?"pbr":"prepared");
    const std::array<const char*,9> preparedNames{{
        "photo-grass-baked.rgb","photo-bark-baked.rgb","photo-stone-baked.rgb",
        "photo-metal-baked.rgb","photo-sand-baked.rgb","photo-sterile-tile-baked.rgb",
        "photo-tv-baked.rgb","plaster-baked.rgb","glass-environment-baked.rgba"
    }};
    if(!materialPreview.empty()){
        if(!std::filesystem::is_directory(materialPreview)){
            std::fprintf(stderr,"MATERIAL_PREVIEW_ERROR invalid_directory_or_pbr\n");
            return false;
        }
        bool any=false;
        for(const auto& entry:std::filesystem::directory_iterator(materialPreview)){
            const std::string name=entry.path().filename().string();
            const bool known=std::find_if(preparedNames.begin(),preparedNames.end(),
                [&](const char* allowed){return name==allowed;})!=preparedNames.end();
            if(!known||!entry.is_regular_file()){
                std::fprintf(stderr,"MATERIAL_PREVIEW_ERROR unexpected_file=%s\n",name.c_str());
                return false;
            }
            any=true;
        }
        if(!any){std::fprintf(stderr,"MATERIAL_PREVIEW_ERROR empty_directory\n");return false;}
    }
    const auto preparedPath=[&](const char* name){
        const auto selected=materialPreview.empty()?materialRoot/name:materialPreview/name;
        const bool overridden=!materialPreview.empty()&&std::filesystem::exists(selected);
        const auto path=overridden?selected:materialRoot/name;
        if(!materialPreview.empty())std::printf("MATERIAL_PREVIEW_MAP file=%s override=%d path=%s\n",
            name,overridden?1:0,path.string().c_str());
        return path;
    };
    if(!loadPhotoMaterial(materialRoot/"magma-baked.rgb",magmaTexture)){
        std::fprintf(stderr,"MAGMA_TEXTURE_FAILED\n");
        return false;
    }
    if(std::getenv("DB_CITY_BAKED")){
    if(!loadPhotoMaterial(materialRoot/"city-facade-baked.rgb",cityFacadeBakedTexture)){
        std::fprintf(stderr,"CITY_FACADE_TEXTURE_FAILED\n");
        return false;
    }
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    const bool plasterLoaded=loadPhotoMaterial(preparedPath("plaster-baked.rgb"),plasterTexture_);
    StaticModelData soulGlass;
    soulGlassModelList_=soulGlass.load((root/"soul-glass.dbmesh").string())?compileStaticModel(soulGlass,false,true):0;
    const bool glassLoaded=loadPhotoMaterial(preparedPath("glass-environment-baked.rgba"),soulGlassTexture_);
    if(glassLoaded){
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    bool foliageLoaded=false;
    {
        constexpr int size=512;
        std::ifstream input(materialRoot/"cc0-fir-foliage.rgba",std::ios::binary);
        std::vector<unsigned char> pixels(std::istreambuf_iterator<char>(input),{});
        if(pixels.size()==static_cast<std::size_t>(size*size*4)){
            glGenTextures(1,&foliageTexture_);glBindTexture(GL_TEXTURE_2D,foliageTexture_);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,size,size,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
            foliageLoaded=true;
        }
    }
    const bool grassPhotoLoaded=loadPhotoMaterial(usePbr?materialRoot/"photo-grass.rgb":preparedPath("photo-grass-baked.rgb"),fieldGrassTexture_);
    const bool barkPhotoLoaded=loadPhotoMaterial(usePbr?materialRoot/"photo-bark.rgb":preparedPath("photo-bark-baked.rgb"),barkTexture_);
    const bool stonePhotoLoaded=loadPhotoMaterial(usePbr?materialRoot/"photo-stone-runtime.rgb":preparedPath("photo-stone-baked.rgb"),stoneTexture_);
    const bool metalPhotoLoaded=loadPhotoMaterial(usePbr?materialRoot/"photo-metal-runtime.rgb":preparedPath("photo-metal-baked.rgb"),metalTexture_);
    const bool sandPhotoLoaded=loadPhotoMaterial(usePbr?materialRoot/"photo-sand.rgb":preparedPath("photo-sand-baked.rgb"),sandTexture_);
    const bool sterileTileLoaded=loadPhotoMaterial(usePbr?materialRoot/"photo-sterile-tile.rgb":preparedPath("photo-sterile-tile-baked.rgb"),sterileTileTexture_);

    if(usePbr){
        pbr.tile=sterileTileTexture_;
        pbr.metal=metalTexture_;

        const GLuint textures[]={
            fieldGrassTexture_,barkTexture_,
            stoneTexture_,sandTexture_
        };

        const char* names[]={
            "photo-grass","photo-bark",
            "photo-stone","photo-sand"
        };

        for(int i=0;i<4;++i){
            auto& material=pbr.additional[i];
            material.albedo=textures[i];
            const std::string name=names[i];

            const bool normalLoaded=loadPhotoMaterial(
                materialRoot/(name+"-normal.rgb"),
                material.normal);

            const bool ormLoaded=loadPhotoMaterial(
                materialRoot/(name+"-orm.rgb"),
                material.orm);

            std::printf("PBR_MATERIAL %s ready=%d\n",
                names[i],normalLoaded&&ormLoaded);
        }


        const bool a=loadPhotoMaterial(
            materialRoot/"photo-sterile-tile-normal.rgb",
            pbr.tileNormal);
        const bool b=loadPhotoMaterial(
            materialRoot/"photo-sterile-tile-orm.rgb",
            pbr.tileOrm);
        const bool c=loadPhotoMaterial(
            materialRoot/"photo-metal-normal.rgb",
            pbr.metalNormal);
        const bool d=loadPhotoMaterial(
            materialRoot/"photo-metal-orm.rgb",
            pbr.metalOrm);

        std::printf("PBR_ASSETS tile=%d metal=%d\n",a&&b,c&&d);
    }
    StaticModelData television;
    televisionModelList=0;
    televisionScreen={};
    if(television.load((root/"television.dbmesh").string()) &&
       television.vertices.size()==6930u*3u && television.batches.size()==1 &&
       television.batches[0].start==0 && television.batches[0].count==6930u){
        televisionScreen.vertices.assign(television.vertices.begin()+TvScreenStart*3u,
            television.vertices.begin()+(TvScreenStart+TvScreenCount)*3u);
        televisionScreen.normals.assign(television.normals.begin()+TvScreenStart*3u,
            television.normals.begin()+(TvScreenStart+TvScreenCount)*3u);
        const auto batch=television.batches[0];
        television.batches={batch,batch};
        television.batches[0].count=TvScreenStart;
        television.batches[1].start=TvScreenStart+TvScreenCount;
        television.batches[1].count=6930u-television.batches[1].start;
        televisionModelList=compileStaticModel(television);
        if(!televisionScreenTexture)glGenTextures(1,&televisionScreenTexture);
    }
    auto& tvMaterial=pbr.additional[4];
    const bool tvAlbedoLoaded=loadPhotoMaterial(usePbr?materialRoot/"photo-tv.rgb":preparedPath("photo-tv-baked.rgb"),televisionTexture);
    tvMaterial.albedo=televisionTexture;
    const bool tvNormalLoaded=loadPhotoMaterial(materialRoot/"photo-tv-normal.rgb",tvMaterial.normal);
    const bool tvOrmLoaded=loadPhotoMaterial(materialRoot/"photo-tv-orm.rgb",tvMaterial.orm);
    std::printf("TV_ASSET mesh=%d albedo=%d normal=%d orm=%d\n",
        televisionModelList!=0,tvAlbedoLoaded,tvNormalLoaded,tvOrmLoaded);

    StaticModelData phone;
    StaticModelData commonTree,twistedTree,deadTree,pineTree,cityWindowBay,cityWindowBaySmall,cityDoorBay,cityDoorWindowBay,cityCornice;
    StaticModelData cityWallWindowBay,cityWallDoorBay,cityWallCorner,cityCrown;
    const bool phoneLoaded=phone.load((root/"phone.dbmesh").string());
    const bool humanLoaded=humanModel_.load((root/"human.dbhuman").string());
    phoneModelList_=phoneLoaded?compileStaticModel(phone):0; phoneShadowList_=phoneLoaded?compileStaticModel(phone,true):0;
    commonTreeModelList_=commonTree.load((root/"environment"/"common-tree.dbmesh").string())?compileStaticModel(commonTree):0;
    twistedTreeModelList_=twistedTree.load((root/"environment"/"twisted-tree.dbmesh").string())?compileStaticModel(twistedTree):0;
    deadTreeModelList_=deadTree.load((root/"environment"/"dead-tree.dbmesh").string())?compileStaticModel(deadTree):0;
    pineTreeModelList_=pineTree.load((root/"environment"/"pine-tree.dbmesh").string())?compileStaticModel(pineTree):0;
    cityWindowBayModelList_=cityWindowBay.load((root/"environment"/"city"/"window-bay.dbmesh").string())?compileStaticModel(cityWindowBay):0;
    cityWindowBaySmallModelList_=cityWindowBaySmall.load((root/"environment"/"city"/"window-bay-small.dbmesh").string())?compileStaticModel(cityWindowBaySmall):0;
    cityDoorBayModelList_=cityDoorBay.load((root/"environment"/"city"/"door-bay.dbmesh").string())?compileStaticModel(cityDoorBay):0;
    cityDoorWindowBayModelList_=cityDoorWindowBay.load((root/"environment"/"city"/"door-window-bay.dbmesh").string())?compileStaticModel(cityDoorWindowBay):0;
    cityCorniceModelList_=cityCornice.load((root/"environment"/"city"/"cornice.dbmesh").string())?compileStaticModel(cityCornice,false,true):0;
    cityWallWindowBayModelList_=cityWallWindowBay.load((root/"environment"/"city"/"wall-window-bay.dbmesh").string())?compileStaticModel(cityWallWindowBay):0;
    cityWallDoorBayModelList_=cityWallDoorBay.load((root/"environment"/"city"/"wall-door-bay.dbmesh").string())?compileStaticModel(cityWallDoorBay):0;
    cityWallCornerModelList_=cityWallCorner.load((root/"environment"/"city"/"wall-corner.dbmesh").string())?compileStaticModel(cityWallCorner):0;
    cityCrownModelList_=cityCrown.load((root/"environment"/"city"/"crown.dbmesh").string())?compileStaticModel(cityCrown,false,true):0;
    bool valid=true;
    const auto require=[&](bool loaded,const char* relative){
        if(!loaded){std::fprintf(stderr,"Required asset failed: %s\n",(root/relative).string().c_str());valid=false;}
    };
    require(glassLoaded,"materials/glass-environment-baked.rgba");
    require(soulGlassModelList_,"soul-glass.dbmesh");
    require(plasterLoaded,"materials/plaster-baked.rgb");
    require(televisionModelList && televisionScreenTexture,"television.dbmesh screen and casing");
    require(tvAlbedoLoaded,"materials/photo-tv.rgb");
    require(tvNormalLoaded,"materials/photo-tv-normal.rgb");
    require(tvOrmLoaded,"materials/photo-tv-orm.rgb");
    require(phoneModelList_ && phoneShadowList_,"phone.dbmesh");
    require(humanLoaded,"human.dbhuman");
    require(menuRegularLoaded,"../fonts/SourceSans3-Regular.ttf");
    require(menuSemiboldLoaded,"../fonts/SourceSans3-Semibold.ttf");
    for(int i=0;i<6;++i){
        const std::string relative=std::string("../fonts/")+menuVariantFiles[i];
        require(menuVariantFonts[i].load(fontRoot/menuVariantFiles[i]),
                relative.c_str());
    }

    require(birdSpriteLoaded && birdSpriteTexture_,"visual-humor-v-birds.rgba");
    require(foliageLoaded && foliageTexture_,"materials/cc0-fir-foliage.rgba");
    require(grassPhotoLoaded && fieldGrassTexture_,"materials/photo-grass.rgb");
    require(barkPhotoLoaded && barkTexture_,"materials/photo-bark.rgb");
    require(stonePhotoLoaded && stoneTexture_,"materials/photo-stone-runtime.rgb");
    require(metalPhotoLoaded && metalTexture_,"materials/photo-metal-runtime.rgb");
    require(sandPhotoLoaded && sandTexture_,"materials/photo-sand.rgb");
    require(sterileTileLoaded && sterileTileTexture_,"materials/photo-sterile-tile.rgb");
    require(commonTreeModelList_,"environment/common-tree.dbmesh");
    require(twistedTreeModelList_,"environment/twisted-tree.dbmesh");
    require(deadTreeModelList_,"environment/dead-tree.dbmesh");
    require(pineTreeModelList_,"environment/pine-tree.dbmesh");
    require(cityWindowBayModelList_,"environment/city/window-bay.dbmesh");
    require(cityWindowBaySmallModelList_,"environment/city/window-bay-small.dbmesh");
    require(cityDoorBayModelList_,"environment/city/door-bay.dbmesh");
    require(cityDoorWindowBayModelList_,"environment/city/door-window-bay.dbmesh");
    require(cityCorniceModelList_,"environment/city/cornice.dbmesh");
    require(cityWallWindowBayModelList_,"environment/city/wall-window-bay.dbmesh");
    require(cityWallDoorBayModelList_,"environment/city/wall-door-bay.dbmesh");
    require(cityWallCornerModelList_,"environment/city/wall-corner.dbmesh");
    require(cityCrownModelList_,"environment/city/crown.dbmesh");
    if(valid)std::printf("Required renderer assets loaded\n");
    return valid;
}

void DesktopRenderer::resize(int width, int height) {
    const int nextWidth=std::max(1,width),nextHeight=std::max(1,height);
    if(nextWidth!=width_||nextHeight!=height_)datamoshFrameReady_=false;
    width_=nextWidth;height_=nextHeight;glViewport(0,0,width_,height_);
}

void DesktopRenderer::setHudVisible(bool visible) {
    hudVisible_ = visible;
}

void DesktopRenderer::setAtmosphereProfile(render_contract::AtmosphereProfile profile){lightingControl_.reference=profile;}
void DesktopRenderer::setLightingControl(const render_contract::RuntimeLightingControl& control){lightingControl_=control;}
render_contract::RuntimeLightingControl& DesktopRenderer::lightingControl(){return lightingControl_;}
const render_contract::RuntimeLightingControl& DesktopRenderer::lightingControl() const{return lightingControl_;}
render_contract::SceneAtmosphere DesktopRenderer::resolvedAtmosphere(const GameState& state) const{
    const auto atmosphere=render_contract::resolveSceneAtmosphere(lightingControl_,{state.time,state.roomIndex,state.vacuum.power*0.62f+state.energy.dischargePositionAmount});
    const auto setting=room_environment::roomPlan(state.roomSeed,state.roomIndex).setting;
    return room_lighting::settingAtmosphere(atmosphere,setting,lightingControl_.reference,lightingControl_.overrideMask);
}

void DesktopRenderer::drawBox(const Vec3& p, const Vec3& s, float pitch, float yaw, float roll, float r, float g, float b, float a) {
    glPushMatrix();
    glTranslatef(p.x, p.y, p.z);
    glRotatef(yaw * 180.0f / PI, 0, 1, 0);
    glRotatef(pitch * 180.0f / PI, 1, 0, 0);
    glRotatef(roll * 180.0f / PI, 0, 0, 1);
    glScalef(s.x, s.y, s.z); gradedColor(r,g,b,a); cube(); glPopMatrix();
}

void DesktopRenderer::drawTexturedBox(unsigned int texture,const Vec3& p,const Vec3& s,float pitch,float yaw,float roll,const VisualColor& tint,float textureWorldScale,float texturePhase){
    const float unit=1.0f/std::max(0.05f,textureWorldScale),uX=s.x*unit,uY=s.y*unit,uZ=s.z*unit;
    glPushMatrix();glTranslatef(p.x,p.y,p.z);glRotatef(yaw*180.0f/PI,0,1,0);glRotatef(pitch*180.0f/PI,1,0,0);glRotatef(roll*180.0f/PI,0,0,1);glScalef(s.x,s.y,s.z);
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,texture);
    glMatrixMode(GL_TEXTURE);glPushMatrix();glLoadIdentity();glTranslatef(texturePhase,std::fmod(texturePhase*1.618f,1.0f),0.0f);glMatrixMode(GL_MODELVIEW);
    const bool pbrActive=beginPbr(texture);
    gradedColor(tint.r,tint.g,tint.b);glBegin(GL_QUADS);
    const auto face=[](float nx,float ny,float nz,float ua,float va,float ub,float vb,float uc,float vc,float ud,float vd,
        float ax,float ay,float az,float bx,float by,float bz,float cx,float cy,float cz,float dx,float dy,float dz){
        glNormal3f(nx,ny,nz);glTexCoord2f(ua,va);glVertex3f(ax,ay,az);glTexCoord2f(ub,vb);glVertex3f(bx,by,bz);glTexCoord2f(uc,vc);glVertex3f(cx,cy,cz);glTexCoord2f(ud,vd);glVertex3f(dx,dy,dz);
    };
    face(0,0,1, 0,0,uX,0,uX,uY,0,uY, -.5f,-.5f,.5f,.5f,-.5f,.5f,.5f,.5f,.5f,-.5f,.5f,.5f);
    face(0,0,-1,uX,0,0,0,0,uY,uX,uY, .5f,-.5f,-.5f,-.5f,-.5f,-.5f,-.5f,.5f,-.5f,.5f,.5f,-.5f);
    face(1,0,0, 0,0,uZ,0,uZ,uY,0,uY, .5f,-.5f,.5f,.5f,-.5f,-.5f,.5f,.5f,-.5f,.5f,.5f,.5f);
    face(-1,0,0,uZ,0,0,0,0,uY,uZ,uY, -.5f,-.5f,-.5f,-.5f,-.5f,.5f,-.5f,.5f,.5f,-.5f,.5f,-.5f);
    face(0,1,0, 0,0,uX,0,uX,uZ,0,uZ, -.5f,.5f,.5f,.5f,.5f,.5f,.5f,.5f,-.5f,-.5f,.5f,-.5f);
    face(0,-1,0,0,uZ,uX,uZ,uX,0,0,0, -.5f,-.5f,-.5f,.5f,-.5f,-.5f,.5f,-.5f,.5f,-.5f,-.5f,.5f);
    glEnd();endPbr(pbrActive);glMatrixMode(GL_TEXTURE);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_TEXTURE_2D);glPopMatrix();
}

void fxRibbon(const Vec3& p,const Quat& q,const Vec3& scale,float start,float sweep,int segments,float inner,float outer,float r,float g,float b,float a){
    const float matrix[16]={1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.z*q.w),2*(q.x*q.z-q.y*q.w),0,2*(q.x*q.y-q.z*q.w),1-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z+q.x*q.w),0,2*(q.x*q.z+q.y*q.w),2*(q.y*q.z-q.x*q.w),1-2*(q.x*q.x+q.y*q.y),0,0,0,0,1};
    glPushMatrix(); glTranslatef(p.x,p.y,p.z); glMultMatrixf(matrix); glScalef(scale.x,scale.y,scale.z); gradedColor(r,g,b,a);
    glBegin(GL_TRIANGLE_STRIP); for(int i=0;i<=segments;++i){const float angle=start+sweep*static_cast<float>(i)/segments; const float c=std::cos(angle),s=std::sin(angle); glVertex3f(c*outer,s*outer,0); glVertex3f(c*inner,s*inner,0);} glEnd(); glPopMatrix();
}

void fxStreak(const Vec3& p,const Quat& q,float length,float width,float r,float g,float b,float a){
    constexpr int segments=12; const float matrix[16]={1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.z*q.w),2*(q.x*q.z-q.y*q.w),0,2*(q.x*q.y-q.z*q.w),1-2*(q.x*q.x+q.z*q.z),2*(q.y*q.z+q.x*q.w),0,2*(q.x*q.z+q.y*q.w),2*(q.y*q.z-q.x*q.w),1-2*(q.x*q.x+q.y*q.y),0,0,0,0,1};
    glPushMatrix(); glTranslatef(p.x,p.y,p.z); glMultMatrixf(matrix); gradedColor(r,g,b,a); glBegin(GL_TRIANGLE_STRIP);
    for(int i=0;i<=segments;++i){const float angle=i*PI*2.0f/segments,c=std::cos(angle),s=std::sin(angle); glVertex3f(c*width,s*width,-length*0.5f); glVertex3f(c*width*0.32f,s*width*0.32f,length*0.5f);} glEnd(); glPopMatrix();
}

struct CpuCanvas {
    int w = PhoneDisplayState::LogicalWidth;
    int h = PhoneDisplayState::LogicalHeight;
    std::vector<unsigned char>& pixels;
};

void cpuClear(CpuCanvas& canvas, float r, float g, float b, float a = 1.0f) {
    const unsigned char rr = static_cast<unsigned char>(clampf(r, 0.0f, 1.0f) * 255.0f);
    const unsigned char gg = static_cast<unsigned char>(clampf(g, 0.0f, 1.0f) * 255.0f);
    const unsigned char bb = static_cast<unsigned char>(clampf(b, 0.0f, 1.0f) * 255.0f);
    const unsigned char aa = static_cast<unsigned char>(clampf(a, 0.0f, 1.0f) * 255.0f);
    for (int i = 0; i < canvas.w * canvas.h; ++i) {
        const int at = i * 4;
        canvas.pixels[at + 0] = rr;
        canvas.pixels[at + 1] = gg;
        canvas.pixels[at + 2] = bb;
        canvas.pixels[at + 3] = aa;
    }
}

void cpuRect(CpuCanvas& canvas, float x, float y, float w, float h, float r, float g, float b, float a) {
    const int x0 = std::max(0, static_cast<int>(std::floor(x)));
    const int y0 = std::max(0, static_cast<int>(std::floor(y)));
    const int x1 = std::min(canvas.w, static_cast<int>(std::ceil(x + w)));
    const int y1 = std::min(canvas.h, static_cast<int>(std::ceil(y + h)));
    const float alpha = clampf(a, 0.0f, 1.0f);
    for (int py = y0; py < y1; ++py) {
        for (int px = x0; px < x1; ++px) {
            const int at = (py * canvas.w + px) * 4;
            canvas.pixels[at + 0] = static_cast<unsigned char>((static_cast<float>(canvas.pixels[at + 0]) * (1.0f - alpha) + r * 255.0f * alpha));
            canvas.pixels[at + 1] = static_cast<unsigned char>((static_cast<float>(canvas.pixels[at + 1]) * (1.0f - alpha) + g * 255.0f * alpha));
            canvas.pixels[at + 2] = static_cast<unsigned char>((static_cast<float>(canvas.pixels[at + 2]) * (1.0f - alpha) + b * 255.0f * alpha));
            canvas.pixels[at + 3] = 255;
        }
    }
}

void cpuMeter(CpuCanvas& canvas, float x, float y, float w, float h, float fill, VisualColor color, float alpha = 0.82f) {
    cpuRect(canvas, x, y, w, h, 0.005f, 0.020f, 0.025f, 0.68f);
    cpuRect(canvas, x, y, w, 2.0f, VisualIdentity::ElectricCyan.r, VisualIdentity::ElectricCyan.g, VisualIdentity::ElectricCyan.b, 0.30f);
    cpuRect(canvas, x, y + h - 2.0f, w, 2.0f, VisualIdentity::ElectricCyan.r, VisualIdentity::ElectricCyan.g, VisualIdentity::ElectricCyan.b, 0.18f);
    cpuRect(canvas, x, y, w * clampf(fill, 0.0f, 1.0f), h, color.r, color.g, color.b, alpha);
}

const MenuFontAtlas& cpuMenuFont(bool semibold) {
    return semibold ? menuSemiboldFont : menuRegularFont;
}

float cpuTextWidth(const std::string& text, float px, bool semibold = false) {
    const MenuFontAtlas& font = cpuMenuFont(semibold);
    const float scale = stbtt_ScaleForPixelHeight(&font.info, px);
    float width = 0.0f;
    int previous = 0;
    for (unsigned char c : text) {
        int advance = 0, bearing = 0;
        stbtt_GetCodepointHMetrics(&font.info, c, &advance, &bearing);
        if (previous) width += static_cast<float>(stbtt_GetCodepointKernAdvance(&font.info, previous, c)) * scale;
        width += static_cast<float>(advance) * scale;
        previous = c;
    }
    return width;
}

void cpuText(CpuCanvas& canvas, const std::string& text, float x, float baseline, float px, float r, float g, float b, float a, bool semibold = false, bool centered = false) {
    const MenuFontAtlas& font = cpuMenuFont(semibold);
    float pen = centered ? x - cpuTextWidth(text, px, semibold) * 0.5f : x;
    const float scale = stbtt_ScaleForPixelHeight(&font.info, px);
    int previous = 0;
    for (unsigned char c : text) {
        int advance = 0, bearing = 0;
        stbtt_GetCodepointHMetrics(&font.info, c, &advance, &bearing);
        if (previous) pen += static_cast<float>(stbtt_GetCodepointKernAdvance(&font.info, previous, c)) * scale;
        int bw = 0, bh = 0, xoff = 0, yoff = 0;
        unsigned char* bitmap = stbtt_GetCodepointBitmap(&font.info, scale, scale, c, &bw, &bh, &xoff, &yoff);
        if (bw > 0 && bh > 0) {
            const int dstX = static_cast<int>(std::floor(pen)) + xoff;
            const int dstY = static_cast<int>(std::floor(baseline)) + yoff;
            for (int yy = 0; yy < bh; ++yy) {
                const int py = dstY + yy;
                if (py < 0 || py >= canvas.h) continue;
                for (int xx = 0; xx < bw; ++xx) {
                    const int pxOut = dstX + xx;
                    if (pxOut < 0 || pxOut >= canvas.w) continue;
                    const float alpha = (static_cast<float>(bitmap[yy * bw + xx]) / 255.0f) * clampf(a, 0.0f, 1.0f);
                    const int at = (py * canvas.w + pxOut) * 4;
                    canvas.pixels[at + 0] = static_cast<unsigned char>(static_cast<float>(canvas.pixels[at + 0]) * (1.0f - alpha) + r * 255.0f * alpha);
                    canvas.pixels[at + 1] = static_cast<unsigned char>(static_cast<float>(canvas.pixels[at + 1]) * (1.0f - alpha) + g * 255.0f * alpha);
                    canvas.pixels[at + 2] = static_cast<unsigned char>(static_cast<float>(canvas.pixels[at + 2]) * (1.0f - alpha) + b * 255.0f * alpha);
                    canvas.pixels[at + 3] = 255;
                }
            }
        }
        stbtt_FreeBitmap(bitmap, nullptr);
        pen += static_cast<float>(advance) * scale;
        previous = c;
    }
}

float cpuStencilTextWidth(const std::string& text, float px) {
    if (text.empty()) return 0.0f;
    return cpuTextWidth(text, px, true) * 1.0f +
        static_cast<float>(text.size() - 1) * px * 0.0f;
}

void cpuStencilText(CpuCanvas& canvas,const std::string& text,float x,float baseline,float px,
                    float r,float g,float b,float a,float age,bool centered=false,bool fluctuate=false,bool rainbow=false,float pressAge=-1.0f,float agitation=0.0f) {
    const MenuFontAtlas& font=cpuMenuFont(true);if(!font.cpuReady||text.empty())return;
    float pen=centered?x-cpuStencilTextWidth(text,px)*0.5f:x;
    const float scale=stbtt_ScaleForPixelHeight(&font.info,px);
    std::uint32_t seed=phone_stencil::textSeed(text);const bool leftToRight=(seed&1u)==0u;int previous=0;
    const auto epoch=menuTypographyEpoch();
    const double seconds=std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    constexpr VisualColor rainbowColors[]={
        {1.0f,0.15f,0.15f},{1.0f,0.55f,0.10f},
        {1.0f,1.0f,0.15f},{0.20f,1.0f,0.35f},
        {0.20f,0.65f,1.0f},{0.45f,0.30f,1.0f},
        {0.85f,0.30f,1.0f}
    };
    for(std::size_t i=0;i<text.size();++i){
        const unsigned char c=static_cast<unsigned char>(text[i]);seed=phone_stencil::glyphSeed(seed,c,i);
        if(previous)pen+=static_cast<float>(stbtt_GetCodepointKernAdvance(&font.info,previous,c))*scale*1.0f;
        int advance=0,bearing=0;stbtt_GetCodepointHMetrics(&font.info,c,&advance,&bearing);
        const float reveal=phone_stencil::glyphReveal(age,i,text.size(),leftToRight);
        const float travel=(leftToRight?-1.0f:1.0f)*(1.0f-reveal)*px*0.055f;
        const float jitterX=(static_cast<float>((seed>>4)&7u)-3.5f)*0.12f,jitterY=(static_cast<float>((seed>>9)&7u)-3.5f)*0.11f;

        const MenuFontAtlas& glyphFont=fluctuate
            ? fluctuatingMenuFont(seed,epoch/5,8)
            : rainbow ? fluctuatingMenuFont(seed,epoch/5,15) : font;
        float motionX=0.0f,motionY=0.0f;
        if(fluctuate||rainbow){
            const double delay=2.0*double(seed&65535u)/65535.0;
            const double period=2.5;
            const double wavePeriod=4.0;
            const double t=std::fmod(seconds+delay,period)/period*4.0;
            const int segment=static_cast<int>(t);
            float u=static_cast<float>(t-segment);
            u=u*u*(3.0f-2.0f*u);
            constexpr float xs[]={0.0f,0.4f,-0.4f,0.3f,0.0f};
            constexpr float ys[]={0.0f,-0.4f,0.4f,0.3f,0.0f};
            const float unit=px/16.0f*(fluctuate?(0.18f+0.82f*clampf(agitation,0.0f,1.0f)):1.0f);
            motionX=(xs[segment]+(xs[segment+1]-xs[segment])*u)*unit;
            motionY=(ys[segment]+(ys[segment+1]-ys[segment])*u)*unit;
            const double phase=(seconds-double(i)*0.08)/wavePeriod;
            motionY-=1.5f*unit*0.5f*
                (1.0f-static_cast<float>(std::cos(phase*6.28318530718)));
        }
        float expansion=1.0f;
        const bool pressed=pressAge>=0.0f&&pressAge<0.6f;
        if(pressed){
            const float t=clampf(pressAge/0.6f,0.0f,1.0f);
            const float segment=t<0.5f?t*2.0f:(t-0.5f)*2.0f;
            const float u=segment*segment*(3.0f-2.0f*segment);
            expansion=t<0.5f?1.0f+0.8f*u:1.8f-0.8f*u;
            const float burst=t<0.5f?u:1.0f-u;
            const float angle=6.2831853f*static_cast<float>(i)/
                static_cast<float>(text.size())+
                (static_cast<float>(seed&255u)/255.0f-0.5f)*0.5f;
            const float distance=(8.0f+12.0f*
                static_cast<float>((seed>>8)&255u)/255.0f)*px/16.0f;
            motionX=std::cos(angle)*distance*burst*expansion;
            motionY=std::sin(angle)*distance*burst*expansion;
        }
        const float glyphScale=stbtt_ScaleForPixelHeight(&glyphFont.info,px)*expansion;
        constexpr VisualColor pressColors[]={
            {1,0,0},{1,0.498f,0},{1,1,0},{0,1,0},
            {0,0,1},{0.294f,0,0.51f},{0.58f,0,0.827f}
        };
        const auto palette=pressed?pressColors[i%7]:rainbowColors[(i+epoch/5)%7];
        const float gr=(rainbow||pressed)?palette.r:r;
        const float gg=(rainbow||pressed)?palette.g:g;
        const float gb=(rainbow||pressed)?palette.b:b;
        if(c!=' '){
            int bw=0,bh=0,xoff=0,yoff=0;unsigned char* bitmap=stbtt_GetCodepointBitmap(&glyphFont.info,glyphScale,glyphScale,c,&bw,&bh,&xoff,&yoff);
            const int compressedW=std::max(1,static_cast<int>(std::ceil(static_cast<float>(bw)*1.0f)));
            const bool bridge=compressedW>=8&&c!='I'&&c!='i'&&c!='l'&&c!='1';const int bridgeX=static_cast<int>(std::round((0.30f+static_cast<float>((seed>>13)&3u)*0.13f)*static_cast<float>(compressedW-1)));
            if(bitmap&&bw>0&&bh>0)for(int yy=0;yy<bh;++yy)for(int dx=0;dx<compressedW;++dx){
                const float yn=bh>1?static_cast<float>(yy)/static_cast<float>(bh-1):0.0f;if(bridge&&reveal<0.96f&&std::abs(dx-bridgeX)<=(px>=42.0f?1:0)&&yn>0.20f&&yn<0.80f)continue;
                const int sx=std::min(bw-1,static_cast<int>(static_cast<float>(dx)/1.0f));unsigned char ink=bitmap[yy*bw+sx];
                const float alpha=static_cast<float>(ink)/255.0f*a*reveal;if(alpha<=0.01f)continue;
                const int ox=static_cast<int>(std::floor(pen+motionX-(expansion-1.0f)*advance*scale*0.5f+static_cast<float>(xoff)*1.0f+static_cast<float>(dx)+jitterX*(1.0f-reveal)+travel)),oy=static_cast<int>(std::floor(baseline+motionY+(expansion-1.0f)*px*0.35f+static_cast<float>(yoff+yy)+jitterY*(1.0f-reveal)));if(ox<0||ox>=canvas.w||oy<0||oy>=canvas.h)continue;
                const int at=(oy*canvas.w+ox)*4;canvas.pixels[at]=static_cast<unsigned char>(canvas.pixels[at]*(1-alpha)+gr*255*alpha);canvas.pixels[at+1]=static_cast<unsigned char>(canvas.pixels[at+1]*(1-alpha)+gg*255*alpha);canvas.pixels[at+2]=static_cast<unsigned char>(canvas.pixels[at+2]*(1-alpha)+gb*255*alpha);canvas.pixels[at+3]=static_cast<unsigned char>(canvas.pixels[at+3]*(1-alpha)+255.0f*alpha);
            }
            stbtt_FreeBitmap(bitmap,nullptr);
            if((seed&3u)!=0u&&reveal>0.0f&&reveal<1.0f){const float fleck=std::max(1.0f,px*0.025f);cpuRect(canvas,pen+jitterX+travel*1.7f,baseline-px*0.45f,fleck,fleck,r,g,b,a*0.28f);}
        }
        pen+=static_cast<float>(advance)*scale*1.0f+px*0.0f;previous=c;
    }
}

// Selection paint belongs to each glyph, not to a stretched panel texture.
// The full label seeds stable variation so it feels handmade without flicker.
void cpuLetterSplatter(CpuCanvas& canvas,const std::string& text,float x,float baseline,float px,
                       const VisualColor& color,float opacity,int gesture,bool centered=false) {
    const MenuFontAtlas& font=cpuMenuFont(true);if(text.empty()||opacity<=0.0f)return;
    float pen=centered?x-cpuStencilTextWidth(text,px)*0.5f:x;
    const float scale=stbtt_ScaleForPixelHeight(&font.info,px);
    std::uint32_t seed=phone_stencil::textSeed(text)^static_cast<std::uint32_t>(gesture*0x9e3779b9u);int previous=0;
    const float direction=gesture==2?-1.0f:(gesture==3?1.0f:0.0f);
    for(std::size_t i=0;i<text.size();++i){
        const unsigned char c=static_cast<unsigned char>(text[i]);seed=phone_stencil::glyphSeed(seed,c,i);
        if(previous)pen+=static_cast<float>(stbtt_GetCodepointKernAdvance(&font.info,previous,c))*scale*1.0f;
        int advance=0,bearing=0;stbtt_GetCodepointHMetrics(&font.info,c,&advance,&bearing);
        if(c!=' '){
            const std::string glyph(1,static_cast<char>(c));
            const float randomX=(static_cast<float>((seed>>4)&15u)-7.5f)*px*0.018f;
            const float randomY=(static_cast<float>((seed>>9)&15u)-7.5f)*px*0.012f;
            const float thrust=direction*(px*(0.10f+static_cast<float>((seed>>14)&7u)*0.015f));
            cpuStencilText(canvas,glyph,pen+randomX+thrust,baseline+randomY,px,color.r,color.g,color.b,opacity*0.30f,1.0f);
            cpuStencilText(canvas,glyph,pen-randomX*0.42f+thrust*0.48f,baseline-randomY*0.55f,px,color.r,color.g,color.b,opacity*0.18f,1.0f);
            const float drop=std::max(1.0f,px*(0.025f+static_cast<float>((seed>>18)&3u)*0.008f));
            cpuRect(canvas,pen+randomX+thrust*1.35f,baseline-px*(0.30f+static_cast<float>((seed>>21)&7u)*0.045f),drop,drop,color.r,color.g,color.b,opacity*0.55f);
        }
        pen+=static_cast<float>(advance)*scale*1.0f+px*0.0f;previous=c;
    }
}

static void sourceSansText(const std::string& value,float x,float y,float scale,
    float r=1.0f,float g=1.0f,float b=1.0f,float a=0.94f){
        const auto& font=cpuMenuFont(true);
        if(!font.cpuReady || value.empty()) return;

        // Preserve existing layout bounds while replacing bitmap typography.
        constexpr float rasterHeight=32.0f;
        struct Glyph {
            int w=0,h=0,x=0,y=0,advance=0;
            std::vector<unsigned char> pixels;
        };
        static std::array<Glyph,256> glyphs;
        static std::array<bool,256> ready{};
        const float fs=stbtt_ScaleForPixelHeight(&font.info,rasterHeight);
        const float px=scale*11.0f;
        const float sy=px/rasterHeight;

        const float sx=sy;

        glBegin(GL_QUADS);
        float pen=x;
        int previous=0;
        for(unsigned char c:value){
            auto& glyph=glyphs[c];
            if(!ready[c]){
                int bearing=0;
                stbtt_GetCodepointHMetrics(&font.info,c,&glyph.advance,&bearing);
                auto* bitmap=stbtt_GetCodepointBitmap(&font.info,fs,fs,c,
                    &glyph.w,&glyph.h,&glyph.x,&glyph.y);
                if(bitmap && glyph.w>0 && glyph.h>0)
                    glyph.pixels.assign(bitmap,bitmap+glyph.w*glyph.h);
                stbtt_FreeBitmap(bitmap,nullptr);
                ready[c]=true;
            }
            if(previous)
                pen+=stbtt_GetCodepointKernAdvance(&font.info,previous,c)*fs*sx;
            for(int row=0;row<glyph.h;++row)
                for(int col=0;col<glyph.w;++col){
                    const float coverage=glyph.pixels[row*glyph.w+col]/255.0f;
                    if(coverage<0.02f) continue;
                    const float gx=pen+(glyph.x+col)*sx;
                    const float gy=y+7.0f*scale+(glyph.y+row)*sy;

                    glColor4f(r,g,b,a*coverage);
                    glVertex2f(gx,gy);
                    glVertex2f(gx+sx,gy);
                    glVertex2f(gx+sx,gy+sy);
                    glVertex2f(gx,gy+sy);
                }
            pen+=glyph.advance*fs*sx;
            previous=c;
        }
        glEnd();
}

static const std::array<unsigned char,240>& spatialSourceGlyph(unsigned char c){
    static std::array<std::array<unsigned char,240>,256> cache{};
    static std::array<bool,256> ready{};
    auto& pixels=cache[c];
    if(ready[c])return pixels;
    const auto& font=cpuMenuFont(true);
    if(!font.cpuReady)return pixels;
    const float scale=stbtt_ScaleForPixelHeight(&font.info,24.0f);
    int w=0,h=0,x=0,y=0;
    auto* bitmap=stbtt_GetCodepointBitmap(&font.info,scale,scale,c,&w,&h,&x,&y);
    if(bitmap&&w>0&&h>0){
        const float fit=std::min(12.0f/w,20.0f/h);
        const int dw=std::max(1,int(w*fit)),dh=std::max(1,int(h*fit));
        for(int row=0;row<dh;++row)for(int col=0;col<dw;++col)
            pixels[((20-dh)/2+row)*12+(12-dw)/2+col]=
                bitmap[std::min(h-1,int(row/fit))*w+std::min(w-1,int(col/fit))];
    }
    stbtt_FreeBitmap(bitmap,nullptr);
    ready[c]=true;
    return pixels;
}


struct SpatialFontGlyph {
    struct Run {float x,y,w,h;};
    std::vector<Run> runs;
    float advance=0;
};

static const SpatialFontGlyph& spatialFontGlyph(unsigned char c){
    static std::array<SpatialFontGlyph,256> cache{};
    static std::array<bool,256> ready{};
    auto& glyph=cache[c];
    if(ready[c])return glyph;

    const auto& font=cpuMenuFont(true);
    if(!font.cpuReady)return glyph;

    constexpr float resolution=96.0f;
    const float scale=stbtt_ScaleForPixelHeight(
        &font.info,resolution);

    int advance=0,bearing=0;
    stbtt_GetCodepointHMetrics(
        &font.info,c,&advance,&bearing);
    glyph.advance=advance*scale/resolution;

    int w=0,h=0,x=0,y=0;
    auto* bitmap=stbtt_GetCodepointBitmap(
        &font.info,scale,scale,c,&w,&h,&x,&y);

    if(bitmap){
        for(int row=0;row<h;++row){
            int col=0;
            while(col<w){
                while(col<w&&bitmap[row*w+col]<128)++col;
                const int start=col;
                while(col<w&&bitmap[row*w+col]>=128)++col;
                if(col>start)glyph.runs.push_back({
                    (x+start)/resolution,
                    -(y+row)/resolution,
                    (col-start)/resolution,
                    1.0f/resolution
                });
            }
        }
        stbtt_FreeBitmap(bitmap,nullptr);
    }
    ready[c]=true;
    return glyph;
}

static float titlePresentationTime(){
    using Clock=std::chrono::steady_clock;
    static const auto started=Clock::now();
    return std::chrono::duration<float>(Clock::now()-started).count();
}

void drawPaletteMenuTitle(const std::string& text, float centerX, float centerY, float px, float time, float opacity, float pointerX,
    float pointerY, bool pointerActive) {
    const MenuFontAtlas& font = cpuMenuFont(true);
    if (text.empty()) return;
    constexpr float rasterSupersample = 2.0f;
    constexpr float referencePx = 96.0f;
    const float rasterToScreen = px / (referencePx * rasterSupersample);
    struct CachedTitleGlyph {
        unsigned char code = 0;
        int bw = 0, bh = 0, xoff = 0, yoff = 0, advance = 0;
        std::vector<unsigned char> bitmap;
    };
    static float cachedPx = -1.0f;
    static std::vector<CachedTitleGlyph> cachedGlyphs;
    const float baseline = centerY + px * 0.34f;
    const float scale = stbtt_ScaleForPixelHeight(&font.info, px);
    const float rasterScale = stbtt_ScaleForPixelHeight(&font.info, referencePx * rasterSupersample);
    if (std::abs(cachedPx - referencePx) > 0.01f || cachedGlyphs.size() != text.size()) {
        cachedPx = referencePx;
        cachedGlyphs.clear();
        cachedGlyphs.reserve(text.size());
        for (unsigned char c : text) {
            CachedTitleGlyph glyph;
            glyph.code = c;
            int bearing = 0;
            stbtt_GetCodepointHMetrics(&font.info, c, &glyph.advance, &bearing);
            unsigned char* bitmap = stbtt_GetCodepointBitmap(&font.info, rasterScale, rasterScale, c, &glyph.bw, &glyph.bh, &glyph.xoff, &glyph.yoff);
            if (bitmap && glyph.bw > 0 && glyph.bh > 0)
                glyph.bitmap.assign(bitmap, bitmap + glyph.bw * glyph.bh);
            stbtt_FreeBitmap(bitmap, nullptr);
            cachedGlyphs.push_back(std::move(glyph));
        }
    }
    // Presentation time survives attract-world resets.
    using Clock=std::chrono::steady_clock;
    static const auto started=Clock::now();
    static auto last=started;
    const auto now=Clock::now();
    const float elapsed=titlePresentationTime();
    const float dt=std::min(0.05f,std::chrono::duration<float>(now-last).count());
    last=now;

    constexpr int columns=49, rows=17;
    struct Node {float x=0,y=0,vx=0,vy=0;};
    static std::array<Node,columns*rows> cloth{};
    const float textWidth=cpuTextWidth(text,px,true);
    const float left=centerX-textWidth*0.5f-px*0.15f;
    const float top=centerY-px*0.85f;
    const float spanX=textWidth+px*0.30f;
    const float spanY=px*1.45f;
    const float radius=px*0.55f;

    const int steps=std::max(1,static_cast<int>(std::ceil(dt*240.0f)));
    const float step=dt/steps;
    for(int sub=0;sub<steps;++sub){
        for(int j=0;j<rows;++j)for(int i=0;i<columns;++i){
            const int n=j*columns+i;
            auto& a=cloth[n];
            float targetX=0.0f,targetY=0.0f;

            if(pointerActive&&elapsed>=2.0f){
                const float dx=left+spanX*i/(columns-1)-pointerX;
                const float dy=top+spanY*j/(rows-1)-pointerY;
                const float d2=dx*dx+dy*dy;
                const float r=px*0.85f;

                if(d2<r*r){
                    const float q=1.0f-d2/(r*r);
                    const float influence=0.28f*q*q;
                    targetX=dx*influence;
                    targetY=dy*influence;
                }
            }

            float ax=95.0f*(targetX-a.x)-7.0f*a.vx;
            float ay=95.0f*(targetY-a.y)-7.0f*a.vy;

            auto connect=[&](int k){
                ax+=240.0f*(cloth[k].x-a.x);
                ay+=240.0f*(cloth[k].y-a.y);
            };
            if(i>0)connect(n-1);
            if(i+1<columns)connect(n+1);
            if(j>0)connect(n-columns);
            if(j+1<rows)connect(n+columns);

            a.vx+=ax*step;
            a.vy+=ay*step;
        }
        for(auto& a:cloth){
            a.x+=a.vx*step;
            a.y+=a.vy*step;
        }
    }

    auto vertex=[&](float x,float y,float amount){
        const float u=clampf((x-left)/spanX,0.0f,1.0f)*(columns-1);
        const float v=clampf((y-top)/spanY,0.0f,1.0f)*(rows-1);
        const int i=std::min(columns-2,static_cast<int>(u));
        const int j=std::min(rows-2,static_cast<int>(v));
        const float a=u-i,b=v-j;
        const Node& n00=cloth[j*columns+i];
        const Node& n10=cloth[j*columns+i+1];
        const Node& n01=cloth[(j+1)*columns+i];
        const Node& n11=cloth[(j+1)*columns+i+1];
        const float dx=(n00.x*(1-a)+n10.x*a)*(1-b)
                     +(n01.x*(1-a)+n11.x*a)*b;
        const float dy=(n00.y*(1-a)+n10.y*a)*(1-b)
                     +(n01.y*(1-a)+n11.y*a)*b;
        glVertex2f(x+dx*amount,y+dy*amount);
    };

    float pen=centerX-textWidth*0.5f;
    int previous=0;
    glBegin(GL_QUADS);
    for (std::size_t i = 0; i < text.size(); ++i) {
        const CachedTitleGlyph& glyph = cachedGlyphs[i];
        const unsigned char c = glyph.code;
        if (previous) pen += static_cast<float>(stbtt_GetCodepointKernAdvance(&font.info, previous, c)) * scale;
        for (int yy = 0; yy < glyph.bh; ++yy) for (int xx = 0; xx < glyph.bw; ++xx) {
            const float alpha = static_cast<float>(glyph.bitmap[yy * glyph.bw + xx]) / 255.0f * 0.96f * opacity;
            if (alpha <= 0.01f) continue;

            const float targetX = pen + static_cast<float>(glyph.xoff + xx) * rasterToScreen;
            const float targetY = baseline + static_cast<float>(glyph.yoff + yy) * rasterToScreen;

            const float seed = std::sin(
                static_cast<float>(i) * 91.7f +
                static_cast<float>(xx) * 17.3f +
                static_cast<float>(yy) * 43.1f
            );
            const float angle = seed * 31.4159f;
            const float radius = 120.0f + std::abs(seed) * 260.0f;

            const float startX = targetX + std::cos(angle) * radius;
            const float startY = targetY + std::sin(angle) * radius;

            const float p = clampf(elapsed / 2.0f, 0.0f, 1.0f);
            const float eased = p * p * (3.0f - 2.0f * p);

            const float x = startX + (targetX - startX) * eased;
            const float y = startY + (targetY - startY) * eased;

            const std::size_t paletteIndex =
                (i * 7u + static_cast<std::size_t>(xx) * 3u +
                 static_cast<std::size_t>(yy) * 11u) % 25u;
            const VisualColor color = VisualIdentity::DataMosaicPalette[paletteIndex];

            const float solid=clampf((elapsed-0.65f)/1.35f,0.0f,1.0f);
            const float merge=solid*solid*(3.0f-2.0f*solid);
            glColor4f(
                color.r+(0.92f-color.r)*merge,
                color.g+(0.96f-color.g)*merge,
                color.b+(0.95f-color.b)*merge,
                alpha+(opacity-alpha)*merge*
                    static_cast<float>(glyph.bitmap[yy*glyph.bw+xx])/255.0f
            );
            vertex(x,y,eased);
            vertex(x+rasterToScreen,y,eased);
            vertex(x+rasterToScreen,y+rasterToScreen,eased);
            vertex(x,y+rasterToScreen,eased);
        }
        pen += static_cast<float>(glyph.advance) * scale;
        previous = c;
    }
    glEnd();
}

void renderPhoneDisplayPixels(const GameState& state, const DeveloperCodecState* codec, std::vector<unsigned char>& pixels) {
    pixels.resize(PhoneDisplayState::LogicalWidth * PhoneDisplayState::LogicalHeight * 4);
    CpuCanvas canvas{PhoneDisplayState::LogicalWidth, PhoneDisplayState::LogicalHeight, pixels};
    const PhoneDisplayState& display = state.phoneDisplay;
    if (state.dead || display.mode == PhoneDisplayMode::Off || display.mode == PhoneDisplayMode::Death) {
        cpuClear(canvas, 0.006f, 0.010f, 0.013f, 1.0f);
        return;
    }
    const Vec3 tint = display.screenTint;
    cpuClear(canvas, 0.025f + tint.x * 0.18f, 0.045f + tint.y * 0.16f, 0.060f + tint.z * 0.15f, 1.0f);
    cpuRect(canvas, 0, 0, static_cast<float>(canvas.w), static_cast<float>(canvas.h), 0.03f, 0.55f, 0.62f, 0.10f + display.brightness * 0.08f);


    if(state.localSettings.terminalHeld){
        const auto& run=state.progression.run;
        const int selected=state.localSettings.terminalSelection%5;
        const char* names[]={"accuracy","relay","guard","rebound","sacrifice"};

        cpuClear(canvas,0.035f,0.045f,0.042f,1.0f);
        const std::string prompt="data> ";
        float y=86.0f;
        const auto line=[&](const std::string& value,
                            float red=0.88f,float green=0.88f,float blue=0.88f){
            cpuText(canvas,value,42.0f,y,52.0f,red,green,blue,1.0f,true);
            y+=69.0f;
        };
        const auto number=[](float value){
            char text[24]{};
            std::snprintf(text,sizeof(text),"%.2f",value);
            return std::string(text);
        };
        line(prompt+"functions",0.50f,0.90f,0.64f);
        y+=22.0f;

        for(int i=0;i<5;++i){
            if(i==selected)
                cpuRect(canvas,34.0f,y-52.0f,652.0f,65.0f,
                        0.16f,0.20f,0.23f,1.0f);
            line(std::string(i==selected?"> ":"  ")+names[i]+
                (i==4 && run.sacrificeLevel==0?" [locked]":""));
        }

        y+=40.0f;
        line(prompt+names[selected],0.50f,0.90f,0.64f);
        y+=20.0f;

        switch(selected){
            case 0:
                line("stacks = "+std::to_string(run.accuracyStacks));
                line("factor = "+number(run.accuracyMultiplier));
                break;
            case 1:
                line("primer = "+std::to_string(run.relayPrimerStacks));
                line("timer = "+number(run.relayPrimerTimer));
                break;
            case 2:
                line("timer = "+number(run.impactGuardTimer));
                break;
            case 3:
                line("timer = "+number(run.lungeReboundTimer));
                break;
            case 4:
                line("level = "+std::to_string(run.sacrificeLevel));
                line("souls = "+std::to_string(state.player.souls));
                line("battery = "+std::to_string(
                    static_cast<int>(state.player.battery)));
                if(run.sacrificeLevel>0){
                    line("souls -= 1");
                    line("battery += "+std::to_string(
                        20+5*(run.sacrificeLevel-1)));
                }
                break;
        }

        y+=20.0f;
        if(state.localSettings.terminalLastExecuted==-2)
            line("ERR: unavailable",1.0f,0.4f,0.3f);
        if(state.localSettings.terminalLastExecuted>=0){
            line(std::string(
                state.localSettings.terminalLastExecuted==4?"execute ":"inspect ")+
                names[state.localSettings.terminalLastExecuted%5]);
            line("OK #"+std::to_string(
                 state.localSettings.terminalExecutions),
                 0.50f,0.90f,0.64f);
        }
        line(prompt+"_",0.50f,0.90f,0.64f);
        return;
    }

    const bool menuVisible = (codec && codec->open && !codec->consoleFocused) || state.upgradeMenu.active || state.cinematic.introActive || !state.started ||
        (state.started && state.uiPaused && !state.multiplayer.enabled);
    if (!menuVisible) {
        const GameplayPhoneModel phone = makeGameplayPhoneModel(state);
        const float vacuum = clampf(state.vacuum.power, 0.0f, 1.0f);
        const float activity = clampf(vacuum * 0.70f + display.powerPulse * 0.20f + display.capturePulse * 0.20f, 0.0f, 1.0f);
        const VisualColor stable = VisualIdentity::ElectricCyan;
        const VisualColor stored = VisualIdentity::AcidChartreuse;
        const VisualColor warning = VisualIdentity::Copper;
        const VisualColor batteryColor = phone.lowBattery ? warning : stable;
        const float reveal = phone_stencil::appearanceAge(display.transitionProgress);

        cpuStencilText(canvas,"ROOM "+std::to_string(phone.roomIndex),84.0f,112.0f,30.0f,
            stable.r,stable.g,stable.b,0.62f,reveal);
        const std::string tokenText="TOKEN "+std::to_string(phone.tokens);
        const float tokenPx=30.0f;
        cpuStencilText(canvas,tokenText,636.0f-cpuTextWidth(tokenText,tokenPx,false),112.0f,tokenPx,
            stored.r,stored.g,stored.b,0.62f,reveal);

        const int objectiveCount=std::max(1,phone.requiredGoals);
        const float objectiveGap=12.0f;
        const float objectiveCell=std::min(46.0f,(552.0f-objectiveGap*static_cast<float>(objectiveCount-1))/static_cast<float>(objectiveCount));
        const float objectiveW=objectiveCell*objectiveCount+objectiveGap*(objectiveCount-1);
        const float objectiveX=(720.0f-objectiveW)*0.5f;
        for(int i=0;i<objectiveCount;++i){
            const bool filled=i<phone.filledGoals;
            const VisualColor color=filled?stored:stable;
            const float x=objectiveX+i*(objectiveCell+objectiveGap);
            cpuRect(canvas,x,164.0f,objectiveCell,objectiveCell,color.r,color.g,color.b,filled?0.92f:0.38f);
            cpuRect(canvas,x+4.0f,168.0f,objectiveCell-8.0f,objectiveCell-8.0f,0.008f,0.020f,0.026f,filled?0.18f:0.86f);
        }

        cpuStencilText(canvas,"CHARGE",84.0f,300.0f,34.0f,
            batteryColor.r,batteryColor.g,batteryColor.b,0.78f,reveal);
        const std::string batteryValue=std::to_string(phone.batteryPercent);
        cpuStencilText(canvas,batteryValue,636.0f-cpuTextWidth(batteryValue,54.0f,true),310.0f,54.0f,
            batteryColor.r,batteryColor.g,batteryColor.b,0.94f,reveal);
        cpuRect(canvas,84.0f,338.0f,552.0f,18.0f,0.008f,0.020f,0.026f,0.92f);
        cpuRect(canvas,84.0f,338.0f,552.0f*phone.batteryFill,18.0f,
            batteryColor.r,batteryColor.g,batteryColor.b,0.90f);

        constexpr int columns=5,rows=6,cells=columns*rows;
        const float cell=54.0f,gap=12.0f,gridW=columns*cell+(columns-1)*gap;
        const float gridX=(720.0f-gridW)*0.5f,gridY=470.0f;
        for(int i=0;i<cells;++i){
            const int col=i%columns,row=i/columns;
            const VisualColor c=VisualIdentity::DataMosaicPalette[i%25];
            const bool filled=i<phone.storedSouls;
            const float wave=0.5f+0.5f*std::sin(state.time*0.9f+i*0.37f+display.screenNoisePhase*8.0f);
            const float alpha=filled?(0.76f+activity*0.16f+wave*0.08f):0.10f;
            const float shade=filled?1.0f:0.24f;
            cpuRect(canvas,gridX+col*(cell+gap),gridY+row*(cell+gap),cell,cell,
                c.r*shade,c.g*shade,c.b*shade,alpha);
        }
        const std::string soulValue=std::to_string(phone.storedSouls)+" / "+std::to_string(phone.soulCapacity);
        cpuStencilText(canvas,soulValue,360.0f-cpuTextWidth(soulValue,42.0f,true)*0.5f,930.0f,42.0f,
            stored.r,stored.g,stored.b,0.88f,reveal);

        const std::string memoryValue="MEMORY "+std::to_string(phone.unlockedMaterialMemories)+" / 3";
        cpuStencilText(canvas,memoryValue,360.0f-cpuTextWidth(memoryValue,25.0f,false)*0.5f,1136.0f,25.0f,
            stable.r,stable.g,stable.b,0.48f,reveal);

        if(phone.supplementalActive){
            const std::string power="POWER "+std::to_string(phone.flowerStacks);
            cpuStencilText(canvas,power,84.0f,1030.0f,30.0f,stored.r,stored.g,stored.b,0.74f,reveal,false,false,true);
            cpuRect(canvas,84.0f,1052.0f,552.0f,10.0f,0.008f,0.020f,0.026f,0.90f);
            cpuRect(canvas,84.0f,1052.0f,552.0f*phone.supplementalFill,10.0f,stored.r,stored.g,stored.b,0.82f);
        }
        if (phone.lowBattery) {
            const float pulse = 0.35f + 0.25f * std::sin(state.time * 4.1f);
            cpuRect(canvas,0,0,static_cast<float>(canvas.w),18.0f,warning.r,warning.g,warning.b,pulse);
            cpuRect(canvas,0,static_cast<float>(canvas.h)-18.0f,static_cast<float>(canvas.w),18.0f,warning.r,warning.g,warning.b,pulse);
        }
        return;
    }

    const PhoneDisplayMenuLayout layout = codec && codec->open ? makePhoneDisplayMenuLayout(makeDeveloperPhonePage(*codec), codec->menuScroll, cpuTextWidth) : makePhoneDisplayMenuLayout(state, cpuTextWidth);
    const float stencilAge=phone_stencil::appearanceAge(display.transitionProgress);
    const Vec3 resolvedAccent=phoneDisplayResolvedAccent(display);
    const VisualColor channelAccent{resolvedAccent.x,resolvedAccent.y,resolvedAccent.z};
    if (!layout.title.empty()) {
        if (layout.paletteTitle) {
            float pen = layout.logicalW * 0.5f - cpuTextWidth(layout.title, layout.titlePx, true) * 0.5f;
            for (std::size_t i = 0; i < layout.title.size(); ++i) {
                const std::string letter(1, layout.title[i]);
                const float hue = std::fmod(state.time * 0.026f + static_cast<float>(i) * 0.115f, 1.0f);
                const float k = hue * 6.0f, f = k - std::floor(k), q = 1.0f - f;
                Vec3 color{1.0f, f, 0.0f};
                switch (static_cast<int>(k) % 6) {
                    case 1: color = {q, 1.0f, 0.0f}; break;
                    case 2: color = {0.0f, 1.0f, f}; break;
                    case 3: color = {0.0f, q, 1.0f}; break;
                    case 4: color = {f, 0.0f, 1.0f}; break;
                    case 5: color = {1.0f, 0.0f, q}; break;
                }
                cpuText(canvas, letter, pen, layout.titleCenterY + layout.titlePx * 0.34f, layout.titlePx, 0.55f + color.x * 0.42f, 0.65f + color.y * 0.34f, 0.72f + color.z * 0.28f, 0.96f, true);
                pen += cpuTextWidth(letter, layout.titlePx, true) + 2.0f;
            }
        } else {
            cpuStencilText(canvas,layout.title,layout.logicalW*0.5f,layout.titleCenterY+layout.titlePx*0.34f,layout.titlePx,0.90f,0.97f,1.0f,0.96f,stencilAge,true);
        }
    }
    if (layout.joinCode) {
        const std::string room = state.multiplayer.roomCode.data();
        std::string typed;
        for (int i = 0; i < 6; ++i) { typed += i < static_cast<int>(room.size()) ? room[i] : '_'; if (i < 5) typed += ' '; }
        cpuStencilText(canvas,typed,layout.logicalW*0.5f,layout.content.y+layout.content.h*0.50f,46.0f,0.88f,1.0f,1.0f,0.94f,stencilAge,true);
    }
    for (int i = 0; i < layout.rowCount; ++i) {
        const PhoneDisplayMenuRow& row = layout.rows[i];
        if (!row.visible) continue;
        const bool selected = row.selectable && (codec && codec->open ? codec->selection : state.hud.menuSelection) == row.selectableIndex;
        if (row.peek) {
            const float top = std::max(row.visual.y, layout.content.y);
            const float bottom = std::min(row.visual.y + row.visual.h, layout.content.y + layout.content.h);
            const float height = std::max(0.0f, bottom - top);
            cpuRect(canvas, row.visual.x + 26.0f, top, row.visual.w - 52.0f, height,
                    VisualIdentity::MetallicTeal.r, VisualIdentity::MetallicTeal.g,
                    VisualIdentity::MetallicTeal.b, 0.24f);
            continue;
        }
        if (row.kind == PhoneMenuRowKind::Section) {
            cpuStencilText(canvas,row.label,row.labelX,row.baselineY,row.fontPx,VisualIdentity::MetallicTeal.r,VisualIdentity::MetallicTeal.g,VisualIdentity::MetallicTeal.b,0.62f,stencilAge);
            continue;
        }
        const PhoneMenuEmphasis emphasis=phoneMenuEmphasis(row.action);
        const bool upgradeUnavailable=state.upgradeMenu.active && row.selectableIndex>=3 &&
            (state.progression.permanent.tokens<=0 || state.progression.permanent.levels[row.selectableIndex-3]>=5);
        const float response=selected?clampf(state.cinematic.textInteraction,0.0f,1.0f):0.0f;
        const int gesture=response>0.006f?state.cinematic.menuPaintGesture:0;
        const float pressAge=selected&&gesture==1&&!upgradeUnavailable
            ? std::max(0.0f,-std::log(std::max(response,0.0001f))/7.0f)
            : -1.0f;
        const VisualColor focusColor=emphasis==PhoneMenuEmphasis::Destructive?VisualIdentity::Copper:
            (emphasis==PhoneMenuEmphasis::Primary?VisualIdentity::AcidChartreuse:channelAccent);
        const float alpha = selected ? 1.0f : 0.72f;
        if (row.kind == PhoneMenuRowKind::TwoColumn) {
            const VisualColor labelColor=emphasis==PhoneMenuEmphasis::Destructive?VisualIdentity::Copper:VisualColor{selected?1.0f:0.70f,selected?1.0f:0.88f,1.0f};
            cpuStencilText(canvas,row.label,row.labelX,row.baselineY,row.fontPx,labelColor.r,labelColor.g,labelColor.b,alpha,stencilAge,false,selected&&!upgradeUnavailable,false,pressAge,response);
            const float valueWidth=cpuStencilTextWidth(row.value,row.fontPx);
            const float valueLeft=row.valueRightX-valueWidth;
            const VisualColor valueColor=upgradeUnavailable?VisualIdentity::MetallicTeal:(selected?channelAccent:VisualIdentity::MetallicTeal);
            cpuStencilText(canvas,row.value,valueLeft,row.baselineY,row.fontPx,valueColor.r,valueColor.g,valueColor.b,upgradeUnavailable?0.48f:(selected?0.98f:0.78f),stencilAge,false,selected&&!upgradeUnavailable,state.upgradeMenu.active&&!upgradeUnavailable,pressAge,response);
            const float amount=phoneMenuVisualAmount(row.action,state.localSettings);
            if(amount>=0.0f&&row.horizontal==PhoneMenuHorizontal::Adjust){
                const float trackW=150.0f,trackH=5.0f;
                const float trackX=row.valueRightX-trackW,trackY=row.baselineY+13.0f;
                cpuRect(canvas,trackX,trackY,trackW,trackH,VisualIdentity::DeepPlum.r,VisualIdentity::DeepPlum.g,VisualIdentity::DeepPlum.b,0.58f);
                const VisualColor fill=selected?channelAccent:VisualIdentity::MetallicTeal;
                cpuRect(canvas,trackX,trackY,std::max(trackH,trackW*amount),trackH,fill.r,fill.g,fill.b,selected?0.94f:0.62f);
                const float thumbX=trackX+clampf(amount,0.0f,1.0f)*(trackW-trackH);
                cpuRect(canvas,thumbX,trackY-2.0f,trackH,trackH+4.0f,fill.r,fill.g,fill.b,selected?1.0f:0.76f);
            }
        } else {
            const bool centered=(codec&&codec->open)||(state.dead&&row.action==PhoneMenuAction::Restart);
            const VisualColor actionColor=emphasis==PhoneMenuEmphasis::Destructive?VisualIdentity::Copper:
                (selected&&emphasis==PhoneMenuEmphasis::Primary?VisualIdentity::AcidChartreuse:VisualColor{selected?1.0f:0.70f,selected?1.0f:0.88f,1.0f});
            cpuStencilText(canvas,row.label,centered?layout.logicalW*0.5f:row.labelX,row.baselineY,row.fontPx,actionColor.r,actionColor.g,actionColor.b,alpha,stencilAge,centered,selected&&!upgradeUnavailable,false,pressAge,response);
        }
    }
    if (!layout.navigationHint.empty()) {
        const float hintPx=fitPhoneDisplayTextPx(layout.navigationHint,26.0f,layout.safe.w,false,cpuTextWidth);
        cpuStencilText(canvas,layout.navigationHint,layout.logicalW*0.5f,layout.logicalH-66.0f,
            hintPx,channelAccent.r,channelAccent.g,channelAccent.b,0.62f,stencilAge,true);
    }
}

std::uint64_t phoneDisplayRenderKey(const GameState& state, const DeveloperCodecState* codec) {
    if(state.dead || state.phoneDisplay.mode == PhoneDisplayMode::Off ||
       state.phoneDisplay.mode == PhoneDisplayMode::Death)return 0;
    std::uint64_t hash = 1469598103934665603ull;
    if((codec && codec->open && !codec->consoleFocused) ||
       state.upgradeMenu.active || state.cinematic.introActive ||
       !state.started ||
       (state.started && state.uiPaused && !state.multiplayer.enabled)){
        const auto typographyEpoch=
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count()/33;
        hashPhoneDisplayValue(hash,static_cast<std::uint64_t>(typographyEpoch));
    }

    hashPhoneDisplayValue(hash, codec && codec->open ? 1u : 0u);
    if (codec && codec->open) {
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(codec->page));
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(codec->selection));
        hashPhoneDisplayFloat(hash, codec->menuScroll, 10.0f);
    }
    const PhoneDisplayState& display = state.phoneDisplay;
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(display.mode));
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(display.previousMode));
    hashPhoneDisplayValue(hash, display.interactive ? 1u : 0u);
    hashPhoneDisplayFloat(hash, display.brightness, 255.0f);
    hashPhoneDisplayFloat(hash, display.contentOpacity, 255.0f);
    hashPhoneDisplayFloat(hash, display.transitionProgress, 240.0f);
    hashPhoneDisplayFloat(hash, display.screenTint.x, 255.0f);
    hashPhoneDisplayFloat(hash, display.screenTint.y, 255.0f);
    hashPhoneDisplayFloat(hash, display.screenTint.z, 255.0f);
    hashPhoneDisplayFloat(hash, display.material.rimEmission, 255.0f);
    hashPhoneDisplayValue(hash, state.started ? 1u : 0u);
    hashPhoneDisplayValue(hash, state.dead ? 1u : 0u);
    hashPhoneDisplayValue(hash, state.uiPaused ? 1u : 0u);
    hashPhoneDisplayValue(hash,state.localSettings.terminalHeld?1u:0u);
    if(state.localSettings.terminalHeld){
        const auto& run=state.progression.run;
        hashPhoneDisplayValue(hash,state.localSettings.terminalSelection);
        hashPhoneDisplayValue(hash,run.sacrificeLevel);
        hashPhoneDisplayValue(hash,state.player.souls);
        hashPhoneDisplayValue(hash,static_cast<int>(state.player.battery));
        hashPhoneDisplayValue(hash,state.localSettings.terminalExecutions);
        hashPhoneDisplayValue(hash,state.localSettings.terminalLastExecuted+1);
        hashPhoneDisplayValue(hash,run.accuracyStacks);
        hashPhoneDisplayFloat(hash,run.accuracyMultiplier,1000.0f);
        hashPhoneDisplayValue(hash,run.relayPrimerStacks);
        hashPhoneDisplayFloat(hash,run.relayPrimerTimer,100.0f);
        hashPhoneDisplayFloat(hash,run.impactGuardTimer,100.0f);
        hashPhoneDisplayFloat(hash,run.lungeReboundTimer,100.0f);
    }
    hashPhoneDisplayValue(hash, state.upgradeMenu.active ? 1u : 0u);
    hashPhoneDisplayValue(hash, state.multiplayer.enabled ? 1u : 0u);
    hashPhoneDisplayValue(hash, state.multiplayer.authoritativeHost ? 1u : 0u);
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max<std::int64_t>(0, state.roomIndex)));
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max<std::int64_t>(0, state.progression.permanent.tokens)));
    for (int level : state.progression.run.temporaryLevels)
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max(0, level)));
    for (int level : state.progression.permanent.levels)
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max(0, level)));
    hashPhoneDisplayValue(hash, state.cinematic.introActive ? 1u : 0u);
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(state.localSettings.menuPage));
    hashPhoneDisplayFloat(hash, state.localSettings.menuScroll, 10.0f);
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max(0, state.hud.menuSelection)));
    hashPhoneDisplayFloat(hash, state.cinematic.textInteraction, 120.0f);
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max(0, std::min(3, state.cinematic.menuPaintGesture))));
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max(-1, state.localSettings.rebindingAction) + 1));
    hashPhoneDisplayValue(hash, state.localSettings.musicMuted ? 1u : 0u);
    hashPhoneDisplayValue(hash, state.localSettings.sfxMuted ? 1u : 0u);
    hashPhoneDisplayValue(hash, state.localSettings.shadows ? 1u : 0u);
    hashPhoneDisplayValue(hash, state.localSettings.particles ? 1u : 0u);
    hashPhoneDisplayValue(hash, state.localSettings.fpsCounter ? 1u : 0u);
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max(0, state.localSettings.graphicsPreset)));
    hashPhoneDisplayFloat(hash, state.localSettings.musicVolume, 100.0f);
    hashPhoneDisplayFloat(hash, state.localSettings.sfxVolume, 100.0f);
    hashPhoneDisplayFloat(hash, state.localSettings.mouseLookSensitivity, 100.0f);
    hashPhoneDisplayFloat(hash, state.localSettings.controllerLookSensitivity, 100.0f);
    hashPhoneDisplayValue(hash, state.localSettings.controllerTriggerSensitivity);
    hashPhoneDisplayValue(hash, state.localSettings.controllerVibration);
    hashPhoneDisplayFloat(hash, state.vacuum.power, 240.0f);
    hashPhoneDisplayFloat(hash, state.hud.criticalHitPulse, 120.0f);
    hashPhoneDisplayValue(hash, state.hud.lowBattery ? 1u : 0u);
    const GameplayPhoneModel phone=makeGameplayPhoneModel(state);
    hashPhoneDisplayFloat(hash,phone.batteryFill,100.0f);
    hashPhoneDisplayValue(hash,static_cast<std::uint64_t>(phone.storedSouls));
    hashPhoneDisplayValue(hash,static_cast<std::uint64_t>(phone.filledGoals));
    hashPhoneDisplayValue(hash,static_cast<std::uint64_t>(phone.requiredGoals));
    hashPhoneDisplayValue(hash,phone.roomClear?1u:0u);
    hashPhoneDisplayValue(hash,static_cast<std::uint64_t>(phone.roomIndex));
    hashPhoneDisplayValue(hash,static_cast<std::uint64_t>(phone.tokens));
    hashPhoneDisplayValue(hash,phone.supplementalActive?1u:0u);
    hashPhoneDisplayFloat(hash,phone.supplementalFill,100.0f);
    hashPhoneDisplayValue(hash,static_cast<std::uint64_t>(phone.flowerStacks));
    for (int key : state.localSettings.keyboardBindings) {
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max(0, key)));
    }
    hashPhoneDisplayString(hash, state.multiplayer.roomCode.data());

    const PhoneMenuPageViewModel page = makePhoneMenuPageModel(state);
    hashPhoneDisplayString(hash, page.title);
    hashPhoneDisplayValue(hash, page.paletteTitle ? 1u : 0u);
    hashPhoneDisplayValue(hash, page.joinCode ? 1u : 0u);
    hashPhoneDisplayValue(hash, page.tablePage ? 1u : 0u);
    hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(page.elementCount));
    for (int i = 0; i < page.elementCount; ++i) {
        const PhoneMenuElement& element = page.elements[i];
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(element.kind));
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(element.action));
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(element.horizontal));
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::max(-1, element.bindingAction) + 1));
        hashPhoneDisplayValue(hash, element.selectable ? 1u : 0u);
        hashPhoneDisplayString(hash, element.label);
        hashPhoneDisplayString(hash, element.value);
    }
    if (page.paletteTitle) {
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::floor(state.time * 15.0f)));
    }
    const PhoneMenuElement* selectedElement=phoneMenuElementForSelection(page,state.hud.menuSelection);
    if(selectedElement&&selectedElement->horizontal==PhoneMenuHorizontal::Adjust)
        hashPhoneDisplayValue(hash,static_cast<std::uint64_t>(std::floor(state.time*8.0f)));
    if (!state.dead && state.started && !state.uiPaused) {
        hashPhoneDisplayValue(hash, static_cast<std::uint64_t>(std::floor(state.time * 10.0f)));
        hashPhoneDisplayFloat(hash, display.powerPulse, 100.0f);
        hashPhoneDisplayFloat(hash, display.capturePulse, 100.0f);
        hashPhoneDisplayFloat(hash, display.screenNoisePhase, 20.0f);
    }
    return hash;
}

void DesktopRenderer::drawBox(const Vec3& p, const Vec3& s, const Quat& q, float r, float g, float b, float a) {
    const float matrix[16] = {
        1-2*(q.y*q.y+q.z*q.z), 2*(q.x*q.y+q.z*q.w), 2*(q.x*q.z-q.y*q.w), 0,
        2*(q.x*q.y-q.z*q.w), 1-2*(q.x*q.x+q.z*q.z), 2*(q.y*q.z+q.x*q.w), 0,
        2*(q.x*q.z+q.y*q.w), 2*(q.y*q.z-q.x*q.w), 1-2*(q.x*q.x+q.y*q.y), 0,
        0,0,0,1
    };
    glPushMatrix(); glTranslatef(p.x,p.y,p.z); glMultMatrixf(matrix); glScalef(s.x,s.y,s.z);
    gradedColor(r,g,b,a); cube(); glPopMatrix();
}

void DesktopRenderer::drawSecretTvScreen(const GameState& state, float phoneProximity) const {
    const auto* frame=tvGifWall_.framePixels(state.time,state.secretTv.signal);
    if(!frame)return;
    constexpr int cols=TvGifWall::Columns,rows=TvGifWall::Rows;
    const float fullness=clampf(state.secretTv.signal/24.0f,0.0f,1.0f);
    const float magnetic=phoneProximity*(0.010f+0.018f*(1.0f-fullness));
    const float clarity=0.62f+0.38f*fullness;
    std::array<unsigned char,cols*rows*3> pixels{};
    const auto byte=[](float v){return static_cast<unsigned char>(clampf(v,0,1)*255.0f+0.5f);};
    for(int row=0;row<rows;++row){
        const float flicker=1.0f-(1.0f-fullness)*phoneProximity*
            (0.05f+0.05f*std::sin(state.time*17.0f+row));
        for(int col=0;col<cols;++col){
            const auto pixel=frame[(rows-1-row)*cols+col];
            const auto at=(row*cols+col)*3;
            if(state.secretTv.broken){
                const float v=0.18f+0.16f*std::abs(std::sin(state.time*47.0f+state.secretTv.signal*1.7f));
                pixels[at]=byte(v);pixels[at+1]=byte(v+0.035f);pixels[at+2]=byte(v+0.045f);
            }else{
                pixels[at]=byte(((pixel>>11)&31)/31.0f*clarity*flicker);
                pixels[at+1]=byte(((pixel>>5)&63)/63.0f*clarity*flicker);
                pixels[at+2]=byte((pixel&31)/31.0f*clarity*flicker);
            }
        }
    }
    glPushAttrib(GL_ENABLE_BIT|GL_CURRENT_BIT|GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT|GL_TEXTURE_BIT);
    glDisable(GL_LIGHTING);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,televisionScreenTexture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,cols,rows,0,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    glColor3f(1,1,1);
    glBegin(GL_TRIANGLES);
    for(std::size_t i=0;i<televisionScreen.vertices.size();i+=3){
        const float x=televisionScreen.vertices[i],y=televisionScreen.vertices[i+1],z=televisionScreen.vertices[i+2];
        const float u=(x+0.3846979f)/0.7693958f,v=(y-0.3408007f)/0.5765442f;
        const float row=v*rows-0.5f,col=u*cols-0.5f;
        const float phase=state.time*5.1f+row*0.83f+col*0.29f;
        const float dy=y*1.35f-state.secretTv.impactPosition.y,dz=x*1.35f-state.secretTv.impactPosition.z;
        const float distance=std::sqrt(dy*dy+dz*dz);
        const float impact=state.secretTv.impactPulse*std::exp(-distance*6.0f)*std::sin(distance*35.0f-state.time*25.0f)*0.09f;
        glTexCoord2f(u-std::sin(phase*0.63f+row)*magnetic*1.6f/1.0386843f+impact,
                     v-std::sin(phase)*magnetic/0.7783347f+impact);
        glVertex3f(42.36f-z*1.35f,y*1.35f,x*1.35f);
    }
    glEnd();glPopAttrib();
}

void DesktopRenderer::drawPhoneDisplayTexture(const GameState& state, const DeveloperCodecState* codec) const {
    if (!phoneDisplayTexture_) {
        glGenTextures(1, &phoneDisplayTexture_);
        glBindTexture(GL_TEXTURE_2D, phoneDisplayTexture_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    } else glBindTexture(GL_TEXTURE_2D, phoneDisplayTexture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const std::uint64_t renderKey = phoneDisplayRenderKey(state, codec);
    if (!phoneDisplayCacheValid_ || renderKey != phoneDisplayCacheKey_ || !phoneDisplayTextureAllocated_) {
        renderPhoneDisplayPixels(state, codec, phoneDisplayPixels_);
        if (!phoneDisplayTextureAllocated_) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, PhoneDisplayState::LogicalWidth, PhoneDisplayState::LogicalHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, phoneDisplayPixels_.data());
            phoneDisplayTextureAllocated_ = true;
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, PhoneDisplayState::LogicalWidth, PhoneDisplayState::LogicalHeight, GL_RGBA, GL_UNSIGNED_BYTE, phoneDisplayPixels_.data());
        }
        phoneDisplayCacheKey_ = renderKey;
        phoneDisplayCacheValid_ = true;
    }

    const PhoneTransformState& phone = framePhone_;
    const float halfW = PHONE_SCREEN_WIDTH * PHONE_DISPLAY_INSET_X * framePhoneScreenScale_.x * 0.5f;
    const float halfH = PHONE_SCREEN_HEIGHT * PHONE_DISPLAY_INSET_Y * framePhoneScreenScale_.y * 0.5f;
    const Vec3 center = phone.screenCenter + phone.screenNormal * PHONE_DISPLAY_PLANE_OFFSET;
    const Vec3 rx = phone.screenRight * halfW;
    const Vec3 uy = phone.screenUp * halfH;
    const PhoneDisplayState& display = state.phoneDisplay;
    const float alpha = codec&&codec->open&&!codec->consoleFocused
        ? 1.0f
        : clampf(0.12f + display.brightness * 0.88f, 0.0f, 1.0f);

    glDisable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glColor4f(1.0f, 1.0f, 1.0f, alpha);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 1); glVertex3f((center-rx-uy).x, (center-rx-uy).y, (center-rx-uy).z);
    glTexCoord2f(1, 1); glVertex3f((center+rx-uy).x, (center+rx-uy).y, (center+rx-uy).z);
    glTexCoord2f(1, 0); glVertex3f((center+rx+uy).x, (center+rx+uy).y, (center+rx+uy).z);
    glTexCoord2f(0, 0); glVertex3f((center-rx+uy).x, (center-rx+uy).y, (center-rx+uy).z);
    glEnd();

    glDisable(GL_TEXTURE_2D);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_LIGHTING);
}

void DesktopRenderer::drawStaticModel(unsigned int list, const Vec3& p, const Vec3& s, const Quat& q) {
    const float matrix[16] = {
        1-2*(q.y*q.y+q.z*q.z), 2*(q.x*q.y+q.z*q.w), 2*(q.x*q.z-q.y*q.w), 0,
        2*(q.x*q.y-q.z*q.w), 1-2*(q.x*q.x+q.z*q.z), 2*(q.y*q.z+q.x*q.w), 0,
        2*(q.x*q.z+q.y*q.w), 2*(q.y*q.z-q.x*q.w), 1-2*(q.x*q.x+q.y*q.y), 0,
        0,0,0,1
    };
    glPushMatrix(); glTranslatef(p.x,p.y,p.z); glMultMatrixf(matrix); glScalef(s.x,s.y,s.z); glCallList(list); glPopMatrix();
}

void DesktopRenderer::setEnemyPoseSampling(int hz, bool trace) {
    enemyPoseHz_ = hz;
    enemyPoseTrace_ = trace;
    enemyPoseSamples_.fill({});
}

void DesktopRenderer::drawHumanModel(const TargetState& target,float time,room_environment::RoomSetting setting,std::size_t slot,bool shadow) const {
    const ScopedMaterial material(semanticMaterial(SemanticSurface::Organic),!shadow);
    const HumanBodyPresentation body=target.humanBodyPresentation();
    const auto& reaction = target.visualReaction;
    auto& vertices = humanVerticesBySlot_[slot];
    if (!humanVerticesReady_[slot]) {
        auto& sampled = enemyPoseSamples_[slot];
        // Attack and hit onsets remain immediate even inside a held interval.
        const bool resample = enemyPoseHz_ == 0 || target.soul.id == 0 ||
            sampled.soulId != target.soul.id || sampled.bucket != enemyPoseBucket_ ||
            target.humanAnimationTime < sampled.animationTime ||
            (target.attackTimer > 0) != (sampled.attackTimer > 0) ||
            target.attackTimer > sampled.attackTimer + 0.001f ||
            target.attackVariant != sampled.attackVariant ||
            target.hitFlash > sampled.hitFlash + 0.001f;
        if (resample) {
        const auto started = enemyPoseTrace_
            ? std::chrono::steady_clock::now()
            : std::chrono::steady_clock::time_point{};

        const Vec3 leftFoot=body.leftFootTarget(),rightFoot=body.rightFootTarget();
        HumanModelFootTargets footTargets{};
        footTargets.left[0]=leftFoot.x;footTargets.left[1]=leftFoot.y;footTargets.left[2]=leftFoot.z;
        footTargets.right[0]=rightFoot.x;footTargets.right[1]=rightFoot.y;footTargets.right[2]=rightFoot.z;
        footTargets.leftContact=body.leftFootContact();footTargets.rightContact=body.rightFootContact();
        footTargets.active=body.authoritative();
        HumanModelExpressiveness expression{
            target.hitFlash,target.hitDirectionLocal,time,reaction.locomotionPhase,
            reaction.locomotionAmount,reaction.commitment,reaction.searchAmount,
            reaction.disruption,reaction.vacuumPullAmount,reaction.individuality};
        expression.physicalArms=body.authoritative();
        expression.physicalGaze=body.authoritative();
        expression.headYaw=body.headYaw*0.01f;
        expression.headPitch=body.headPitch*0.01f;
        for(int i=0;i<6;++i)expression.armAngles[i]=body.armAngle(i);
        humanModel_.skin(target.humanAnimationTime,target.attackTimer,
            target.attackVariant,vertices,expression,footTargets);
        if (enemyPoseTrace_) {
            ++enemyPoseObservation_.evaluations;
            enemyPoseObservation_.vertices += vertices.size()/3;
            enemyPoseObservation_.skinMilliseconds +=
                std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-started).count();
        }
        sampled = {target.soul.id, enemyPoseBucket_,
            target.humanAnimationTime, target.attackTimer,
            target.hitFlash, target.attackVariant};
        }
        humanVerticesReady_[slot] = true;
    }
    if (vertices.empty()) return;
    const bool aliveHuman=!target.slurpable;const HumanVisualPose pose=makeHumanVisualPose(target.visualYaw,target.scale,time,target.visualReaction,aliveHuman,body);
    const float attackT=target.attackTimer>0?1-clampf(target.attackTimer/HUMAN_SWING_ATTACK_DURATION,0.0f,1.0f):0;
    const float low=target.attackVariant>=2?1.0f:0.0f;
    const float reach=target.attackTimer>0?smoothStep01(clampf((attackT-HUMAN_SWING_COMMIT_PHASE)/(HUMAN_SWING_END_PHASE-HUMAN_SWING_COMMIT_PHASE),0.0f,1.0f)):0.0f;
    const Vec3 attackForward=lengthSq(target.attackDirection)>0.001f?normalized(target.attackDirection):Vec3{-std::sin(target.visualYaw),0,-std::cos(target.visualYaw)};
    const Quat rootQ=quaternionFromEulerXYZ(
        pose.torsoPitch,
        target.visualYaw+PI,
        pose.torsoRoll);
    const Vec3 attackLunge=attackForward*(target.attackTimer>0?reach*0.075f*target.scale:0.0f);
    const Vec3 root{target.pos.x+attackLunge.x,target.pos.y+(target.attackTimer>0?std::sin(attackT*PI)*0.024f*low:0),target.pos.z+attackLunge.z};
    const float matrix[16]={1-2*(rootQ.y*rootQ.y+rootQ.z*rootQ.z),2*(rootQ.x*rootQ.y+rootQ.z*rootQ.w),2*(rootQ.x*rootQ.z-rootQ.y*rootQ.w),0,2*(rootQ.x*rootQ.y-rootQ.z*rootQ.w),1-2*(rootQ.x*rootQ.x+rootQ.z*rootQ.z),2*(rootQ.y*rootQ.z+rootQ.x*rootQ.w),0,2*(rootQ.x*rootQ.z+rootQ.y*rootQ.w),2*(rootQ.y*rootQ.z-rootQ.x*rootQ.w),1-2*(rootQ.x*rootQ.x+rootQ.y*rootQ.y),0,0,0,0,1};

    if(!shadow && slot==0 && body.authoritative()
       && std::getenv("DB_TRACE_POSE")){
        float anchors[2][3]{};
        humanModel_.measureFootAnchors(vertices,anchors);
        const Vec3 targets[2]{
            body.leftFootTarget(),body.rightFootTarget()};
        const float contacts[2]{
            body.leftFootContact(),body.rightFootContact()};
        const float yaw=target.visualYaw+PI;
        const float c=std::cos(yaw),s=std::sin(yaw);

        for(int i=0;i<2;++i){
            const Vec3 a{anchors[i][0],anchors[i][1],anchors[i][2]};
            const Vec3 v{
                a.x*pose.scale*pose.expressiveScale.x,
                a.y*pose.scale*pose.expressiveScale.y,
                a.z*pose.scale*pose.expressiveScale.z};
            const Vec3 rendered=root+Vec3{
                matrix[0]*v.x+matrix[4]*v.y+matrix[8]*v.z,
                matrix[1]*v.x+matrix[5]*v.y+matrix[9]*v.z,
                matrix[2]*v.x+matrix[6]*v.y+matrix[10]*v.z};
            const Vec3 t=targets[i]*target.scale;
            const Vec3 requested=target.pos+Vec3{
                c*t.x+s*t.z,t.y,-s*t.x+c*t.z};
            std::fprintf(stderr,
                "POSE %.6f %d %.3f %.6f %.6f\n",
                time,i,contacts[i],
                std::sqrt(lengthSq(a-targets[i]))*target.scale,
                std::sqrt(lengthSq(rendered-requested)));
        }
    }

    glPushMatrix();glTranslatef(root.x,root.y,root.z);glMultMatrixf(matrix);const float weird=std::getenv("DB_WEIRD")?100.0f:1.0f;
    const float paper=weird>1.0f
        ? clampf(reaction.searchAmount*0.85f+reaction.vacuumPullAmount,0.0f,0.98f)
        : 0.0f;
    const auto exaggerate=[&](float v){
        return clampf(1.0f+(v-1.0f)*weird,0.12f,2.8f);
    };
    glScalef(
        pose.scale*exaggerate(pose.expressiveScale.x),
        pose.scale*exaggerate(pose.expressiveScale.y),
        pose.scale*exaggerate(pose.expressiveScale.z)*(1.0f-paper));
    if(shadow){
        glColor4f(0.012f,0.018f,0.022f,0.28f);
    }else{
        // Model-file materials are deliberately not authoritative here: the source
        // asset is pale and made enemies read as unstyled mannequins. Gameplay
        // actors belong to Data's dark shell / bright signal value hierarchy.
        const VisualColor base=enemyShellColor(target.brute,target.attackVariant,0);const VisualColor damageColor=humanDamageSurfaceColor(base,setting,target.armor,target.brute?4.0f:2.0f,target.slurpable,target.hitFlash);
        const float searchSignal=reaction.searchAmount*reaction.awareness*(0.12f+reaction.uncertainty*0.10f);
        const float threatSignal=reaction.commitment*reaction.awareness*0.22f;
        const float fractureSignal=reaction.disruption*0.16f;
        const VisualColor signalColor{
            damageColor.r+(VisualIdentity::ElectricCyan.r-damageColor.r)*searchSignal+(VisualIdentity::ElectricMagenta.r-damageColor.r)*threatSignal+(VisualIdentity::WarmGold.r-damageColor.r)*fractureSignal,
            damageColor.g+(VisualIdentity::ElectricCyan.g-damageColor.g)*searchSignal+(VisualIdentity::ElectricMagenta.g-damageColor.g)*threatSignal+(VisualIdentity::WarmGold.g-damageColor.g)*fractureSignal,
            damageColor.b+(VisualIdentity::ElectricCyan.b-damageColor.b)*searchSignal+(VisualIdentity::ElectricMagenta.b-damageColor.b)*threatSignal+(VisualIdentity::WarmGold.b-damageColor.b)*fractureSignal};
        const bool parryCue=target.attackTimer>0&&attackT>=0.22f&&attackT<=0.46f;const float cue=parryCue?(0.10f+0.05f*std::sin(time*28.0f)):0.0f;const float cueColor[4]={signalColor.r+(0.55f-signalColor.r)*cue,signalColor.g+(0.96f-signalColor.g)*cue,signalColor.b+(1.0f-signalColor.b)*cue,humanModel_.color[3]};
        gradedColor(cueColor[0],cueColor[1],cueColor[2],cueColor[3]);
    }
    const float thinning=humanShellThinningAmount(
        target.armor,target.brute?4.0f:2.0f,target.slurpable);
    if(shadow && thinning<=0.0f){
        glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
        glEnableClientState(GL_VERTEX_ARRAY);
        glVertexPointer(3,GL_FLOAT,0,vertices.data());
        glDrawElements(GL_TRIANGLES,
            static_cast<GLsizei>(humanModel_.indices.size()),
            GL_UNSIGNED_INT,humanModel_.indices.data());
        glPopClientAttrib();
        glPopMatrix();
        return;
    }
    glBegin(GL_TRIANGLES);
    const Vec3 critCenter=humanShellCritCenter();
    const float shellAbsorption=
        smoothStep01(clampf(thinning/0.44f,0.0f,1.0f))*0.075f;
    const auto& indices=humanModel_.indices;
    const auto vertexAt=[&](std::uint32_t index){
        const std::size_t offset=static_cast<std::size_t>(index)*3u;
        return Vec3{vertices[offset],vertices[offset+1],vertices[offset+2]};
    };
    for(std::size_t i=0;i+2<indices.size();i+=3){
        Vec3 a=vertexAt(indices[i]);
        Vec3 b=vertexAt(indices[i+1]);
        Vec3 c=vertexAt(indices[i+2]);
        if(thinning>0.0f){
            const std::size_t triangle=i/3;
            const Vec3 center=(a+b+c)*(1.0f/3.0f);
            const float sample=humanShellTriangleDataSample(triangle);
            const float threshold=clampf(
                thinning*(0.56f+humanShellCritInfluence(center)*1.20f),
                0.0f,0.72f);
            if(sample<threshold)continue;
            if(thinning>0.001f){
                const float channel=0.30f+(1.0f-sample)*0.70f;
                const float absorption=shellAbsorption*channel;
                a=a+(critCenter-a)*absorption;
                b=b+(critCenter-b)*absorption;
                c=c+(critCenter-c)*absorption;
            }
        }
        if(!shadow){
            Vec3 n{};
            triangle_geometry::faceNormal(a,b,c,n);
            glNormal3f(n.x,n.y,n.z);
        }
        glVertex3f(a.x,a.y,a.z);
        glVertex3f(b.x,b.y,b.z);
        glVertex3f(c.x,c.y,c.z);
    }
    glEnd();glPopMatrix();
}

void DesktopRenderer::drawEnemyReactionBillboard(const GameState& state,const TargetState& target){
    // Reactions belong to the combat body. Once the soul is exposed, the
    // capture silhouette must read cleanly without a surviving speech card.
    if(!target.alive||target.slurpable)return;
    const float hit=clampf(target.hitFlash,0.0f,1.0f),pull=clampf(target.vacuumPullAmount,0.0f,1.0f);
    const float activity=std::max(hit,pull*0.82f);
    if(activity<0.08f)return;
    constexpr const char* phrases[]={"RUDE","MY KNEES","WAIT","LETS GO","NOT THE PHONE","BEEP"};
    const unsigned hash=static_cast<unsigned>(std::abs(target.walkTargetSequence)*31+
        static_cast<int>(target.phase*997.0f)+target.attackVariant*17);
    const char* phrase=phrases[hash%6u];const int lengthChars=static_cast<int>(std::strlen(phrase));
    const float revealProgress=hit>pull?clampf((1.0f-hit)*2.6f+0.18f,0.0f,1.0f):clampf(pull*1.35f,0.0f,1.0f);
    const int visibleChars=std::max(1,std::min(lengthChars,static_cast<int>(std::ceil(lengthChars*revealProgress))));
    Vec3 right=normalized(cross3(state.camera.forward,{0,1,0}));if(lengthSq(right)<0.01f)right={1,0,0};
    const Vec3 up=normalized(cross3(right,state.camera.forward));
    const float beat=std::pow(std::max(0.0f,std::sin(state.time*18.0f+hash*0.17f)),4.0f);
    const float cameraDepth=std::max(0.25f,dot3(target.pos-state.camera.pos,state.camera.forward));
    const float depthScale=clampf(cameraDepth/4.0f,0.42f,1.0f);
    const float pixel=0.024f*depthScale*(1.0f+activity*0.18f),sx=1.0f+beat*0.22f,sy=1.0f-beat*0.16f;
    const float width=(visibleChars*6.0f-1.0f)*pixel*sx,height=7.0f*pixel*sy;
    const Vec3 center=target.pos+Vec3{0,(1.56f+activity*0.18f)*target.scale,0};
    glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    glColor4f(0.018f,0.022f,0.027f,0.58f*activity);glBegin(GL_QUADS);
    const Vec3 padR=right*(width*0.56f),padU=up*(height*0.72f);
    for(const Vec3& p:{center-padR-padU,center+padR-padU,center+padR+padU,center-padR+padU})glVertex3f(p.x,p.y,p.z);
    glEnd();
    const Vec3 origin=center-right*(width*0.5f)+up*(height*0.5f);
    glBegin(GL_QUADS);
    for(int index=0;index<visibleChars;++index){
        const auto& glyph=spatialSourceGlyph(phrase[index]);
        for(int row=0;row<20;++row)for(int col=0;col<12;++col){
            const float ink=glyph[row*12+col]/255.0f;
            if(ink<0.08f)continue;
            const float x=(index*6.0f+(col+0.5f)*5.0f/12.0f)*pixel*sx;
            const float y=-(row+0.5f)*7.0f/20.0f*pixel*sy;
            const Vec3 p=origin+right*x+up*y;
            const Vec3 rx=right*(pixel*sx*2.5f/12.0f);
            const Vec3 uy=up*(pixel*sy*3.5f/20.0f);
            glColor4f(VisualIdentity::AcidChartreuse.r,VisualIdentity::AcidChartreuse.g,
                VisualIdentity::AcidChartreuse.b,ink*(0.82f+activity*0.18f));
            for(const Vec3& q:{p-rx-uy,p+rx-uy,p+rx+uy,p-rx+uy})
                glVertex3f(q.x,q.y,q.z);
        }
    }
    glEnd();
    glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);
}

void DesktopRenderer::drawSoulFlesh(const TargetState& target,const Vec3& center){
    auto index=[](int x,int y,int z){return x+y*3+z*9;};
    auto emitQuad=[&](int ia,int ib,int ic,int id){const Vec3 a=center+target.latticeSurfacePos[ia],b=center+target.latticeSurfacePos[ib],c=center+target.latticeSurfacePos[ic],d=center+target.latticeSurfacePos[id];Vec3 n{};triangle_geometry::faceNormal(a,b,c,n);glNormal3f(n.x,n.y,n.z);glVertex3f(a.x,a.y,a.z);glVertex3f(b.x,b.y,b.z);glVertex3f(c.x,c.y,c.z);triangle_geometry::faceNormal(a,c,d,n);glNormal3f(n.x,n.y,n.z);glVertex3f(a.x,a.y,a.z);glVertex3f(c.x,c.y,c.z);glVertex3f(d.x,d.y,d.z);};
    constexpr float fleshOpacity=1.0f;
    if(fleshOpacity>0.001f){
    glPushAttrib(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_ENABLE_BIT);
    if(fleshOpacity<.999f){glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);}
    gradedColor(VisualIdentity::DigitalBlood.r,VisualIdentity::DigitalBlood.g,VisualIdentity::DigitalBlood.b,fleshOpacity);glBegin(GL_TRIANGLES);
    for(int y=0;y<2;++y)for(int z=0;z<2;++z){emitQuad(index(0,y,z),index(0,y+1,z),index(0,y+1,z+1),index(0,y,z+1));emitQuad(index(2,y,z),index(2,y,z+1),index(2,y+1,z+1),index(2,y+1,z));}
    for(int x=0;x<2;++x)for(int z=0;z<2;++z){emitQuad(index(x,0,z),index(x,0,z+1),index(x+1,0,z+1),index(x+1,0,z));emitQuad(index(x,2,z),index(x+1,2,z),index(x+1,2,z+1),index(x,2,z+1));}
    for(int x=0;x<2;++x)for(int y=0;y<2;++y){emitQuad(index(x,y,0),index(x+1,y,0),index(x+1,y+1,0),index(x,y+1,0));emitQuad(index(x,y,2),index(x,y+1,2),index(x+1,y+1,2),index(x+1,y,2));}
    glEnd();
    glPopAttrib();
    }
    if(target.tetherVisible){const Vec3 base=target.tetherAnchor,apex=target.tetherDestination,axis=base-apex;const float len=length(axis);if(len>0.001f){const Vec3 forward=axis*(1.0f/len);const Vec3 reference=std::abs(forward.y)>0.92f?Vec3{1,0,0}:Vec3{0,1,0};const Vec3 right=normalized(cross3(forward,reference)),up=normalized(cross3(right,forward));const float activity=clampf(std::max(target.vacuumPullAmount,target.ingestProgress),0.0f,1.0f),radius=0.11f+target.tetherWidth*0.16f+activity*0.035f;constexpr int segments=20;glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glDepthMask(GL_FALSE);glBegin(GL_TRIANGLE_FAN);glColor4f(VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,0.15f+activity*0.10f);glVertex3f(apex.x,apex.y,apex.z);for(int i=0;i<=segments;++i){const float angle=2.0f*PI*static_cast<float>(i)/segments;const Vec3 edge=base+right*(std::cos(angle)*radius)+up*(std::sin(angle)*radius);glColor4f(VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,0.012f+activity*0.018f);glVertex3f(edge.x,edge.y,edge.z);}glEnd();glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);}}
}

void DesktopRenderer::drawFieldGrass(float halfWidth, float minZ, float maxZ, float y, bool worldAligned) const {
    const auto material=semanticMaterial(SemanticSurface::FieldGround,VisualIdentity::FieldGround);
    const ScopedMaterial applied(material);
    const float scale=material.textureWorldScale;
    const float u0 = worldAligned ? -halfWidth / scale : 0.0f;
    const float v0 = worldAligned ? minZ / scale : 0.0f;
    const float u1 = u0 + 2.0f * halfWidth / scale;
    const float v1 = v0 + (maxZ - minZ) / scale;
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,fieldGrassTexture_);
    const bool pbrActive=beginPbr(fieldGrassTexture_);
    glColor3f(1,1,1);glNormal3f(0,1,0);glBegin(GL_QUADS);
    glTexCoord2f(u0,v0);glVertex3f(-halfWidth,y,minZ);
    glTexCoord2f(u1,v0);glVertex3f(halfWidth,y,minZ);
    glTexCoord2f(u1,v1);glVertex3f(halfWidth,y,maxZ);
    glTexCoord2f(u0,v1);glVertex3f(-halfWidth,y,maxZ);
    glEnd();endPbr(pbrActive);glDisable(GL_TEXTURE_2D);
}

void DesktopRenderer::drawCityGround(int tileIndex, bool finite) const{
    if(!citySurfaceTexture_){const auto pixels=city_surface_texture::pixels();glGenTextures(1,&citySurfaceTexture_);glBindTexture(GL_TEXTURE_2D,citySurfaceTexture_);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,city_surface_texture::Size,city_surface_texture::Size,0,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());}
    const auto material=semanticMaterial(SemanticSurface::CityAsphalt,render_contract::CityGround.baseColor);
    const ScopedMaterial applied(material);
    const float z0=static_cast<float>(tileIndex)*ROOM_DEPTH,scale=material.textureWorldScale;
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,citySurfaceTexture_);glColor3f(1,1,1);glNormal3f(0,1,0);glBegin(GL_QUADS);
    field_island::forEachGroundOverlay({0,0.003f,z0},{ROOM_WIDTH,0,ROOM_DEPTH},z0,finite,
        [&](std::size_t,Vec3 center,Vec3 size){
            const float x0=center.x-size.x*0.5f,x1=center.x+size.x*0.5f;
            const float nearZ=center.z-size.z*0.5f,farZ=center.z+size.z*0.5f;
            const float u0=(x0+ROOM_WIDTH*0.5f)/scale,u1=(x1+ROOM_WIDTH*0.5f)/scale;
            const float v0=(nearZ-z0+ROOM_DEPTH*0.5f)/scale,v1=(farZ-z0+ROOM_DEPTH*0.5f)/scale;
            glTexCoord2f(u0,v0);glVertex3f(x0,center.y,nearZ);
            glTexCoord2f(u1,v0);glVertex3f(x1,center.y,nearZ);
            glTexCoord2f(u1,v1);glVertex3f(x1,center.y,farZ);
            glTexCoord2f(u0,v1);glVertex3f(x0,center.y,farZ);
        },frameGroundFootprint_);
    glEnd();glDisable(GL_TEXTURE_2D);
}

void DesktopRenderer::drawBirdFlocks(const GameState& state,int tileIndex,room_environment::RoomSetting setting) const{
    if(shadowGeometryPass_)return;
    if((setting!=room_environment::RoomSetting::Field&&setting!=room_environment::RoomSetting::Coastal))return;
    // The public-domain atlas contains authored idle, peck, hop, takeoff,
    // flight and landing rows. Deterministic local schedules make the birds
    // inhabitants of each room; nearby violence interrupts every schedule.
    const float tileZ=static_cast<float>(tileIndex)*ROOM_DEPTH;
    Vec3 cameraRight=normalized(cross3(state.camera.forward,{0,1,0}));
    if(lengthSq(cameraRight)<0.01f)cameraRight={1,0,0};
    const Vec3 cameraUp=normalized(cross3(cameraRight,state.camera.forward));
    glDisable(GL_LIGHTING);glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,birdSpriteTexture_);
    glEnable(GL_ALPHA_TEST);glAlphaFunc(GL_GREATER,0.08f);
    glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.88f,0.94f,0.96f,0.84f);
    const bool disturbed=state.environmentVisual.latestShotAge<1.8f||state.hud.criticalHitPulse>0.22f;
    for(int flock=0;flock<2;++flock){
        const float direction=flock==0?1.0f:-1.0f;
        const float localTime=std::fmod(state.time+static_cast<float>(tileIndex*7+flock*11)*1.73f,26.0f);
        float stateStart=0.0f,stateDuration=4.5f;
        bool airborne=false;
        if(disturbed){stateStart=0.0f;stateDuration=8.0f;airborne=true;}
        else if(localTime<8.0f){stateStart=0.0f;stateDuration=8.0f;}
        else if(localTime<10.5f){stateStart=8.0f;stateDuration=2.5f;}
        else if(localTime<12.0f){stateStart=10.5f;stateDuration=1.5f;airborne=true;}
        else if(localTime<23.0f){stateStart=12.0f;stateDuration=11.0f;airborne=true;}
        else {stateStart=23.0f;stateDuration=3.0f;}
        const float stateT=clampf((localTime-stateStart)/std::max(0.01f,stateDuration),0.0f,1.0f);
        for(int bird=0;bird<5;++bird){
            const float rank=static_cast<float>(bird),wing=bird==0?0.0f:static_cast<float>((bird+1)/2);
            const float side=bird==0?0.0f:(bird&1?1.0f:-1.0f);
            const float roostX=-3.7f+flock*6.4f+direction*wing*0.62f+side*0.18f;
            float x=roostX+direction*(!airborne?std::sin(stateT*PI*3.0f)*0.16f:0.0f);
            float y=0.24f+(!airborne?std::abs(std::sin(stateT*PI*3.0f))*0.10f:0.0f);
            float z=tileZ+(flock==0?-2.8f:3.0f)+side*wing*0.74f;
            if(airborne){
                const float flightT=disturbed?clampf(state.environmentVisual.latestShotAge/1.8f,0.0f,1.0f):stateT;
                x=roostX+direction*(flightT*9.0f-wing*0.58f);
                const float arc=disturbed?1.0f:std::sin(stateT*PI);
                y=0.30f+arc*(3.0f+flock*0.55f)-wing*0.07f+std::sin(state.time*0.9f+rank)*0.08f;
                z+=side*wing*0.22f;
            }
            const float halfW=0.34f+(bird%2)*0.025f,halfH=0.23f+(bird%3)*0.012f;
            const Vec3 center{x,y,z},rx=cameraRight*halfW,uy=cameraUp*halfH;
            const int frame=(static_cast<int>(std::floor(state.time*(airborne?10.0f:3.0f)+rank*1.7f+flock*2.0f)))%8;
            float u0=static_cast<float>(frame)/8.0f,u1=static_cast<float>(frame+1)/8.0f;
            if(direction<0.0f)std::swap(u0,u1);
            const float v0=0.0f,v1=1.0f;
            glBegin(GL_QUADS);
            glTexCoord2f(u0,v1);glVertex3f((center-rx-uy).x,(center-rx-uy).y,(center-rx-uy).z);
            glTexCoord2f(u1,v1);glVertex3f((center+rx-uy).x,(center+rx-uy).y,(center+rx-uy).z);
            glTexCoord2f(u1,v0);glVertex3f((center+rx+uy).x,(center+rx+uy).y,(center+rx+uy).z);
            glTexCoord2f(u0,v0);glVertex3f((center-rx+uy).x,(center-rx+uy).y,(center-rx+uy).z);
            glEnd();
        }
    }
    glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);glDisable(GL_TEXTURE_2D);glEnable(GL_LIGHTING);
}

void DesktopRenderer::drawFoliageCards(const Vec3& center,const Vec3& size,float yaw,const VisualColor& tint,unsigned int seed) const{
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,foliageTexture_);
    glEnable(GL_ALPHA_TEST);glAlphaFunc(GL_GREATER,0.30f);
    glDisable(GL_CULL_FACE);glColor3f(tint.r,tint.g,tint.b);
    for(int plane=0;plane<3;++plane){
        const float angle=yaw+static_cast<float>(plane)*PI/3.0f;
        const Vec3 right{std::cos(angle)*size.x*0.5f,0,std::sin(angle)*size.z*0.5f};
        const Vec3 down{0,size.y*0.5f,0};
        const float uFlip=room_environment::unit(seed+static_cast<unsigned int>(plane)*17u)>0.5f?1.0f:0.0f;
        glBegin(GL_QUADS);glNormal3f(-std::sin(angle),0,std::cos(angle));
        glTexCoord2f(uFlip,1);glVertex3f(center.x-right.x-down.x,center.y-down.y,center.z-right.z-down.z);
        glTexCoord2f(1.0f-uFlip,1);glVertex3f(center.x+right.x-down.x,center.y-down.y,center.z+right.z-down.z);
        glTexCoord2f(1.0f-uFlip,0);glVertex3f(center.x+right.x+down.x,center.y+down.y,center.z+right.z+down.z);
        glTexCoord2f(uFlip,0);glVertex3f(center.x-right.x+down.x,center.y+down.y,center.z-right.z+down.z);glEnd();
    }
    glEnable(GL_CULL_FACE);glDisable(GL_ALPHA_TEST);glDisable(GL_TEXTURE_2D);
}

void DesktopRenderer::drawFieldBackdrop(const GameState& state,int tileIndex) const{
    if(shadowGeometryPass_)return;
    const float z0=static_cast<float>(tileIndex)*ROOM_DEPTH;
    const unsigned int key=room_environment::roomKey(state.roomSeed,state.roomIndex)^static_cast<unsigned int>((tileIndex+5)*0x9e3779b9u);
    struct Dressing { float x,z,height,yaw; unsigned int list; float widthCorrection; unsigned char family; };
    // Asymmetric edge groups frame the playable clearing. They are visual
    // history rather than obstacles, so the central route remains honest.
    const float driftA=(room_environment::unit(key+1u)-0.5f)*2.4f;
    const float driftB=(room_environment::unit(key+2u)-0.5f)*2.8f;
    const Dressing group[]{
        {-14.15f,-15.0f+driftA,7.6f, 0.10f,pineTreeModelList_,0.78f,0},
        {-13.65f, -7.4f+driftB,5.4f,-0.18f,commonTreeModelList_,0.94f,1},
        { 14.20f,  4.8f-driftA,6.7f, 0.36f,twistedTreeModelList_,0.82f,2},
        { 13.80f, 13.6f-driftB,8.4f,-0.12f,pineTreeModelList_,0.76f,0},
        {-13.95f, 15.7f+driftA,4.1f, 0.58f,deadTreeModelList_,0.88f,2},
        {-8.60f,-20.2f+driftB,3.8f, 0.28f,pineTreeModelList_,0.72f,0},
        {-2.40f,-21.6f-driftA,3.1f,-0.36f,commonTreeModelList_,0.82f,1},
        { 4.80f,-20.7f+driftA,4.4f, 0.12f,pineTreeModelList_,0.70f,0},
        {10.40f,-21.9f-driftB,3.5f,-0.46f,twistedTreeModelList_,0.74f,2},
    };
    int treeIndex=0;
    for(const auto& tree:group){
        const unsigned int treeKey=key+static_cast<unsigned int>((tree.z+20.0f)*17.0f)+static_cast<unsigned int>(treeIndex++)*97u;
        const float familyVariation=0.92f+room_environment::unit(treeKey)*0.16f;
        const float height=tree.height*familyVariation;
        const room_environment::EnvironmentPropSpec proxy{room_environment::EnvironmentPrimitive::Tree,room_environment::EnvironmentRole::Detail,{tree.x,0,z0+tree.z},{height*tree.widthCorrection,height,height*tree.widthCorrection},tree.yaw,tree.family};
        const auto variant=tree_geometry::authoredVariant(proxy,treeKey);
        const Vec3 base{tree.x,0.006f,z0+tree.z};
        drawStaticModel(tree.list,base,{height*tree.widthCorrection*variant.widthScale,height,height*tree.widthCorrection*variant.depthScale},quaternionFromEulerXYZ(variant.pitch,tree.yaw+variant.yawJitter,variant.roll));
        if(state.localSettings.graphicsPreset>0){
            const float rootRadius=height*(tree.family==1?0.028f:0.021f);
            const int roots=tree.family==1?5:3;
            for(int root=0;root<roots;++root){
                const float angle=tree.yaw+variant.yawJitter+static_cast<float>(root)*PI*2.0f/static_cast<float>(roots)+room_environment::unit(treeKey+static_cast<unsigned int>(root)*19u)*0.24f;
                const float reach=rootRadius*(tree.family==1?5.0f:4.0f)*variant.rootSpread;
                const Vec3 end=base+Vec3{std::cos(angle)*reach,0.016f,std::sin(angle)*reach};
                drawTaperedSegment(base+Vec3{0,rootRadius*0.30f,0},end,rootRadius*0.42f,0.014f,{0.27f,0.20f,0.13f},6);
            }
        }
    }
}

void DesktopRenderer::drawCityStreet(const GameState& state,int tileIndex,room_environment::RoomForm form,bool finite) const{
    const float z0=static_cast<float>(tileIndex)*ROOM_DEPTH;
    const std::uint32_t key=room_environment::roomKey(state.roomSeed,state.roomIndex)^static_cast<std::uint32_t>((tileIndex+11)*0x9e3779b9u);
    const auto street=city_street::plan(form,key,state.localSettings.graphicsPreset);
    const float sidewalkCenter=street.roadHalfWidth+street.sidewalkWidth*0.5f;

    const auto streetOverlay=[&](Vec3 center,Vec3 size,float pitch,float yaw,float roll,float r,float g,float b){
        field_island::forEachGroundOverlay(center,size,z0,finite,[&](std::size_t,Vec3 p,Vec3 dims){
            drawBox(p,dims,pitch,yaw,roll,r,g,b);
        },frameGroundFootprint_);
    };
    const auto texturedOverlay=[&](Vec3 center,Vec3 size,float pitch,float yaw,float roll,VisualColor color,float scale,float phase){
        field_island::forEachGroundOverlay(center,size,z0,finite,[&](std::size_t,Vec3 p,Vec3 dims){
            drawTexturedBox(citySurfaceTexture_,p,dims,pitch,yaw,roll,color,scale,phase);
        },frameGroundFootprint_);
    };

    // The street section is one construction system: recessed asphalt, raised
    // pedestrian edges, a transverse intersection, gutters, and markings.
    texturedOverlay({0,0.010f,z0},{street.roadHalfWidth*2.0f,0.022f,ROOM_DEPTH},0,0,0,{0.68f,0.70f,0.71f},2.15f,std::fmod((tileIndex+7)*0.173f,1.0f));
    for(float side:{-1.0f,1.0f}){
        streetOverlay({side*sidewalkCenter,0.050f,z0},{street.sidewalkWidth,0.10f,ROOM_DEPTH-0.28f},0,0,0,0.40f,0.405f,0.39f);
        streetOverlay({side*(street.roadHalfWidth+0.055f),0.082f,z0},{0.11f,0.164f,ROOM_DEPTH-0.20f},0,0,0,0.54f,0.53f,0.49f);
        streetOverlay({side*(street.roadHalfWidth-0.12f),0.022f,z0},{0.16f,0.024f,ROOM_DEPTH-0.36f},0,0,0,0.075f,0.085f,0.09f);
    }
    texturedOverlay({0,0.025f,z0+street.intersectionCenter},{ROOM_WIDTH-0.7f,0.026f,street.intersectionWidth},0,0,0,{0.61f,0.63f,0.64f},2.15f,std::fmod((tileIndex+13)*0.127f,1.0f));
    for(int approach:{-1,1})for(int stripe=0;stripe<7;++stripe){
        const float x=-street.roadHalfWidth+0.58f+static_cast<float>(stripe)*(street.roadHalfWidth*2.0f-1.16f)/6.0f;
        const float z=z0+street.intersectionCenter+static_cast<float>(approach)*(street.intersectionWidth*0.5f+0.42f);
        streetOverlay({x,0.041f,z},{0.34f,0.014f,0.68f},0,0,0,0.72f,0.71f,0.64f);
    }
    for(int dash=0;dash<8;++dash){
        const float localZ=-17.5f+static_cast<float>(dash)*5.0f;
        if(std::abs(localZ-street.intersectionCenter)<street.intersectionWidth*0.62f)continue;
        const float wear=0.76f+0.12f*room_environment::unit(key+static_cast<std::uint32_t>(dash)*13u);
        streetOverlay({0,0.032f,z0+localZ},{0.075f,0.012f,1.75f},0,0,0,0.62f*wear,0.50f*wear,0.22f*wear);
    }
    // Drain covers repeat by civil-engineering rhythm rather than random
    // scatter. They sit in the gutter and visually explain water/wear.
    for(float side:{-1.0f,1.0f})for(int drain=0;drain<4;++drain){
        const float localZ=-14.5f+static_cast<float>(drain)*9.7f+(side>0?1.6f:0.0f);
        streetOverlay({side*(street.roadHalfWidth-0.16f),0.038f,z0+localZ},{0.28f,0.016f,0.62f},0,0,0,0.07f,0.085f,0.09f);
        for(int slot=0;slot<3;++slot)streetOverlay({side*(street.roadHalfWidth-0.16f),0.048f,z0+localZ-0.20f+slot*0.20f},{0.19f,0.006f,0.035f},0,0,0,0.20f,0.22f,0.22f);
    }

    // Optional inhabited-edge repetition scales with quality, while the street
    // section and skyline identity survive every preset.
    const float lampX=street.roadHalfWidth+street.sidewalkWidth-street.lampInset;
    for(float side:{-1.0f,1.0f})for(int lamp=0;lamp<street.lampPairs;++lamp){
        const float localZ=city_street::lampZ(street,lamp)+(side>0?1.1f:-1.1f);
        const float poleHeight=2.75f;
        drawBox({side*lampX,poleHeight*0.5f,z0+localZ},{0.075f,poleHeight,0.075f},0,0,0,0.13f,0.15f,0.16f);
        drawBox({side*(lampX-0.18f),poleHeight-0.04f,z0+localZ},{0.42f,0.065f,0.075f},0,0,0,0.13f,0.15f,0.16f);
        glDisable(GL_LIGHTING);drawBox({side*(lampX-0.37f),poleHeight-0.10f,z0+localZ},{0.16f,0.055f,0.11f},0,0,0,0.78f,0.71f,0.52f);glEnable(GL_LIGHTING);
    }
    for(int cluster=0;cluster<street.serviceClusters;++cluster){
        const float side=(cluster&1)?1.0f:-1.0f;
        const float localZ=-10.5f+cluster*19.0f+(room_environment::unit(key+81u+cluster)-0.5f)*2.0f;
        const float outer=street.roadHalfWidth+street.sidewalkWidth+0.46f;
        drawBox({side*outer,0.44f,z0+localZ},{0.62f,0.88f,0.44f},0,0,0,0.18f,0.21f,0.21f);
        drawBox({side*(outer-side*0.32f),0.50f,z0+localZ},{0.018f,0.52f,0.25f},0,0,0,0.075f,0.09f,0.095f);
        for(int vent=0;vent<3;++vent)drawBox({side*(outer-side*0.335f),0.61f-vent*0.13f,z0+localZ},{0.012f,0.025f,0.19f},0,0,0,0.36f,0.38f,0.36f);
        // A restrained service-status lamp makes the utility cluster readable
        // as street infrastructure rather than another anonymous grey box.
        glDisable(GL_LIGHTING);
        drawBox({side*(outer-side*0.342f),0.76f,z0+localZ},{0.014f,0.075f,0.12f},0,0,0,0.42f,0.68f,0.64f);
        glEnable(GL_LIGHTING);
    }

    for(int side:{-1,1})for(int index=0;index<street.skylineBands;++index){
        const auto block=city_street::skylineBlock(street,key,tileIndex,side,index);
        const VisualColor body=block.family==0?VisualColor{0.245f,0.26f,0.27f}:(block.family==1?VisualColor{0.31f,0.27f,0.235f}:VisualColor{0.20f,0.225f,0.245f});
        drawBox({block.x,block.height*0.5f,z0+block.z},{block.width,block.height,block.depth},0,0,0,body.r,body.g,body.b);
        drawBox({block.x,block.height+0.10f,z0+block.z},{block.width*1.04f,0.20f,block.depth*1.04f},0,0,0,body.r*0.78f,body.g*0.80f,body.b*0.82f);
        const float faceX=block.x-static_cast<float>(side)*block.width*0.505f;
        const int rows=state.localSettings.graphicsPreset<=0?2:3;
        const unsigned int facadeKey=key^static_cast<unsigned int>((side+2)*193+(index+1)*977);
        const auto atmosphereInputs=render_contract::effectiveAtmosphereInputs(lightingControl_,{state.time,state.roomIndex,state.vacuum.power*0.62f});
        const float nightPresence=0.34f+(1.0f-render_contract::celestialDaylight(atmosphereInputs.time))*0.66f;
        for(int row=0;row<rows;++row)for(int bay=0;bay<2;++bay){
            const float y=1.4f+row*(block.height-2.0f)/static_cast<float>(std::max(1,rows-1));
            const float z=z0+block.z+(bay?0.22f:-0.22f)*block.depth;
            const bool occupied=city_facade::windowOccupied(facadeKey,row,bay);
            if(occupied){
                const float warmth=city_facade::occupiedWindowWarmth(facadeKey,row,bay);
                glDisable(GL_LIGHTING);
                drawBox({faceX,y,z},{0.025f,0.34f,block.depth*0.26f},0,0,0,(0.58f+warmth*0.18f)*nightPresence,(0.34f+warmth*0.12f)*nightPresence,(0.13f+warmth*0.05f)*nightPresence);
                glEnable(GL_LIGHTING);
            }else drawBox({faceX,y,z},{0.025f,0.34f,block.depth*0.26f},0,0,0,0.025f,0.038f,0.045f);
        }
    }
}

void DesktopRenderer::drawFacetedRock(const room_environment::EnvironmentPropSpec& prop,int roomSeed,int roomIndex,int propIndex,float zOffset,const VisualColor& color,unsigned int texture,float textureWorldScale){
    const auto mesh=faceted_rock::makeVisualMesh(prop,roomSeed,roomIndex,propIndex,zOffset);
    if(texture){glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,texture);}
    const bool pbrActive=texture&&beginPbr(texture);
    gradedColor(color.r,color.g,color.b);glBegin(GL_TRIANGLES);
    for(int i=0;i<mesh.vertexCount;++i){
        const float x=mesh.positions[i*3],y=mesh.positions[i*3+1],z=mesh.positions[i*3+2];
        const float nx=mesh.normals[i*3],ny=mesh.normals[i*3+1],nz=mesh.normals[i*3+2];
        glNormal3f(nx,ny,nz);
        {const float ax=std::abs(nx),ay=std::abs(ny),az=std::abs(nz);if(ay>=ax&&ay>=az)glTexCoord2f(x/textureWorldScale,z/textureWorldScale);else if(ax>=az)glTexCoord2f(z/textureWorldScale,y/textureWorldScale);else glTexCoord2f(x/textureWorldScale,y/textureWorldScale);}
        glVertex3f(x,y,z);
    }
    glEnd();endPbr(pbrActive);if(texture)glDisable(GL_TEXTURE_2D);
}

void DesktopRenderer::drawTaperedSegment(const Vec3& start,const Vec3& end,float startRadius,float endRadius,const VisualColor& color,int sides){
    const Vec3 axis=end-start;const float axisLength=length(axis);if(axisLength<0.001f)return;
    const Vec3 up=axis*(1.0f/axisLength),reference=std::abs(up.y)>0.92f?Vec3{1,0,0}:Vec3{0,1,0};
    const Vec3 right=normalized(cross3(up,reference)),forward=normalized(cross3(right,up));
    gradedColor(color.r,color.g,color.b);glBegin(GL_TRIANGLES);
    for(int side=0;side<sides;++side){
        const float a0=2.0f*PI*static_cast<float>(side)/sides,a1=2.0f*PI*static_cast<float>(side+1)/sides;
        const Vec3 radial0=right*std::cos(a0)+forward*std::sin(a0),radial1=right*std::cos(a1)+forward*std::sin(a1);
        const Vec3 b0=start+radial0*startRadius,b1=start+radial1*startRadius,t0=end+radial0*endRadius,t1=end+radial1*endRadius;
        const Vec3 n0=normalized(radial0*axisLength-up*(endRadius-startRadius)),n1=normalized(radial1*axisLength-up*(endRadius-startRadius));
        glNormal3f(n0.x,n0.y,n0.z);glVertex3f(b0.x,b0.y,b0.z);glNormal3f(n1.x,n1.y,n1.z);glVertex3f(b1.x,b1.y,b1.z);glNormal3f(n1.x,n1.y,n1.z);glVertex3f(t1.x,t1.y,t1.z);
        glNormal3f(n0.x,n0.y,n0.z);glVertex3f(b0.x,b0.y,b0.z);glNormal3f(n1.x,n1.y,n1.z);glVertex3f(t1.x,t1.y,t1.z);glNormal3f(n0.x,n0.y,n0.z);glVertex3f(t0.x,t0.y,t0.z);
        glNormal3f(-up.x,-up.y,-up.z);glVertex3f(start.x,start.y,start.z);glVertex3f(b1.x,b1.y,b1.z);glVertex3f(b0.x,b0.y,b0.z);
        glNormal3f(up.x,up.y,up.z);glVertex3f(end.x,end.y,end.z);glVertex3f(t0.x,t0.y,t0.z);glVertex3f(t1.x,t1.y,t1.z);
    }
    glEnd();
}

void DesktopRenderer::drawSlopeWedge(const SlopeSupport& slope,float zOffset,const VisualColor& color){
    const auto mesh=makeSlopeWedgeMesh(slope,zOffset);gradedColor(color.r,color.g,color.b);glBegin(GL_TRIANGLES);
    for(int i=0;i<mesh.vertexCount;++i){glNormal3f(mesh.normals[i*3],mesh.normals[i*3+1],mesh.normals[i*3+2]);glVertex3f(mesh.positions[i*3],mesh.positions[i*3+1],mesh.positions[i*3+2]);}glEnd();
}

bool DesktopRenderer::ensureShadowMap(int size) const{
    if(!shadowSupportChecked_){
        shadowSupportChecked_=true;
        shadowGenFramebuffers=loadGlProc<GenFramebuffersProc>("glGenFramebuffers","glGenFramebuffersEXT");
        shadowBindFramebuffer=loadGlProc<BindFramebufferProc>("glBindFramebuffer","glBindFramebufferEXT");
        shadowFramebufferTexture2D=loadGlProc<FramebufferTexture2DProc>("glFramebufferTexture2D","glFramebufferTexture2DEXT");
        shadowCheckFramebufferStatus=loadGlProc<CheckFramebufferStatusProc>("glCheckFramebufferStatus","glCheckFramebufferStatusEXT");
        shadowDeleteFramebuffers=loadGlProc<DeleteFramebuffersProc>("glDeleteFramebuffers","glDeleteFramebuffersEXT");
        shadowActiveTexture=loadGlProc<ActiveTextureProc>("glActiveTexture","glActiveTextureARB");
        shadowMapSupported_=shadowGenFramebuffers&&shadowBindFramebuffer&&shadowFramebufferTexture2D&&shadowCheckFramebufferStatus&&shadowActiveTexture;
        std::printf("Directional shadow map: %s\n",shadowMapSupported_?"supported":"unsupported");
    }
    if(!shadowMapSupported_||size<=0)return false;
    if(shadowFramebuffer_&&shadowMapSize_==size)return true;
    if(shadowDepthTexture_){glDeleteTextures(1,&shadowDepthTexture_);shadowDepthTexture_=0;}
    if(shadowFramebuffer_&&shadowDeleteFramebuffers){shadowDeleteFramebuffers(1,&shadowFramebuffer_);shadowFramebuffer_=0;}
    glGenTextures(1,&shadowDepthTexture_);glBindTexture(GL_TEXTURE_2D,shadowDepthTexture_);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
    const GLfloat border[]{1,1,1,1};glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_R_TO_TEXTURE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);glTexParameteri(GL_TEXTURE_2D,GL_DEPTH_TEXTURE_MODE,GL_ALPHA);
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,size,size,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
    shadowGenFramebuffers(1,&shadowFramebuffer_);shadowBindFramebuffer(GL_FRAMEBUFFER,shadowFramebuffer_);
    shadowFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,shadowDepthTexture_,0);glDrawBuffer(GL_NONE);glReadBuffer(GL_NONE);
    shadowMapSupported_=shadowCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    shadowBindFramebuffer(GL_FRAMEBUFFER,0);glBindTexture(GL_TEXTURE_2D,0);shadowMapSize_=shadowMapSupported_?size:0;
    return shadowMapSupported_;
}

void DesktopRenderer::drawShadowGeometry(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,const scene_lighting_response::Response& response,render_contract::ShadowQuality quality,const Vec3* doorwayEye) const{
    shadowGeometryPass_=true;
    const int horizon=quality==render_contract::ShadowQuality::MappedPretty?2:1;
    DoorwayView doorwayView(doorwayEye?*doorwayEye:Vec3{},state.topology.currentTileIndex,doorwayEye!=nullptr);
    for(int offset=-horizon;offset<=horizon;++offset){
        doorwayView.select(offset);
        drawRoomTile(state,plan,state.topology.currentTileIndex+offset,response);
    }
    doorwayView.clear();
    if(!state.camera.firstPerson&&state.player.alive){drawStaticModel(phoneModelList_,framePhone_.position,framePhoneBodyScale_,framePhone_.orientation);}
    if(state.multiplayer.enabled)for(const auto& peer:state.multiplayer.peers)if(peer.active&&peer.playerId!=state.multiplayer.localPlayerId&&peer.player.alive){drawStaticModel(phoneModelList_,peer.phoneTransform.position,peer.phoneVisual.bodyScale,peer.phoneTransform.orientation);}
    const float tileOrigin=static_cast<float>(state.topology.currentTileIndex)*ROOM_DEPTH;const auto setting=plan.setting;
    for (int offset = -1; offset <= 1; ++offset) {
        doorwayView.select(offset);
        for (std::size_t slot = 0; slot < state.targets.size(); ++slot) {
            const auto& source = state.targets[slot];
            if (!source.alive || source.slurpable) continue;
            auto target = source;
            target.pos.z = tileOrigin + static_cast<float>(offset) * ROOM_DEPTH +
                (target.pos.z - std::floor((target.pos.z + ROOM_DEPTH * 0.5f) / ROOM_DEPTH) * ROOM_DEPTH);
            drawHumanModel(target, state.time, setting, slot, true);
        }
    }
    doorwayView.clear();
    shadowGeometryPass_=false;
}

void DesktopRenderer::drawLocalShadowReceivers(const GameState& state) const{
    const float tileOrigin=static_cast<float>(state.topology.currentTileIndex)*ROOM_DEPTH;
    // Local fixture light is already accounted for by fixed-function lighting
    // on walls and props. Restrict its shadow compositor to the walkable floor
    // so it adds cast silhouettes instead of double-darkening whole surfaces.
    field_island::forEachGroundOverlay({0,0.020f,tileOrigin},
        {ROOM_WIDTH-0.55f,0.002f,ROOM_DEPTH-0.55f},tileOrigin,usesFieldIsland(state),
        [&](std::size_t,Vec3 center,Vec3 size){drawBox(center,size,0,0,0,0,0,0);},frameGroundFootprint_);
}

bool DesktopRenderer::renderShadowDepth(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,const scene_lighting_response::Response& response,const Vec3& sunDirection,render_contract::ShadowQuality quality) const{
    const int size=shadowControl_.resolution>0?shadowControl_.resolution:render_contract::shadowMapResolution(quality);if(!ensureShadowMap(size))return false;
    const float coverage=render_contract::shadowCoverage(quality)*shadowControl_.coverageScale,texel=coverage*2.0f/static_cast<float>(size);
    Vec3 center=state.player.pos;center.x=std::round(center.x/texel)*texel;center.z=std::round(center.z/texel)*texel;center.y=2.8f;
    const Vec3 light=normalized(sunDirection),eye=center+light*52.0f;
    shadowBindFramebuffer(GL_FRAMEBUFFER,shadowFramebuffer_);glViewport(0,0,size,size);glClear(GL_DEPTH_BUFFER_BIT);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);glDisable(GL_LIGHTING);glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(shadowControl_.biasFactor,shadowControl_.biasUnits);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();glOrtho(-coverage,coverage,-coverage,coverage,1.0f,110.0f);glGetFloatv(GL_PROJECTION_MATRIX,shadowProjection_);
    glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();lookAt(eye,center,{0,1,0});glGetFloatv(GL_MODELVIEW_MATRIX,shadowView_);
    float lightProjection[16];multiplyMatrix(shadowProjection_,shadowView_,lightProjection);shadowProjectionHash_=lighting_evidence::fnv1a(lighting_evidence::Fnv1aOffset,lightProjection,sizeof(lightProjection));
    drawShadowGeometry(state,plan,response,quality);
    glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_POLYGON_OFFSET_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);shadowBindFramebuffer(GL_FRAMEBUFFER,0);glViewport(0,0,width_,height_);return true;
}

bool DesktopRenderer::renderLocalShadowDepth(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,const scene_lighting_response::Response& response,const room_lighting::LocalShadowSource& source,render_contract::ShadowQuality quality) const{
    const int size=shadowControl_.resolution>0?shadowControl_.resolution:render_contract::shadowMapResolution(quality);if(!source.enabled||!ensureShadowMap(size))return false;
    const float coverage=source.coverage*shadowControl_.coverageScale;
    const Vec3 target{source.worldPosition.x,0.0f,source.worldPosition.z};
    shadowBindFramebuffer(GL_FRAMEBUFFER,shadowFramebuffer_);glViewport(0,0,size,size);glClear(GL_DEPTH_BUFFER_BIT);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);glDisable(GL_LIGHTING);glEnable(GL_POLYGON_OFFSET_FILL);glPolygonOffset(shadowControl_.biasFactor*0.5f,shadowControl_.biasUnits*0.5f);
    const float nearPlane=0.75f,halfNear=nearPlane*coverage/std::max(0.5f,source.worldPosition.y);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();glFrustum(-halfNear,halfNear,-halfNear,halfNear,nearPlane,source.worldPosition.y+1.0f);glGetFloatv(GL_PROJECTION_MATRIX,shadowProjection_);
    glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();lookAt(source.worldPosition,target,{0,0,-1});glGetFloatv(GL_MODELVIEW_MATRIX,shadowView_);
    float lightProjection[16];multiplyMatrix(shadowProjection_,shadowView_,lightProjection);shadowProjectionHash_=lighting_evidence::fnv1a(lighting_evidence::Fnv1aOffset,lightProjection,sizeof(lightProjection));
    drawShadowGeometry(state,plan,response,quality);
    glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_POLYGON_OFFSET_FILL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);shadowBindFramebuffer(GL_FRAMEBUFFER,0);glViewport(0,0,width_,height_);return true;
}

void DesktopRenderer::drawShadowDepthMap() const{
    if(!shadowDepthTexture_||!shadowMapSupported_)return;
    const float inset=18.0f,w=std::min(360.0f,static_cast<float>(width_)*0.34f),h=w*0.5625f,x=static_cast<float>(width_)-w-inset,y=inset;
    glDisable(GL_LIGHTING);glDisable(GL_FOG);glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);glDepthMask(GL_FALSE);
    shadowActiveTexture(GL_TEXTURE0);glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,shadowDepthTexture_);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_NONE);glTexParameteri(GL_TEXTURE_2D,GL_DEPTH_TEXTURE_MODE,GL_LUMINANCE);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();glOrtho(0,width_,height_,0,-1,1);glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
    glColor4f(1,1,1,1);glBegin(GL_QUADS);glTexCoord2f(0,1);glVertex2f(x,y);glTexCoord2f(1,1);glVertex2f(x+w,y);glTexCoord2f(1,0);glVertex2f(x+w,y+h);glTexCoord2f(0,0);glVertex2f(x,y+h);glEnd();
    glDisable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,0);glMatrixMode(GL_MODELVIEW);glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
    glBindTexture(GL_TEXTURE_2D,shadowDepthTexture_);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_R_TO_TEXTURE);glTexParameteri(GL_TEXTURE_2D,GL_DEPTH_TEXTURE_MODE,GL_ALPHA);glBindTexture(GL_TEXTURE_2D,0);
    glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);glEnable(GL_FOG);glEnable(GL_LIGHTING);
}

void DesktopRenderer::applyMappedShadow(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,const scene_lighting_response::Response& response,render_contract::ShadowQuality quality,float strength,const Vec3* doorwayEye) const{
    if(!shadowMapSupported_||!shadowDepthTexture_||strength<=0.001f)return;
    float cameraView[16],inverseCamera[16],lightVp[16],worldToShadow[16];glGetFloatv(GL_MODELVIEW_MATRIX,cameraView);invertRigidMatrix(cameraView,inverseCamera);multiplyMatrix(shadowProjection_,shadowView_,lightVp);multiplyMatrix(lightVp,inverseCamera,worldToShadow);
    const float bias[16]={0.5f,0,0,0, 0,0.5f,0,0, 0,0,0.5f,0, 0.5f,0.5f,0.5f,1};float textureMatrix[16];multiplyMatrix(bias,worldToShadow,textureMatrix);
    glStencilMask(0xff);glClearStencil(0);glClear(GL_STENCIL_BUFFER_BIT);glEnable(GL_STENCIL_TEST);glStencilFunc(GL_ALWAYS,1,0xff);glStencilOp(GL_KEEP,GL_KEEP,GL_REPLACE);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);glDepthMask(GL_FALSE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glEnable(GL_ALPHA_TEST);glAlphaFunc(GL_LESS,0.5f);glDisable(GL_BLEND);glDisable(GL_LIGHTING);
    shadowActiveTexture(GL_TEXTURE1);glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,shadowDepthTexture_);glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_COMBINE);glTexEnvi(GL_TEXTURE_ENV,GL_COMBINE_ALPHA,GL_REPLACE);glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE0_ALPHA,GL_TEXTURE);glTexEnvi(GL_TEXTURE_ENV,GL_OPERAND0_ALPHA,GL_SRC_ALPHA);
    glMatrixMode(GL_TEXTURE);glPushMatrix();glLoadMatrixf(textureMatrix);glMatrixMode(GL_MODELVIEW);
    glPushMatrix();glLoadIdentity();const GLfloat sPlane[]{1,0,0,0},tPlane[]{0,1,0,0},rPlane[]{0,0,1,0},qPlane[]{0,0,0,1};glTexGenfv(GL_S,GL_EYE_PLANE,sPlane);glTexGenfv(GL_T,GL_EYE_PLANE,tPlane);glTexGenfv(GL_R,GL_EYE_PLANE,rPlane);glTexGenfv(GL_Q,GL_EYE_PLANE,qPlane);glPopMatrix();glEnable(GL_TEXTURE_GEN_S);glEnable(GL_TEXTURE_GEN_T);glEnable(GL_TEXTURE_GEN_R);glEnable(GL_TEXTURE_GEN_Q);shadowActiveTexture(GL_TEXTURE0);
    if(shadowObservation_.localFixture){
        drawLocalShadowReceivers(state);
    }else{
        shadowReceiverPass_=true;
        drawShadowGeometry(state,plan,response,quality,doorwayEye);
        shadowReceiverPass_=false;
    }
    shadowActiveTexture(GL_TEXTURE1);glDisable(GL_TEXTURE_GEN_S);glDisable(GL_TEXTURE_GEN_T);glDisable(GL_TEXTURE_GEN_R);glDisable(GL_TEXTURE_GEN_Q);glMatrixMode(GL_TEXTURE);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_TEXTURE_2D);shadowActiveTexture(GL_TEXTURE0);
    glDisable(GL_ALPHA_TEST);glDepthFunc(GL_LEQUAL);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glStencilMask(0);glStencilFunc(GL_EQUAL,1,0xff);glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);glDisable(GL_DEPTH_TEST);glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();glOrtho(0,width_,height_,0,-1,1);glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();glColor4f(0.015f,0.020f,0.028f,strength);glBegin(GL_QUADS);glVertex2f(0,0);glVertex2f(static_cast<float>(width_),0);glVertex2f(static_cast<float>(width_),static_cast<float>(height_));glVertex2f(0,static_cast<float>(height_));glEnd();glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);
    glDisable(GL_BLEND);glDisable(GL_STENCIL_TEST);glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);
}

void DesktopRenderer::updateCoastalWater(const GameState& state, const room_environment::RoomEnvironmentPlan& plan) const{
    if(plan.setting!=room_environment::RoomSetting::Coastal){coastalWaterTime_=state.time;return;}
    const bool changed=coastalWaterRoom_!=state.roomIndex||coastalWaterSeed_!=state.roomSeed||coastalWaterTime_<0.0f||state.time<coastalWaterTime_;
    if(changed){coastalWaterSimulation_.reset();coastalWaterRoom_=state.roomIndex;coastalWaterSeed_=state.roomSeed;coastalWaterTime_=state.time;coastalWaterPreviousPlayer_=state.player.pos;return;}
    const float elapsed=std::min(0.10f,std::max(0.0f,state.time-coastalWaterTime_));
    if(elapsed<=0.000001f)return;
    const int steps=std::max(1,std::min(8,static_cast<int>(std::ceil(elapsed/(1.0f/120.0f)))));
    for(int step=0;step<steps;++step)coastalWaterSimulation_.step(elapsed/static_cast<float>(steps));
    const float tileOrigin=static_cast<float>(state.topology.currentTileIndex)*ROOM_DEPTH;
    const float localZ=state.player.pos.z-tileOrigin;
    if(coastal_water::contains(state.player.pos.x,localZ)){
        const float speed=std::sqrt(state.player.vel.x*state.player.vel.x+state.player.vel.z*state.player.vel.z);
        const float movement=std::sqrt((state.player.pos.x-coastalWaterPreviousPlayer_.x)*(state.player.pos.x-coastalWaterPreviousPlayer_.x)+(state.player.pos.z-coastalWaterPreviousPlayer_.z)*(state.player.pos.z-coastalWaterPreviousPlayer_.z));
        const float strength=-(0.10f+std::min(1.0f,speed/10.0f)*0.24f)*std::min(1.0f,elapsed*60.0f);
        coastalWaterSimulation_.disturb(state.player.pos.x,localZ,strength,0.48f+std::min(0.55f,movement*2.5f));
        if(speed>1.0f){const float inv=1.0f/std::max(0.001f,speed);coastalWaterSimulation_.disturb(state.player.pos.x-state.player.vel.x*inv*0.44f,localZ-state.player.vel.z*inv*0.44f,-strength*0.52f,0.52f);}
    }
    coastalWaterPreviousPlayer_=state.player.pos;
    coastalWaterTime_=state.time;
}

void DesktopRenderer::drawRoomTile(const GameState& state, const room_environment::RoomEnvironmentPlan& plan,int tileIndex,const scene_lighting_response::Response& lightingResponse) const {
    const auto lightRig=room_lighting::roomLightRig(plan.setting,plan.form);
    const float z0 = static_cast<float>(tileIndex) * ROOM_DEPTH;
    constexpr float doorWidth = world::DoorwayHalfWidth * 2.0f;

    constexpr float doorHeight = world::DoorwayLintelY;

    const float sideW = (ROOM_WIDTH - doorWidth) * 0.5f;
    const float sideX = doorWidth * 0.5f + sideW * 0.5f;
    const float topH = ROOM_WALL_HEIGHT - doorHeight;
    const float topY = doorHeight + topH * 0.5f;
    const float wallR = VisualIdentity::RoomWall.r, wallG = VisualIdentity::RoomWall.g, wallB = VisualIdentity::RoomWall.b;
    const bool field=plan.setting==room_environment::RoomSetting::Field,city=plan.setting==room_environment::RoomSetting::City,sterile=plan.setting==room_environment::RoomSetting::Sterile,coastal=plan.setting==room_environment::RoomSetting::Coastal;
    const bool openNatural=(field&&plan.form==room_environment::RoomForm::Open)||coastal;
    const std::uint32_t realityKey=room_environment::roomKey(state.roomSeed,state.roomIndex);
    const bool mutationEligible=state.roomIndex>=8&&!state.roomInspector;
    const auto& permanent=state.progression.permanent;
    const bool wireframeUnlocked=material_unlocks::unlocked(material_unlocks::Memory::Wireframe,permanent.lifetimeRoomsCleared,permanent.bestRoomCleared);
    const bool gummyUnlocked=material_unlocks::unlocked(material_unlocks::Memory::Gummy,permanent.lifetimeRoomsCleared,permanent.bestRoomCleared);
    const bool festiveUnlocked=material_unlocks::unlocked(material_unlocks::Memory::Festive,permanent.lifetimeRoomsCleared,permanent.bestRoomCleared);
    const bool wireframeMutation=mutationEligible&&wireframeUnlocked&&room_environment::mix(realityKey+0x71u)%43u==0u;
    const bool gummyMutation=mutationEligible&&gummyUnlocked&&!wireframeMutation&&room_environment::mix(realityKey+0x93u)%47u==0u;
    const bool festiveMutation=mutationEligible&&festiveUnlocked&&!wireframeMutation&&!gummyMutation&&room_environment::mix(realityKey+0xb5u)%53u==0u;
    const auto drawStructuralBox=[&](const Vec3& center,const Vec3& size,float pitch,float yaw,float roll,float r,float g,float b){
        if(sterile){const ScopedMaterial material(semanticMaterial(SemanticSurface::SterilePanel,{r,g,b}));drawTexturedBox(sterileTileTexture_,center,size,pitch,yaw,roll,{r*0.82f,g*0.86f,b*0.88f},1.34f,std::fmod(std::abs(center.x*0.071f+center.z*0.037f),1.0f));}
        else drawBox(center,size,pitch,yaw,roll,r,g,b);
    };
    const bool island = usesFieldIsland(state);
    if (island) {
        for (const auto& surface : frameGroundFootprint_.surfaces()) {
            const float minZ = z0 + surface.minZ;
            const float maxZ = z0 + surface.maxZ;
            if (maxZ <= minZ) continue;
            const float coreDepth = surface.halfWidth == frameGroundFootprint_.halfWidth ? 1.28f : 0.92f;
            glPushMatrix();
            glTranslatef(0, world::GroundSurfaceY - coreDepth * 0.5f, (minZ + maxZ) * 0.5f);
            glScalef(surface.halfWidth * 2.0f, coreDepth, maxZ - minZ);
            gradedColor(0.12f, 0.10f, 0.075f);
            cube(false);
            glPopMatrix();
            if (field) drawFieldGrass(surface.halfWidth, minZ, maxZ, world::GroundSurfaceY, true);
        }
    } else drawBox({0,-0.04f,z0},{openNatural?ROOM_WIDTH*2.8f:ROOM_WIDTH,0.08f,ROOM_DEPTH},0,0,0,field?VisualIdentity::FieldGround.r:(sterile?0.58f:(coastal?0.24f:VisualIdentity::RoomFloor.r)),field?VisualIdentity::FieldGround.g:(sterile?0.61f:(coastal?0.43f:VisualIdentity::RoomFloor.g)),field?VisualIdentity::FieldGround.b:(sterile?0.63f:(coastal?0.50f:VisualIdentity::RoomFloor.b)));
    if(!island&&field&&plan.form==room_environment::RoomForm::Open){
        if(festiveMutation||gummyMutation)drawTexturedBox(sandTexture_,{0,0.005f,z0},{ROOM_WIDTH-0.55f,0.018f,ROOM_DEPTH-0.55f},0,0,0,festiveMutation?VisualColor{0.86f,0.94f,0.98f}:VisualColor{1.0f,0.46f,0.86f},2.8f,std::fmod(state.roomIndex*0.173f,1.0f));
        else drawFieldGrass(ROOM_WIDTH * 0.5f, z0 - ROOM_DEPTH * 0.5f, z0 + ROOM_DEPTH * 0.5f, 0.003f);
    }
    if(city){drawCityGround(tileIndex,island);drawCityStreet(state,tileIndex,plan.form,island);}
    if (coastal) field_island::forEachGroundOverlay({0,0.005f,z0},{23.5f,0.018f,35.5f},z0,island,
        [&](std::size_t,Vec3 center,Vec3 size){drawTexturedBox(sandTexture_,center,size,0,0,0,festiveMutation?VisualColor{0.80f,0.88f,0.92f}:VisualColor{0.91f,0.84f,0.68f},2.8f,std::fmod(state.roomIndex*0.173f,1.0f));},frameGroundFootprint_);
    if (sterile) field_island::forEachGroundOverlay({0,0.006f,z0},{ROOM_WIDTH-0.55f,0.016f,ROOM_DEPTH-0.55f},z0,island,
        [&](std::size_t,Vec3 center,Vec3 size){drawTexturedBox(sterileTileTexture_,center,size,0,0,0,{0.76f,0.79f,0.78f},1.34f,std::fmod(state.roomIndex*0.113f,1.0f));},frameGroundFootprint_);

    if(island && !shadowGeometryPass_){
        glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT |
                     GL_TEXTURE_BIT | GL_COLOR_BUFFER_BIT);
        glDisable(GL_LIGHTING);
        glDisable(GL_CULL_FACE);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D,magmaTexture);
        glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);

        for(int i=0;i<lava::count(state.roomIndex);++i){
            const auto p=lava::patch(state.roomSeed,state.roomIndex,i);
            const float r=lava::radius(p);
            constexpr int segments=8;

            const auto ring=[&](float expansion,float y){
                for(int corner=0;corner<4;++corner){
                    const float cx=p.x+(corner==0||corner==3?1:-1)
                        *(p.width*.5f-r);
                    const float cz=p.z+(corner<2?1:-1)
                        *(p.depth*.5f-r);
                    for(int j=0;j<=segments;++j){
                        const float a=(corner+float(j)/segments)*PI*.5f;
                        const float x=cx+std::cos(a)*(r+expansion);
                        const float z=cz+std::sin(a)*(r+expansion);
                        glTexCoord2f(x*.55f,z*.55f);
                        glVertex3f(x,y,z+z0);
                    }
                }
            };

            glColor3f(.32f,.22f,.18f);
            glBegin(GL_TRIANGLE_FAN);
            glTexCoord2f(p.x*.55f,p.z*.55f);
            glVertex3f(p.x,.024f,p.z+z0);
            ring(.14f,.024f);
            glTexCoord2f((p.x+p.width*.5f+.14f)*.55f,
                         (p.z+p.depth*.5f-r)*.55f);
            glVertex3f(p.x+p.width*.5f+.14f,.024f,
                       p.z+p.depth*.5f-r+z0);
            glEnd();

            const float glow=.92f+.08f*std::sin(state.time*1.4f+i);
            glColor3f(glow,glow,glow);
            glBegin(GL_TRIANGLE_FAN);
            glTexCoord2f(p.x*.55f,p.z*.55f);
            glVertex3f(p.x,.027f,p.z+z0);
            ring(0.0f,.027f);
            glTexCoord2f((p.x+p.width*.5f+0.0f)*.55f,
                         (p.z+p.depth*.5f-r)*.55f);
            glVertex3f(p.x+p.width*.5f+0.0f,.027f,
                       p.z+p.depth*.5f-r+z0);
            glEnd();
        }
        glPopAttrib();
    }


    // Experimental retained static fixture visibility.
    if(sterile && !shadowGeometryPass_ &&
       !std::getenv("DB_DISABLE_BAKED_LIGHTMAP")){
        constexpr int N=128;
        static GLuint lightmap=0;
        static std::vector<unsigned char> previousGeometry;
        std::vector<unsigned char> geometry;
        const auto append=[&](const auto& value){
            const auto* bytes=reinterpret_cast<const unsigned char*>(&value);
            geometry.insert(geometry.end(),bytes,bytes+sizeof(value));
        };
        append(state.roomSeed);
        append(state.roomIndex);
        append(plan.form);
        append(lightingControl_.localLightMask);
        for(int i=0;i<lightRig.localLightCount;++i)
            append(lightingControl_.localLightIntensity[i]);
        append(state.roomColliderCount);
        for(int i=0;i<state.roomColliderCount;++i){
            const auto& c=state.roomColliders[i];
            append(c.minX);append(c.maxX);
            append(c.minZ);append(c.maxZ);
            append(c.bottomY);append(c.topY);
        }

        glPushAttrib(GL_ENABLE_BIT|GL_COLOR_BUFFER_BIT|
                     GL_DEPTH_BUFFER_BIT|GL_TEXTURE_BIT|
                     GL_CURRENT_BIT|GL_FOG_BIT);

        if(!lightmap || geometry!=previousGeometry){
            const auto started=std::chrono::steady_clock::now();
            previousGeometry=geometry;
            std::vector<unsigned char> pixels(N*N*3);

            const auto blocked=[&](Vec3 a,Vec3 b){
                const Vec3 d=b-a;
                for(int i=0;i<state.roomColliderCount;++i){
                    const auto& c=state.roomColliders[i];
                    float lo=0.001f,hi=0.999f;
                    const auto slab=[&](float p,float v,float mn,float mx){
                        if(std::abs(v)<0.000001f)
                            return p>=mn&&p<=mx;
                        float t0=(mn-p)/v,t1=(mx-p)/v;
                        if(t0>t1)std::swap(t0,t1);
                        lo=std::max(lo,t0);
                        hi=std::min(hi,t1);
                        return lo<=hi;
                    };
                    if(slab(a.x,d.x,c.minX,c.maxX)&&
                       slab(a.y,d.y,c.bottomY,c.topY)&&
                       slab(a.z,d.z,c.minZ,c.maxZ))
                        return true;
                }
                return false;
            };

            for(int z=0;z<N;++z)for(int x=0;x<N;++x){
                const Vec3 p{
                    ((x+0.5f)/N-0.5f)*ROOM_WIDTH,
                    0.035f,
                    ((z+0.5f)/N-0.5f)*ROOM_DEPTH
                };

                float visible=0,total=0;
                for(int i=0;i<lightRig.localLightCount;++i){
                    if(!(lightingControl_.localLightMask&(1u<<i)))
                        continue;
                    const auto& f=lightRig.localLights[i];
                    const float intensity=f.intensity*
                        lightingControl_.localLightIntensity[i];

                    // Sample the physical width of each fixture.
                    for(int sample=0;sample<7;++sample){
                        Vec3 q=f.localPosition;
                        q.x+=f.fixtureSize.x*
                            (sample/6.0f-0.5f);
                        const Vec3 d=q-p;
                        const float r=std::sqrt(lengthSq(d));
                        const float weight=intensity*
                            std::max(0.0f,d.y/std::max(r,0.001f))/
                            (0.48f+0.035f*r+
                             1.25f*r*r/(f.radius*f.radius));
                        total+=weight;
                        if(!blocked(p,q))visible+=weight;
                    }
                }

                const float visibility=total>0.00001f?
                    visible/total:1.0f;
                const float shade=0.48f+0.52f*visibility;
                const int k=(z*N+x)*3;
                pixels[k]=static_cast<unsigned char>(255*shade);
                pixels[k+1]=static_cast<unsigned char>(
                    255*(0.06f+0.94f*shade));
                pixels[k+2]=static_cast<unsigned char>(
                    255*(0.09f+0.91f*shade));
            }

            if(!lightmap)glGenTextures(1,&lightmap);
            glBindTexture(GL_TEXTURE_2D,lightmap);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,N,N,0,
                         GL_RGB,GL_UNSIGNED_BYTE,pixels.data());

            const double ms=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-started).count();
            std::printf("LIGHTMAP room=%d size=%dx%d bytes=%zu bake_ms=%.3f\n",
                state.roomIndex,N,N,pixels.size(),ms);
        }

        glDisable(GL_LIGHTING);
        glDisable(GL_FOG);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D,lightmap);
        glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_DST_COLOR,GL_ZERO);
        glDepthMask(GL_FALSE);
        glColor4f(1,1,1,1);

        const float w=ROOM_WIDTH*0.5f;
        const float d=ROOM_DEPTH*0.5f;
        const auto surfaceQuad=[&](float hw,float nearZ,float farZ){
            if(farZ<=nearZ)return;
            const auto vertex=[&](float x,float z){
                glTexCoord2f((x+w)/(2*w),(z+d)/(2*d));
                glVertex3f(x,0.017f,z0+z);
            };
            glBegin(GL_QUADS);
            vertex(-hw,nearZ);
            vertex( hw,nearZ);
            vertex( hw,farZ);
            vertex(-hw,farZ);
            glEnd();
        };
        if(island){
            for(const auto& surface:frameGroundFootprint_.surfaces())
                surfaceQuad(surface.halfWidth,surface.minZ,surface.maxZ);
        }else surfaceQuad(w,-d,d);
        glPopAttrib();
    }
    if(sterile){
        drawStructuralBox({0,ROOM_WALL_HEIGHT+0.08f,z0},{ROOM_WIDTH,0.16f,ROOM_DEPTH},0,0,0,wallR,wallG,wallB);
        glDisable(GL_LIGHTING);
        if(!shadowGeometryPass_)for(int i=0;i<lightRig.localLightCount;++i){const auto& fixture=lightRig.localLights[i];if(fixture.visibleFixture){const bool enabled=(lightingControl_.localLightMask&(1u<<i))!=0&&lightingControl_.localLightIntensity[static_cast<std::size_t>(i)]>0.001f;const float scale=enabled?lightingControl_.localLightIntensity[static_cast<std::size_t>(i)]:0.055f;drawBox(fixture.localPosition+Vec3{0,0,z0},fixture.fixtureSize,0,0,0,fixture.color.r*fixture.intensity*scale,fixture.color.g*fixture.intensity*scale,fixture.color.b*fixture.intensity*scale);}}
        glEnable(GL_LIGHTING);
    }
    if(openNatural){
        for(float seam:{-ROOM_DEPTH*0.5f,ROOM_DEPTH*0.5f}){
            const VisualColor frame=field?VisualColor{0.20f,0.27f,0.22f}:VisualColor{0.33f,0.36f,0.34f};
            drawBox({-NaturalDoorPostHalfWidth,NaturalDoorHeaderY*.5f+(island ? world::GroundSurfaceY : 0.0f),z0+seam},{0.24f,NaturalDoorHeaderY,0.28f},0,0,0,frame.r,frame.g,frame.b);
            drawBox({ NaturalDoorPostHalfWidth,NaturalDoorHeaderY*.5f+(island ? world::GroundSurfaceY : 0.0f),z0+seam},{0.24f,NaturalDoorHeaderY,0.28f},0,0,0,frame.r,frame.g,frame.b);
            drawBox({0,NaturalDoorHeaderY+(island ? world::GroundSurfaceY : 0.0f),z0+seam},{(NaturalDoorPostHalfWidth+.12f)*2.0f,0.24f,0.28f},0,0,0,frame.r,frame.g,frame.b);
        }
        if(field && !island)drawFieldBackdrop(state,tileIndex);
    }else if(city){
        // City is a continuous exterior world. Buildings and the street section
        // define its edges; reusing the Sterile room shell created the former
        // giant terminal wall and destroyed urban depth.
    }else{
        for (float seam : {-ROOM_DEPTH*0.5f, ROOM_DEPTH*0.5f}) {
            drawStructuralBox({-sideX,ROOM_WALL_HEIGHT*0.5f,z0+seam},{sideW,ROOM_WALL_HEIGHT,0.5f},0,0,0,wallR,wallG,wallB);
            drawStructuralBox({ sideX,ROOM_WALL_HEIGHT*0.5f,z0+seam},{sideW,ROOM_WALL_HEIGHT,0.5f},0,0,0,wallR,wallG,wallB);
            drawStructuralBox({0,topY,z0+seam},{doorWidth,topH,0.5f},0,0,0,wallR,wallG,wallB);
        }
        drawStructuralBox({-ROOM_WIDTH*0.5f,ROOM_WALL_HEIGHT*0.5f,z0},{0.5f,ROOM_WALL_HEIGHT,ROOM_DEPTH},0,0,0,wallR,wallG,wallB);
        drawStructuralBox({ ROOM_WIDTH*0.5f,ROOM_WALL_HEIGHT*0.5f,z0},{0.5f,ROOM_WALL_HEIGHT,ROOM_DEPTH},0,0,0,wallR,wallG,wallB);
    }
    // Render-only mid-scale composition. These pieces break up room-sized slabs
    // without changing collision, traversal, or the authored capacity plan.
    if(field && !island){
        const float boundaryX=ROOM_WIDTH*0.5f-0.42f;
        for(int side=-1;side<=1;side+=2)for(int marker=0;marker<5;++marker){
            const float localZ=-ROOM_DEPTH*0.38f+static_cast<float>(marker)*ROOM_DEPTH*0.19f;
            const float height=0.48f+0.16f*std::sin(static_cast<float>(tileIndex*7+marker*3+side));
            drawBox({side*boundaryX,height*0.5f,z0+localZ},{0.09f,height,0.09f},0,0,side*0.025f,0.20f,0.31f,0.19f);
        }
    }else if(sterile){
        for(int side=-1;side<=1;side+=2){
            for(int bay=0;bay<5;++bay){
                const float localZ=-ROOM_DEPTH*0.40f+bay*ROOM_DEPTH*0.20f;
                drawStructuralBox({side*(ROOM_WIDTH*0.5f-0.24f),ROOM_WALL_HEIGHT*0.47f,z0+localZ},{0.035f,ROOM_WALL_HEIGHT*0.62f,ROOM_DEPTH*0.0028f},0,0,0,0.32f,0.39f,0.42f);
            }
            glDisable(GL_LIGHTING);drawBox({side*(ROOM_WIDTH*0.5f-0.215f),0.42f,z0},{0.028f,0.055f,ROOM_DEPTH-1.0f},0,0,0,0.30f,0.72f,0.78f);glEnable(GL_LIGHTING);
        }
    }else if(coastal&&!shadowGeometryPass_){
        const int strips=state.localSettings.graphicsPreset<=0?12:(state.localSettings.graphicsPreset==1?18:24);
        const int steps=state.localSettings.graphicsPreset<=0?24:(state.localSettings.graphicsPreset==1?36:48);
        const float x0=coastal_water::ShoreX,x1=coastal_water::FarX,zMin=z0+coastal_water::MinZ,zMax=z0+coastal_water::MaxZ;
        // The existing Ground054 sand becomes darker and finer where it is
        // saturated. Reusing one source material keeps the shore coherent.
        field_island::forEachGroundOverlay({x0-0.34f,0.026f,z0},{0.86f,0.018f,ROOM_DEPTH*0.98f},z0,island,
            [&](std::size_t,Vec3 center,Vec3 size){
                drawTexturedBox(sandTexture_,center,size,0,0,0,{0.64f,0.60f,0.49f},1.65f,std::fmod((state.roomIndex+tileIndex)*0.217f,1.0f));
            },frameGroundFootprint_);
        const float playerLocalZ=state.player.pos.z-z0;
        const float playerSpeed=std::sqrt(state.player.vel.x*state.player.vel.x+state.player.vel.z*state.player.vel.z);
        const bool playerInThisWater=tileIndex==state.topology.currentTileIndex&&coastal_water::contains(state.player.pos.x,playerLocalZ);
        const auto waterHeight=[&](float x,float localZ){return coastal_water::surfaceHeight(x,localZ,state.time)+(island?world::GroundSurfaceY:0.0f)+(tileIndex==state.topology.currentTileIndex?coastalWaterSimulation_.sample(x,localZ):0.0f);};
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);glBegin(GL_TRIANGLES);
        const auto waterVertex=[&](float x,float z){const float localZ=z-z0;constexpr float epsilon=0.055f;const float y=waterHeight(x,localZ);const Vec3 normal=normalized(Vec3{waterHeight(x-epsilon,localZ)-waterHeight(x+epsilon,localZ),epsilon*2.0f,waterHeight(x,localZ-epsilon)-waterHeight(x,localZ+epsilon)});glNormal3f(normal.x,normal.y,normal.z);const float shore=coastal_water::shoreAmount(x);const float crest=clampf((y-(island?world::GroundSurfaceY:0.0f)-0.025f)*4.8f,0.0f,0.22f);glColor4f(0.035f+shore*0.025f+crest,0.30f+shore*0.17f+crest,0.43f+shore*0.23f+crest,0.74f+shore*0.12f);glVertex3f(x,y,z);};
        for(int ix=0;ix<strips;++ix)for(int iz=0;iz<steps;++iz){const float xa=x0+(x1-x0)*ix/strips,xb=x0+(x1-x0)*(ix+1)/strips,za=zMin+(zMax-zMin)*iz/steps,zb=zMin+(zMax-zMin)*(iz+1)/steps;waterVertex(xa,za);waterVertex(xb,za);waterVertex(xb,zb);waterVertex(xa,za);waterVertex(xb,zb);waterVertex(xa,zb);}glEnd();
        glDisable(GL_LIGHTING);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glBegin(GL_LINES);for(int foam=0;foam<4;++foam){const float x=x0+0.12f+foam*0.36f+std::sin(state.time*0.64f+foam*1.7f+tileIndex)*0.10f;glColor4f(0.72f,0.92f,0.96f,0.34f-foam*0.045f);for(int iz=0;iz<steps;++iz){const float za=zMin+(zMax-zMin)*iz/steps,zb=zMin+(zMax-zMin)*(iz+1)/steps;const float waveXa=x+std::sin(za*0.55f+state.time)*0.035f,waveXb=x+std::sin(zb*0.55f+state.time)*0.035f;glVertex3f(waveXa,waterHeight(waveXa,za-z0)+0.012f,za);glVertex3f(waveXb,waterHeight(waveXb,zb-z0)+0.012f,zb);}}glEnd();
        if(playerInThisWater){
            const float speedAmount=clampf(playerSpeed/8.0f,0.0f,1.0f);glLineWidth(1.0f+speedAmount*1.5f);glBegin(GL_LINES);
            for(int ring=0;ring<3;++ring){const float age=std::fmod(state.time*1.35f+ring/3.0f,1.0f),radius=0.18f+age*(0.58f+speedAmount*0.52f);glColor4f(0.62f,0.92f,1.0f,(1.0f-age)*(0.09f+speedAmount*0.25f));for(int segment=0;segment<24;++segment){if((segment+ring*5)%8==0)continue;const float a=2.0f*PI*segment/24.0f,b=2.0f*PI*(segment+1)/24.0f;const float rippleA=radius*(1.0f+0.045f*std::sin(a*3.0f+state.time*2.1f+ring)),rippleB=radius*(1.0f+0.045f*std::sin(b*3.0f+state.time*2.1f+ring));const float ax=state.player.pos.x+std::cos(a)*rippleA,az=playerLocalZ+std::sin(a)*rippleA*0.58f,bx=state.player.pos.x+std::cos(b)*rippleB,bz=playerLocalZ+std::sin(b)*rippleB*0.58f;glVertex3f(ax,waterHeight(ax,az)+0.014f,z0+az);glVertex3f(bx,waterHeight(bx,bz)+0.014f,z0+bz);}}glEnd();glLineWidth(1.0f);
        }
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);
    }
    if(tileIndex==state.topology.currentTileIndex&&lightingResponse.exitGlow>0.01f){
        const VisualColor guide=sterile?VisualColor{0.62f,0.88f,0.94f}:VisualColor{0.72f,0.90f,0.82f};
        glDisable(GL_LIGHTING);drawBox({0,doorHeight+0.12f,z0-ROOM_DEPTH*0.5f+0.27f},{doorWidth,0.12f,0.08f},0,0,0,guide.r*(0.38f+lightingResponse.exitGlow*0.62f),guide.g*(0.38f+lightingResponse.exitGlow*0.62f),guide.b*(0.38f+lightingResponse.exitGlow*0.62f));glEnable(GL_LIGHTING);
    }
    const int authoredObstacleCount=(state.traversalLab||state.slopeLab)?state.roomColliderCount:std::min(state.roomColliderCount,plan.obstacleCount);
    for (int i=0;i<authoredObstacleCount;++i) {
        const RoomCollider& c=state.roomColliders[i];
        const float materialPhase=0.5f+0.5f*std::sin(static_cast<float>(state.roomSeed*3+state.roomIndex*11+i*17));
        const VisualColor substrate=roomSubstrateColor(plan.setting);
        const VisualColor obstacleColor={
            VisualIdentity::RoomObstacle.r*0.72f+substrate.r*(0.20f+materialPhase*0.08f),
            VisualIdentity::RoomObstacle.g*0.72f+substrate.g*(0.20f+materialPhase*0.08f),
            VisualIdentity::RoomObstacle.b*0.72f+substrate.b*(0.20f+materialPhase*0.08f)};
        const unsigned int obstacleTexture=sterile?sterileTileTexture_:(plan.setting==room_environment::RoomSetting::City?metalTexture_:stoneTexture_);
        const VisualColor basePhotoTint=sterile?VisualColor{0.72f,0.75f,0.74f}:
            (plan.setting==room_environment::RoomSetting::City?VisualColor{0.68f,0.72f,0.75f}:
            (coastal?VisualColor{0.82f,0.80f,0.68f}:VisualColor{0.74f,0.78f,0.68f}));
        // Related surfaces share a material family without sharing one exact
        // swatch. The deterministic warm/cool drift avoids a patchwork look
        // while breaking up the old room-wide color uniformity.
        const float warm=0.92f+materialPhase*0.14f,cool=1.06f-materialPhase*0.11f,green=0.96f+std::sin(materialPhase*6.28318f)*0.045f;
        const VisualColor variedPhotoTint={basePhotoTint.r*warm,basePhotoTint.g*green,basePhotoTint.b*cool};
        const VisualColor photoTint=wireframeMutation?VisualColor{0.12f,0.15f,0.18f}:(gummyMutation?(i&1?VisualColor{0.98f,0.42f,0.72f}:VisualColor{0.36f,0.90f,0.82f}):variedPhotoTint);
        const bool coastalRock=coastal&&!wireframeMutation&&!gummyMutation;
        if(plan.setting==room_environment::RoomSetting::City){
            const VisualColor plaster=(i%3)==0?VisualColor{0.40f,0.38f,0.34f}:((i%3)==1?VisualColor{0.34f,0.37f,0.38f}:VisualColor{0.42f,0.36f,0.33f});
            if(shadowGeometryPass_)
                drawBox({c.center.x,c.center.y,z0+c.center.z},{c.width,c.height,c.depth},0,0,0,plaster.r,plaster.g,plaster.b);
            else
                drawTexturedBox(plasterTexture_,{c.center.x,c.center.y,z0+c.center.z},{c.width,c.height,c.depth},0,0,0,
                    {plaster.r*1.18f,plaster.g*1.18f,plaster.b*1.18f},1.7f,materialPhase);
        }else if(coastalRock){
            const auto role=room_environment::obstacleRole(plan,state.roomSeed,state.roomIndex,i);
            const room_environment::EnvironmentPropSpec rock{room_environment::EnvironmentPrimitive::Rock,role,{c.center.x,c.bottomY,c.center.z},{c.width,c.height/0.71f,c.depth},materialPhase*0.34f,static_cast<unsigned char>(i%3)};
            drawFacetedRock(rock,state.roomSeed,state.roomIndex,i,z0,photoTint,stoneTexture_,1.35f);
        }else drawTexturedBox(obstacleTexture,{c.center.x,c.center.y,z0+c.center.z},{c.width,c.height,c.depth},0,0,0,photoTint,1.8f,materialPhase);
        if(shadowGeometryPass_&&plan.setting==room_environment::RoomSetting::City)continue;
        // The accent lines have no opaque shadow surface.
        if(wireframeMutation&&!shadowGeometryPass_){glDisable(GL_LIGHTING);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);drawBox({c.center.x,c.center.y,z0+c.center.z},{c.width+0.018f,c.height+0.018f,c.depth+0.018f},0,0,0,(i&1)?0.92f:0.18f,0.24f,(i&1)?0.78f:0.94f);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);glEnable(GL_LIGHTING);}
        // The translucent shell is a color effect over the opaque caster.
        if(gummyMutation&&!shadowGeometryPass_){const float pulse=0.015f+0.012f*std::sin(state.time*2.2f+i);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);drawBox({c.center.x,c.center.y,z0+c.center.z},{c.width+pulse,c.height+pulse,c.depth+pulse},0,0,0,(i&1)?0.98f:0.28f,(i&1)?0.34f:0.92f,(i&1)?0.66f:0.78f,0.16f);glDepthMask(GL_TRUE);glDisable(GL_BLEND);}
        // A shallow dark plinth provides contact and a worn cap catches the
        // directional light. Both stay inside the authored collider footprint.
        if(!coastalRock){
            drawBox({c.center.x,0.022f,z0+c.center.z},{c.width*0.94f,0.035f,c.depth*0.94f},0,0,0,obstacleColor.r*0.34f,obstacleColor.g*0.36f,obstacleColor.b*0.38f);
            drawBox({c.center.x,c.topY+0.012f,z0+c.center.z},{c.width*0.88f,0.024f,c.depth*0.88f},0,0,0,std::min(1.0f,obstacleColor.r*1.18f),std::min(1.0f,obstacleColor.g*1.16f),std::min(1.0f,obstacleColor.b*1.14f));
        }
        if(festiveMutation){drawBox({c.center.x,c.topY+0.042f,z0+c.center.z},{c.width*0.94f,0.055f,c.depth*0.94f},0,0,0,0.88f,0.94f,0.96f);drawBox({c.center.x,c.center.y,z0+c.center.z-c.depth*0.505f},{c.width*(0.22f+0.05f*(i%3)),c.height*0.12f,0.025f},0,0,0,(i&1)?0.70f:0.12f,(i&1)?0.10f:0.58f,0.12f);}
        if(plan.setting==room_environment::RoomSetting::Sterile){
            const float faceZ=z0+c.center.z-c.depth*0.5f-0.014f;
            drawBox({c.center.x,c.center.y,faceZ},{c.width*0.64f,c.height*0.52f,0.022f},0,0,0,obstacleColor.r*0.66f,obstacleColor.g*0.72f,obstacleColor.b*0.76f);
            glDisable(GL_LIGHTING);drawBox({c.center.x,c.center.y+c.height*0.22f,faceZ-0.014f},{c.width*0.46f,0.025f,0.012f},0,0,0,0.28f,0.70f,0.76f);glEnable(GL_LIGHTING);
            for(float side:{-1.0f,1.0f})drawBox({c.center.x+side*c.width*0.43f,c.center.y,faceZ-0.022f},{0.045f,c.height*0.82f,0.035f},0,0,0,0.20f,0.24f,0.25f);
            if(c.height>1.25f){for(float side:{-1.0f,1.0f})drawBox({c.center.x+side*c.width*0.32f,0.075f,z0+c.center.z},{0.12f,0.15f,c.depth*0.64f},0,0,0,0.18f,0.21f,0.21f);}
        }else if(plan.setting==room_environment::RoomSetting::City){
            // Buildings line the sides of the route, so their authored facade
            // faces inward along X.  The old decoration was placed on -Z and
            // was practically invisible during play.
            const float inward=c.center.x>0.0f?-1.0f:1.0f;
            const float faceX=c.center.x+inward*(c.width*0.5f+0.014f);
            const unsigned int facadeKey=room_environment::roomKey(state.roomSeed,state.roomIndex)^static_cast<unsigned int>((i+1)*0x9e3779b9u);
            const auto facade=city_facade::grammar(c.depth,c.height,facadeKey);
            const VisualColor frame=facade.family==0?VisualColor{0.24f,0.25f,0.24f}:(facade.family==1?VisualColor{0.29f,0.25f,0.21f}:VisualColor{0.17f,0.20f,0.21f});
            const VisualColor glass=facade.family==1?VisualColor{0.055f,0.075f,0.082f}:VisualColor{0.026f,0.046f,0.058f};
            const float facadeZ=z0+c.center.z;
            static const bool disableCityCorners=std::getenv("DB_DISABLE_CITY_CORNERS")!=nullptr;
            const int authoredCadence=state.localSettings.graphicsPreset>=2?2:3;
            // Window mullions and wall tessellation affect the visible form,
            // but not the building-scale shadow silhouette. Shadow passes use
            // the gameplay-aligned structural mass and avoid submitting tens
            // of thousands of invisible facade vertices two extra times.
            const bool authoredFacade=!shadowGeometryPass_&&state.localSettings.graphicsPreset>0&&(i%authoredCadence)==0;
            const Quat facadeOrientation=quaternionFromEulerXYZ(0.0f,inward>0.0f?-PI*0.5f:PI*0.5f,0.0f);
            const auto atmosphereInputs=render_contract::effectiveAtmosphereInputs(lightingControl_,{state.time,state.roomIndex,state.vacuum.power*0.62f});
            const float nightPresence=0.34f+(1.0f-render_contract::celestialDaylight(atmosphereInputs.time))*0.66f;
            // Base, corner piers, cornice and crown establish a readable
            // construction hierarchy before any windows are added.
            drawBox({faceX,c.bottomY+facade.baseHeight*0.5f,facadeZ},{0.055f,facade.baseHeight,c.depth*1.015f},0,0,0,frame.r*0.72f,frame.g*0.72f,frame.b*0.72f);
            for(float edge:{-1.0f,1.0f})drawBox({faceX,c.center.y,facadeZ+edge*c.depth*0.48f},{0.065f,c.height*0.94f,0.10f},0,0,0,frame.r,frame.g,frame.b);
            for(int story=0;story<facade.stories;++story){
                const bool authoredStory=authoredFacade&&story<(state.localSettings.graphicsPreset>=2?3:2);
                const float y=city_facade::storyCenter(facade,story,c.bottomY);
                const float courseY=c.bottomY+static_cast<float>(story+1)*facade.storyHeight-facade.corniceHeight*0.5f;
                if(!authoredStory)drawBox({faceX,courseY,facadeZ},{0.070f,facade.corniceHeight,c.depth*0.985f},0,0,0,frame.r,frame.g,frame.b);
                for(int bay=0;bay<facade.bays;++bay){
                    const float z=city_facade::bayCenter(facade,bay,facadeZ);
                    const bool entrance=story==0&&bay==facade.entranceBay;
                    const float openingW=facade.bayWidth*(entrance?0.58f:facade.windowWidthRatio);
                    const float openingH=entrance?facade.storyHeight*0.70f:facade.storyHeight*facade.windowHeightRatio;
                    const float openingY=entrance?c.bottomY+openingH*0.5f+facade.baseHeight*0.18f:y+facade.storyHeight*0.04f;
                    static const bool bakedFacade=std::getenv("DB_CITY_BAKED")!=nullptr;
                    if(bakedFacade&&!entrance&&!shadowGeometryPass_){
                        const float x=faceX+inward*0.085f;
                        const float bottom=c.bottomY+story*facade.storyHeight;
                        const float top=bottom+facade.storyHeight;
                        const float left=z+inward*facade.bayWidth*0.5f;
                        const float right=z-inward*facade.bayWidth*0.5f;

                        glPushAttrib(GL_ENABLE_BIT|GL_CURRENT_BIT|GL_TEXTURE_BIT|GL_LIGHTING_BIT);

                        glDisable(GL_CULL_FACE);
                        glEnable(GL_TEXTURE_2D);
                        glBindTexture(GL_TEXTURE_2D,cityFacadeBakedTexture);
                        glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
                        glColor3f(1,1,1);
                        glBegin(GL_QUADS);
                        glNormal3f(inward,0,0);
                        glTexCoord2f(0,0);glVertex3f(x,bottom,left);
                        glTexCoord2f(1,0);glVertex3f(x,bottom,right);
                        glTexCoord2f(1,1);glVertex3f(x,top,right);
                        glTexCoord2f(0,1);glVertex3f(x,top,left);
                        glEnd();
                        glPopAttrib();
                        continue;
                    }
                    drawBox({faceX+inward*facade.recessDepth,openingY,z},{0.034f,openingH,openingW},0,0,0,glass.r,glass.g,glass.b);
                    if(authoredStory){
                        // Retain the complete authored plaster wall course
                        // from the CC0 kit, not merely its detached window.
                        // The collider remains one stable building mass while
                        // presentation gets real lintels, reveals and joints.
                        const unsigned int wallModule=entrance?cityWallDoorBayModelList_:cityWallWindowBayModelList_;
                        drawStaticModel(wallModule,{faceX,c.bottomY+story*facade.storyHeight,z},{facade.bayWidth,facade.storyHeight,0.12f},facadeOrientation);
                        const unsigned int module=entrance?(facade.family==2?cityDoorWindowBayModelList_:cityDoorBayModelList_):
                            (facade.family==2?cityWindowBaySmallModelList_:cityWindowBayModelList_);
                        // These are the kit's actual CC0 window and door
                        // assemblies, including separate frame and glass
                        // batches. We fit their one-bay proportions to the
                        // existing grammar while collision remains the mass.
                        drawStaticModel(module,{faceX+inward*0.052f,c.bottomY+story*facade.storyHeight,z},{facade.bayWidth,facade.storyHeight,0.12f},facadeOrientation);
                        gradedColor(frame.r*1.08f,frame.g*1.06f,frame.b*1.02f);
                        drawStaticModel(cityCorniceModelList_,{faceX+inward*0.065f,courseY-facade.corniceHeight*0.5f,z},{facade.bayWidth/15.0f,facade.corniceHeight,0.28f},facadeOrientation);
                    }else{
                        const float jamb=std::max(0.025f,facade.bayWidth*0.035f);
                        for(float edge:{-1.0f,1.0f})drawBox({faceX+inward*0.012f,openingY,z+edge*openingW*0.53f},{0.055f,openingH*1.08f,jamb},0,0,0,frame.r,frame.g,frame.b);
                        drawBox({faceX+inward*0.012f,openingY+openingH*0.54f,z},{0.055f,jamb,openingW*1.10f},0,0,0,frame.r,frame.g,frame.b);
                        drawBox({faceX+inward*0.020f,openingY-openingH*0.55f,z},{0.075f,jamb*1.25f,openingW*1.16f},0,0,0,frame.r*1.14f,frame.g*1.12f,frame.b*1.08f);
                        if(!entrance){
                            drawBox({faceX+inward*(facade.recessDepth+0.006f),openingY,z},{0.018f,openingH*0.035f,openingW*0.94f},0,0,0,frame.r*0.82f,frame.g*0.86f,frame.b*0.88f);
                            drawBox({faceX+inward*(facade.recessDepth+0.006f),openingY,z},{0.018f,openingH*0.94f,openingW*0.025f},0,0,0,frame.r*0.82f,frame.g*0.86f,frame.b*0.88f);
                        }
                    }
                    if(!entrance&&city_facade::windowOccupied(facadeKey,story,bay)){
                        const float warmth=city_facade::occupiedWindowWarmth(facadeKey,story,bay);
                        const VisualColor occupied{0.38f+warmth*0.12f,0.25f+warmth*0.08f,0.12f+warmth*0.035f};
                        glDisable(GL_LIGHTING);
                        // Sit just behind the visible frame but in front of the
                        // imported glass batch, whose authored depth otherwise
                        // masks the interior plane completely.
                        drawBox({faceX+inward*0.078f,openingY,z},{0.012f,openingH*0.66f,openingW*0.68f},0,0,0,occupied.r*nightPresence,occupied.g*nightPresence,occupied.b*nightPresence);
                        glEnable(GL_LIGHTING);
                    }
                    if(entrance)drawBox({faceX+inward*0.07f,c.bottomY+0.045f,z},{0.18f,0.09f,openingW*1.35f},0,0,0,0.18f,0.18f,0.17f);
                }
                if(authoredStory&&state.localSettings.graphicsPreset>=2&&cityWallCornerModelList_&&!disableCityCorners){
                    // A real L-shaped termination from the source kit gives
                    // the facade thickness at both ends instead of ending a
                    // detailed wall against a decorative rectangular pier.
                    for(float edge:{-1.0f,1.0f})
                        drawStaticModel(cityWallCornerModelList_,{faceX,c.bottomY+story*facade.storyHeight,facadeZ+edge*(c.depth*0.5f-0.14f)},{0.28f,facade.storyHeight,0.28f},facadeOrientation);
                }
            }
            drawBox({c.center.x,c.topY+facade.crownHeight*0.5f,z0+c.center.z},{c.width*1.035f,facade.crownHeight,c.depth*1.035f},0,0,0,frame.r*1.08f,frame.g*1.06f,frame.b*1.02f);
            if(authoredFacade){
                for(int bay=0;bay<facade.bays;++bay){
                    const float z=city_facade::bayCenter(facade,bay,facadeZ);
                    drawStaticModel(cityCrownModelList_,{faceX+inward*0.035f,c.topY,z},{facade.bayWidth*0.25f,facade.crownHeight,0.18f},facadeOrientation);
                }
            }
            if(c.height>1.8f){drawBox({c.center.x-inward*c.width*0.20f,c.topY+facade.crownHeight+0.13f,z0+c.center.z+c.depth*0.18f},{c.width*0.24f,0.26f,c.depth*0.22f},0,0,0,0.23f,0.25f,0.25f);drawBox({c.center.x+inward*c.width*0.18f,c.topY+facade.crownHeight+0.10f,z0+c.center.z-c.depth*0.16f},{0.08f,0.20f,0.08f},0,0,0,0.16f,0.18f,0.18f);}
        }else if(field||coastal){
            const VisualColor growth=field?VisualColor{0.16f,0.34f,0.19f}:VisualColor{0.46f,0.48f,0.36f};
            drawBox({c.center.x,0.055f,z0+c.center.z-c.depth*0.46f},{c.width*0.76f,0.065f,0.035f},0,0,0,growth.r,growth.g,growth.b);
        }
        if(plan.setting==room_environment::RoomSetting::City&&plan.form==room_environment::RoomForm::Corridor&&room_environment::obstacleRole(plan,state.roomSeed,state.roomIndex,i)==room_environment::EnvironmentRole::Landmark){
            const float tierH=gameplay::WORLD_SCALE.storyHeight*0.34f;
            drawBox({c.center.x,c.topY+tierH*0.5f,z0+c.center.z},{c.width*0.58f,tierH,c.depth*0.62f},0,0,0,0.34f,0.40f,0.44f);
        }
    }
    for(int i=0;i<state.slopeSupportCount;++i)drawSlopeWedge(state.slopeSupports[i],z0,{0.39f,0.42f,0.36f});
    if(state.slopeLab)for(int i=0;i<state.rockSupportCount;++i){const auto& rock=state.rockSupports[i];const VisualColor substrate=roomSubstrateColor(plan.setting);drawFacetedRock(rock.prop,rock.roomSeed,rock.roomIndex,rock.propIndex,z0,{substrate.r*0.82f,substrate.g*0.82f,substrate.b*0.82f},stoneTexture_,1.35f);}
    const auto traversalPresentation=room_environment::traversalPresentationFor(plan.setting,state.roomInspector||state.traversalLab);
    const auto& geometry = frameRoomGeometry_;
    for(int i=0;i<plan.traversal.surfaceCount;++i){const auto& surface=plan.traversal.surfaces[i];if(!geometry.traversalIncluded[i]||room_environment::usesShallowElevation(plan,surface))continue;const auto spec=room_environment::physicalTraversalObstacle(surface);
        const auto center=spec.center+Vec3{0,0,z0};
        const VisualColor tint{
            traversalPresentation.color.x,
            traversalPresentation.color.y,
            traversalPresentation.color.z};
        if(shadowGeometryPass_||state.roomInspector||state.traversalLab){
            drawBox(center,spec.size,0,0,0,tint.r,tint.g,tint.b);
        }else{
            const unsigned int texture=sterile?sterileTileTexture_:
                (city?metalTexture_:stoneTexture_);
            drawTexturedBox(texture,center,spec.size,0,0,0,tint,1.8f);
        }
    }
    if(plan.sidewalks&&!city){
        const bool canyon=plan.form==room_environment::RoomForm::Canyon,skyline=plan.form==room_environment::RoomForm::Skyline;
        const float walkX=canyon?3.55f:(skyline?8.15f:5.2f),walkW=canyon?1.1f:(skyline?2.4f:1.35f);
        drawBox({-walkX,0.025f,z0},{walkW,0.05f,ROOM_DEPTH-1.0f},0,0,0,0.43f,0.45f,0.46f);drawBox({walkX,0.025f,z0},{walkW,0.05f,ROOM_DEPTH-1.0f},0,0,0,0.43f,0.45f,0.46f);
    }
    for(int i=0;i<room_environment::environmentPropCount(plan);++i){
        if(!geometry.propIncluded[i])continue;
        const auto prop=room_environment::environmentProp(plan,state.roomSeed,state.roomIndex,i);const Vec3 p=prop.center+Vec3{0,0,z0};
        using room_environment::EnvironmentPrimitive;
        if(prop.primitive==EnvironmentPrimitive::House){
            int partIndex=0;for(const auto& part:house_geometry::parts(prop,z0)){const float variation=0.92f+0.045f*static_cast<float>((partIndex++ + prop.variant)%3);const VisualColor color=part.surface==0?VisualColor{0.40f*variation,0.47f*variation,0.50f*variation}:(part.surface==3?VisualColor{0.035f,0.045f,0.048f}:VisualColor{(part.surface==1?0.30f:0.26f)*variation,(part.surface==1?0.37f:0.32f)*variation,(part.surface==1?0.41f:0.36f)*variation});if(part.surface==0)drawTexturedBox(plan.setting==room_environment::RoomSetting::City?metalTexture_:stoneTexture_,part.center,part.size,0,part.yaw,0,color,1.35f,std::fmod((prop.variant+partIndex)*0.173f,1.0f));else drawBox(part.center,part.size,0,part.yaw,0,color.r,color.g,color.b);}
            const Vec3 front{std::sin(prop.yaw),0,std::cos(prop.yaw)},right{std::cos(prop.yaw),0,-std::sin(prop.yaw)};
            const Vec3 face=p+front*(prop.size.z*0.505f);
            const bool authoredCityLandmark=plan.setting==room_environment::RoomSetting::City&&prop.role==room_environment::EnvironmentRole::Landmark&&state.localSettings.graphicsPreset>0;
            drawBox({p.x,0.028f,p.z},{prop.size.x*0.88f,0.055f,prop.size.z*0.88f},0,prop.yaw,0,0.07f,0.10f,0.10f);
            drawBox(p+Vec3{0,prop.size.y*0.79f,0},{prop.size.x*1.06f,0.075f,prop.size.z*1.06f},0,prop.yaw,0,0.18f,0.22f,0.23f);
            for(float side:{-1.0f,1.0f}){
                const Vec3 window=face+right*(side*prop.size.x*0.255f)+Vec3{0,prop.size.y*0.47f,0}+front*0.012f;
                if(authoredCityLandmark)drawStaticModel(cityWindowBaySmallModelList_,window-Vec3{0,prop.size.y*0.12f,0}+front*0.022f,{prop.size.x*0.25f,prop.size.y*0.24f,0.10f},quaternionFromEulerXYZ(0,prop.yaw,0));
                else{
                    drawBox(window,{prop.size.x*0.23f,prop.size.y*0.20f,0.028f},0,prop.yaw,0,0.025f,0.035f,0.040f);
                    drawBox(window+Vec3{0,prop.size.y*0.105f,0},{prop.size.x*0.27f,0.025f,0.045f},0,prop.yaw,0,0.42f,0.48f,0.47f);
                    drawBox(window-Vec3{0,prop.size.y*0.105f,0},{prop.size.x*0.27f,0.025f,0.045f},0,prop.yaw,0,0.28f,0.32f,0.32f);
                    drawBox(window,{0.024f,prop.size.y*0.23f,0.045f},0,prop.yaw,0,0.34f,0.39f,0.39f);
                }
            }
            const Vec3 step=face+Vec3{0,0.055f,0}+front*0.24f;
            drawBox(step,{prop.size.x*0.34f,0.11f,0.46f},0,prop.yaw,0,0.20f,0.22f,0.21f);
            if(authoredCityLandmark)drawStaticModel(cityDoorBayModelList_,face+front*0.030f,{prop.size.x*0.28f,prop.size.y*0.54f,0.12f},quaternionFromEulerXYZ(0,prop.yaw,0));
        }
        else if(prop.primitive==EnvironmentPrimitive::Tree){
            const unsigned int treeSeed=room_environment::roomKey(state.roomSeed,state.roomIndex)^static_cast<unsigned int>((i+1)*0x45d9f3bu);
            const auto treeProfile=tree_geometry::profile(prop);
            const auto authoredVariant=tree_geometry::authoredVariant(prop,treeSeed);
            const unsigned int authoredTree=treeProfile.archetype==tree_geometry::Archetype::Broad?commonTreeModelList_:
                (treeProfile.archetype==tree_geometry::Archetype::WindShaped?twistedTreeModelList_:pineTreeModelList_);
                const float widthCorrection=treeProfile.archetype==tree_geometry::Archetype::Broad?0.94f:
                    (treeProfile.archetype==tree_geometry::Archetype::WindShaped?0.82f:0.77f);
                // The converted models are one unit tall and grounded at Y=0.
                // Preserve their authored proportions, using prop height as the
                // single source of truth for climbing and world scale.
                drawStaticModel(authoredTree,p+Vec3{0,0.008f,0},{prop.size.y*widthCorrection*authoredVariant.widthScale,prop.size.y,prop.size.y*widthCorrection*authoredVariant.depthScale},quaternionFromEulerXYZ(authoredVariant.pitch,prop.yaw+authoredVariant.yawJitter,authoredVariant.roll));
                const VisualColor bark{0.28f,0.205f,0.13f};
                const float rootRadius=std::max(prop.size.x,prop.size.z)*0.075f;
                for(int root=0;root<3;++root){
                    const float angle=prop.yaw+static_cast<float>(root)*PI*2.0f/3.0f+room_environment::unit(treeSeed+root)*0.22f;
                    const Vec3 rootEnd=p+Vec3{std::cos(angle)*rootRadius*3.2f*authoredVariant.rootSpread,0.018f,std::sin(angle)*rootRadius*3.2f*authoredVariant.rootSpread};
                    drawTaperedSegment(p+Vec3{0,rootRadius*0.30f,0},rootEnd,rootRadius*0.42f,0.018f,bark,6);
                }
        }
        else if(prop.primitive==EnvironmentPrimitive::LawnFragment){const ScopedMaterial material(semanticMaterial(SemanticSurface::FieldLawn));drawTexturedBox(fieldGrassTexture_,p,prop.size,0,prop.yaw,0,field_material_family::GroundTint,field_material_family::GroundTextureWorldScale,std::fmod(prop.variant*0.219f,1.0f));}
        else if(prop.primitive==EnvironmentPrimitive::Ruin){int ruinIndex=0;for(const auto& part:ruin_geometry::parts(prop,z0)){const float phase=std::fmod((prop.variant+ruinIndex)*0.137f,1.0f);const float weather=0.88f+0.055f*static_cast<float>((ruinIndex++ + prop.variant)%3);const VisualColor color=part.surface==0?VisualColor{0.84f*weather,0.82f*weather,0.72f*weather}:VisualColor{0.70f*weather,0.70f*weather,0.66f*weather};drawTexturedBox(stoneTexture_,part.center,part.size,0,0,0,color,1.25f,phase);if(part.size.y>0.42f)drawBox({part.center.x,part.center.y-part.size.y*0.39f,part.center.z-part.size.z*0.505f},{part.size.x*0.74f,0.045f,0.024f},0,0,0,0.20f,0.27f,0.20f);}}
        else if(prop.primitive==EnvironmentPrimitive::Rock){const bool fieldRock=plan.setting==room_environment::RoomSetting::Field;const ScopedMaterial material(semanticMaterial(fieldRock?SemanticSurface::FieldRock:SemanticSurface::Default));const VisualColor tint=fieldRock?field_material_family::RockTint:roomSubstrateColor(plan.setting);drawFacetedRock(prop,state.roomSeed,state.roomIndex,i,z0,tint,stoneTexture_,fieldRock?field_material_family::RockTextureWorldScale:1.35f);}
        else {for(const auto& part:marker_pillar_geometry::parts(prop,z0)){const VisualColor color=part.surface==0?VisualColor{0.70f,0.76f,0.78f}:VisualColor{0.72f,0.90f,0.94f};if(part.surface==0)drawTexturedBox(metalTexture_,part.center,part.size,0,0,0,color,0.92f);else drawBox(part.center,part.size,0,0,0,color.r,color.g,color.b);}}
    }
    // Bird sprites are withheld until their atlas rows, schedules, and world
    // placement form a complete behavior instead of intermittent billboards.
    if(plan.grass&&!shadowGeometryPass_){const ScopedMaterial material(semanticMaterial(SemanticSurface::FieldVegetation));const int maximum=state.localSettings.graphicsPreset<=0?room_environment::GrassBladeCountLow:room_environment::GrassBladeCountHigh,grassCount=static_cast<int>(maximum*plan.grassAmount);room_environment::GrassReactionInputs reaction{state.player.pos,state.phoneTransform.vacuumPullPoint,state.environmentVisual.latestShotOrigin,state.vacuum.power,state.environmentVisual.latestShotAge};const VisualColor bladeRoot=gummyMutation?VisualColor{0.72f,0.12f,0.46f}:(festiveMutation?VisualColor{0.56f,0.68f,0.68f}:field_material_family::BladeRoot);const VisualColor bladeTip=gummyMutation?VisualColor{0.98f,0.48f,0.82f}:(festiveMutation?VisualColor{0.90f,0.97f,1.0f}:field_material_family::BladeTip);glBegin(GL_TRIANGLES);for(int i=0;i<grassCount;++i){auto blade=room_environment::grassBlade(state.roomSeed,state.roomIndex,tileIndex,i);if(island)blade=field_island::placeGrass(blade);blade.root.z+=z0;const float cosine=std::cos(blade.phase),sine=std::sin(blade.phase);const Vec3 tip=room_environment::grassTip(blade,state.time,reaction),side{cosine*blade.width*0.5f,0,sine*blade.width*0.5f};const Vec3 rootL=blade.root-side,rootR=blade.root+side;const float tone=0.82f+room_environment::unit(static_cast<unsigned int>(i*17+tileIndex*131))*0.22f;gradedColor(bladeRoot.r*tone,bladeRoot.g*tone,bladeRoot.b*tone);glNormal3f(0.18f*cosine,0.96f,0.18f*sine);glVertex3f(rootL.x,rootL.y,rootL.z);glVertex3f(rootR.x,rootR.y,rootR.z);gradedColor(bladeTip.r*tone,bladeTip.g*tone,bladeTip.b*tone);glVertex3f(tip.x,tip.y,tip.z);}glEnd();}
}

Vec3 DesktopRenderer::applyCamera(const GameState& state, float aspect) {
    Vec3 renderPos=state.camera.pos,renderTarget=state.camera.lookTarget;
    float renderFov=state.camera.verticalFovDegrees;
    const bool gameplayCamera=state.started&&!state.camera.firstPerson&&state.camera.spectatedPlayerId<0&&!state.cinematic.introActive&&!state.cinematic.deathActive;
    if(gameplayCamera){
        float capture=0.0f;Vec3 soulFocus=renderTarget;
        for(const auto& target:state.targets)if(target.alive&&target.slurpable){
            const float activity=clampf(std::max({target.vacuumPullAmount,target.soulVisual.latchAmount*0.72f,target.ingestProgress}),0.0f,1.0f);
            if(activity>capture){capture=activity;soulFocus=target.pos+Vec3{0,0.57f+target.soulVisual.verticalOffset,0};}
        }
        const float captureEase=capture*capture*(3.0f-2.0f*capture);
        const Vec3 forward=normalized(renderTarget-renderPos),right=normalized(cross3(forward,{0,1,0}));
        // Extraction gains weight through a slow focus pull and restrained
        // dolly. The world-space camera state remains authoritative for aim.
        renderTarget+=(soulFocus-renderTarget)*(captureEase*0.085f);
        renderPos-=forward*(captureEase*0.105f);
        renderPos.y-=captureEase*0.018f;
        renderFov+=captureEase*1.15f;
        // Critical impact is a brief directional recoil rather than broadband
        // shake; amplitude is deliberately below normal camera follow error.
        const float impact=clampf(state.hud.criticalHitPulse,0.0f,1.0f);
        const float recoil=impact*impact;
        renderPos-=forward*(recoil*0.045f);
        const float lateral=std::sin(state.time*31.0f)*recoil*0.014f;
        renderPos+=right*lateral;renderTarget+=right*(lateral*0.42f);
        renderFov-=recoil*0.65f;
    }
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); perspective(renderFov, aspect, VisualIdentity::CameraNearPlane, VisualIdentity::CameraFarPlane);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity(); lookAt(renderPos, renderTarget, {0,1,0});
    return renderPos;
}

void DesktopRenderer::drawHud(const GameState& state) const {
    // GLFW reports the Retina backing framebuffer here, not macOS logical
    // points. Render HUD geometry on a bounded logical canvas so a 2x backing
    // scale does not make every label and meter appear half-sized. Keeping the
    // aspect ratio intact also makes the same rule useful at 1440p and 4K.
    const int framebufferWidth=width_,framebufferHeight=height_;
    const float hudScale=clampf(std::min(static_cast<float>(framebufferWidth)/1280.0f,static_cast<float>(framebufferHeight)/720.0f),1.0f,2.5f);
    struct RestoreFramebufferSize { int& width;int& height;int oldWidth;int oldHeight;~RestoreFramebufferSize(){width=oldWidth;height=oldHeight;} } restore{width_,height_,framebufferWidth,framebufferHeight};
    width_=std::max(1,static_cast<int>(std::lround(framebufferWidth/hudScale)));
    height_=std::max(1,static_cast<int>(std::lround(framebufferHeight/hudScale)));
    float overlayAlpha=1.0f;
    const auto quad=[&](float x,float y,float w,float h,float r,float g,float b,float a) {
        glColor4f(r,g,b,a*overlayAlpha);
        glBegin(GL_QUADS);
        glVertex2f(x,y); glVertex2f(x+w,y); glVertex2f(x+w,y+h); glVertex2f(x,y+h);
        glEnd();
    };
    const auto rotatedQuad=[&](float cx,float cy,float w,float h,float angle,float r,float g,float b,float a) {
        const float c=std::cos(angle),s=std::sin(angle),hx=w*0.5f,hy=h*0.5f;
        const Vec3 corners[4]={{-hx,-hy,0},{hx,-hy,0},{hx,hy,0},{-hx,hy,0}};
        glColor4f(r,g,b,a*overlayAlpha); glBegin(GL_QUADS);
        for(const Vec3& p:corners) glVertex2f(cx+p.x*c-p.y*s,cy+p.x*s+p.y*c);
        glEnd();
    };
    const auto text=[](const std::string& value,float x,float y,float scale,
        float r=1.0f,float g=1.0f,float b=1.0f,float a=0.94f){
        sourceSansText(value,x,y,scale,r,g,b,a);
    };
    const auto rainbow=[&](float hue){hue-=std::floor(hue);const float x=hue*6.0f,i=std::floor(x),f=x-i,q=1.0f-f;switch(static_cast<int>(i)%6){case 0:return Vec3{1,f,0};case 1:return Vec3{q,1,0};case 2:return Vec3{0,1,f};case 3:return Vec3{0,q,1};case 4:return Vec3{f,0,1};default:return Vec3{1,0,q};}};

    glDisable(GL_LIGHTING); glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    glOrtho(0.0,static_cast<double>(width_),static_cast<double>(height_),0.0,-1.0,1.0);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    const float menuUiScale=clampf(std::min(static_cast<float>(width_)/1280.0f,static_cast<float>(height_)/720.0f),0.55f,1.8f);
    const float menuCanvasW=static_cast<float>(width_)/menuUiScale;
    if(state.localSettings.fpsCounter){const std::string fps="FPS "+std::to_string(static_cast<int>(std::round(displayedFps)));text(fps,width_-fps.size()*7.2f-12,68,1.2f,0.72f,1.0f,0.90f);}

    if(state.attractMode){
        const float cx=width_*0.5f;
        const float exitLinear=state.cinematic.attractExitActive?clampf(state.cinematic.attractExitElapsed/0.62f,0.0f,1.0f):0.0f;
        const float exitEase=exitLinear*exitLinear*(3.0f-2.0f*exitLinear);
        const float age=titlePresentationTime();
        const float reveal=clampf((age-0.85f)/2.15f,0.0f,1.0f);
        const float progress=reveal*reveal*(3.0f-2.0f*reveal);
        if(reveal<1.0f){
            constexpr int cols=64,rows=36;
            const float titleY=height_*0.19f;
            const float halfTitle=cpuTextWidth("DATA",96.0f*menuUiScale,true)*0.5f;
            const float feather=height_*0.18f;
            const float reach=-feather+progress*
                (std::hypot(static_cast<float>(width_),static_cast<float>(height_))+feather*3.0f);

            auto point=[&](int i,int j){
                const float x=width_*static_cast<float>(i)/cols;
                const float y=height_*static_cast<float>(j)/rows;
                const float dx=std::max(0.0f,std::abs(x-cx)-halfTitle);
                const float dy=y-titleY;
                const float distance=std::hypot(dx,dy);
                const float ripple=height_*0.035f*
                    std::sin(x/width_*19.0f+y/height_*13.0f-age*2.0f)*
                    std::sin(y/height_*17.0f-x/width_*11.0f);
                const float q=clampf((distance+ripple-reach)/feather,0.0f,1.0f);
                const float darkness=0.10f+0.90f*q*q*(3.0f-2.0f*q);
                glColor4f(0,0,0,darkness+(1.0f-darkness)*exitEase);
                glVertex2f(x,y);
            };

            for(int j=0;j<rows;++j){
                glBegin(GL_TRIANGLE_STRIP);
                for(int i=0;i<=cols;++i){
                    point(i,j);
                    point(i,j+1);
                }
                glEnd();
            }
        }else{
            quad(0,0,static_cast<float>(width_),static_cast<float>(height_),
                0,0,0,0.10f+exitEase*0.90f);
        }
        const float titleOpacity=1.0f-clampf((exitEase-0.68f)/0.32f,0.0f,1.0f);
        drawPaletteMenuTitle("DATA",cx,height_*(0.19f+exitEase*0.25f),(96.0f-exitEase*26.0f)*menuUiScale,state.time,titleOpacity,
            titlePointerX_*width_/framebufferWidth,
            titlePointerY_*height_/framebufferHeight,
            titlePointerActive_);

        glMatrixMode(GL_MODELVIEW);glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);return;
    }
    const bool pausedSolo=state.started&&state.uiPaused&&!state.multiplayer.enabled&&!state.upgradeMenu.active;
    if(state.dead){
        const float fade=clampf(state.cinematic.overlayFade,0.0f,1.0f);
        quad(0,0,static_cast<float>(width_),static_cast<float>(height_),0.0f,0.0f,0.0f,0.18f*fade);
        constexpr int canvasW=512,canvasH=192;
        static std::vector<unsigned char> deathPixels(canvasW*canvasH*4);
        static GLuint deathTexture=0;
        CpuCanvas canvas{canvasW,canvasH,deathPixels};
        cpuClear(canvas,0,0,0,0);

        const auto drawDeathChoice=[&](const std::string& label,int choice,float baseline){
            const bool selected=state.cinematic.deathChoice==choice;
            const float response=selected?clampf(state.cinematic.textInteraction,0.0f,1.0f):0.0f;
            const float alpha=(selected?1.0f:0.54f)*fade;
            cpuStencilText(canvas,label,canvasW*0.5f,baseline,42.0f,
                selected?1.0f:0.70f,selected?1.0f:0.88f,1.0f,
                alpha,1.0f,true,selected,false,-1.0f,response);
        };
        drawDeathChoice("Again?",0,64.0f);
        drawDeathChoice("Quit",1,136.0f);

        if(!deathTexture)glGenTextures(1,&deathTexture);
        glPushAttrib(GL_ENABLE_BIT|GL_TEXTURE_BIT|GL_COLOR_BUFFER_BIT|GL_CURRENT_BIT);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        glBindTexture(GL_TEXTURE_2D,deathTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,canvasW,canvasH,0,
            GL_RGBA,GL_UNSIGNED_BYTE,deathPixels.data());

        const float w=canvasW*0.75f,h=canvasH*0.75f;
        const float x=width_*0.5f-w*0.5f;
        const float y=height_*0.56f-30.0f;
        glColor4f(1,1,1,1);
        glBegin(GL_QUADS);
        glTexCoord2f(0,0);glVertex2f(x,y);
        glTexCoord2f(1,0);glVertex2f(x+w,y);
        glTexCoord2f(1,1);glVertex2f(x+w,y+h);
        glTexCoord2f(0,1);glVertex2f(x,y+h);
        glEnd();
        glPopAttrib();
        glMatrixMode(GL_MODELVIEW);glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);return;
    }
    if(state.cinematic.introActive||!state.started||pausedSolo){
        if(state.cinematic.menuEnterActive){
            const float linear=clampf(state.cinematic.menuEnterElapsed/0.48f,0.0f,1.0f);
            const float fade=1.0f-linear*linear*(3.0f-2.0f*linear);
            quad(0,0,static_cast<float>(width_),static_cast<float>(height_),0.0f,0.0f,0.0f,fade);
        }
        glMatrixMode(GL_MODELVIEW);glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);return;
    }

    if(state.multiplayer.enabled){const std::string code=state.multiplayer.roomCode.data();const std::string net=state.multiplayer.status.data(),focus=code.empty()?net:code;const float w=std::max(92.0f,static_cast<float>(focus.size())*8.1f+18.0f),x=width_-w-12.0f;quad(x,12,w,30,0.005f,0.012f,0.016f,0.54f);text(focus,x+(w-focus.size()*7.2f)*0.5f,20,1.2f,0.66f,0.96f,1.0f);}
    if(state.camera.spectatedPlayerId>=0){
        const std::string label="SPECTATING  P"+std::to_string(state.camera.spectatedPlayerId+1);
        const float scale=1.35f,tw=label.size()*6.0f*scale,pw=tw+24.0f,px=(width_-pw)*0.5f;
        quad(px,18,pw,24,0.005f,0.012f,0.016f,0.62f);
        quad(px,18,pw,1.5f,VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,0.82f);
        text(label,px+12.0f,25,scale,0.72f,0.96f,1.0f,0.94f);
        glMatrixMode(GL_MODELVIEW);glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);return;
    }

    if(state.traversalLab){
        const float panelW=520.0f,panelX=(width_-panelW)*0.5f;
        quad(panelX,12,panelW,74,0.005f,0.012f,0.016f,0.72f);
        quad(panelX,12,panelW,1,VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,0.78f);
        text("TRAVERSAL LAB",panelX+12,20,1.65f,0.82f,1.0f,0.94f);
        text("CENTER  GAPS 1.5  2.0  2.5",panelX+12,40,1.15f,1.0f,1.0f,1.0f);
        text("LEFT  LEDGES     RIGHT  ASCENT",panelX+12,55,1.05f,0.72f,0.94f,1.0f);
        text("SPACE JUMP   F LUNGE   SHIFT SPRINT",panelX+12,70,1.0f,0.82f,1.0f,0.88f);
    }
    if(state.roomInspector){
        const auto& r=state.roomInspectorReport;const float panelW=std::min(780.0f,static_cast<float>(width_)-24.0f),panelX=(width_-panelW)*0.5f;
        quad(panelX,12,panelW,148,0.005f,0.012f,0.016f,0.82f);quad(panelX,12,panelW,1,VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,0.82f);
        text(std::string(room_environment::premiseName(r.premise))+"  "+room_environment::settingName(r.setting)+" / "+room_environment::formName(r.form)+" / "+room_environment::scaleName(r.scale)+" / "+room_environment::conditionName(r.condition)+" / INTENT "+room_environment::traversalIntentName(r.traversalIntent),panelX+12,20,1.30f,0.82f,1.0f,0.94f);
        text("SEED "+std::to_string(r.seed)+"  ROOM "+std::to_string(r.roomIndex)+"  ROUTE "+(r.requiredRouteValid?"VALID":"INVALID"),panelX+12,42,1.05f,1.0f,1.0f,1.0f);
        text("SURF "+std::to_string(r.traversalSurfaceCount)+"  EDGE "+std::to_string(r.traversalEdgeCount)+" (REQ "+std::to_string(r.requiredEdgeCount)+")  COLLIDER "+std::to_string(r.colliderCount)+"  PROP "+std::to_string(r.presentationPropCount),panelX+12,61,1.0f,0.72f,0.94f,1.0f);
        text("ROLE MASS "+std::to_string(r.environmentRoleCounts[static_cast<int>(room_environment::EnvironmentRole::Mass)])+"  LANDMARK "+std::to_string(r.environmentRoleCounts[static_cast<int>(room_environment::EnvironmentRole::Landmark)])+"  TRAVERSAL "+std::to_string(r.environmentRoleCounts[static_cast<int>(room_environment::EnvironmentRole::Traversal)])+"  DETAIL "+std::to_string(r.environmentRoleCounts[static_cast<int>(room_environment::EnvironmentRole::Detail)])+"  HUMAN "+std::to_string(gameplay::WORLD_SCALE.humanHeight).substr(0,4)+"  STORY "+std::to_string(gameplay::WORLD_SCALE.storyHeight).substr(0,4),panelX+12,79,0.88f,0.82f,0.94f,1.0f);
        text("ENEMY "+std::to_string(r.enemyCount)+" / "+std::to_string(r.enemyBudget)+"  TRANSPARENT "+std::to_string(r.transparentPrimitiveCount)+"  VISIBLE~ "+std::to_string(r.visiblePrimitiveEstimate)+"  DRAW "+(r.drawCallBucket==0?"LOW":(r.drawCallBucket==1?"MED":"HIGH")),panelX+12,96,1.0f,0.82f,1.0f,0.88f);
        text(std::string("[ ] PREMISE  R SEED  E ENEMIES ")+(state.roomInspectorEnemies?"ON":"OFF"),panelX+12,119,1.0f,1.0f,1.0f,1.0f);
        text("5 KEEP  6 TUNE  7 REDESIGN  8 REMOVE",panelX+12,133,1.0f,0.72f,1.0f,0.74f);
    }
    if((state.traversalLab||state.slopeLab||state.rallyLab||state.roomInspector)&&state.hud.buildLabel[0])
        text(state.hud.buildLabel.data(),12,336,1.0f,0.58f,0.92f,1.0f,0.82f);
    // The collision-authoritative head center owns an actionable data glyph.
    // Body motion leads; the symbol only reinforces combat timing or impact.
    overlayAlpha=state.hud.critMarkerOpacity;
    {const Vec3 viewForward=normalized(state.camera.lookTarget-state.camera.pos),viewRight=normalized(cross3(viewForward,{0,1,0})),viewUp=cross3(viewRight,viewForward);const float tanHalf=std::tan(state.camera.verticalFovDegrees*PI/360.0f),aspect=static_cast<float>(width_)/std::max(1,height_);constexpr char glyphs[]="01ABCDEFHIKMNPRSTXYZ+-/:";for(int i=0;i<TARGET_COUNT;++i){const TargetState& target=state.targets[i];if(!target.alive||target.slurpable)continue;const float attackT=target.attackTimer>0?1-clampf(target.attackTimer/HUMAN_SWING_ATTACK_DURATION,0,1):-1.0f;if(target.attackTimer<=0.0f&&target.hitFlash<=0.08f)continue;const float attackBob=target.attackTimer>0?std::sin(attackT*PI)*0.035f*(target.attackVariant>=2?1.0f:0.0f):0;const Vec3 world{target.pos.x,(HUMAN_VISUAL_SPEC.totalHeight-HUMAN_VISUAL_SPEC.headRadius)*target.scale+attackBob,target.pos.z},delta=world-state.camera.pos;const float depth=dot3(delta,viewForward);if(depth<=0.18f||depth>16.0f)continue;const float nx=dot3(delta,viewRight)/(depth*tanHalf*aspect),ny=dot3(delta,viewUp)/(depth*tanHalf);if(std::abs(nx)>1.04f||std::abs(ny)>1.04f)continue;const float armorMax=target.brute?4.0f:2.0f,damage=1.0f-clampf(target.armor/armorMax,0,1);const bool perfectReady=attackT>=0.22f&&attackT<=0.46f;const Vec3 baseColor=rainbow(0.51f+damage*0.38f);const Vec3 magenta{VisualIdentity::ElectricMagenta.r,VisualIdentity::ElectricMagenta.g,VisualIdentity::ElectricMagenta.b};const Vec3 color=mix3(baseColor,magenta,clampf(state.hud.criticalHitPulse*0.75f+(perfectReady?0.18f:0.0f),0.0f,1.0f));const int cycle=(static_cast<int>(state.time*10.0f)+i*7+state.roomIndex*3)%static_cast<int>(sizeof(glyphs)-1);const float perspectiveScale=clampf(8.0f/depth,0.82f,1.55f),marker=(11.0f+damage*4.0f+(perfectReady?3.0f:0))*perspectiveScale,scale=(1.35f+damage*0.28f+(perfectReady?0.18f:0))*perspectiveScale,sx=(nx*0.5f+0.5f)*width_,sy=(0.5f-ny*0.5f)*height_,alpha=0.72f+damage*0.20f+(perfectReady?0.08f:0),spin=state.time*0.9f+i*0.37f;rotatedQuad(sx,sy,marker,marker,PI*0.25f+spin,color.x,color.y,color.z,0.10f+damage*0.08f);rotatedQuad(sx-marker,sy,marker*0.52f,2,spin*0.08f,color.x,color.y,color.z,alpha);rotatedQuad(sx+marker,sy,marker*0.52f,2,spin*0.08f,color.x,color.y,color.z,alpha);rotatedQuad(sx,sy-marker,2,marker*0.52f,spin*0.08f,color.x,color.y,color.z,alpha);rotatedQuad(sx,sy+marker,2,marker*0.52f,spin*0.08f,color.x,color.y,color.z,alpha);text(std::string(1,glyphs[cycle]),sx-2.5f*scale+1,sy-3.5f*scale+1,scale,0,0,0,alpha*0.85f);text(std::string(1,glyphs[cycle]),sx-2.5f*scale,sy-3.5f*scale,scale,color.x,color.y,color.z,alpha);}}
    overlayAlpha=1.0f;
    {const auto labelFor=[](int signal)->const char*{switch(signal){case 1:return "HELP";case 2:return "PING";case 3:return "GROUP";case 4:return "OK";default:return "";}};const auto colorFor=[](int signal)->VisualColor{switch(signal){case 1:return VisualIdentity::ElectricMagenta;case 2:return VisualIdentity::ElectricCyan;case 3:return VisualIdentity::AcidChartreuse;case 4:return VisualIdentity::WarmGold;default:return VisualIdentity::ElectricCyan;}};const Vec3 viewForward=normalized(state.camera.lookTarget-state.camera.pos),viewRight=normalized(cross3(viewForward,{0,1,0})),viewUp=cross3(viewRight,viewForward);const float tanHalf=std::tan(state.camera.verticalFovDegrees*PI/360.0f),aspect=static_cast<float>(width_)/std::max(1,height_);const auto drawSignal=[&](const PlayerState& player){if(player.commSignal<1||player.commSignal>4||player.commSignalTimer<=0.0f)return;const Vec3 world=player.pos+Vec3{0,1.05f,0},delta=world-state.camera.pos;const float depth=dot3(delta,viewForward);if(depth<=0.18f||depth>24.0f)return;const float nx=dot3(delta,viewRight)/(depth*tanHalf*aspect),ny=dot3(delta,viewUp)/(depth*tanHalf);if(std::abs(nx)>1.08f||std::abs(ny)>1.08f)return;const char* label=labelFor(player.commSignal);const VisualColor c=colorFor(player.commSignal);const float sx=(nx*0.5f+0.5f)*width_,sy=(0.5f-ny*0.5f)*height_,fade=clampf(player.commSignalTimer/0.35f,0.0f,1.0f),scale=clampf(9.0f/depth,1.15f,2.15f),tw=std::strlen(label)*6.0f*scale,pw=tw+18.0f*scale,ph=13.0f*scale,pulse=0.5f+0.5f*std::sin(state.time*8.0f);quad(sx-pw*0.5f,sy-ph*0.5f,pw,ph,VisualIdentity::DeepPlum.r*0.12f,VisualIdentity::DeepPlum.g*0.12f,VisualIdentity::DeepPlum.b*0.12f,0.52f*fade);quad(sx-pw*0.5f,sy-ph*0.5f,pw,1.4f*scale,c.r,c.g,c.b,(0.58f+0.18f*pulse)*fade);text(label,sx-tw*0.5f,sy-3.5f*scale,scale,c.r,c.g,c.b,0.96f*fade);};drawSignal(state.player);for(const auto& peer:state.multiplayer.peers)if(peer.active)drawSignal(peer.player);}

    // Reflex-critical state remains glanceable without duplicating the phone's
    // detailed instrument panel. Objective text appears only after progress or
    // completion gives the player a reason to consult it.
    {const float charge=clampf(state.player.battery/100.0f,0.0f,1.0f);const bool low=state.hud.lowBattery;const VisualColor chargeColor=low?VisualIdentity::Copper:VisualIdentity::ElectricCyan;const float w=220.0f,h=5.0f,x=(width_-w)*0.5f,y=22.0f;quad(x,y,w,h,VisualIdentity::DeepPlum.r,VisualIdentity::DeepPlum.g,VisualIdentity::DeepPlum.b,0.54f);quad(x,y,std::max(h,w*charge),h,chargeColor.r,chargeColor.g,chargeColor.b,low?0.96f:0.68f);if(state.roomClear||state.depositedSouls>0){const std::string objective=state.roomClear?"PATH OPEN":std::to_string(state.depositedSouls)+" / "+std::to_string(std::max(1,state.requiredSouls));const float s=1.0f;text(objective,width_-22.0f-objective.size()*6.0f*s,height_-35.0f,s,state.roomClear?VisualIdentity::AcidChartreuse.r:VisualIdentity::ElectricCyan.r,state.roomClear?VisualIdentity::AcidChartreuse.g:VisualIdentity::ElectricCyan.g,state.roomClear?VisualIdentity::AcidChartreuse.b:VisualIdentity::ElectricCyan.b,0.74f);}}
    if(std::max(state.hud.headshotPulse,state.hud.criticalHitPulse)>0.001f){const float charge=clampf(state.hud.headshotKillCharge,0,1),pulse=std::max(state.hud.headshotPulse,state.hud.criticalHitPulse),eased=pulse*pulse,w=static_cast<float>(width_),h=static_cast<float>(height_),breath=0.5f+0.5f*std::sin(state.time*2.4f),mist=12.0f+charge*9.0f+state.hud.perfectPulse*4.0f;const Vec3 magenta{VisualIdentity::ElectricMagenta.r,VisualIdentity::ElectricMagenta.g,VisualIdentity::ElectricMagenta.b};const Vec3 violet{0.58f,0.34f,0.92f};const Vec3 cyan{VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b};const Vec3 core=mix3(violet,magenta,0.72f),accent=mix3(cyan,magenta,0.46f);const float veil=eased*(0.035f+charge*0.070f),wisp=pulse*(0.075f+charge*0.105f),spark=pulse*(0.10f+charge*0.14f);quad(0,0,w,mist,core.x,core.y,core.z,veil);quad(0,h-mist,w,mist,accent.x,accent.y,accent.z,veil);quad(0,0,mist,h,accent.x,accent.y,accent.z,veil*0.90f);quad(w-mist,0,mist,h,core.x,core.y,core.z,veil*0.90f);for(int i=0;i<3;++i){const float phase=state.time*(0.55f+i*0.17f)+i*2.1f,drift=0.5f+0.5f*std::sin(phase),len=w*(0.22f+0.10f*i+0.08f*breath),thick=1.2f+i*1.1f+charge*1.4f,alpha=wisp*(0.72f-0.14f*i),x=clampf(drift*(w+len)-len,0.0f,w-len);const Vec3 c=i==1?accent:core;quad(x,2.0f+i*4.0f,len,thick,c.x,c.y,c.z,alpha);quad(w-x-len,h-3.0f-i*4.4f,len,thick,c.x,c.y,c.z,alpha*0.82f);const float y=clampf((0.5f+0.5f*std::sin(phase*0.81f+1.7f))*(h+len)-len,0.0f,h-len);quad(2.0f+i*4.0f,y,thick,len,c.x,c.y,c.z,alpha*0.70f);quad(w-3.0f-i*4.4f,h-y-len,thick,len,c.x,c.y,c.z,alpha*0.64f);}const float corner=clampf(std::min(w,h)*0.10f,34.0f,84.0f);quad(0,0,corner,2.0f,core.x,core.y,core.z,spark);quad(0,0,2.0f,corner,accent.x,accent.y,accent.z,spark*0.85f);quad(w-corner,h-2.0f,corner,2.0f,accent.x,accent.y,accent.z,spark*0.75f);quad(w-2.0f,h-corner,2.0f,corner,core.x,core.y,core.z,spark*0.65f);}

    if(false&&state.hud.energyTicker[0]&&state.time<state.hud.energyTickerUntil){const std::string ticker=state.hud.energyTicker.data();const float scale=1.35f,tw=ticker.size()*6*scale,pw=std::max(118.0f,tw+16.0f),px=(width_-pw)*0.5f;const int type=state.hud.energyTickerType;const VisualColor tickerColor=type==1?VisualIdentity::Copper:(type==0?VisualIdentity::SignalGreen:VisualIdentity::ElectricCyan);quad(px,72,pw,18,0,0,0,0.54f);quad(px,72,pw,1,tickerColor.r,tickerColor.g,tickerColor.b,0.72f);text(ticker,(width_-tw)*0.5f,77,scale,tickerColor.r,tickerColor.g,tickerColor.b);}
    if(state.player.grabbedByTarget>=0){const std::string hint="WIGGLE  A  D";const float s=1.7f;text(hint,(width_-hint.size()*6*s)*0.5f,height_*0.69f,s,1.0f,0.82f,0.68f,0.94f);}
    if(state.player.downed){const std::string hint="SIGNAL DOWN  "+std::to_string(static_cast<int>(std::ceil(state.player.bleedoutTimer)));const float s=1.8f;text(hint,(width_-hint.size()*6*s)*0.5f,height_*0.55f,s,1.0f,0.48f,0.42f,0.96f);}
    if(state.player.inSecretRoom){const std::string hint=state.secretTv.broken?"NO SIGNAL":"SIGNAL "+std::to_string(state.secretTv.signal)+"   SHOOT TO DONATE";const float s=1.35f;text(hint,(width_-hint.size()*6*s)*0.5f,54,s,0.72f,0.94f,0.96f,0.88f);}

    // One persistent reticle rotor owns four independently translated arms.
    const float cx=width_*0.5f, cy=height_*0.5f;
    const float spread=state.hud.crosshairSpreadPixels,arm=14.0f,thick=3.0f;
    const float angle=state.hud.crosshairRotationDegrees*PI/180.0f;
    const bool joining=state.hud.shootJoinTimer>0.0f;
    const float rr=joining?1.0f:0.498f,rg=joining?1.0f:0.906f,rb=1.0f;
    const float reticleAlpha=0.98f*clampf(state.hud.crosshairOpacity,0.0f,1.0f);
    const auto rotateCenter=[&](float x,float y){return Vec3{cx+x*std::cos(angle)-y*std::sin(angle),cy+x*std::sin(angle)+y*std::cos(angle),0};};
    Vec3 center=rotateCenter(0,-spread); rotatedQuad(center.x,center.y,thick,arm,angle,rr,rg,rb,reticleAlpha);
    center=rotateCenter(0,spread); rotatedQuad(center.x,center.y,thick,arm,angle,rr,rg,rb,reticleAlpha);
    center=rotateCenter(-spread,0); rotatedQuad(center.x,center.y,arm,thick,angle,rr,rg,rb,reticleAlpha);
    center=rotateCenter(spread,0); rotatedQuad(center.x,center.y,arm,thick,angle,rr,rg,rb,reticleAlpha);

    if(state.uiPaused&&state.multiplayer.enabled&&!state.upgradeMenu.active){
        glPushMatrix();glScalef(menuUiScale,menuUiScale,1.0f);
        const float pw=360.0f,ph=116.0f,px=menuCanvasW-pw-12.0f,py=48.0f;
        quad(px,py,pw,ph,0.01f,0.03f,0.04f,0.16f);quad(px,py,pw,1,1,1,1,0.55f);quad(px,py+ph-1,pw,1,1,1,1,0.40f);quad(px,py,1,ph,1,1,1,0.42f);quad(px+pw-1,py,1,ph,1,1,1,0.42f);
        text("PAUSED",px+12,py+12,2.0f);const float pauseTilt=std::sin(state.time*2.4f)*0.018f,pulse=clampf(state.cinematic.textInteraction,0,1),buttonScale=2.45f+pulse*0.06f;rotatedQuad(px+pw*0.5f,py+63,pw-24,58,pauseTilt,0.16f,0.86f,1.0f,0.18f);text("RESUME",px+pw*0.5f-6*6*buttonScale*0.5f,py+54-3.5f*buttonScale,buttonScale,0.92f,1.0f,1.0f);
    }
    if(state.uiPaused&&state.multiplayer.enabled&&!state.upgradeMenu.active)glPopMatrix();

    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING);
}

void DesktopRenderer::drawDoorDataMosh(const GameState& state) const {
    if(state.doorTransition.active && !state.upgradeMenu.active)return;
    if(std::getenv("DB_ANAMORPHIC_TEST") && datamoshFrameReady_)return;


    if(!datamoshTexture_){
        glGenTextures(1,&datamoshTexture_);
        glBindTexture(GL_TEXTURE_2D,datamoshTexture_);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D,datamoshTexture_);
    if(!datamoshFrameReady_||datamoshWidth_!=width_||datamoshHeight_!=height_){
        glCopyTexImage2D(GL_TEXTURE_2D,0,GL_RGB,0,0,width_,height_,0);
        datamoshWidth_=width_;
        datamoshHeight_=height_;
        datamoshFrameReady_=true;
    }else{
        glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,width_,height_);
    }
    glGetFloatv(GL_PROJECTION_MATRIX,datamoshProjection_);
    glGetFloatv(GL_MODELVIEW_MATRIX,datamoshView_);
}

namespace {
// Reads back the fixed-function lighting state. Any GL error while reading marks
// the affected blocks unobserved instead of reporting stale or invented values.
lighting_evidence::GlFixedFunctionState observeGlFixedFunctionState(const char* capturePoint){
    using namespace lighting_evidence;
    GlFixedFunctionState gl{};
    while(glGetError()!=GL_NO_ERROR){}
    for(int i=0;i<GlLightCount;++i){
        GlLightState& light=gl.light[static_cast<std::size_t>(i)];const GLenum id=GL_LIGHT0+i;
        light.enabled=glIsEnabled(id)==GL_TRUE;
        glGetLightfv(id,GL_POSITION,light.position.data());glGetLightfv(id,GL_DIFFUSE,light.diffuse.data());glGetLightfv(id,GL_AMBIENT,light.ambient.data());
        glGetLightfv(id,GL_CONSTANT_ATTENUATION,&light.constantAttenuation);glGetLightfv(id,GL_LINEAR_ATTENUATION,&light.linearAttenuation);glGetLightfv(id,GL_QUADRATIC_ATTENUATION,&light.quadraticAttenuation);
    }
    gl.lights={glGetError()==GL_NO_ERROR,capturePoint};
    glGetFloatv(GL_LIGHT_MODEL_AMBIENT,gl.globalAmbient.data());
    gl.globalAmbientBlock={glGetError()==GL_NO_ERROR,capturePoint};
    gl.fogEnabled=glIsEnabled(GL_FOG)==GL_TRUE;glGetFloatv(GL_FOG_COLOR,gl.fogColor.data());glGetFloatv(GL_FOG_DENSITY,&gl.fogDensity);
    gl.fogBlock={glGetError()==GL_NO_ERROR,capturePoint};
    gl.normalize=glIsEnabled(GL_NORMALIZE)==GL_TRUE;gl.lighting=glIsEnabled(GL_LIGHTING)==GL_TRUE;gl.colorMaterial=glIsEnabled(GL_COLOR_MATERIAL)==GL_TRUE;gl.depthTest=glIsEnabled(GL_DEPTH_TEST)==GL_TRUE;
    gl.flagsBlock={glGetError()==GL_NO_ERROR,capturePoint};
    return gl;
}
}

void DesktopRenderer::preparePhonePose(const GameState& state, bool bypass) const {
    framePhone_ = state.phoneTransform;
    framePhoneBodyScale_ = state.phoneVisual.bodyScale;
    framePhoneScreenScale_ = state.phoneVisual.screenScale;
    if (phonePoseHz_ == 0 || bypass) {
        phonePoseSample_.reset();
        return;
    }

    // Preserve the current interpolated heading. Hold only the local articulation.
    const Quat heading = quatNormalized({0.0f, framePhone_.orientation.y, 0.0f, framePhone_.orientation.w});
    const std::array<int, 2> room{state.roomSeed, state.roomIndex};
    const auto bucket = static_cast<std::int64_t>(std::floor(static_cast<double>(state.time) * phonePoseHz_ + 0.0001));
    const bool cut = !phonePoseSample_ || phonePoseSample_->room != room ||
        state.frame < phonePoseSample_->frame || bucket < phonePoseSample_->bucket ||
        lengthSq(lastPhonePosition_ - state.player.pos) > 4.0f;
    const bool landed = paperPhone_ && !cut && !lastPhoneGrounded_ && state.player.grounded;
    if (cut) paperLandingTime_ = -1.0f;
    if (landed) paperLandingTime_ = state.time;
    if (cut || landed || phonePoseSample_->bucket != bucket ||
        state.meleeVisual.actionSequence != phonePoseSample_->meleeSequence) {
        if (!phonePoseSample_ && paperPhone_)
            std::printf("PHONE_STYLE_ACTIVE paper-cutout hz=%d frame=%d menu_blend=%.6f\n",
                phonePoseHz_, state.frame, state.phoneDisplay.presentationBlend);
        const Quat inverseHeading = quatConjugate(heading);
        phonePoseSample_ = PhonePoseSample{room, state.frame, bucket, state.meleeVisual.actionSequence,
            rotate(inverseHeading, framePhone_.position - state.player.pos),
            inverseHeading * framePhone_.orientation, framePhoneBodyScale_, framePhoneScreenScale_,
            dot3(framePhone_.screenCenter - framePhone_.position, framePhone_.screenNormal)};
        if (paperPhone_) {
            // Keep the screen attached to the same paper cutout through each beat.
            const auto& melee = state.meleeVisual;
            const float landingAge = state.time - paperLandingTime_;
            Vec3 shape{1.08f, 1.0f, 0.38f};
            if (state.player.grounded && paperLandingTime_ >= 0 && landingAge < 0.23f)
                shape = landingAge < 0.12f ? Vec3{1.36f, 0.72f, 0.38f} : Vec3{0.96f, 1.12f, 0.38f};
            else if (melee.visualTimer > 0.0f || melee.airLungeLandingPending) {
                const float progress = 1.0f - clampf(melee.visualTimer / std::max(0.001f, melee.visualDuration), 0.0f, 1.0f);
                shape = progress < 0.18f ? Vec3{1.27f, 0.83f, 0.38f}
                    : progress < 0.76f || melee.airLungeLandingPending ? Vec3{0.87f, 1.31f, 0.38f}
                    : Vec3{1.18f, 0.92f, 0.38f};
            }
            auto& sample = *phonePoseSample_;
            if (state.player.grounded)
                sample.offset.y += PHONE_BODY_HEIGHT * sample.bodyScale.y * (shape.y - 1.0f) * 0.5f;
            sample.bodyScale = {sample.bodyScale.x * shape.x, sample.bodyScale.y * shape.y, sample.bodyScale.z * shape.z};
            sample.screenScale.x *= shape.x;
            sample.screenScale.y *= shape.y;
            sample.screenOffset *= shape.z;
        }
    }
    lastPhonePosition_ = state.player.pos;
    lastPhoneGrounded_ = state.player.grounded;
    phonePoseSample_->frame = state.frame;
    const auto& sample = *phonePoseSample_;
    framePhone_.position = state.player.pos + rotate(heading, sample.offset);
    framePhone_.orientation = quatNormalized(heading * sample.tilt);
    framePhone_.screenRight = rotate(framePhone_.orientation, {1,0,0});
    framePhone_.screenUp = rotate(framePhone_.orientation, {0,1,0});
    framePhone_.screenNormal = rotate(framePhone_.orientation, {0,0,1});
    framePhone_.screenCenter = framePhone_.position + framePhone_.screenNormal * sample.screenOffset;
    framePhoneBodyScale_ = sample.bodyScale;
    framePhoneScreenScale_ = sample.screenScale;
}

void DesktopRenderer::draw(const GameState& state,const DeveloperCodecState* codec) const {
    // The exponentially decaying menu blend need not reach exactly zero.
    // All passes use this draw's pose inputs. Mirrored instances only translate the result.
    constexpr float settledPhoneMenuBlend = 0.01f;
    const bool bypassPhonePose = !state.started || state.uiPaused || state.attractMode ||
        state.camera.firstPerson || !state.player.alive || state.player.downed || state.dead ||
        state.upgradeMenu.active || state.phoneDisplay.presentationBlend > settledPhoneMenuBlend || (codec && codec->open);
    preparePhonePose(state, bypassPhonePose);
    if(!bypassPhonePose && state.player.grounded &&
       !state.player.inSecretRoom && usesFieldIsland(state) &&
       state.player.pos.y-PHONE_BODY_HEIGHT*0.5f<=0.12f){
        const float z=state.player.pos.z-ROOM_DEPTH*std::floor(
            (state.player.pos.z+ROOM_DEPTH*0.5f)/ROOM_DEPTH);
        const float sink=PHONE_BODY_HEIGHT*0.40f*
            lava::immersion(state.roomSeed,state.roomIndex,
                            state.player.pos.x,z);
        framePhone_.position.y-=sink;
        framePhone_.screenCenter.y-=sink;
    }
    humanVerticesReady_.fill(false);
    if (enemyPoseTrace_) enemyPoseObservation_ = {};
    if (enemyPoseHz_ > 0) {
        const std::array<int, 2> room{state.roomSeed, state.roomIndex};
        const auto bucket = static_cast<std::int64_t>(std::floor(static_cast<double>(state.time) * enemyPoseHz_ + 0.0001));
        if (room != enemyPoseRoom_ || state.frame < enemyPoseLastFrame_ || bucket < enemyPoseBucket_)
            enemyPoseSamples_.fill({});
        for (std::size_t slot = 0; slot < state.targets.size(); ++slot)
            if (!state.targets[slot].alive || state.targets[slot].slurpable) enemyPoseSamples_[slot] = {};
        enemyPoseRoom_ = room;
        enemyPoseLastFrame_ = state.frame;
        enemyPoseBucket_ = bucket;
    }

    const std::array<int, 3> roomKey{state.roomSeed, state.roomIndex, state.slopeLab};
    if (roomPlanKey_ != roomKey) {
        roomPlan_ = room_environment::roomPlan(state.roomSeed, state.roomIndex);
        frameGroundFootprint_ = room_environment::roomGroundFootprint(roomPlan_, state.roomSeed, state.roomIndex);
        frameRoomGeometry_ = state.slopeLab
            ? room_environment::RoomGeometryCapacityPlan{}
            : room_environment::acceptedRoomGeometry(roomPlan_, state.roomSeed, state.roomIndex, ROOM_COLLIDER_COUNT);
        roomPlanKey_ = roomKey;
    }
    const auto& plan = roomPlan_;
    updateCoastalWater(state,plan);
    ++fpsFrames;const auto now=std::chrono::steady_clock::now();const float elapsed=std::chrono::duration<float>(now-fpsWindowStart).count();if(elapsed>=0.5f){displayedFps=fpsFrames/elapsed;fpsFrames=0;fpsWindowStart=now;}
    const auto atmosphere=resolvedAtmosphere(state);
    // The screen is an always-on physical object, not an effect that only
    // exists while attacking. Its idle floor is deliberately modest in day
    // light but keeps the phone present in night and sealed-room lighting.
    const float phoneIllumination=0.16f+state.phoneDisplay.localLightIntensity*0.58f+state.vacuum.power*0.42f+state.energy.dischargePositionAmount;
    const auto atmosphereInputs=render_contract::effectiveAtmosphereInputs(lightingControl_,{state.time,state.roomIndex,phoneIllumination});
    auto lightRig=room_lighting::roomLightRig(plan.setting,plan.form);
    const bool openSky=plan.setting!=room_environment::RoomSetting::Sterile;
    const auto resolvedSun=render_contract::resolveSunState(atmosphereInputs.time,openSky,lightRig.sunDirection);
    lightRig.sunDirection=resolvedSun.direction;
    const float objectiveProgress=state.requiredSouls>0?static_cast<float>(state.depositedSouls)/static_cast<float>(state.requiredSouls):0.0f;
    float captureActivity=0.0f;Vec3 capturePosition=state.phoneTransform.screenCenter;
    for(const auto& target:state.targets)if(target.alive&&target.slurpable){const float activity=clampf(std::max({target.vacuumPullAmount,target.soulVisual.latchAmount*0.72f,target.ingestProgress}),0.0f,1.0f);if(activity>captureActivity){captureActivity=activity;capturePosition=target.pos+Vec3{0,0.57f+target.soulVisual.verticalOffset,0};}}
    float completionAfterglow=0.0f,completionWeight=0.0f;Vec3 completionPosition{};
    for(const auto& particle:state.particles)if(particle.life>0.0f&&particle.maxLife>0.0f&&particle.material==ParticleMaterial::SignalResidue){
        const float age=particle.maxLife-particle.life;
        const float fresh=clampf(1.0f-age/1.15f,0.0f,1.0f);
        if(fresh>0.0f){completionAfterglow=std::max(completionAfterglow,fresh);completionPosition+=particle.pos*fresh;completionWeight+=fresh;}
    }
    if(captureActivity<=0.001f&&completionWeight>0.001f)capturePosition=completionPosition*(1.0f/completionWeight);
    const auto lightingResponse=scene_lighting_response::resolve({state.vacuum.power,state.energy.dischargePositionAmount,state.environmentVisual.latestShotAge,state.hud.criticalHitPulse,objectiveProgress,state.roomClear,captureActivity,completionAfterglow});
    const bool menuPresentation=!render_contract::allowsMappedSceneShadows(
        state.started,state.dead,state.cinematic.introActive,state.multiplayer.enabled,
        state.upgradeMenu.active,state.attractMode);
    auto shadowQuality=render_contract::resolveShadowQuality(shadowControl_,state.localSettings.graphicsPreset,state.localSettings.shadows,true);
    const auto requestedShadowQuality=shadowQuality;
    const bool mappedRequested=shadowQuality!=render_contract::ShadowQuality::Off;
    const float fixtureShadowTileOrigin=static_cast<float>(state.topology.currentTileIndex)*ROOM_DEPTH;
    auto localShadowSource=room_lighting::primaryLocalShadowSource(lightRig,fixtureShadowTileOrigin,state.player.pos.z);
    if(localShadowSource.enabled&&((lightingControl_.localLightMask&(1u<<localShadowSource.lightIndex))==0||lightingControl_.localLightIntensity[static_cast<std::size_t>(localShadowSource.lightIndex)]<=0.001f))localShadowSource.enabled=false;
    const bool directionalShadow=mappedRequested&&resolvedSun.castsDirectionalShadows&&!menuPresentation&&renderShadowDepth(state,plan,lightingResponse,resolvedSun.direction,shadowQuality);
    const bool localFixtureShadow=mappedRequested&&!directionalShadow&&!menuPresentation&&renderLocalShadowDepth(state,plan,lightingResponse,localShadowSource,shadowQuality);
    const bool mappedReady=directionalShadow||localFixtureShadow;
    // A failed mapped request must not silently activate a different shadow
    // implementation. That made lighting ablations change two causal variables
    // and allowed octagonal ground shadows to reappear during mapped-shadow work.
    if(mappedRequested&&!mappedReady)shadowQuality=render_contract::ShadowQuality::Off;
    const float mappedStrength=(localFixtureShadow?(requestedShadowQuality==render_contract::ShadowQuality::MappedPretty?0.62f:0.52f):(requestedShadowQuality==render_contract::ShadowQuality::MappedPretty?0.38f:0.31f)*resolvedSun.daylight)*shadowControl_.strengthScale;
    shadowObservation_={};shadowObservation_.requested=requestedShadowQuality;shadowObservation_.effective=shadowQuality;shadowObservation_.mappedRequested=mappedRequested;shadowObservation_.mappedReady=mappedReady;shadowObservation_.directional=directionalShadow;shadowObservation_.localFixture=localFixtureShadow;shadowObservation_.supported=shadowMapSupported_;shadowObservation_.sourceIndex=localFixtureShadow?localShadowSource.lightIndex:-1;shadowObservation_.sourcePosition=localFixtureShadow?localShadowSource.worldPosition:Vec3{};shadowObservation_.resolution=mappedRequested?(shadowControl_.resolution>0?shadowControl_.resolution:render_contract::shadowMapResolution(requestedShadowQuality)):0;shadowObservation_.strength=mappedReady?mappedStrength:0.0f;shadowObservation_.coverage=mappedRequested?(localShadowSource.enabled?localShadowSource.coverage:render_contract::shadowCoverage(requestedShadowQuality))*shadowControl_.coverageScale:0.0f;shadowObservation_.biasFactor=shadowControl_.biasFactor;shadowObservation_.biasUnits=shadowControl_.biasUnits;shadowObservation_.projectionHash=mappedReady?shadowProjectionHash_:0;
    glClearColor(atmosphere.background.r,atmosphere.background.g,atmosphere.background.b,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    const Vec3 renderEye = applyCamera(state, static_cast<float>(width_)/static_cast<float>(height_));
    glEnable(GL_LIGHTING);glColorMaterial(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE);glEnable(GL_COLOR_MATERIAL);
    applyMaterial(semanticMaterial(SemanticSurface::Default));
    const float lightTileOrigin=static_cast<float>(state.topology.currentTileIndex)*ROOM_DEPTH;
    auto resolvedLighting=room_lighting::resolveSceneLighting(atmosphere,lightRig,lightingResponse,state.phoneTransform.screenCenter,state.environmentVisual.latestShotOrigin,lightTileOrigin,capturePosition);
    for(int i=0;i<3;++i){auto& light=resolvedLighting.localLights[static_cast<std::size_t>(i)];const bool enabled=(lightingControl_.localLightMask&(1u<<i))!=0;light.enabled=light.enabled&&enabled;if(light.enabled){const float scale=lightingControl_.localLightIntensity[static_cast<std::size_t>(i)];light.diffuse={light.diffuse.r*scale,light.diffuse.g*scale,light.diffuse.b*scale};}}
    const GLfloat ambient[]={resolvedLighting.ambient.r,resolvedLighting.ambient.g,resolvedLighting.ambient.b,1.0f};glLightModelfv(GL_LIGHT_MODEL_AMBIENT,ambient);
    applyLight(GL_LIGHT0,resolvedLighting.sun);applyLight(GL_LIGHT1,resolvedLighting.fill);applyLight(GL_LIGHT2,resolvedLighting.phone);
    for(int i=0;i<3;++i)applyLight(GL_LIGHT3+i,resolvedLighting.localLights[static_cast<std::size_t>(i)]);
    applyLight(GL_LIGHT6,resolvedLighting.shot);applyLight(GL_LIGHT7,resolvedLighting.exit);
    glEnable(GL_FOG);const GLfloat fogColor[]={resolvedLighting.fog.color.r,resolvedLighting.fog.color.g,resolvedLighting.fog.color.b,1.0f};glFogfv(GL_FOG_COLOR,fogColor);glFogi(GL_FOG_MODE,GL_EXP2);glFogf(GL_FOG_DENSITY,resolvedLighting.fog.density);
    glEnable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_LIGHTING); glEnable(GL_NORMALIZE);
    if (lightingObservationEnabled_) {
        // Observation point: every world-pass light is set; HUD and later passes have not touched GL state yet.
        // Rigs with CeilingFixtures disable the global sun/fill (GL_LIGHT0/1); the enabled flags record that.
        lightingObservation_={true,atmosphere,atmosphereInputs,lightRig,
            {state.vacuum.power,state.energy.dischargePositionAmount,state.environmentVisual.latestShotAge,state.hud.criticalHitPulse,objectiveProgress,state.roomClear},lightingResponse,
            observeGlFixedFunctionState("DesktopRenderer::draw:world-pass-lights-set")};
    }
    if(shadowControl_.geometryOnly){
        glDisable(GL_LIGHTING);glDisable(GL_FOG);glEnable(GL_DEPTH_TEST);drawShadowGeometry(state,plan,lightingResponse,requestedShadowQuality);glEnable(GL_FOG);glEnable(GL_LIGHTING);
        if(mappedReady&&shadowControl_.showDepthMap)drawShadowDepthMap();
        if(codec&&codec->open)drawDeveloperCodec(*codec);
        return;
    }
    const bool cheapVisuals=state.localSettings.graphicsPreset<=0;
    const auto actorVisible=[&](const Vec3& position){const Vec3 delta=position-state.camera.pos;const float maxDist=cheapVisuals?38.0f:55.0f;return lengthSq(delta)<maxDist*maxDist&&dot3(delta,state.camera.forward)>-8.0f;};
    if(openSky){
        const Vec3 forward=state.camera.forward;
        Vec3 right=normalized(cross3(forward,{0,1,0}));if(lengthSq(right)<0.01f)right={1,0,0};
        const Vec3 up=normalized(cross3(right,forward));
        const float distance=VisualIdentity::CameraFarPlane*0.88f;
        const float halfHeight=distance*0.70f,halfWidth=halfHeight*static_cast<float>(width_)/static_cast<float>(height_);
        const Vec3 center=state.camera.pos+forward*distance;
        const VisualColor zenith{
            clampf(atmosphere.background.r*0.44f+atmosphere.sun.r*0.10f,0.0f,1.0f),
            clampf(atmosphere.background.g*0.54f+atmosphere.sun.g*0.10f,0.0f,1.0f),
            clampf(atmosphere.background.b*0.72f+atmosphere.sun.b*0.10f,0.0f,1.0f)};
        const VisualColor horizon{
            clampf(atmosphere.background.r*0.74f+atmosphere.fog.r*0.26f+0.08f,0.0f,1.0f),
            clampf(atmosphere.background.g*0.78f+atmosphere.fog.g*0.22f+0.07f,0.0f,1.0f),
            clampf(atmosphere.background.b*0.86f+atmosphere.fog.b*0.14f+0.03f,0.0f,1.0f)};
        glDisable(GL_LIGHTING);glDisable(GL_FOG);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
        glBegin(GL_QUADS);
        glColor3f(zenith.r,zenith.g,zenith.b);glVertex3f((center-right*halfWidth+up*halfHeight).x,(center-right*halfWidth+up*halfHeight).y,(center-right*halfWidth+up*halfHeight).z);
        glColor3f(zenith.r,zenith.g,zenith.b);glVertex3f((center+right*halfWidth+up*halfHeight).x,(center+right*halfWidth+up*halfHeight).y,(center+right*halfWidth+up*halfHeight).z);
        glColor3f(horizon.r,horizon.g,horizon.b);glVertex3f((center+right*halfWidth-up*halfHeight).x,(center+right*halfWidth-up*halfHeight).y,(center+right*halfWidth-up*halfHeight).z);
        glColor3f(horizon.r,horizon.g,horizon.b);glVertex3f((center-right*halfWidth-up*halfHeight).x,(center-right*halfWidth-up*halfHeight).y,(center-right*halfWidth-up*halfHeight).z);
        glEnd();
        glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);glEnable(GL_FOG);glEnable(GL_LIGHTING);
    }
    // A restrained physical disc anchors the outdoor lighting. It is drawn as
    // part of the distant sky and is then naturally occluded by world geometry.
    if(openSky){
        const Vec3 celestial=normalized(lightRig.sunDirection);
        const float daylight=render_contract::celestialDaylight(atmosphereInputs.time);
        const bool sunAbove=celestial.y>-0.04f;
        const Vec3 direction=sunAbove?celestial:celestial*-1.0f;
        const Vec3 center=state.camera.pos+direction*82.0f;
        Vec3 right=normalized(cross3(state.camera.forward,{0,1,0}));if(lengthSq(right)<0.01f)right={1,0,0};
        const Vec3 up=normalized(cross3(right,state.camera.forward));
        const float radius=sunAbove?(1.65f+0.45f*(1.0f-daylight)):0.82f;
        const VisualColor color=sunAbove?atmosphere.sun:VisualColor{0.43f,0.52f,0.66f};
        glDisable(GL_LIGHTING);glDisable(GL_FOG);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glDepthMask(GL_FALSE);
        glBegin(GL_TRIANGLE_FAN);glColor4f(color.r,color.g,color.b,sunAbove?0.82f:0.42f);glVertex3f(center.x,center.y,center.z);
        constexpr int celestialSegments=28;for(int i=0;i<=celestialSegments;++i){const float a=2.0f*PI*static_cast<float>(i)/celestialSegments;const Vec3 edge=center+right*(std::cos(a)*radius)+up*(std::sin(a)*radius);glColor4f(color.r,color.g,color.b,0.0f);glVertex3f(edge.x,edge.y,edge.z);}glEnd();
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_FOG);glEnable(GL_LIGHTING);
    }
    const bool inheritSurface =
        shadowActiveTexture &&
        datamoshFrameReady_ &&
        (!state.upgradeMenu.active || std::getenv("DB_ANAMORPHIC_TEST")) &&
        (state.doorTransition.active || std::getenv("DB_ANAMORPHIC_TEST")) &&
        (state.localSettings.particles || state.localSettings.portalWindow);

    if(inheritSurface){
        float view[16],inverseView[16],oldVP[16],eyeToOld[16],projection[16];
        glGetFloatv(GL_MODELVIEW_MATRIX,view);
        invertRigidMatrix(view,inverseView);
        multiplyMatrix(datamoshProjection_,datamoshView_,oldVP);
        multiplyMatrix(oldVP,inverseView,eyeToOld);

        const float bias[16]={
            0.5f,0,0,0,
            0,0.5f,0,0,
            0,0,0.5f,0,
            0.5f,0.5f,0.5f,1
        };
        multiplyMatrix(bias,eyeToOld,projection);

        shadowActiveTexture(GL_TEXTURE1);
        glPushAttrib(GL_TEXTURE_BIT | GL_ENABLE_BIT);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D,datamoshTexture_);

        // Interpolate between inherited color modulation
        // and the ordinary illuminated surface.
        const float strength=std::getenv("DB_ANAMORPHIC_TEST")
            ? 1.0f : clampf(state.doorTransition.progress,0,1);
        const GLfloat amount[]={1-strength,1-strength,1-strength,1-strength};
        glTexEnvfv(GL_TEXTURE_ENV,GL_TEXTURE_ENV_COLOR,amount);
        glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_COMBINE);
        glTexEnvi(GL_TEXTURE_ENV,GL_COMBINE_RGB,GL_INTERPOLATE);
        glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE0_RGB,GL_PREVIOUS);
        glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE1_RGB,GL_TEXTURE);
        glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE2_RGB,GL_CONSTANT);
        glTexEnvi(GL_TEXTURE_ENV,GL_OPERAND2_RGB,GL_SRC_ALPHA);
        glTexEnvi(GL_TEXTURE_ENV,GL_OPERAND0_RGB,GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV,GL_OPERAND1_RGB,GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV,GL_COMBINE_ALPHA,GL_REPLACE);
        glTexEnvi(GL_TEXTURE_ENV,GL_SOURCE0_ALPHA,GL_PREVIOUS);
        glTexEnvi(GL_TEXTURE_ENV,GL_OPERAND0_ALPHA,GL_SRC_ALPHA);

        glMatrixMode(GL_TEXTURE);
        glPushMatrix();
        glLoadMatrixf(projection);
        glMatrixMode(GL_MODELVIEW);

        glPushMatrix();
        glLoadIdentity();
        const GLfloat planes[4][4]={
            {1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}
        };
        const GLenum coords[]={GL_S,GL_T,GL_R,GL_Q};
        const GLenum enables[]={
            GL_TEXTURE_GEN_S,GL_TEXTURE_GEN_T,
            GL_TEXTURE_GEN_R,GL_TEXTURE_GEN_Q
        };
        for(int i=0;i<4;++i){
            glTexGeni(coords[i],GL_TEXTURE_GEN_MODE,GL_EYE_LINEAR);
            glTexGenfv(coords[i],GL_EYE_PLANE,planes[i]);
            glEnable(enables[i]);
        }
        glPopMatrix();
        shadowActiveTexture(GL_TEXTURE0);
    }

    const bool framedIsland=usesFieldIsland(state)&&!state.player.inSecretRoom&&
        (plan.setting==room_environment::RoomSetting::Field||plan.setting==room_environment::RoomSetting::Coastal);
    DoorwayView doorwayView(renderEye,state.topology.currentTileIndex,false);
    for(int offset=-ROOM_VISUAL_HORIZON;offset<=ROOM_VISUAL_HORIZON;++offset){
        doorwayView.select(offset);
        drawRoomTile(state,plan,state.topology.currentTileIndex+offset,lightingResponse);
    }
    doorwayView.clear();

    if(inheritSurface){
        shadowActiveTexture(GL_TEXTURE1);
        glMatrixMode(GL_TEXTURE);
        glPopMatrix();
        glMatrixMode(GL_MODELVIEW);
        glPopAttrib();
        shadowActiveTexture(GL_TEXTURE0);
    }


    // The secret room is deliberately disconnected from the repeating corridor:
    // a tiny, cheap collection of boxes makes it feel like found backstage space.
    if(state.secretTv.available){
        const float knock=clampf(state.secretTv.knockPulse,0.0f,1.0f);
        const float breathe=0.04f+0.035f*std::sin(state.time*2.1f);
        const float push=knock*(0.10f+0.018f*std::sin(state.time*41.0f));
        const float alpha=(state.secretTv.broken?0.12f:0.25f)+knock*0.28f;
        const Vec3 wallCenter=state.secretTv.entrancePos+Vec3{0.0f,1.22f,0.0f};
        const Vec3 pushedCenter=wallCenter+state.secretTv.entranceNormal*push;
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
        drawBox(pushedCenter,{0.08f+push*0.42f,2.30f+breathe+knock*0.10f,2.20f+breathe+knock*0.08f},0,0,0,VisualIdentity::TvMembrane.r,VisualIdentity::TvMembrane.g,VisualIdentity::TvMembrane.b,alpha);
        if(knock>0.025f)drawBox(pushedCenter+state.secretTv.entranceNormal*(0.07f+push*0.5f),{0.03f,1.82f+knock*0.24f,1.72f+knock*0.20f},0,0,0,VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,0.18f*knock);
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);
    }
    if(state.player.inSecretRoom){
        drawBox({40.4f,-0.65f,0},{7.4f,1.30f,6.4f},0,0,0,VisualIdentity::SecretFloor.r,VisualIdentity::SecretFloor.g,VisualIdentity::SecretFloor.b);
        glPushAttrib(GL_ENABLE_BIT|GL_TEXTURE_BIT|GL_CURRENT_BIT);
        glEnable(GL_TEXTURE_2D);
        glDisable(GL_CULL_FACE);
        glBindTexture(GL_TEXTURE_2D,televisionTexture);
        const bool tvPbr=beginPbr(televisionTexture);
        drawStaticModel(televisionModelList,
            {42.36f,0.0f,0.0f},{1.35f,1.35f,1.35f},
            quaternionFromEulerXYZ(0,-1.5707963f,0));
        endPbr(tvPbr);
        glPopAttrib();
        float phoneProximity=0.0f;const Vec3 tvPosition{41.82f,0.78f,0};
        const auto includePhone=[&](const PlayerState& player,bool active){if(!active||!player.inSecretRoom)return;const float distance=length(player.pos-tvPosition);phoneProximity=std::max(phoneProximity,1.0f-clampf(distance/6.0f,0.0f,1.0f));};
        includePhone(state.player,true);if(state.multiplayer.enabled)for(const auto& peer:state.multiplayer.peers)includePhone(peer.player,peer.active);
        drawSecretTvScreen(state,phoneProximity);
        drawBox({41.35f,0.18f,-0.80f},{1.8f,0.055f,0.055f},0,0.18f,0,VisualIdentity::SecretCable.r,VisualIdentity::SecretCable.g,VisualIdentity::SecretCable.b);
        drawBox({41.45f,0.16f,0.76f},{2.1f,0.045f,0.045f},0,-0.22f,0,VisualIdentity::SecretCable.r,VisualIdentity::SecretCable.g,VisualIdentity::SecretCable.b);
    }

    const bool developerPhoneOverlay=false;
    const GLboolean phoneDepthWasEnabled=developerPhoneOverlay?glIsEnabled(GL_DEPTH_TEST):GL_FALSE;
    if(developerPhoneOverlay)glDisable(GL_DEPTH_TEST);
    if (developerPhoneOverlay || state.phoneVisual.visible || state.upgradeMenu.active || state.localSettings.terminalHeld) {
        const Vec3 phonePos=framePhone_.position;
        const auto& pv=state.phoneVisual;
        const Quat phoneOrientation=framePhone_.orientation;
        {const ScopedMaterial material(semanticMaterial(SemanticSurface::PhoneMetal,VisualIdentity::PhoneBody));
        drawStaticModel(phoneModelList_,phonePos,framePhoneBodyScale_,phoneOrientation);}
        const float glow=std::min(1.0f,0.45f+pv.screenGlow*0.36f);
        {const ScopedMaterial material(semanticMaterial(SemanticSurface::PhoneGlass,{VisualIdentity::PhoneEmission.r*glow,VisualIdentity::PhoneEmission.g*glow,VisualIdentity::PhoneEmission.b*glow}));
        drawBox(framePhone_.screenCenter,{PHONE_SCREEN_WIDTH*PHONE_DISPLAY_INSET_X*framePhoneScreenScale_.x,PHONE_SCREEN_HEIGHT*PHONE_DISPLAY_INSET_Y*framePhoneScreenScale_.y,PHONE_SCREEN_DEPTH*0.30f},phoneOrientation,VisualIdentity::PhoneEmission.r*glow,VisualIdentity::PhoneEmission.g*glow,VisualIdentity::PhoneEmission.b*glow);}
        if(developerPhoneOverlay||(state.phoneDisplay.mode!=PhoneDisplayMode::Off&&state.phoneDisplay.mode!=PhoneDisplayMode::Death))
            drawPhoneDisplayTexture(state, nullptr);
        const float idleScreenAura=0.055f+(openSky?1.0f-render_contract::celestialDaylight(atmosphereInputs.time):0.42f)*0.085f;
        glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glDepthMask(GL_FALSE);
        drawBox(framePhone_.screenCenter+framePhone_.screenNormal*0.010f,{PHONE_SCREEN_WIDTH*PHONE_DISPLAY_INSET_X*framePhoneScreenScale_.x*1.055f,PHONE_SCREEN_HEIGHT*PHONE_DISPLAY_INSET_Y*framePhoneScreenScale_.y*1.035f,PHONE_SCREEN_DEPTH*0.18f},phoneOrientation,state.phoneDisplay.emissionColor.x,state.phoneDisplay.emissionColor.y,state.phoneDisplay.emissionColor.z,idleScreenAura);
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);
        const float captureAura=clampf(pv.captureContactAmount*0.72f+std::max(0.0f,pv.ingestBulge)*0.58f+captureActivity*0.34f+completionAfterglow*0.42f,0.0f,1.0f);
        if(captureAura>0.015f){glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glDepthMask(GL_FALSE);const float pulse=0.92f+0.08f*std::sin(state.time*24.0f);drawBox(framePhone_.screenCenter+framePhone_.screenNormal*0.012f,{PHONE_SCREEN_WIDTH*PHONE_DISPLAY_INSET_X*framePhoneScreenScale_.x*(1.04f+captureAura*0.12f)*pulse,PHONE_SCREEN_HEIGHT*PHONE_DISPLAY_INSET_Y*framePhoneScreenScale_.y*(1.03f+captureAura*0.10f)*pulse,PHONE_SCREEN_DEPTH*0.22f},phoneOrientation,VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,0.14f+captureAura*0.24f);glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);}
    }
    if(developerPhoneOverlay&&phoneDepthWasEnabled)glEnable(GL_DEPTH_TEST);
    if(state.multiplayer.enabled)for(const auto& peer:state.multiplayer.peers)if(peer.active&&peer.playerId!=state.multiplayer.localPlayerId&&peer.player.alive){
        const auto& pv=peer.phoneVisual;
        {const ScopedMaterial material(semanticMaterial(SemanticSurface::PhoneMetal,{0.32f,0.86f,1.0f}));
        drawStaticModel(phoneModelList_,peer.phoneTransform.position,pv.bodyScale,peer.phoneTransform.orientation);}
        {const ScopedMaterial material(semanticMaterial(SemanticSurface::PhoneGlass,{0.05f,0.55f,0.78f}));
        drawBox(peer.phoneTransform.screenCenter,{PHONE_SCREEN_WIDTH*PHONE_DISPLAY_INSET_X,PHONE_SCREEN_HEIGHT*PHONE_DISPLAY_INSET_Y,PHONE_SCREEN_DEPTH*0.30f},peer.phoneTransform.orientation,0.05f,0.55f,0.78f);}
    }

    const MeleeVisualState& melee=state.meleeVisual;
    if(melee.visualTimer>0.0f && !melee.locomotionLunge){
        const float t=1.0f-clampf(melee.visualTimer/std::max(0.001f,melee.visualDuration),0.0f,1.0f);
        const float fade=1.0f-t, hitBoost=melee.visualHit?1.25f:0.72f;
        glDisable(GL_LIGHTING); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        const Quat slashQ=quatAxisAngle({0,1,0},state.player.yaw)*quatAxisAngle({1,0,0},PI*0.5f)*quatAxisAngle({0,0,1},-PI*0.28f+t*PI*1.15f);
        fxRibbon(melee.origin+melee.direction*(0.66f+0.22f*t),slashQ,{(0.75f+t*0.72f)*hitBoost,(0.75f+t*0.72f)*hitBoost,1},0,PI*1.35f,24,0.494f,0.546f,VisualIdentity::ElectricMagenta.r,VisualIdentity::ElectricMagenta.g,VisualIdentity::ElectricMagenta.b,fade*0.66f);
        const Vec3 delta=melee.impact-melee.origin; const float len=std::max(0.3f,length(delta));
        const Vec3 mid=melee.origin+delta*0.46f; const float yaw=std::atan2(delta.x,delta.z); const float pitch=-std::asin(clampf(delta.y/std::max(len,0.001f),-1.0f,1.0f));
        const Quat streakQ=quatAxisAngle({0,1,0},yaw)*quatAxisAngle({1,0,0},pitch);
        fxStreak(mid,streakQ,len*(0.70f+std::sin(t*PI)*0.18f),0.11f*(1+std::sin(t*PI)*1.2f),VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,fade*0.44f);
        fxRibbon(melee.impact,{}, {(0.45f+t*1.45f)*hitBoost,(0.45f+t*1.45f)*hitBoost,1},0,PI*2,24,0.318f,0.362f,VisualIdentity::AcidChartreuse.r,VisualIdentity::AcidChartreuse.g,VisualIdentity::AcidChartreuse.b,melee.visualHit?fade*0.82f:fade*0.24f);
        glDisable(GL_BLEND); glEnable(GL_LIGHTING);
    }

    struct TranslucentSoulDraw { Vec3 center; Vec3 scale; float pitch,yaw,roll; VisualColor color; float opacity; float distanceSquared; int tileOffset; };
    std::array<TranslucentSoulDraw,TARGET_COUNT*3+CAPTURE_COUNT*(2*ROOM_VISUAL_HORIZON+1)+BULLET_COUNT> translucentSouls{};
    int translucentSoulCount=0;
    const auto queueGlass=[&](const Vec3& center,const Vec3& scale,float pitch,float yaw,float roll,
                              const VisualColor& color,float opacity,int tileOffset){
        const Vec3 delta=center-state.camera.pos;
        translucentSouls[translucentSoulCount++]={center,scale,pitch,yaw,roll,color,opacity,lengthSq(delta),tileOffset};
    };
    const float tileOrigin=static_cast<float>(state.topology.currentTileIndex)*ROOM_DEPTH;
    for(int offset=-1;offset<=1;++offset)for (std::size_t slot = 0; slot < state.targets.size(); ++slot) {
        if (!state.targets[slot].alive) continue;
        auto target = state.targets[slot];
        Vec3 p=target.pos; p.z=tileOrigin+static_cast<float>(offset)*ROOM_DEPTH+(target.pos.z-std::floor((target.pos.z+ROOM_DEPTH*0.5f)/ROOM_DEPTH)*ROOM_DEPTH);
        if(!actorVisible(p))continue;
        doorwayView.select(offset);
        const float mirrorShift=p.z-target.pos.z;
        target.tetherAnchor.z+=mirrorShift;target.tetherDestination.z+=mirrorShift;target.latchPoint.z+=mirrorShift;
        target.pos = p;
        if (!target.slurpable) {
            drawHumanModel(target,state.time,plan.setting,slot);
        }
        if (target.slurpable && target.soulCubeAmount > 0.001f) {
            const auto& sv=target.soulVisual;
            if (!sv.visible) continue;
            const Vec3 soulCenter=p+Vec3{0,0.57f+sv.verticalOffset,0};
            drawSoulFlesh(target,soulCenter);
            const float cube=0.72f*0.78f*target.scale*sv.morphScale;
            const VisualColor prismColor={sv.color.r*0.48f+VisualIdentity::SoulPrism.r*0.52f,sv.color.g*0.48f+VisualIdentity::SoulPrism.g*0.52f,sv.color.b*0.48f+VisualIdentity::SoulPrism.b*0.52f};
            const float readableShellOpacity=clampf(sv.shellOpacity/0.68f,0.06f,1.0f)*target.soulCubeAmount;
            queueGlass(soulCenter,{cube*sv.scale.x,cube*sv.scale.y,cube*sv.scale.z},0,sv.rotationY,0,prismColor,readableShellOpacity,offset);
        }
        // Let the final startled utterance bridge the physical body and its
        // newly exposed data substrate instead of vanishing on the kill tick.
        drawEnemyReactionBillboard(state,target);
    }
    doorwayView.clear();
    if(mappedReady){
        applyMappedShadow(state,plan,lightingResponse,shadowQuality,mappedStrength,framedIsland?&renderEye:nullptr);
        if(shadowControl_.showDepthMap)drawShadowDepthMap();
    }
    for(int offset=-ROOM_VISUAL_HORIZON;offset<=ROOM_VISUAL_HORIZON;++offset)for (int captureIndex=0;captureIndex<state.requiredSouls;++captureIndex) {
        doorwayView.select(offset);
        const auto& capture=state.captures[captureIndex];
        Vec3 p=capture.pos; p.z+=tileOrigin+static_cast<float>(offset)*ROOM_DEPTH;
        drawBox(p+Vec3{0,0,-0.04f},{0.72f,0.72f,0.06f},0,0,0,VisualIdentity::MetallicTeal.r*0.74f,VisualIdentity::MetallicTeal.g*0.74f,VisualIdentity::MetallicTeal.b*0.74f);
        drawBox(p,{0.52f,0.52f,0.08f},0,0,0,0.02f,0.03f,0.04f);
        if(capture.filled) queueGlass(p+Vec3{0,0,0.12f},{0.36f,0.36f,0.36f},state.time*1.5f,state.time*2.0f,state.time,VisualIdentity::SoulBase,1.0f,offset);
    }
    doorwayView.clear();
    // Captured and released souls use the same prepared solid material.
    for (const auto& bullet:state.bullets) if (bullet.alive) {
        const float size=0.72f*1.12f*(bullet.brute?1.7f:1.0f);
        queueGlass(bullet.pos,{size,size,size},bullet.spin*1.2f,bullet.spin*1.7f,bullet.spin*0.9f,VisualIdentity::SoulBase,1.0f,
            static_cast<int>(std::floor((bullet.pos.z+ROOM_DEPTH*.5f)/ROOM_DEPTH))-state.topology.currentTileIndex);
    }
    std::sort(translucentSouls.begin(),translucentSouls.begin()+translucentSoulCount,[](const auto& a,const auto& b){return a.distanceSquared>b.distanceSquared;});
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    // Draw one camera-facing surface of each convex shell. With culling
    // disabled, several cube faces compound alpha and produce false opacity.
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
    // Baked environment reflection on one glass surface, using the existing
    // fixed-function sphere-map coordinates. No extra interior geometry.
    glPushAttrib(GL_ENABLE_BIT|GL_TEXTURE_BIT|GL_CURRENT_BIT);
    glDisable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D,soulGlassTexture_);
    glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_MODULATE);
    glTexGeni(GL_S,GL_TEXTURE_GEN_MODE,GL_SPHERE_MAP);
    glTexGeni(GL_T,GL_TEXTURE_GEN_MODE,GL_SPHERE_MAP);
    glEnable(GL_TEXTURE_GEN_S);glEnable(GL_TEXTURE_GEN_T);
    for(int i=0;i<translucentSoulCount;++i){
        const auto& soul=translucentSouls[i];
        doorwayView.select(soul.tileOffset);
        glPushMatrix();
        glTranslatef(soul.center.x,soul.center.y,soul.center.z);
        glRotatef(soul.yaw*180.0f/PI,0,1,0);
        glRotatef(soul.pitch*180.0f/PI,1,0,0);
        glRotatef(soul.roll*180.0f/PI,0,0,1);
        glScalef(soul.scale.x,soul.scale.y,soul.scale.z);
        // Reflections already contain their light response; do not grade
        // them a second time as if they were a diffuse painted surface.
        glColor4f(.82f+.18f*soul.color.r,.90f+.10f*soul.color.g,
                  .88f+.12f*soul.color.b,soul.opacity);
        glCallList(soulGlassModelList_);
        glPopMatrix();
    }
    doorwayView.clear();
    glPopAttrib();
    glDisable(GL_CULL_FACE); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    for(const auto& flower:state.flowers) if(flower.active){
        for(int offset=-ROOM_VISUAL_HORIZON;offset<=ROOM_VISUAL_HORIZON;++offset){
            doorwayView.select(offset);
            const Vec3 center{flower.pos.x,flower.pos.y,flower.pos.z+static_cast<float>(state.topology.currentTileIndex+offset)*ROOM_DEPTH};
            constexpr char flowerGlyphs[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
            const unsigned int phase=static_cast<unsigned int>(state.time*3.0f),positionHash=static_cast<unsigned int>(std::abs(flower.pos.x)*97.0f+std::abs(flower.pos.z)*193.0f)+static_cast<unsigned int>(state.roomIndex)*17u;
            unsigned int symbolHash=(phase+positionHash)*1664525u+1013904223u;
            const bool functionFlower=flower.function!=FunctionId::None;
            const auto& glyph=spatialSourceGlyph(
                functionFlower?'F':flowerGlyphs[(symbolHash>>16)%36u]);
            const Vec3 toCamera=normalized(state.camera.pos-center);const Vec3 glyphRight=normalized(cross3({0,1,0},toCamera));const Vec3 glyphUp=normalized(cross3(toCamera,glyphRight));const float glyphYaw=std::atan2(toCamera.x,toCamera.z);
            glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
            glEnable(GL_CULL_FACE);glCullFace(GL_BACK);
            drawBox(center,{0.72f,0.72f,0.72f},0,flower.rotationY,0,functionFlower?0.12f:VisualIdentity::Flower.r,
                functionFlower?0.85f:VisualIdentity::Flower.g,
                functionFlower?1.0f:VisualIdentity::Flower.b,0.36f);
            glDisable(GL_CULL_FACE);glDepthMask(GL_TRUE);glDisable(GL_BLEND);
            drawBox(center,{0.29f,0.29f,0.29f},flower.rotationY*0.42f,-flower.rotationY*0.61f,0,VisualIdentity::FlowerCore.r,VisualIdentity::FlowerCore.g,VisualIdentity::FlowerCore.b);
            glDisable(GL_LIGHTING);
            glBegin(GL_QUADS);
            for(int row=0;row<20;++row)for(int col=0;col<12;++col){
                const float ink=glyph[row*12+col]/255.0f;
                if(ink<0.25f)continue;
                const Vec3 p=center+toCamera*0.375f+
                    glyphRight*((col+0.5f-6.0f)*0.36f/12.0f)+
                    glyphUp*((10.0f-row-0.5f)*0.504f/20.0f);
                const Vec3 rx=glyphRight*(0.18f/12.0f);
                const Vec3 uy=glyphUp*(0.252f/20.0f);
                glColor4f(0.94f*ink,ink,0.86f*ink,1.0f);
                for(const Vec3& q:{p-rx-uy,p+rx-uy,p+rx+uy,p-rx+uy})
                    glVertex3f(q.x,q.y,q.z);
            }
            glEnd();
            glEnable(GL_LIGHTING);
        }
    }
    doorwayView.clear();
    if(completionAfterglow>0.015f&&completionWeight>0.001f){
        const float release=1.0f-completionAfterglow;
        const float span=0.34f+release*0.82f;
        const Vec3 echoCenter=capturePosition+Vec3{0,0.035f-release*0.08f,0};
        glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE);glDepthMask(GL_FALSE);
        drawBox(echoCenter,{span,0.018f,span},0,release*PI*0.30f,0,VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,completionAfterglow*0.16f);
        drawBox(echoCenter,{span*0.64f,0.022f,span*0.64f},0,-release*PI*0.46f,0,VisualIdentity::ElectricMagenta.r,VisualIdentity::ElectricMagenta.g,VisualIdentity::ElectricMagenta.b,completionAfterglow*0.11f);
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);glEnable(GL_LIGHTING);
    }
    if(state.localSettings.particles)for(const auto& particle:state.particles) if(particle.life>0.0f) {
        const float t=particle.maxLife>0.0f?clampf(particle.life/particle.maxLife,0.0f,1.0f):0.0f;
        const float size=particle.size*t;
        const VisualColor color=particleMaterialColor(particle.material,plan.setting,t);
        if(particle.material==ParticleMaterial::SignalResidue&&particleSurfaceSettled(particle)){
            const float spread=std::max(0.035f,size);
            const unsigned int seed=(static_cast<unsigned int>(std::fabs(particle.pos.x)*7919.0f)^
                static_cast<unsigned int>(std::fabs(particle.pos.z)*4733.0f)^
                static_cast<unsigned int>(std::fabs(particle.pos.y)*104729.0f))*2654435761u;
            auto hashf=[seed](unsigned int salt){
                unsigned int h=(seed^(salt*2246822519u))*3266489917u;h^=h>>15;h*=2654435761u;h^=h>>13;
                return static_cast<float>(h&0xFFFFu)/65535.0f;
            };
            const float baseRotation=hashf(1u)*PI*2.0f;
            const float dr=color.r*0.30f,dg=color.g*0.22f,db=color.b*0.34f;
            const Vec3 surfaceNormal=particleSurfaceNormal(particle);
            Vec3 tangent=cross3(std::abs(surfaceNormal.y)>0.92f?Vec3{1,0,0}:Vec3{0,1,0},surfaceNormal);
            tangent=normalized(tangent);const Vec3 bitangent=normalized(cross3(surfaceNormal,tangent));
            const Vec3 tiltAxis=normalized(cross3(Vec3{0,1,0},surfaceNormal));
            const float tiltAngle=std::acos(clampf(surfaceNormal.y,-1.0f,1.0f));
            const Quat tilt=lengthSq(tiltAxis)>0.0001f?quatAxisAngle(tiltAxis,tiltAngle):Quat{};
            // irregular dark fluid stain: several overlapping, unevenly sized lobes
            const int lobeCount=4;
            for(int lobe=0;lobe<lobeCount;++lobe){
                const float lobeAngle=baseRotation+static_cast<float>(lobe)*(PI*0.5f)+(hashf(10u+static_cast<unsigned int>(lobe))-0.5f)*1.1f;
                const float lobeRadius=spread*(0.30f+0.55f*hashf(20u+static_cast<unsigned int>(lobe)));
                const Vec3 lobeOffset=tangent*(std::cos(lobeAngle)*lobeRadius)
                    +bitangent*(std::sin(lobeAngle)*lobeRadius)+surfaceNormal*0.005f;
                const float lobeW=spread*(0.95f+0.65f*hashf(30u+static_cast<unsigned int>(lobe)));
                const float lobeD=spread*(0.75f+0.60f*hashf(40u+static_cast<unsigned int>(lobe)));
                const Quat orientation=quatAxisAngle(surfaceNormal,lobeAngle)*tilt;
                drawBox(particle.pos+lobeOffset,{lobeW,0.010f,lobeD},orientation,dr,dg,db,0.70f*t);
            }
            // restrained embedded signal fragments: small, dim glints, not a bright emblem
            const int glintCount=3;
            for(int g=0;g<glintCount;++g){
                const float glintAngle=baseRotation*1.7f+hashf(50u+static_cast<unsigned int>(g))*PI*2.0f;
                const float glintRadius=spread*0.4f*hashf(60u+static_cast<unsigned int>(g));
                const Vec3 glintOffset=tangent*(std::cos(glintAngle)*glintRadius)
                    +bitangent*(std::sin(glintAngle)*glintRadius)+surfaceNormal*0.011f;
                const float glintSize=spread*(0.12f+0.10f*hashf(70u+static_cast<unsigned int>(g)));
                const Quat orientation=quatAxisAngle(surfaceNormal,glintAngle)*tilt;
                drawBox(particle.pos+glintOffset,{glintSize,0.006f,glintSize},orientation,color.r,color.g,color.b,0.38f*t);
            }
        } else {
            drawBox(particle.pos,{size,size,size},particle.life*8.0f,particle.life*4.0f,particle.life*6.0f,color.r,color.g,color.b,(particle.material==ParticleMaterial::Environment?0.82f*t:0.9f));
        }
    }

    if(codec&&codec->showColliders){
        glPushAttrib(GL_ENABLE_BIT | GL_POLYGON_BIT | GL_LINE_BIT | GL_CURRENT_BIT);
        glDisable(GL_LIGHTING);glDisable(GL_CULL_FACE);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);glLineWidth(2.0f);
        const float z0=static_cast<float>(state.topology.currentTileIndex)*ROOM_DEPTH;
        for(int i=0;i<state.roomColliderCount;++i){const auto& c=state.roomColliders[i];drawBox({c.center.x,c.center.y,z0+c.center.z},{c.width,c.height,c.depth},0,0,0,VisualIdentity::ElectricMagenta.r,VisualIdentity::ElectricMagenta.g,VisualIdentity::ElectricMagenta.b);}
        glPopAttrib();
    }

    if(hudVisible_ &&
       state.hud.energyTicker[0] &&
       state.time<state.hud.energyTickerUntil){

        static float lastUntil=-1.0f;
        static int lastSeed=0;
        static Vec3 origin{},right{},up{},normal{};

        const float until=state.hud.energyTickerUntil;
        const float age=clampf(
            1.05f-(until-state.time),0.0f,1.05f);

        if(lastUntil!=until || lastSeed!=state.roomSeed){
            lastUntil=until;
            lastSeed=state.roomSeed;

            normal=normalized(state.camera.forward)*-1.0f;
            right=normalized(cross3({0,1,0},normal));
            if(lengthSq(right)<0.01f)right={1,0,0};
            up=normalized(cross3(normal,right));

            origin=state.camera.pos+
                state.camera.forward*2.2f+
                up*0.32f;
        }

        const char* message=state.hud.energyTicker.data();
        const int count=static_cast<int>(std::strlen(message));

        const float height=0.115f;
        const float advance=height*0.67f;
        const float cellX=height*0.60f/12.0f;
        const float cellY=height/20.0f;
        const float thickness=0.009f;

        const float impulse=age*std::exp(-age*12.0f)*12.0f;
        const float dissolve=clampf((1.05f-age)/0.24f,0,1);

        const int type=state.hud.energyTickerType;
        const VisualColor color=type==1?VisualIdentity::Copper:
            (type==0?VisualIdentity::SignalGreen:
                     VisualIdentity::ElectricCyan);

        glPushAttrib(GL_ENABLE_BIT|GL_CURRENT_BIT|
                     GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);

        glEnable(GL_DEPTH_TEST);
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_LIGHTING);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);

        const auto vertex=[](const Vec3& p){
            glVertex3f(p.x,p.y,p.z);
        };

        glBegin(GL_QUADS);


        float totalWidth=0;
        for(int i=0;i<count;++i)
            totalWidth+=spatialFontGlyph(message[i]).advance;

        const float fontSize=0.19f;
        float pen=-totalWidth*fontSize*0.5f;

        for(int i=0;i<count;++i){
            const auto& glyph=spatialFontGlyph(message[i]);
            const float phase=i*1.618f;
            const Vec3 center=origin+
                right*(pen*(1.0f+impulse*0.18f))+
                up*(age*0.16f+
                    std::sin(age*5.0f+phase)*0.006f+
                    impulse*std::sin(phase)*0.045f);

            for(const auto& run:glyph.runs){
                const Vec3 a=center+
                    right*(run.x*fontSize)+
                    up*(run.y*fontSize);
                const Vec3 b=a+right*(run.w*fontSize);
                const Vec3 c=b-up*(run.h*fontSize);
                const Vec3 d=a-up*(run.h*fontSize);
                const Vec3 depth=normal*thickness;

                glColor4f(color.r,color.g,color.b,dissolve);
                vertex(a);vertex(b);vertex(c);vertex(d);
                vertex(a-depth);vertex(d-depth);
                vertex(c-depth);vertex(b-depth);

                glColor4f(color.r*0.48f,color.g*0.48f,
                          color.b*0.48f,dissolve);
                vertex(a);vertex(d);
                vertex(d-depth);vertex(a-depth);
                vertex(b);vertex(b-depth);
                vertex(c-depth);vertex(c);
                vertex(a);vertex(a-depth);
                vertex(b-depth);vertex(b);
                vertex(d);vertex(c);
                vertex(c-depth);vertex(d-depth);
            }
            pen+=glyph.advance*fontSize;
        }

        glEnd();
        glPopAttrib();
    }

    if(hudVisible_)drawHud(state);
    if(state.localSettings.particles||state.localSettings.portalWindow)
        drawDoorDataMosh(state);

    if(codec&&codec->open)drawDeveloperCodec(*codec);
    glFlush();
}

void DesktopRenderer::drawDeveloperCodec(const DeveloperCodecState& codec) const{
    glDisable(GL_DEPTH_TEST);glDisable(GL_LIGHTING);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();const float deckScale=DeveloperDeckLayout::scale(width_,height_);
    const float logicalW=width_/deckScale,logicalH=height_/deckScale;
    glOrtho(0,logicalW,logicalH,0,-1,1);glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();
    const auto quad=[](float x,float y,float w,float h,float r,float g,float b,float a){glColor4f(r,g,b,a);glBegin(GL_QUADS);glVertex2f(x,y);glVertex2f(x+w,y);glVertex2f(x+w,y+h);glVertex2f(x,y+h);glEnd();};
    const auto text=[](const std::string& value,float x,float y,float scale,
        float r=1.0f,float g=1.0f,float b=1.0f,float a=0.94f){
        sourceSansText(value,x,y,scale,r,g,b,a);
    };

    const float w=1120.0f,h=610.0f,x=(logicalW-w)*0.5f,y=(logicalH-h)*0.5f;
    quad(x,y,w,h,0.005f,0.012f,0.016f,0.96f);quad(x,y,w,3,VisualIdentity::ElectricCyan.r,VisualIdentity::ElectricCyan.g,VisualIdentity::ElectricCyan.b,0.94f);
    text("DEVELOPER DECK",x+18,y+14,1.60f,0.78f,0.98f,1.0f,0.98f);
    text("LOCAL / LIVE GAMEPLAY / ESC CLOSE",x+18,y+35,0.92f,0.52f,0.72f,0.76f,0.88f);
    const std::string focus=codec.actionFocus?"ACTION FOCUS  ARROWS MOVE  ENTER RUN  TAB COMMAND":"COMMAND FOCUS  TYPE + ENTER  TAB ACTIONS";
    text(focus,x+18,y+54,0.94f,codec.actionFocus?VisualIdentity::AcidChartreuse.r:0.72f,codec.actionFocus?VisualIdentity::AcidChartreuse.g:0.96f,codec.actionFocus?VisualIdentity::AcidChartreuse.b:1.0f,0.96f);
    const float split=x+w*0.58f,leftX=x+16,leftW=split-leftX-12,rightX=split+12;
    quad(split,y+78,1,h-138,0.18f,0.38f,0.42f,0.54f);
    text("QUICK ACTIONS",leftX,y+82,1.08f,0.72f,0.94f,1.0f,0.92f);
    const float rowH=DeveloperDeckLayout::actionH+6,columnW=DeveloperDeckLayout::columnW;
    for(int i=0;i<static_cast<int>(DeveloperCodecQuickActions.size());++i){
        const float bx=x+DeveloperDeckLayout::actionX(i),by=y+DeveloperDeckLayout::actionY(i);
        const bool selected=codec.hoveredAction==i||(codec.actionFocus&&i==codec.quickActionSelection);
        quad(bx,by,columnW,rowH-6,selected?0.06f:0.012f,selected?0.28f:0.035f,selected?0.34f:0.045f,selected?0.96f:0.82f);
        quad(bx,by,selected?4.0f:1.0f,rowH-6,selected?VisualIdentity::AcidChartreuse.r:VisualIdentity::MetallicTeal.r,selected?VisualIdentity::AcidChartreuse.g:VisualIdentity::MetallicTeal.g,selected?VisualIdentity::AcidChartreuse.b:VisualIdentity::MetallicTeal.b,selected?0.98f:0.52f);
        text(DeveloperCodecQuickActions[i].label,bx+12,by+11,1.35f,selected?0.88f:0.68f,selected?1.0f:0.82f,selected?0.90f:0.86f,selected?1.0f:0.88f);
    }
    text("ACTIVITY",rightX,y+82,1.08f,0.72f,0.94f,1.0f,0.92f);
    float lineY=y+107.0f;for(int i=0;i<codec.outputCount;++i,lineY+=20.0f)text(codec.output[i],rightX,lineY,1.15f,0.76f,0.88f,0.90f,0.92f);
    const float commandY=y+h-48;quad(x+14,commandY,w-28,32,codec.actionFocus?0.008f:0.018f,codec.actionFocus?0.018f:0.065f,codec.actionFocus?0.024f:0.070f,0.98f);
    text(std::string(codec.actionFocus?"TAB COMMAND  > ":"> ")+codec.input+(codec.actionFocus?"":"_"),x+24,commandY+10,1.40f,VisualIdentity::AcidChartreuse.r,VisualIdentity::AcidChartreuse.g,VisualIdentity::AcidChartreuse.b,codec.actionFocus?0.58f:1.0f);
    glMatrixMode(GL_MODELVIEW);glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);
}
