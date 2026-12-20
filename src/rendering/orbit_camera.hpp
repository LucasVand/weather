#pragma once
#include "rendering/world_bounds.hpp"
#include <algorithm>
#include <cmath>
#include <simd/simd.h>

class OrbitCamera {
public:
  explicit OrbitCamera(const WorldBounds& world, int pivotPercent = 15)
      : world_(world), radius_(world.radius()), distance_(3 * radius_) {
    setPivotPercent(pivotPercent);
  }

  int pivotPercent() const { return pivotPercent_; }

  void setPivotPercent(int percent) {
    pivotPercent_ = std::clamp(percent, 0, 100);
    auto target = world_.orbitPivot(pivotPercent_ / 100.f);
    // Keep the eye stationary until the user returns to orbit.
    if (free_)
      flightOffset_ += target_ - target;
    target_ = target;
  }

  void reset() { *this = OrbitCamera(world_, pivotPercent_); }

  void orbit(float dx, float dy) {
    const auto before = frame(1).eye;
    yaw_ = std::remainder(yaw_ - dx * 0.007f, 6.2831853f);
    pitch_ = std::clamp(pitch_ + dy * 0.007f, -1.55f, 1.55f);
    if (free_)
      flightOffset_ += before - frame(1).eye;
  }

  bool isFree() const { return free_; }
  void toggleFree() {
    free_ = !free_;
    flightOffset_ = {};
  }

  void fly(float forward, float right, float up) {
    if (!free_)
      return;
    const auto basis = frame(1).skyRayBasis;
    flightOffset_ += forward * basis.columns[2] + right * simd_normalize(basis.columns[0]) +
                     simd_float3{0, up, 0};
  }

  void zoom(float steps) {
    distance_ = zoomTarget_ = zoomDistance(steps);
  }

  void scrollTrackpad(float points) {
    // AppKit supplies high-resolution movement, including momentum events.
    constexpr float pointsPerWheelStep = 40.f;
    zoomTarget_ = zoomDistance(points / pointsPerWheelStep);
  }

  void updateZoom(float seconds) {
    if (distance_ == zoomTarget_)
      return;
    // Smooth short bursts without adding a second momentum curve.
    constexpr float responseSeconds = 0.035f;
    distance_ += (zoomTarget_ - distance_) * (1.f - std::exp(-seconds / responseSeconds));
    if (std::abs(distance_ - zoomTarget_) < zoomTarget_ * 1e-5f)
      distance_ = zoomTarget_;
  }

  struct Frame {
    simd_float4x4 viewProjection;
    simd_float3x3 skyRayBasis;
    simd_float3 eye;
  };

  Frame frame(float aspect) const {
    const simd_float3 back = {std::cos(pitch_) * std::sin(yaw_), std::sin(pitch_),
                              std::cos(pitch_) * std::cos(yaw_)};
    const simd_float3 right = {std::cos(yaw_), 0, -std::sin(yaw_)};
    const auto up = simd_cross(back, right);
    const auto eye = target_ + flightOffset_ + distance_ * back;
    simd_float4x4 view = {{{right.x, up.x, back.x, 0},
                           {right.y, up.y, back.y, 0},
                           {right.z, up.z, back.z, 0},
                           {-simd_dot(right, eye), -simd_dot(up, eye), -simd_dot(back, eye), 1}}};

    // Right-handed perspective with Metal's [0, 1] depth range.
    const float near = radius_ * 0.005f, far = simd_length(eye) + 3 * radius_;
    const float scale = 1 / std::tan(0.39269908f); // 45 degree vertical FOV
    const float depth = far / (near - far);
    simd_float4x4 projection = {
        {{scale / aspect, 0, 0, 0}, {0, scale, 0, 0}, {0, 0, depth, -1}, {0, 0, near * depth, 0}}};
    // Maps (clip x, clip y, 1) to an unnormalized world-space viewing ray.
    simd_float3x3 rays = {{right * (aspect / scale), up / scale, -back}};
    return {simd_mul(projection, view), rays, eye};
  }

private:
  WorldBounds world_;
  int pivotPercent_;
  bool free_ = false;
  simd_float3 target_, flightOffset_{};
  float radius_, distance_;
  float zoomTarget_ = distance_;

  float zoomDistance(float steps) const {
    return std::clamp(zoomTarget_ * std::exp(-steps * 0.12f), radius_ * 0.1f, radius_ * 30);
  }

  float yaw_ = 0.65f, pitch_ = 0.35f;
};
