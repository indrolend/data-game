#include <cstdlib>
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

struct HumanModelVertex {
  float position[3];
  std::uint16_t bones[4];
  float weights[4];
};
struct HumanModelBone {
  int parent = -1;
  unsigned char flags = 0, kind = 0;
  signed char side = 0;
  float inverse[16]{};
};
struct HumanModelPose {
  float position[3];
  float quaternion[4];
  float scale[3];
};

struct HumanModelExpressiveness {
  float hitAmount = 0.0f;
  float hitDirection = 0.0f;
  float time = 0.0f;
  float locomotionPhase = 0.0f;
  float locomotionAmount = 0.0f;
  float commitment = 0.0f;
  float searchAmount = 0.0f;
  float disruption = 0.0f;
  float vacuumPull = 0.0f;
  float individuality = 0.0f;
  float armAngles[6]{};
  bool physicalArms = false;
  float headYaw=0.0f,headPitch=0.0f;
  bool physicalGaze=false;
};

struct HumanModelFootTargets {
  float left[3]{}, right[3]{};
  float leftContact = 0.0f, rightContact = 0.0f;
  bool active = false;
};

struct HumanModelData {
  std::vector<HumanModelVertex> vertices;
  std::vector<HumanModelBone> bones;
  std::vector<HumanModelPose> poses;
  unsigned int frameCount = 0;
  float minY = 0, unitScale = 1,
        color[4]{0.60382736f, 0.60382736f, 0.60382736f, 1};
  float bindMatrix[16]{}, bindMatrixInverse[16]{}, rootParentMatrix[16]{};

