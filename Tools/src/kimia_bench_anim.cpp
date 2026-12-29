// kimia_bench_anim — repeatable animation-path benchmark for KCHAR/KANIM.
//
// Phase 45 (animation fidelity & runtime performance): every operation on
// the native character path is timed separately — KCHAR parse, skinned
// construction, KANIM parse, KANIM binding, pose evaluation, skin-matrix
// computation, mesh skinning, Animator transitions — plus the quality
// numbers the optimizations must not buy with deformation or foot slide:
// foot-slide speed (clip treadmill space AND world space through a live
// World gait), joint separation and edge stretch at the kick strike.
//
// Method: each timed op gets warm-up batches, then N samples of a batch
// sized for ~50 ms; the median sample is reported. Run from the repo root
// so the asset/world relative paths resolve. Output is stable
// "label value unit" lines for before/after diffing.

#include <kimia/Animator.h>
#include <kimia/AssetPipeline.h>
#include <kimia/JobSystem.h>
#include <kimia/CharacterFormats.h>
#include <kimia/CharacterValidation.h>
#include <kimia/Skeleton.h>
#include <kimia/World.h>
#include <kimia/WorldIO.h>

#include <algorithm>
#include <numeric>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::u64;
using kimia::usize;

namespace {

using Clock = std::chrono::steady_clock;

f64 micros(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration<f64, std::micro>(b - a).count();
}

void report(const char* label, f64 value, const char* unit) {
  std::printf("%-38s %12.3f %s\n", label, value, unit);
}

void reportCount(const char* label, long long value) {
  std::printf("%-38s %12lld count\n", label, value);
}

// Runs fn() `batch` times per sample; returns median microseconds per call.
template <typename Fn>
f64 timeOp(const char* label, i32 batch, Fn&& fn) {
  for (i32 i = 0; i < 3; ++i) fn();  // warm-up: caches, pages, branch predictors
  std::vector<f64> samples;
  for (i32 s = 0; s < 7; ++s) {
    const auto t0 = Clock::now();
    for (i32 i = 0; i < batch; ++i) fn();
    samples.push_back(micros(t0, Clock::now()) / static_cast<f64>(batch));
  }
  std::sort(samples.begin(), samples.end());
  const f64 median = samples[samples.size() / 2U];
  report(label, median, "us/op");
  return median;
}

std::string readRss() {
  std::ifstream status("/proc/self/status");
  std::string line;
  while (std::getline(status, line)) {
    if (line.rfind("VmRSS:", 0U) == 0U) return line.substr(6U);
  }
  return "unknown";
}

u64 fileSize(const std::string& path) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  return ec ? 0U : static_cast<u64>(size);
}

// Joint separation at a posed strike, the phase-44 test's method: vertex
// pairs dominated by different bones that sit within 25 mm in bind pose
// must still sit together when posed.
void separationReport(const kimia::SkinnedMesh& mesh, const kimia::MeshData& posed, const char* tag) {
  const auto& skins = mesh.skins;
  const auto& bindPos = mesh.bindMesh.positions;
  std::vector<kimia::i32> dominant(skins.size(), -1);
  for (usize v = 0; v < skins.size(); ++v) {
    f64 best = 0.0;
    for (kimia::u32 i = 0; i < kimia::kMaxBoneInfluences; ++i) {
      if (skins[v].weights[i] > best) {
        best = skins[v].weights[i];
        dominant[v] = static_cast<kimia::i32>(skins[v].bones[i]);
      }
    }
  }
  f64 maxSep = 0.0, sumSep = 0.0;
  usize pairs = 0U;
  for (usize i = 0; i < bindPos.size(); ++i) {
    for (usize j = i + 1U; j < bindPos.size(); ++j) {
      if (dominant[i] < 0 || dominant[i] == dominant[j]) continue;
      if ((bindPos[i] - bindPos[j]).length() > 0.025) continue;
      const f64 sep = (posed.positions[j] - posed.positions[i]).length();
      maxSep = std::max(maxSep, sep);
      sumSep += sep;
      ++pairs;
    }
  }
  char label[64];
  std::snprintf(label, sizeof(label), "%s maxSep", tag);
  report(label, maxSep, "m");
  std::snprintf(label, sizeof(label), "%s meanSep", tag);
  report(label, pairs > 0U ? sumSep / static_cast<f64>(pairs) : 0.0, "m");
  std::snprintf(label, sizeof(label), "%s pairs", tag);
  reportCount(label, static_cast<long long>(pairs));
}

}  // namespace

