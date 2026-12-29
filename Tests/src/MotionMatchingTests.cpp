#include <kimia/MotionMatching.h>
#include <kimia_test.h>

#include <chrono>
#include <cmath>
#include <cstdio>

namespace {

using kimia::AnimationClip;
using kimia::Bone;
using kimia::BoneKey;
using kimia::BoneTrack;
using kimia::MotionDatabase;
using kimia::MotionMatchQuery;
using kimia::MotionMatchResult;
using kimia::PoseFeatures;
using kimia::Skeleton;
using kimia::Transform3D;
using kimia::Vec3;
using kimia::f64;
using kimia::i32;
using kimia::samplePose;
using kimia::usize;

Skeleton makeSkeleton() {
  Skeleton skeleton;
  const auto bone = [](const char* name, i32 parent, const Vec3& pos) {
    Bone b;
    b.name = name;
    b.parent = parent;
    b.restPose.position = pos;
    return b;
  };
  skeleton.bones.push_back(bone("Hips", -1, Vec3{0.0, 1.0, 0.0}));
  skeleton.bones.push_back(bone("LeftLeg", 0, Vec3{0.11, -0.05, 0.0}));
  skeleton.bones.push_back(bone("LeftFoot", 1, Vec3{0.0, -0.47, 0.0}));
  skeleton.bones.push_back(bone("RightLeg", 0, Vec3{-0.11, -0.05, 0.0}));
  skeleton.bones.push_back(bone("RightFoot", 3, Vec3{0.0, -0.47, 0.0}));
  return skeleton;
}

AnimationClip makeRunClip(const char* name, f64 metersPerSecond, f64 duration, f64 swingDeg = 25.0) {
  AnimationClip clip;
  clip.name = name;
  clip.duration = duration;
  clip.loop = true;
  BoneTrack track;
  track.bone = 0;
  BoneKey k0;
  k0.time = 0.0;
  k0.pose.position = Vec3{0.0, 1.0, 0.0};
  BoneKey k1;
  k1.time = duration;
  k1.pose.position = Vec3{0.0, 1.0, metersPerSecond * duration};
  track.keys = {k0, k1};
  clip.tracks.push_back(track);
  // Leg swing so the foot features identify the cycle phase (without it
  // every entry of a uniform run ties and phase is unobservable).
  const auto swingTrack = [&](i32 bone, const Vec3& restPos, f64 phaseFlip) {
    BoneTrack leg;
    leg.bone = bone;
    constexpr f64 kPi = 3.141592653589793;
    for (i32 step = 0; step <= 8; ++step) {
      BoneKey key;
      key.time = duration * static_cast<f64>(step) / 8.0;
      const f64 sign = (step % 2 == 0 ? -1.0 : 1.0) * phaseFlip;
      key.pose.position = restPos;
      key.pose.rotation =
          kimia::Quat::fromAxisAngle(Vec3{1.0, 0.0, 0.0}, sign * swingDeg * kPi / 180.0);
      leg.keys.push_back(key);
    }
    return leg;
  };
  clip.tracks.push_back(swingTrack(1, Vec3{0.11, -0.05, 0.0}, 1.0));
  clip.tracks.push_back(swingTrack(3, Vec3{-0.11, -0.05, 0.0}, -1.0));
  return clip;
}

PoseFeatures featuresAt(const Skeleton& skeleton, const AnimationClip& clip, f64 time) {
  std::vector<Transform3D> pose, prev;
  samplePose(skeleton, clip, time, pose);
  samplePose(skeleton, clip, time - 1.0 / 30.0, prev);
  return MotionDatabase::extractFeatures(skeleton, pose, prev, 1.0 / 30.0);
}

}  // namespace