  bool load(const std::string &path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input)
      return false;
    const auto end = input.tellg();
    if (end < 236)
      return false;
    input.seekg(0);
    std::vector<unsigned char> bytes(static_cast<std::size_t>(end));
    if (!input.read(reinterpret_cast<char *>(bytes.data()), end))
      return false;
    std::size_t at = 0;
    auto take = [&](void *output, std::size_t count) {
      if (at + count > bytes.size())
        return false;
      std::memcpy(output, bytes.data() + at, count);
      at += count;
      return true;
    };
    char magic[4];
    std::uint32_t vertexCount = 0, boneCount = 0, reserved = 0;
    if (!take(magic, 4) || std::memcmp(magic, "DBH1", 4) != 0 ||
        !take(&vertexCount, 4) || !take(&boneCount, 4) ||
        !take(&frameCount, 4) || !take(&reserved, 4))
      return false;
    if (vertexCount > 100000u || boneCount > 256u || frameCount == 0 ||
        frameCount > 240u)
      return false;
    if (!take(&minY, 4) || !take(&unitScale, 4) || !take(color, 16) ||
        !take(bindMatrix, 64) || !take(bindMatrixInverse, 64) ||
        !take(rootParentMatrix, 64))
      return false;
    vertices.resize(vertexCount);
    for (auto &v : vertices)
      if (!take(v.position, 12) || !take(v.bones, 8) || !take(v.weights, 16))
        return false;
    bones.resize(boneCount);
    for (auto &b : bones) {
      unsigned char packed[4];
      if (!take(&b.parent, 4) || !take(packed, 4) || !take(b.inverse, 64))
        return false;
      b.flags = packed[0];
      b.kind = packed[1];
      b.side = static_cast<signed char>(packed[2]);
      if (b.parent >= static_cast<int>(boneCount))
        return false;
    }
    poses.resize(static_cast<std::size_t>(frameCount) * boneCount);
    for (auto &p : poses)
      if (!take(p.position, 12) || !take(p.quaternion, 16) ||
          !take(p.scale, 12))
        return false;
    if (at != bytes.size())
      return false;
    for (const auto &v : vertices)
      for (int k = 0; k < 4; ++k)
        if (v.bones[k] >= boneCount && v.weights[k] > 0)
          return false;
    return valid();
  }
  bool valid() const {
    return !vertices.empty() && !bones.empty() &&
           poses.size() == static_cast<std::size_t>(frameCount) * bones.size();
  }

  void localPose(float animationTime, float attackTimer, int attackVariant,
                 std::vector<float> &output,
                 const HumanModelExpressiveness &expressiveness = {}) const {
    output.clear();
    if (!valid()) return;
    const std::size_t boneCount = bones.size();
    const float frame = std::fmod(std::max(0.0f, animationTime) *
                                      static_cast<float>(frameCount),
                                  static_cast<float>(frameCount));
    const unsigned int f0 = static_cast<unsigned int>(frame) % frameCount;
    const unsigned int f1 = (f0 + 1) % frameCount;
    const float blend = frame - static_cast<float>(f0);
    output.resize(boneCount * 16u);
    for (std::size_t i = 0; i < boneCount; ++i) {
      const HumanModelPose &a = poses[static_cast<std::size_t>(f0) * boneCount + i];
      const HumanModelPose &b = poses[static_cast<std::size_t>(f1) * boneCount + i];
      float p[3], s[3], q[4];
      for (int k = 0; k < 3; ++k) {
        p[k] = a.position[k] + (b.position[k] - a.position[k]) * blend;
        s[k] = a.scale[k] + (b.scale[k] - a.scale[k]) * blend;
      }
      slerp(a.quaternion, b.quaternion, blend, q);
      if (attackTimer > 0.0f) applyAttack(bones[i], attackTimer, attackVariant, q);
      applyExpressiveness(bones[i], expressiveness, q);
      compose(p, q, s, output.data() + i * 16u);
      if (bones[i].parent < 0) {
        float root[16];
        multiply(root, rootParentMatrix, output.data() + i * 16u);
        std::copy(root, root + 16, output.data() + i * 16u);
      }
    }
  }

  void skin(float animationTime, float attackTimer, int attackVariant,
            std::vector<float> &output,
            const HumanModelExpressiveness &expressiveness = {},
            const HumanModelFootTargets &footTargets = {}) const {
    if (!valid()) {
      output.clear();
      return;
    }
    const std::size_t boneCount = bones.size();
    const float frame = std::fmod(std::max(0.0f, animationTime) *
                                      static_cast<float>(frameCount),
                                  static_cast<float>(frameCount));
    const unsigned int f0 = static_cast<unsigned int>(frame) % frameCount,
                       f1 = (f0 + 1) % frameCount;
    const float blend = frame - static_cast<float>(f0);
    std::vector<float> worlds(boneCount * 16u), skinMatrices(boneCount * 16u);
    for (std::size_t i = 0; i < boneCount; ++i) {
      const HumanModelPose &a =
          poses[static_cast<std::size_t>(f0) * boneCount + i];
      const HumanModelPose &b =
          poses[static_cast<std::size_t>(f1) * boneCount + i];
      float p[3], s[3], q[4];
      for (int k = 0; k < 3; ++k) {
        p[k] = a.position[k] + (b.position[k] - a.position[k]) * blend;
        s[k] = a.scale[k] + (b.scale[k] - a.scale[k]) * blend;
      }
      slerp(a.quaternion, b.quaternion, blend, q);
      if (attackTimer > 0.0f)
        applyAttack(bones[i], attackTimer, attackVariant, q);
      applyExpressiveness(bones[i], expressiveness, q);
      float local[16];
      compose(p, q, s, local);
      float *world = worlds.data() + i * 16u;
      if (bones[i].parent >= 0)
        multiply(world,
                 worlds.data() +
                     static_cast<std::size_t>(bones[i].parent) * 16u,
                 local);
      else
        multiply(world, rootParentMatrix, local);
      multiply(skinMatrices.data() + i * 16u, world, bones[i].inverse);
    }
    if (footTargets.active)
      ensureFootCorrectionWeights();
    float footAnchors[2][3]{}, footAnchorTotals[2]{};
    output.resize(vertices.size() * 3u);
    for (std::size_t i = 0; i < vertices.size(); ++i) {
      float bound[3];
      point(bindMatrix, vertices[i].position, bound);
      float sum[3]{0, 0, 0};
      for (int k = 0; k < 4; ++k) {
        const float w = vertices[i].weights[k];
        if (w <= 0)
          continue;
        float transformed[3];
        point(skinMatrices.data() +
                  static_cast<std::size_t>(vertices[i].bones[k]) * 16u,
              bound, transformed);
        for (int axis = 0; axis < 3; ++axis)
          sum[axis] += transformed[axis] * w;
      }
      output[i * 3] = sum[0] * unitScale;
      output[i * 3 + 1] = (sum[1] - minY) * unitScale;
      output[i * 3 + 2] = sum[2] * unitScale;
      if (footTargets.active) {
        for (int side = 0; side < 2; ++side) {
          const float weight=footAnchorWeights_[side][i];
          footAnchorTotals[side]+=weight;
          for(int axis=0;axis<3;++axis)
            footAnchors[side][axis]+=output[i*3u+axis]*weight;
        }
      }
    }
    if (footTargets.active)
      applyFootTargets(output, footTargets, footAnchors, footAnchorTotals);
  }


  void measureFootAnchors(const std::vector<float>& mesh,
                          float anchors[2][3]) const {
    ensureFootCorrectionWeights();
    for(int side=0;side<2;++side){
      float total=0;
      for(std::size_t i=0;i<vertices.size();++i){
        const float w=footAnchorWeights_[side][i];
        total+=w;
        for(int k=0;k<3;++k)
          anchors[side][k]+=mesh[i*3+k]*w;
      }
      if(total>0)
        for(int k=0;k<3;++k)
          anchors[side][k]/=total;
    }
  }

  void footCorrectionWeights(std::vector<float> &left,
                             std::vector<float> &right) const {
    ensureFootCorrectionWeights();
    left = footCorrectionWeights_[0];
    right = footCorrectionWeights_[1];
  }

  void footCorrections(float animationTime, float attackTimer, int attackVariant,
                       const HumanModelExpressiveness &expressiveness,
                       const HumanModelFootTargets &targets,
                       float corrections[2][3]) const {
    std::fill(&corrections[0][0], &corrections[0][0] + 6, 0.0f);
    if (!valid() || !targets.active) return;
    ensureFootCorrectionWeights();
    const std::size_t boneCount = bones.size();
    const float frame = std::fmod(std::max(0.0f, animationTime) *
        static_cast<float>(frameCount), static_cast<float>(frameCount));
    const unsigned int f0 = static_cast<unsigned int>(frame) % frameCount;
    const unsigned int f1 = (f0 + 1) % frameCount;
    const float blend = frame - static_cast<float>(f0);
    std::vector<float> worlds(boneCount * 16u), skinMatrices(boneCount * 16u);
    for (std::size_t i = 0; i < boneCount; ++i) {
      const HumanModelPose &a = poses[static_cast<std::size_t>(f0) * boneCount + i];
      const HumanModelPose &b = poses[static_cast<std::size_t>(f1) * boneCount + i];
      float p[3], s[3], q[4];
      for (int k = 0; k < 3; ++k) {
        p[k] = a.position[k] + (b.position[k] - a.position[k]) * blend;
        s[k] = a.scale[k] + (b.scale[k] - a.scale[k]) * blend;
      }
      slerp(a.quaternion, b.quaternion, blend, q);
      if (attackTimer > 0.0f) applyAttack(bones[i], attackTimer, attackVariant, q);
      applyExpressiveness(bones[i], expressiveness, q);
      float local[16]; compose(p, q, s, local);
      float *world = worlds.data() + i * 16u;
      if (bones[i].parent >= 0)
        multiply(world, worlds.data() + static_cast<std::size_t>(bones[i].parent) * 16u, local);
      else multiply(world, rootParentMatrix, local);
      multiply(skinMatrices.data() + i * 16u, world, bones[i].inverse);
    }
    float anchors[2][3]{}, totals[2]{};
    for (std::size_t i = 0; i < vertices.size(); ++i) {
      if (footAnchorWeights_[0][i] <= 0.0f && footAnchorWeights_[1][i] <= 0.0f) continue;
      float bound[3], sum[3]{};
      point(bindMatrix, vertices[i].position, bound);
      for (int k = 0; k < 4; ++k) {
        const float weight = vertices[i].weights[k];
        if (weight <= 0.0f) continue;
        float transformed[3];
        point(skinMatrices.data() + static_cast<std::size_t>(vertices[i].bones[k]) * 16u,
              bound, transformed);
        for (int axis = 0; axis < 3; ++axis) sum[axis] += transformed[axis] * weight;
      }
      const float position[3]{sum[0] * unitScale, (sum[1] - minY) * unitScale,
                              sum[2] * unitScale};
      for (int side = 0; side < 2; ++side) {
        const float weight = footAnchorWeights_[side][i];
        totals[side] += weight;
        for (int axis = 0; axis < 3; ++axis) anchors[side][axis] += position[axis] * weight;
      }
    }
    const float *desired[2]{targets.left, targets.right};
    for (int side = 0; side < 2; ++side) {
      if (totals[side] <= 0.001f) continue;
      float magnitudeSquared = 0.0f;
      for (int axis = 0; axis < 3; ++axis) {
        anchors[side][axis] /= totals[side];
        corrections[side][axis] = desired[side][axis] - anchors[side][axis];
        magnitudeSquared += corrections[side][axis] * corrections[side][axis];
      }
      const float magnitude = std::sqrt(magnitudeSquared);
      if (magnitude > 0.16f)
        for (float &component : corrections[side]) component *= 0.16f / magnitude;
      const float contact = std::clamp(side == 0 ? targets.leftContact : targets.rightContact,
                                       0.0f, 1.0f);
      for (float &component : corrections[side]) component *= 0.20f + contact * 0.80f;
    }
  }