int main(int argc, char** argv) {
  std::string characterPath = "assets/characters/footballer.kchar";
  std::string worldPath;  // empty: build the match fixture from street_iran
  bool skipWorld = false;
  bool probe = false;
  for (i32 i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--character" && i + 1 < argc) characterPath = argv[++i];
    else if (arg == "--world" && i + 1 < argc) worldPath = argv[++i];
    else if (arg == "--skip-world") skipWorld = true;
    else if (arg == "--probe") probe = true;
  }

  std::printf("# kimia_bench_anim\n");
  std::printf("# compiler %s | hardware_concurrency %u | VmRSS at start:%s\n", __VERSION__,
              std::thread::hardware_concurrency(), readRss().c_str());
  std::printf("# character %s\n", characterPath.c_str());

  std::string error;
  const auto parsed = kimia::assets::loadCharacterAsset(characterPath, error);
  if (!parsed.has_value()) {
    std::printf("FAIL parse footballer: %s\n", error.c_str());
    return 1;
  }
  kimia::assets::SkinnedAsset skinnedAsset;
  if (!kimia::assets::characterToSkinnedAsset(*parsed, skinnedAsset, error)) {
    std::printf("FAIL construct footballer: %s\n", error.c_str());
    return 1;
  }
  const kimia::SkinnedMesh& mesh = skinnedAsset.skinned;
  const kimia::Skeleton& skeleton = mesh.skeleton;

  reportCount("bones", static_cast<long long>(skeleton.bones.size()));
  reportCount("vertices", static_cast<long long>(mesh.bindMesh.positions.size()));
  reportCount("indices", static_cast<long long>(mesh.bindMesh.indices.size()));
  report("kchar_file_bytes", static_cast<f64>(fileSize(characterPath)), "B");
  {
    usize blended = 0U;
    for (const auto& skin : mesh.skins) {
      u32 active = 0U;
      for (kimia::u32 i = 0; i < kimia::kMaxBoneInfluences; ++i) active += skin.weights[i] > 0.0 ? 1U : 0U;
      blended += active > 1U ? 1U : 0U;
    }
    reportCount("blended_vertices", static_cast<long long>(blended));
  }

  // ---- Timed stages -------------------------------------------------------
  volatile bool sink = false;
  timeOp("parse_kchar", 20, [&] {
    auto again = kimia::assets::loadCharacterAsset(characterPath, error);
    sink = again.has_value() || sink;
  });
  timeOp("construct_skinned", 20, [&] {
    kimia::assets::SkinnedAsset again;
    sink = kimia::assets::characterToSkinnedAsset(*parsed, again, error) || sink;
  });
  timeOp("load_kchar_total", 20, [&] {
    auto again = kimia::assets::loadCharacterSkinned(characterPath, error);
    sink = again.has_value() || sink;
  });

  const char* clipNames[4] = {"idle", "walk", "run", "kick"};
  const std::string clipDir = characterPath.substr(0U, characterPath.find_last_of('/') + 1U) + "footballer/";
  struct ClipSet {
    std::optional<kimia::assets::KanimClip> parsed;
    kimia::AnimationClip bound;
    bool boundOk = false;
  };
  ClipSet clips[4];
  for (usize c = 0; c < 4U; ++c) {
    const std::string path = clipDir + clipNames[c] + ".kanim";
    char label[64];
    std::snprintf(label, sizeof(label), "parse_kanim_%s", clipNames[c]);
    timeOp(label, 100, [&] {
      auto again = kimia::assets::loadAnimationAsset(path, error);
      sink = again.has_value() || sink;
    });
    clips[c].parsed = kimia::assets::loadAnimationAsset(path, error);
    if (!clips[c].parsed.has_value()) {
      std::printf("FAIL parse %s: %s\n", path.c_str(), error.c_str());
      return 1;
    }
    kimia::assets::KanimApplyReport bindReport;
    clips[c].boundOk =
        kimia::assets::bindKanimToSkeleton(*clips[c].parsed, skeleton, clips[c].bound, bindReport, error);
    if (!clips[c].boundOk) {
      std::printf("FAIL bind %s: %s\n", path.c_str(), error.c_str());
      return 1;
    }
    std::snprintf(label, sizeof(label), "bind_kanim_%s", clipNames[c]);
    timeOp(label, 200, [&] {
      kimia::AnimationClip again;
      kimia::assets::KanimApplyReport report2;
      sink = kimia::assets::bindKanimToSkeleton(*clips[c].parsed, skeleton, again, report2, error) || sink;
    });
    reportCount((std::string("tracks_") + clipNames[c]).c_str(),
                static_cast<long long>(clips[c].parsed->tracks.size()));
  }

  const kimia::AnimationClip& walk = clips[1].bound;
  const kimia::AnimationClip& kick = clips[3].bound;

  std::vector<kimia::Transform3D> pose;
  timeOp("pose_eval_samplePose_walk", 2000, [&] {
    kimia::samplePose(skeleton, walk, 0.37, pose);
  });

  std::vector<kimia::Mat4> matrices;
  kimia::samplePose(skeleton, walk, 0.37, pose);
  timeOp("skin_matrices_walk", 2000, [&] {
    kimia::computeSkinMatrices(skeleton, pose, matrices);
  });

  kimia::MeshData warmMesh;
  kimia::computeSkinMatrices(skeleton, pose, matrices);
  timeOp("skinmesh_walk_warm_out", 200, [&] {
    sink = kimia::skinMesh(mesh, matrices, warmMesh) || sink;
  });
  {
    const auto workers = std::max(1U, std::thread::hardware_concurrency());
    kimia::JobSystem pool(workers, 64);
    timeOp("skinmesh_walk_jobs_pool", 200, [&] {
      sink = kimia::skinMesh(mesh, matrices, warmMesh, &pool) || sink;
    });
    // Parallel skinning must be bit-identical to serial (independent
    // per-vertex work); verify once here, assert in the test suite.
    kimia::MeshData serialMesh, pooledMesh;
    kimia::skinMesh(mesh, matrices, serialMesh);
    kimia::skinMesh(mesh, matrices, pooledMesh, &pool);
    f64 maxDiff = 0.0;
    for (usize v = 0; v < serialMesh.positions.size() && v < pooledMesh.positions.size(); ++v) {
      maxDiff = std::max(maxDiff, (serialMesh.positions[v] - pooledMesh.positions[v]).length());
    }
    report("skinmesh_jobs_max_diff_vs_serial", maxDiff, "m");
  }
  timeOp("posemesh_kick_fresh_out", 100, [&] {
    kimia::MeshData fresh;
    sink = kimia::poseMesh(mesh, kick, 0.38, fresh) || sink;
  });

  // Animator: gait-style playback with a blend transition every 45 frames.
  {
    kimia::Animator animator(&skeleton);
    const kimia::AnimatorClip walkRef{&skeleton, &walk, "walk"};
    const kimia::AnimatorClip runRef{&skeleton, &clips[2].bound, "run"};
    animator.bindAction("walk", walkRef, true, 1.0, 0.15);
    animator.bindAction("run", runRef, true, 1.0, 0.15);
    animator.playAction("walk");
    std::vector<kimia::Transform3D> animPose;
    const auto runFrames = [&](i32 frames) {
      for (i32 f = 0; f < frames; ++f) {
        if (f > 0 && f % 45 == 0) animator.playAction(f / 45 % 2 == 0 ? "run" : "walk");
        animator.update(1.0 / 60.0);
        sink = animator.samplePose(animPose) || sink;
      }
    };
    runFrames(120);  // warm-up incl. first transitions
    const auto t0 = Clock::now();
    runFrames(600);
    const auto t1 = Clock::now();
    report("animator_frame_gait_blends", micros(t0, t1) / 600.0, "us/frame");
  }

  std::printf("# VmRSS after timed stages:%s\n", readRss().c_str());

  // ---- Quality snapshot ---------------------------------------------------
  const auto charReport = kimia::assets::validateCharacter(*parsed);
  reportCount("validator_character_warnings", static_cast<long long>(charReport.warningCount()));
  reportCount("validator_character_errors", static_cast<long long>(charReport.errorCount()));
  for (usize c = 0; c < 4U; ++c) {
    const auto animReport = kimia::assets::validateAnimation(*clips[c].parsed, &parsed->skeleton);
    char label[64];
    std::snprintf(label, sizeof(label), "clip_%s_foot_slide_max", clipNames[c]);
    report(label, animReport.maxFootSlideSpeed, "m/s");
    std::snprintf(label, sizeof(label), "clip_%s_foot_slide_mean", clipNames[c]);
    report(label, animReport.meanFootSlideSpeed, "m/s");
    std::snprintf(label, sizeof(label), "clip_%s_seam_pos", clipNames[c]);
    report(label, animReport.loopSeamMaxPositionError, "m");
    std::snprintf(label, sizeof(label), "clip_%s_root_travel", clipNames[c]);
    report(label, animReport.rootTravel, "m");
    std::snprintf(label, sizeof(label), "clip_%s_warnings", clipNames[c]);
    reportCount(label, static_cast<long long>(animReport.warningCount()));
  }

  kimia::MeshData strike;
  if (kimia::poseMesh(mesh, kick, 0.38, strike)) {
    const auto deformation = kimia::assets::measureDeformation(mesh.bindMesh, strike);
    report("kick_strike_max_stretch", deformation.maxStretch, "x");
    report("kick_strike_mean_stretch", deformation.meanStretch, "x");
    separationReport(mesh, strike, "kick_strike");
  }
  for (usize c = 0; c < 4U; ++c) {
    kimia::MeshData posed;
    if (kimia::poseMesh(mesh, clips[c].bound, clips[c].bound.duration * 0.5, posed)) {
      const auto deformation = kimia::assets::measureDeformation(mesh.bindMesh, posed);
      char label[64];
      std::snprintf(label, sizeof(label), "pose_%s_mid_max_stretch", clipNames[c]);
      report(label, deformation.maxStretch, "x");
    }
  }

  // ---- World-space foot slide through live gait ---------------------------
  if (!skipWorld) {
    const kimia::i32 leftFoot = skeleton.findBone("LeftFoot");
    const kimia::i32 rightFoot = skeleton.findBone("RightFoot");
    // One fixed material point per foot (bind-pose sole centre), tracked
    // through the run. Tracking "the current lowest vertex" instead would
    // switch heel↔toe at every strike/toe-off and fabricate velocity.
    i32 footVertex[2] = {-1, -1};
    {
      const i32 feet[2] = {leftFoot, rightFoot};
      for (usize foot = 0; foot < 2U; ++foot) {
        f64 bestY = 1e300, bestZ = 0.0;
        for (usize v = 0; v < mesh.skins.size(); ++v) {
          const auto& skin = mesh.skins[v];
          f64 best = 0.0;
          kimia::i32 dominant = -1;
          for (kimia::u32 i = 0; i < kimia::kMaxBoneInfluences; ++i) {
            if (skin.weights[i] > best) {
              best = skin.weights[i];
              dominant = static_cast<kimia::i32>(skin.bones[i]);
            }
          }
          if (dominant != feet[foot]) continue;
          const kimia::Vec3& p = mesh.bindMesh.positions[v];
          if (p.y < bestY - 1e-9 || (std::abs(p.y - bestY) <= 1e-9 && std::abs(p.z) < std::abs(bestZ))) {
            bestY = p.y;
            bestZ = p.z;
            footVertex[foot] = static_cast<i32>(v);
          }
        }
      }
    }

    kimia::WorldEditor world;
    if (worldPath.empty()) {
      // Match fixture (the phase-43/44 test's recipe): street_iran with its
      // Squad role entity re-skinned to the native footballer, so AI bodies
      // pose from .kanim gait clips through the real locomotion path.
      const std::string fixturePath = "build/bench45/anim_world.kimia";
      std::error_code ec;
      std::filesystem::create_directories("build/bench45", ec);
      const std::string absChar =
          std::filesystem::absolute(characterPath).string();
      const std::string absDir = absChar.substr(0U, absChar.find_last_of('/') + 1U);
      kimia::WorldEditor base;
      if (!base.loadWorld("Worlds/street_iran.kimia", error)) {
        std::printf("FAIL fixture base world: %s\n", error.c_str());
        return 1;
      }
      std::string saved;
      if (!kimia::WorldIO::save(base.world(), saved)) {
        std::printf("FAIL fixture save\n");
        return 1;
      }
      std::string text;
      usize cursor = 0U;
      while (cursor <= saved.size()) {
        const usize end = saved.find('\n', cursor);
        const std::string line =
            saved.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
        if (line.rfind("e \"Squad\"", 0U) != 0U) text += line + "\n";
        if (end == std::string::npos) break;
        cursor = end + 1U;
      }
      text += "e \"Squad\" mesh cube pos 0.000000 0.000000 0.000000 scale 1.000000 1.000000 1.000000 meshfile \"" +
              absChar +
              "\" color 0.250000 0.450000 0.950000 rough 0.600000"
              " anim \"idle\" \"idle\" loop 1.000000 \"" +
              absDir + "footballer/idle.kanim\" anim \"walk\" \"walk\" loop 1.000000 \"" + absDir +
              "footballer/walk.kanim\" anim \"run\" \"run\" loop 1.000000 \"" + absDir +
              "footballer/run.kanim\"\n";
      {
        std::ofstream out(fixturePath);
        out << text;
        if (!out) {
          std::printf("FAIL fixture write %s\n", fixturePath.c_str());
          return 1;
        }
      }
      worldPath = fixturePath;
    }
    if (!world.loadWorld(worldPath, error)) {
      std::printf("FAIL world %s: %s\n", worldPath.c_str(), error.c_str());
      return 1;
    }
    if (!world.enterPlayMode()) {
      std::printf("FAIL enterPlayMode\n");
      return 1;
    }
    std::vector<kimia::u32> sampled;
    for (const kimia::u32 id : world.squadIds()) {
      if (id == kimia::kPrimaryCharacter) continue;
      sampled.push_back(id);
      if (sampled.size() >= 2U) break;
    }

    const auto footLocalMin = [&](const kimia::MeshData& posedMesh, usize foot) {
      const i32 v = footVertex[foot];
      return v >= 0 ? posedMesh.positions[static_cast<usize>(v)] : kimia::Vec3{0.0, 0.0, 0.0};
    };
    const auto toWorld = [&](kimia::u32 id, const kimia::Vec3& local) {
      const kimia::Vec3 body = world.squadPosition(id);
      const f64 yaw = world.squadFacing(id);
      const f64 c = std::cos(yaw), s = std::sin(yaw);
      return kimia::Vec3{body.x + local.x * c + local.z * s, body.y - 0.5 + local.y,
                         body.z - local.x * s + local.z * c};
    };

    struct PhaseStats {
      f64 maxSpeed = 0.0, sum = 0.0;
      long long samples = 0;
    };
    // Samples are collected first, then scored with a RELATIVE contact band
    // (within 40 mm of the phase's lowest foot height) — the same rule the
    // clip validator uses. An absolute band would report "no contact" for a
    // clip whose authored bob keeps the sole 5 cm off the bind ground.
    struct Sample {
      kimia::Vec3 world;
      f64 localY = 0.0;
      kimia::WorldEditor::Gait gait = kimia::WorldEditor::Gait::Idle;
      i32 clipAge = 0;  // frames since this character's clip last changed
    };
    const auto runPhase = [&](const char* tag, f64 skill, i32 frames) {
      world.setAiSkill(skill);
      std::vector<std::vector<Sample>> tracks(sampled.size() * 2U);
      std::vector<std::string> prevClip(sampled.size());
      std::vector<i32> clipAge(sampled.size(), 0);
      kimia::MeshData posedMesh;
      for (i32 f = 0; f < frames; ++f) {
        world.update(1.0 / 60.0);
        for (usize si = 0; si < sampled.size(); ++si) {
          const kimia::u32 id = sampled[si];
          if (!world.posedCharacterMesh(id, posedMesh)) continue;
          const std::string clipNow = world.characterClip(id);
          clipAge[si] = clipNow == prevClip[si] ? clipAge[si] + 1 : 0;
          prevClip[si] = clipNow;
          for (usize foot = 0; foot < 2U; ++foot) {
            const kimia::Vec3 local = footLocalMin(posedMesh, foot);
            tracks[si * 2U + foot].push_back(
                Sample{toWorld(id, local), local.y, world.gaitState(id), clipAge[si]});
          }
        }
      }
      PhaseStats stats;
      std::vector<f64> speeds;
      std::vector<f64> speedsWalk, speedsRun, speedsOther, speedsWalkSettled, speedsRunSettled;
      f64 minY = 1e300;
      for (const auto& track : tracks) {
        for (const Sample& s : track) minY = std::min(minY, s.localY);
      }
      for (const auto& track : tracks) {
        for (usize i = 1; i < track.size(); ++i) {
          if (track[i].localY > minY + 0.04 && track[i - 1U].localY > minY + 0.04) continue;
          // Formation resets and tackle knockdowns teleport the body; a
          // >0.5 m single-frame jump is a teleport, not foot motion.
          if ((track[i].world - track[i - 1U].world).length() > 0.5) continue;
          const f64 vx = (track[i].world.x - track[i - 1U].world.x) * 60.0;
          const f64 vz = (track[i].world.z - track[i - 1U].world.z) * 60.0;
          const f64 speed = std::sqrt(vx * vx + vz * vz);
          stats.maxSpeed = std::max(stats.maxSpeed, speed);
          stats.sum += speed;
          ++stats.samples;
          speeds.push_back(speed);
          if (track[i].gait == kimia::WorldEditor::Gait::Walk) {
            speedsWalk.push_back(speed);
            if (track[i].clipAge >= 18) speedsWalkSettled.push_back(speed);
          } else if (track[i].gait == kimia::WorldEditor::Gait::Run || track[i].gait == kimia::WorldEditor::Gait::Sprint) {
            speedsRun.push_back(speed);
            if (track[i].clipAge >= 18) speedsRunSettled.push_back(speed);
          } else speedsOther.push_back(speed);
        }
      }
      std::sort(speeds.begin(), speeds.end());
      const f64 p95 = speeds.empty() ? 0.0 : speeds[static_cast<usize>(0.95 * static_cast<f64>(speeds.size() - 1U))];
      char label[64];
      std::snprintf(label, sizeof(label), "world_%s_foot_slide_max", tag);
      report(label, stats.maxSpeed, "m/s");
      std::snprintf(label, sizeof(label), "world_%s_foot_slide_mean", tag);
      report(label, stats.samples > 0 ? stats.sum / static_cast<f64>(stats.samples) : 0.0, "m/s");
      std::snprintf(label, sizeof(label), "world_%s_foot_slide_p95", tag);
      report(label, p95, "m/s");
      std::snprintf(label, sizeof(label), "world_%s_contact_samples", tag);
      reportCount(label, stats.samples);
      const auto gaitMean = [](const std::vector<f64>& v) {
        return v.empty() ? 0.0 : std::accumulate(v.begin(), v.end(), 0.0) / static_cast<f64>(v.size());
      };
      std::snprintf(label, sizeof(label), "world_%s_walkgait_mean", tag);
      report(label, gaitMean(speedsWalk), "m/s");
      std::snprintf(label, sizeof(label), "world_%s_walkgait_samples", tag);
      reportCount(label, static_cast<long long>(speedsWalk.size()));
      std::snprintf(label, sizeof(label), "world_%s_rungait_mean", tag);
      report(label, gaitMean(speedsRun), "m/s");
      std::snprintf(label, sizeof(label), "world_%s_rungait_samples", tag);
      reportCount(label, static_cast<long long>(speedsRun.size()));
      std::snprintf(label, sizeof(label), "world_%s_walkgait_settled_mean", tag);
      report(label, gaitMean(speedsWalkSettled), "m/s");
      std::snprintf(label, sizeof(label), "world_%s_walkgait_settled_samples", tag);
      reportCount(label, static_cast<long long>(speedsWalkSettled.size()));
      std::snprintf(label, sizeof(label), "world_%s_rungait_settled_mean", tag);
      report(label, gaitMean(speedsRunSettled), "m/s");
      std::snprintf(label, sizeof(label), "world_%s_rungait_settled_samples", tag);
      reportCount(label, static_cast<long long>(speedsRunSettled.size()));
      std::snprintf(label, sizeof(label), "world_%s_othergait_mean", tag);
      report(label, gaitMean(speedsOther), "m/s");
      std::snprintf(label, sizeof(label), "world_%s_min_foot_y", tag);
      report(label, minY < 1e299 ? minY : 0.0, "m");
    };

    if (probe && !sampled.empty()) {
      // Diagnostic: condition the foot-slide samples on steady straight
      // Walk (no yaw rate, walk clip actually playing) to separate the
      // mechanism (rate matching) from match chaos (turns, actions).
      world.setAiSkill(0.2);
      const kimia::u32 pid = sampled[0];
      const auto footPt = [&](const kimia::MeshData& pm, usize foot) {
        const i32 v = footVertex[foot];
        return v >= 0 ? pm.positions[static_cast<usize>(v)] : kimia::Vec3{0.0, 0.0, 0.0};
      };
      struct P { kimia::Vec3 w; f64 ly; f64 yaw; bool walk; f64 bodySpeed; f64 footZ; i32 clipAge; };
      std::vector<P> pts[2];
      kimia::MeshData pm;
      std::string prevClipName;
      i32 clipAgeNow = 0;
      kimia::Vec3 prevBody = world.squadPosition(pid);
      for (i32 f = 0; f < 900; ++f) {
        world.update(1.0 / 60.0);
        const kimia::Vec3 bodyNow = world.squadPosition(pid);
        const f64 bodySpeed = (bodyNow - prevBody).length() * 60.0;
        prevBody = bodyNow;
        if (!world.posedCharacterMesh(pid, pm)) continue;
        const std::string clipNow2 = world.characterClip(pid);
        clipAgeNow = clipNow2 == prevClipName ? clipAgeNow + 1 : 0;
        prevClipName = clipNow2;
        const bool isWalk = world.gaitState(pid) == kimia::WorldEditor::Gait::Walk &&
                            world.characterClip(pid) == "walk";
        for (usize foot = 0; foot < 2U; ++foot) {
          const kimia::Vec3 local = footPt(pm, foot);
          pts[foot].push_back(P{toWorld(pid, local), local.y, world.squadFacing(pid), isWalk, bodySpeed,
                                local.z, clipAgeNow});
        }
      }
      f64 minY = 1e300;
      for (auto& t : pts) for (const auto& q : t) minY = std::min(minY, q.ly);
      const auto stats = [&](bool steadyOnly) {
        f64 sum = 0.0, mx = 0.0;
        long long n = 0;
        for (auto& t : pts) {
          for (usize i = 1; i < t.size(); ++i) {
            if (t[i].ly > minY + 0.04 && t[i - 1U].ly > minY + 0.04) continue;
            if ((t[i].w - t[i - 1U].w).length() > 0.5) continue;
            if (steadyOnly && !(t[i].walk && t[i].clipAge >= 18 &&
                                 std::abs(t[i].yaw - t[i - 1U].yaw) < 0.004))
              continue;
            const f64 vx = (t[i].w.x - t[i - 1U].w.x) * 60.0;
            const f64 vz = (t[i].w.z - t[i - 1U].w.z) * 60.0;
            const f64 sp = std::sqrt(vx * vx + vz * vz);
            sum += sp; mx = std::max(mx, sp); ++n;
          }
        }
        return std::pair<f64, long long>{n > 0 ? sum / static_cast<f64>(n) : 0.0, n};
      };
      const auto all = stats(false);
      const auto steady = stats(true);
      std::printf("probe pid=%u all: mean=%.3f n=%lld | steadyWalkStraight: mean=%.3f n=%lld minY=%.3f\n",
                  pid, all.first, all.second, steady.first, steady.second, minY);
      // Implied playback rate from the left sole's local-Z zero crossings
      // during Walk samples: crossings/2 = cycles over the walk frames.
      {
        long long crossings = 0, walkFrames = 0;
        f64 bodySum = 0.0;
        long long bodyN = 0;
        f64 prevZ = 0.0;
        bool havePrev = false;
        for (const P& q : pts[0]) {
          if (!q.walk) {
            havePrev = false;
            continue;
          }
          ++walkFrames;
          bodySum += q.bodySpeed;
          ++bodyN;
          if (havePrev && ((prevZ < 0.0 && q.footZ >= 0.0) || (prevZ >= 0.0 && q.footZ < 0.0))) ++crossings;
          prevZ = q.footZ;
          havePrev = true;
        }
        const f64 cycles = static_cast<f64>(crossings) * 0.5;
        const f64 sec = static_cast<f64>(walkFrames) / 60.0;
        const f64 impliedRate = sec > 0.0 ? cycles * 0.8 / sec : 0.0;  // walk duration 0.8s
        std::printf("probe walkFrames=%lld crossings=%lld impliedRate=%.3f meanBodySpeed=%.3f\n",
                    walkFrames, crossings, impliedRate,
                    bodyN > 0 ? bodySum / static_cast<f64>(bodyN) : 0.0);
      }
    }
    runPhase("run_skill06", 0.6, 720);
    runPhase("walk_skill02", 0.2, 720);
    runPhase("idle_settle", 0.0, 420);
    std::printf("# VmRSS at end:%s\n", readRss().c_str());
  }
  (void)sink;
  return 0;
}