KIMIA_TEST(motion_matching_search_picks_matching_clip_and_phase) {
  const Skeleton skeleton = makeSkeleton();
  const AnimationClip slow = makeRunClip("slow", 1.5, 1.0);
  const AnimationClip fast = makeRunClip("fast", 6.0, 1.0);

  MotionDatabase db;
  KIMIA_REQUIRE(db.build(skeleton, {&slow, &fast}) == 60U);

  // Query from the fast clip at t=0.5, asking to keep running at 6 m/s:
  // the winner must be the fast clip at (near) that phase.
  MotionMatchQuery query;
  query.current = featuresAt(skeleton, fast, 0.25);  // left leg fully forward
  KIMIA_REQUIRE(query.current.hasFeet);
  KIMIA_REQUIRE(std::abs(query.current.rootVelocity.z - 6.0) < 0.05);
  query.desiredVelocity = Vec3{0.0, 0.0, 6.0};
  const MotionMatchResult best = db.search(query);
  KIMIA_REQUIRE(best.found);
  KIMIA_REQUIRE(best.clip == "fast");
  // The swing pattern repeats every 0.5 s, so 0.25 and 0.75 are equivalent.
  KIMIA_REQUIRE(std::abs(best.time - 0.25) < 0.05 || std::abs(best.time - 0.75) < 0.05);
  KIMIA_REQUIRE(best.cost < 0.05);
  KIMIA_REQUIRE(best.evaluated == 60U);

  // Same current pose, but asking for a slow walk: velocity + trajectory
  // terms must pull the winner into the slow clip.
  query.desiredVelocity = Vec3{0.0, 0.0, 1.5};
  const MotionMatchResult slowed = db.search(query);
  KIMIA_REQUIRE(slowed.found);
  KIMIA_REQUIRE(slowed.clip == "slow");
}

KIMIA_TEST(motion_matching_budgets_and_topk) {
  const Skeleton skeleton = makeSkeleton();
  const AnimationClip slow = makeRunClip("slow", 1.5, 1.0);
  const AnimationClip fast = makeRunClip("fast", 6.0, 1.0);
  MotionDatabase db;
  KIMIA_REQUIRE(db.build(skeleton, {&slow, &fast}) == 60U);

  MotionMatchQuery query;
  query.current = featuresAt(skeleton, fast, 0.25);
  query.desiredVelocity = Vec3{0.0, 0.0, 6.0};

  // Evaluation budget: at most 5 entries are scored, result still valid.
  query.maxEvaluations = 5;
  const MotionMatchResult budgeted = db.search(query);
  KIMIA_REQUIRE(budgeted.found);
  KIMIA_REQUIRE(budgeted.evaluated == 5U);

  // Top-K: ascending costs, winner first.
  query.maxEvaluations = 0;
  const std::vector<MotionMatchResult> top = db.searchK(query, 3);
  KIMIA_REQUIRE(top.size() == 3U);
  KIMIA_REQUIRE(top[0].clip == "fast");
  KIMIA_REQUIRE(top[0].cost <= top[1].cost && top[1].cost <= top[2].cost);
}

KIMIA_TEST(motion_matching_search_scales_to_large_databases) {
  const Skeleton skeleton = makeSkeleton();
  const AnimationClip a = makeRunClip("c1", 6.0, 30.0);
  const AnimationClip b = makeRunClip("c2", 6.0, 30.0);
  const AnimationClip c = makeRunClip("c3", 6.0, 30.0);
  const AnimationClip d = makeRunClip("c4", 6.0, 30.0);
  MotionDatabase db;
  KIMIA_REQUIRE(db.build(skeleton, {&a, &b, &c, &d}) == 3600U);

  MotionMatchQuery query;
  query.current = featuresAt(skeleton, a, 3.25);
  query.desiredVelocity = Vec3{0.0, 0.0, 6.0};
  const auto started = std::chrono::steady_clock::now();
  const MotionMatchResult best = db.search(query);
  const f64 ms =
      std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - started).count();
  std::printf("NOTE motionmatching search 3600 entries: %.2f ms\n", ms);
  KIMIA_REQUIRE(best.found);
  KIMIA_REQUIRE(best.evaluated == 3600U);
  KIMIA_REQUIRE(ms < 200.0);  // linear scan over 3600 entries is ~1 ms territory
}