private:
  static void multiply(float *out, const float *a, const float *b) {
    float v[16]{};
    for (int c = 0; c < 4; ++c)
      for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 4; ++k)
          v[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k];
    std::memcpy(out, v, sizeof(v));
  }
  static void point(const float *m, const float *p, float *out) {
    out[0] = m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12];
    out[1] = m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13];
    out[2] = m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14];
  }
  static void compose(const float *p, const float *q, const float *s,
                      float *m) {
    const float x = q[0], y = q[1], z = q[2], w = q[3], x2 = x + x, y2 = y + y,
                z2 = z + z, xx = x * x2, xy = x * y2, xz = x * z2, yy = y * y2,
                yz = y * z2, zz = z * z2, wx = w * x2, wy = w * y2, wz = w * z2;
    m[0] = (1 - (yy + zz)) * s[0];
    m[1] = (xy + wz) * s[0];
    m[2] = (xz - wy) * s[0];
    m[3] = 0;
    m[4] = (xy - wz) * s[1];
    m[5] = (1 - (xx + zz)) * s[1];
    m[6] = (yz + wx) * s[1];
    m[7] = 0;
    m[8] = (xz + wy) * s[2];
    m[9] = (yz - wx) * s[2];
    m[10] = (1 - (xx + yy)) * s[2];
    m[11] = 0;
    m[12] = p[0];
    m[13] = p[1];
    m[14] = p[2];
    m[15] = 1;
  }
  static void slerp(const float *a, const float *b, float t, float *q) {
    float bx = b[0], by = b[1], bz = b[2], bw = b[3],
          dot = a[0] * bx + a[1] * by + a[2] * bz + a[3] * bw;
    if (dot < 0) {
      dot = -dot;
      bx = -bx;
      by = -by;
      bz = -bz;
      bw = -bw;
    }
    if (dot > 0.9995f) {
      q[0] = a[0] + (bx - a[0]) * t;
      q[1] = a[1] + (by - a[1]) * t;
      q[2] = a[2] + (bz - a[2]) * t;
      q[3] = a[3] + (bw - a[3]) * t;
    } else {
      const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f)),
                  sinTheta = std::sin(theta),
                  wa = std::sin((1 - t) * theta) / sinTheta,
                  wb = std::sin(t * theta) / sinTheta;
      q[0] = a[0] * wa + bx * wb;
      q[1] = a[1] * wa + by * wb;
      q[2] = a[2] * wa + bz * wb;
      q[3] = a[3] * wa + bw * wb;
    }
    const float inv =
        1 / std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int k = 0; k < 4; ++k)
      q[k] *= inv;
  }
  static void quaternionToEuler(const float *q, float &x, float &y, float &z) {
    float m[16], p[3]{}, s[3]{1, 1, 1};
    compose(p, q, s, m);
    y = std::asin(std::clamp(m[8], -1.0f, 1.0f));
    if (std::abs(m[8]) < 0.9999999f) {
      x = std::atan2(-m[9], m[10]);
      z = std::atan2(-m[4], m[0]);
    } else {
      x = std::atan2(m[6], m[5]);
      z = 0;
    }
  }
  static void eulerToQuaternion(float x, float y, float z, float *q) {
    const float c1 = std::cos(x / 2), c2 = std::cos(y / 2),
                c3 = std::cos(z / 2), s1 = std::sin(x / 2),
                s2 = std::sin(y / 2), s3 = std::sin(z / 2);
    q[0] = s1 * c2 * c3 + c1 * s2 * s3;
    q[1] = c1 * s2 * c3 - s1 * c2 * s3;
    q[2] = c1 * c2 * s3 + s1 * s2 * c3;
    q[3] = c1 * c2 * c3 - s1 * s2 * s3;
  }
  enum RigRegion {
    RigOther = 0,
    RigSpine = 1,
    RigHead = 2,
    RigShoulder = 3,
    RigUpperArm = 4,
    RigForearm = 5,
    RigHand = 6,
    RigPelvis = 7,
    RigThigh = 8,
    RigShin = 9,
    RigFoot = 10,
    RigToe = 11
  };
  static RigRegion rigRegion(const HumanModelBone &bone) {
    if (bone.kind == 1)
      return RigShoulder;
    if (bone.kind == 2)
      return RigUpperArm;
    if (bone.kind == 3)
      return RigForearm;
    if (bone.kind == 4)
      return RigHand;
    if (bone.kind == 5)
      return RigPelvis;
    if (bone.kind == 6)
      return RigThigh;
    if (bone.kind == 7)
      return RigShin;
    if (bone.kind == 8)
      return RigFoot;
    if (bone.kind == 9)
      return RigToe;
    if (bone.flags & 2)
      return RigHead;
    if (bone.flags & 1)
      return RigSpine;
    return RigOther;
  }
  static bool rigIsLeftArm(const HumanModelBone &bone) { return bone.flags & 4; }
  static bool rigIsRightArm(const HumanModelBone &bone) { return bone.flags & 8; }

  mutable std::vector<float> footCorrectionWeights_[2];
  mutable std::vector<float> footAnchorWeights_[2];

  void ensureFootCorrectionWeights() const {
    if(footCorrectionWeights_[0].size()==vertices.size()
        &&footCorrectionWeights_[1].size()==vertices.size())return;
    for(int side=0;side<2;++side){
      footCorrectionWeights_[side].assign(vertices.size(),0.0f);
      footAnchorWeights_[side].assign(vertices.size(),0.0f);
    }
    for (std::size_t vertexIndex = 0; vertexIndex < vertices.size(); ++vertexIndex) {
      for (int influence = 0; influence < 4; ++influence) {
        const float weight = vertices[vertexIndex].weights[influence];
        if (weight <= 0.0f)
          continue;
        const HumanModelBone &bone = bones[vertices[vertexIndex].bones[influence]];
        const RigRegion region = rigRegion(bone);
        if (bone.side == 0)
          continue;
        const int side = bone.side < 0 ? 0 : 1;
        if(region==RigFoot||region==RigToe)
          footAnchorWeights_[side][vertexIndex]+=weight;
        // Contact correction is strongest below the ankle. Large weighted
        // translations on the shin were visually bending the calf sideways;
        // the authored thigh/knee rotations now carry almost all of the leg.
        const float gain = region == RigFoot || region == RigToe ? 1.0f
            : region == RigShin ? 0.22f : region == RigThigh ? 0.055f : 0.0f;
        footCorrectionWeights_[side][vertexIndex]+=weight*gain;
      }
    }
  }

  void applyFootTargets(std::vector<float> &output,
                        const HumanModelFootTargets &targets,
                        float anchors[2][3],const float anchorWeights[2]) const {
    float corrections[2][3]{};
    const float *desired[2]{targets.left, targets.right};
    for (int side = 0; side < 2; ++side) {
      if (anchorWeights[side] <= 0.001f)
        continue;
      float magnitudeSq = 0.0f;
      for (int axis = 0; axis < 3; ++axis) {
        anchors[side][axis] /= anchorWeights[side];
        corrections[side][axis] = desired[side][axis] - anchors[side][axis];
        magnitudeSq += corrections[side][axis] * corrections[side][axis];
      }
      const float magnitude = std::sqrt(magnitudeSq);
      if (magnitude > 0.16f)
        for (float &component : corrections[side])
          component *= 0.16f / magnitude;
    }
    const float contacts[2]{std::clamp(targets.leftContact, 0.0f, 1.0f),
                            std::clamp(targets.rightContact, 0.0f, 1.0f)};
    for (std::size_t vertexIndex = 0; vertexIndex < vertices.size(); ++vertexIndex) {
      for (int side = 0; side < 2; ++side) {
        const float authority = footCorrectionWeights_[side][vertexIndex]
            * (0.20f + contacts[side] * 0.80f);
        for (int axis = 0; axis < 3; ++axis)
          output[vertexIndex * 3u + axis] += corrections[side][axis] * authority;
      }
    }
  }

  static void applyExpressiveness(const HumanModelBone &bone,
                                  const HumanModelExpressiveness &expression,
                                  float *q) {
    if (std::getenv("DB_NO_EXPRESSION")) return;
    const bool left = rigIsLeftArm(bone), right = rigIsRightArm(bone);
    const RigRegion region = rigRegion(bone);
    const float hit = std::clamp(expression.hitAmount, 0.0f, 1.0f);
    const float active=std::clamp(expression.locomotionAmount,0.0f,1.0f);
    const float commitment=std::clamp(expression.commitment,0.0f,1.0f);
    const float disruption=std::clamp(expression.disruption,0.0f,1.0f);
    const float vacuum=std::clamp(expression.vacuumPull,0.0f,1.0f);
    const float side = left ? -1.0f : 1.0f;
    const float direction = std::clamp(expression.hitDirection, -1.0f, 1.0f);
    const float stride=std::sin(expression.locomotionPhase);
    const float sideStride=std::sin(expression.locomotionPhase+(bone.side<0?0.0f:3.14159265358979323846f));
    const float scan=std::sin(expression.time*(1.35f+std::abs(expression.individuality)*0.55f)
        +expression.individuality*2.7f)*std::clamp(expression.searchAmount,0.0f,1.0f);
    const bool idle=active<0.08f&&commitment<0.10f&&disruption<0.08f&&vacuum<0.05f;
    const float idleCycle=std::fmod(std::max(0.0f,expression.time+expression.individuality*7.0f),18.0f);
    const bool sitting=idle&&expression.individuality<-0.30f&&idleCycle<8.0f;
    const bool handGame=idle&&std::abs(expression.individuality)<=0.30f&&idleCycle>5.0f&&idleCycle<12.0f;
    const bool handInspect=idle&&expression.individuality>0.30f&&idleCycle<9.0f;
    float dx=0.0f,dy=0.0f,dz=0.0f;
    if(region==RigSpine){
      dx-=commitment*0.055f;dy-=stride*active*0.035f;
      dz+=stride*active*0.030f+scan*0.035f+expression.individuality*disruption*0.045f;
    }else if(region==RigHead){
      if(expression.physicalGaze){
        dx+=expression.headPitch;
        dy+=expression.headYaw;
        // Let uncertainty show as a held asymmetric tilt while gaze tracks
        // independently. A disruption lifts the chin and interrupts the tilt.
        const float searching=std::clamp(expression.searchAmount,0.0f,1.0f);
        const float mannerism=std::clamp(expression.individuality,-1.0f,1.0f);
        const float recoil=std::max(hit,disruption);
        dz+=searching*(0.09f+0.18f*mannerism)*(1.0f-commitment)*(1.0f-recoil);
        dx-=0.16f*recoil;
      }else{
        dx-=commitment*0.025f;dy+=scan*0.15f;dz+=scan*0.055f;
      }
    }else if(region==RigPelvis){
      dy+=stride*active*0.045f;dz-=stride*active*0.040f;
    }else if(region==RigThigh&&bone.side!=0){
      dx+=sideStride*active*0.13f-disruption*0.035f;
    }else if(region==RigShin&&bone.side!=0){
      const float lift=std::max(0.0f,-sideStride)*active;
      // The knee is a forward hinge here: no generic yaw/roll reorientation.
      dx+=lift*0.19f+disruption*0.025f;
    }else if(region==RigFoot&&bone.side!=0){
      dx-=sideStride*active*0.045f;
    }
    if(left||right){
      const float counter=left?-stride:stride;
      const float armGain=region==RigHand?0.72f:region==RigForearm?0.86f:
          region==RigUpperArm?1.0f:region==RigShoulder?0.52f:0.24f;
      dx+=counter*active*0.13f*armGain-vacuum*(0.14f+0.10f*armGain);
      dy+=side*scan*0.045f*armGain;
      dz+=side*(counter*active*0.035f-vacuum*0.09f)*armGain;
      if(hit>0.001f&&!expression.physicalArms){
        const float gain=region==RigHand?1.0f:region==RigForearm?0.76f:
            region==RigUpperArm?0.48f:region==RigShoulder?0.28f:0.18f;
        const float rebound=std::sin(expression.time*24.0f+side*0.9f)*hit*gain;
        dx+=rebound*0.34f;
        dy+=(side*0.20f-direction*0.24f)*rebound;
        dz+=side*rebound*0.38f;
      }
    }
    if(expression.physicalArms&&(left||right)){
      const int index=left?0:3;
      if(region==RigUpperArm){
        dx+=expression.armAngles[index];
        dz+=expression.armAngles[index+1];
      }else if(region==RigForearm){
        dx+=expression.armAngles[index+2];
      }
    }
    if(sitting){
      if(region==RigSpine)dx+=0.16f;
      if(region==RigPelvis)dx-=0.24f;
      if(region==RigThigh&&bone.side!=0){dx+=1.06f;dy+=side*0.42f;dz+=side*0.20f;}
      if(region==RigShin&&bone.side!=0)dx-=1.34f;
      if((left||right)&&(region==RigUpperArm||region==RigForearm)){dx-=0.42f;dz+=side*0.32f;}
    }else if(handInspect&&(left||right)){
      const float inspect=0.72f+std::sin(expression.time*2.8f+side)*0.18f;
      if(region==RigUpperArm){dx-=inspect;dy+=side*0.34f;}
      if(region==RigForearm){dx-=inspect*0.76f;dz-=side*0.24f;}
    }else if(handGame&&(left||right)){
      const float throwBeat=std::pow(std::max(0.0f,std::sin(expression.time*5.4f)),3.0f);
      if(region==RigUpperArm)dx-=0.38f+throwBeat*0.46f;
      if(region==RigForearm){dx-=0.62f;dz+=side*(0.22f+throwBeat*0.18f);}
    }
    if(handInspect&&region==RigHead){dy+=std::sin(expression.time*1.7f)*0.12f;dx+=0.08f;}
    if(dx==0.0f&&dy==0.0f&&dz==0.0f)return;
    float x, y, z;
    quaternionToEuler(q, x, y, z);
    x+=dx;y+=dy;z+=dz;
    eulerToQuaternion(x, y, z, q);
  }

  static void applyAttack(const HumanModelBone &bone, float timer, int variant,
                          float *q) {
    constexpr float duration = 0.86f;
    const float t = 1 - std::clamp(timer / duration, 0.0f, 1.0f);
    const float pi = 3.14159265358979323846f;
    const float windup = std::sin(std::clamp(t / 0.30f, 0.0f, 1.0f) * pi * 0.5f) * (t < 0.30f ? 1.0f : 0.0f);
    const float sweepT = std::clamp((t - 0.30f) / 0.42f, 0.0f, 1.0f);
    const float strike = std::sin(sweepT * pi);
    const float reach = std::clamp(sweepT * 1.35f, 0.0f, 1.0f);
    const float recover = std::sin(std::clamp((t - 0.72f) / 0.28f, 0.0f, 1.0f) * pi);
    const float side = (variant % 2 == 0) ? 1.0f : -1.0f,
                low = variant >= 2 ? 1.0f : 0.0f;
    const RigRegion region = rigRegion(bone);
    float dx = 0, dy = 0, dz = 0;
    if (region == RigSpine) {
      dx += windup * (0.10f + low * 0.03f) - reach * (0.22f + low * 0.08f) + recover * 0.08f;
      dy += side * (windup * -0.10f + strike * 0.12f);
      dz += side * (windup * -0.22f + strike * 0.20f - recover * 0.08f);
    }
    if (region == RigHead) {
      dx += -reach * 0.10f + windup * 0.04f;
      dy += side * (windup * 0.06f + strike * 0.04f);
      dz += side * (windup * -0.08f + strike * 0.06f);
    }
    const bool lead =
        (side > 0 && rigIsRightArm(bone)) || (side < 0 && rigIsLeftArm(bone));
    const bool back =
        (side > 0 && rigIsLeftArm(bone)) || (side < 0 && rigIsRightArm(bone));
    if (lead || back) {
      const float armSide = lead ? side : -side;
      const float wind = windup;
      const float deadReach = lead ? (reach * 1.28f + strike * 0.34f) : (reach * 0.22f);
      const float drag = lead ? 1.0f : 0.34f;
      dx += lead ? wind * 0.54f : -wind * 0.16f;
      dy += lead ? -side * wind * 0.62f : side * wind * 0.16f;
      dz += lead ? -side * wind * 0.66f : side * wind * 0.18f;
      switch (region) {
      case RigShoulder:
        dx += lead ? -deadReach * (0.28f + low * 0.12f) : reach * 0.08f;
        dy += armSide * deadReach * (0.30f + low * 0.08f);
        dz += armSide * (strike * 0.24f - recover * 0.10f) * drag;
        break;
      case RigUpperArm:
        dx += lead ? -deadReach * (0.92f + low * 0.24f) : reach * 0.16f;
        dy += armSide * deadReach * (0.46f + low * 0.10f);
        dz += armSide * (strike * 0.32f - recover * 0.14f) * drag;
        break;
      case RigForearm:
        dx += lead ? -deadReach * (1.18f + low * 0.18f) : reach * 0.18f;
        dy += armSide * deadReach * 0.24f;
        dz += armSide * (strike * 0.22f - recover * 0.10f) * drag;
        break;
      case RigHand:
        dx += lead ? -deadReach * (0.68f + low * 0.12f) : reach * 0.08f;
        dy += armSide * deadReach * 0.18f;
        dz += armSide * (strike * 0.38f - recover * 0.18f) * drag;
        break;
      default:
        dx += lead ? -deadReach * 0.45f : reach * 0.10f;
        dz += armSide * strike * 0.18f * drag;
        break;
      }
    }
    if (dx != 0 || dy != 0 || dz != 0) {
      float x, y, z;
      quaternionToEuler(q, x, y, z);
      eulerToQuaternion(x + dx, y + dy, z + dz, q);
    }
  }
};
