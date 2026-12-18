#include <kimia/CharacterFormats.h>
#include <kimia/Hair.h>
#include <kimia/Skeleton.h>
#include <kimia_test.h>

#include <cmath>
#include <limits>
#include <string>

namespace {

using kimia::AnimationClip;
using kimia::HairAsset;
using kimia::HairBinding;
using kimia::HairBudget;
using kimia::HairRenderMode;
using kimia::HairRenderSettings;
using kimia::HairRenderStatus;
using kimia::HairSimReport;
using kimia::HairSimSettings;
using kimia::HairSimState;
using kimia::HairStrand;
using kimia::Mat4;
using kimia::MeshData;
using kimia::Quat;
using kimia::Skeleton;
using kimia::Transform3D;
using kimia::Vec3;
using kimia::bindHair;
using kimia::buildHairMesh;
using kimia::computeWorldMatrices;
using kimia::f64;
using kimia::i32;
using kimia::assets::parseCharacterText;
using kimia::parseHairText;
using kimia::poseHairRigid;
using kimia::resetHairSim;
using kimia::stepHairSim;
using kimia::usize;
using kimia::validateHairAsset;
using kimia::assets::writeCharacterText;
using kimia::writeHairText;

constexpr f64 kNan = std::numeric_limits<f64>::quiet_NaN();

HairStrand makeStrand(f64 xOffset, usize points = 5) {
  HairStrand strand;
  strand.thicknessRoot = 0.008;
  strand.thicknessTip = 0.002;
  strand.color = Vec3{0.2, 0.15, 0.1};
  for (usize i = 0; i < points; ++i) {
    const f64 t = static_cast<f64>(i) / static_cast<f64>(points - 1);
    strand.points.push_back(Vec3{xOffset, 1.62 - 0.22 * t, -0.05 * t});
  }
  return strand;
}

HairAsset makeHair() {
  HairAsset asset;
  asset.name = "TestHair";
  asset.attachmentBoneName = "Head";
  asset.strands.push_back(makeStrand(0.0));
  asset.strands.push_back(makeStrand(0.03));
  return asset;
}

std::vector<Transform3D> restLocals(const Skeleton& rig) {
  std::vector<Transform3D> locals(rig.boneCount());
  for (usize i = 0; i < rig.boneCount(); ++i) {
    locals[i] = rig.bones[i].restPose;
  }
  return locals;
}

f64 dist(const Vec3& a, const Vec3& b) {
  return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) +
                   (a.z - b.z) * (a.z - b.z));
}

KIMIA_TEST(hair_asset_validation_rejects_bad_input) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  HairBudget budget;
  std::string error;

  HairAsset valid = makeHair();
  KIMIA_REQUIRE(validateHairAsset(valid, &rig, budget, error));

  HairAsset bad = valid;
  bad.strands[0].points[2].x = kNan;
  KIMIA_REQUIRE(!validateHairAsset(bad, &rig, budget, error));
  KIMIA_REQUIRE(error.find("non-finite") != std::string::npos);

  bad = valid;
  bad.strands[0].points.resize(1);
  KIMIA_REQUIRE(!validateHairAsset(bad, &rig, budget, error));

  bad = valid;
  bad.strands[1].thicknessTip = 0.05;  // thicker than the root
  KIMIA_REQUIRE(!validateHairAsset(bad, &rig, budget, error));

  bad = valid;
  bad.strands.push_back(makeStrand(0.06));
  HairBudget tiny;
  tiny.maxStrands = 2;
  KIMIA_REQUIRE(!validateHairAsset(bad, &rig, tiny, error));
  KIMIA_REQUIRE(error.find("budget") != std::string::npos);

  bad = valid;
  bad.attachmentBoneName = "Nope";
  KIMIA_REQUIRE(!validateHairAsset(bad, &rig, budget, error));

  bad = valid;
  bad.attachmentBoneName.clear();
  KIMIA_REQUIRE(!validateHairAsset(bad, &rig, budget, error));
  // Without a skeleton the bone cannot be resolved either.
  KIMIA_REQUIRE(!validateHairAsset(bad, nullptr, budget, error));
}

KIMIA_TEST(hair_binding_and_rigid_pose_follow_the_head_bone) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  HairAsset asset = makeHair();
  std::string error;

  HairBinding binding;
  KIMIA_REQUIRE(bindHair(asset, rig, binding, error));
  KIMIA_REQUIRE(binding.bound);
  const i32 head = rig.findBone("Head");
  KIMIA_REQUIRE(head == binding.boneIndex);

  // Rest pose round-trips through bone-local space.
  std::vector<Mat4> world;
  computeWorldMatrices(rig, restLocals(rig), world);
  std::vector<std::vector<Vec3>> posed;
  poseHairRigid(asset, binding, world, posed);
  KIMIA_REQUIRE(posed.size() == 2);
  for (usize s = 0; s < posed.size(); ++s) {
    for (usize i = 0; i < posed[s].size(); ++i) {
      KIMIA_REQUIRE(kimia::test::near(posed[s][i].x, asset.strands[s].points[i].x, 1e-9));
      KIMIA_REQUIRE(kimia::test::near(posed[s][i].y, asset.strands[s].points[i].y, 1e-9));
      KIMIA_REQUIRE(kimia::test::near(posed[s][i].z, asset.strands[s].points[i].z, 1e-9));
    }
  }

  // Pure translation of the head moves every point by the same delta.
  auto locals = restLocals(rig);
  locals[static_cast<usize>(head)].position =
      Vec3{locals[static_cast<usize>(head)].position.x + 1.0,
           locals[static_cast<usize>(head)].position.y + 0.5,
           locals[static_cast<usize>(head)].position.z - 2.0};
  computeWorldMatrices(rig, locals, world);
  poseHairRigid(asset, binding, world, posed);
  KIMIA_REQUIRE(kimia::test::near(posed[0][0].x, asset.strands[0].points[0].x + 1.0, 1e-9));
  KIMIA_REQUIRE(kimia::test::near(posed[0][0].y, asset.strands[0].points[0].y + 0.5, 1e-9));
  KIMIA_REQUIRE(kimia::test::near(posed[0][0].z, asset.strands[0].points[0].z - 2.0, 1e-9));

  // Pure rotation keeps every inter-point distance (rigid follow).
  locals = restLocals(rig);
  locals[static_cast<usize>(head)].rotation =
      Quat::fromAxisAngle(Vec3{0.0, 1.0, 0.0}, 0.7);
  computeWorldMatrices(rig, locals, world);
  poseHairRigid(asset, binding, world, posed);
  for (usize i = 0; i + 1 < posed[0].size(); ++i) {
    const f64 before = dist(asset.strands[0].points[i], asset.strands[0].points[i + 1]);
    const f64 after = dist(posed[0][i], posed[0][i + 1]);
    KIMIA_REQUIRE(kimia::test::near(before, after, 1e-9));
  }
  // The root stays on the bone: distance to the head origin is preserved.
  const Vec3 headOriginRest = world[static_cast<usize>(head)] * Vec3{0, 0, 0};
  locals = restLocals(rig);
  computeWorldMatrices(rig, locals, world);
  const f64 rootToHeadRest =
      dist(asset.strands[0].points[0], world[static_cast<usize>(head)] * Vec3{0, 0, 0});
  locals[static_cast<usize>(head)].rotation =
      Quat::fromAxisAngle(Vec3{0.0, 0.0, 1.0}, 1.1);
  computeWorldMatrices(rig, locals, world);
  poseHairRigid(asset, binding, world, posed);
  const f64 rootToHeadMoved = dist(posed[0][0], world[static_cast<usize>(head)] * Vec3{0, 0, 0});
  KIMIA_REQUIRE(kimia::test::near(rootToHeadRest, rootToHeadMoved, 1e-9));
  (void)headOriginRest;

  // Uniform scale of the head scales the strand with it.
  locals = restLocals(rig);
  locals[static_cast<usize>(head)].scale = Vec3{2.0, 2.0, 2.0};
  computeWorldMatrices(rig, locals, world);
  poseHairRigid(asset, binding, world, posed);
  for (usize i = 0; i + 1 < posed[0].size(); ++i) {
    const f64 before = dist(asset.strands[0].points[i], asset.strands[0].points[i + 1]);
    const f64 after = dist(posed[0][i], posed[0][i + 1]);
    KIMIA_REQUIRE(kimia::test::near(before * 2.0, after, 1e-9));
  }
}

KIMIA_TEST(hair_simulation_preserves_length_and_gravity_pulls_tips) {
  HairAsset asset;
  asset.strands.push_back(makeStrand(0.0, 6));
  // Start horizontal so gravity has somewhere to pull.
  for (usize i = 0; i < asset.strands[0].points.size(); ++i) {
    asset.strands[0].points[i] =
        Vec3{0.05 * static_cast<f64>(i), 1.6, 0.0};
  }

  std::vector<std::vector<Vec3>> rigid{asset.strands[0].points};
  HairSimState state;
  resetHairSim(rigid, asset, state);

  HairSimSettings settings;
  settings.stiffness = 0.0;
  settings.damping = 0.02;
  settings.maxStretch = 1.02;
  settings.substeps = 3;
  settings.constraintIterations = 4;

  HairSimReport report;
  std::string error;
  for (usize frame = 0; frame < 150; ++frame) {
    KIMIA_REQUIRE(stepHairSim(rigid, 1.0 / 60.0, settings, state, report, error));
  }

  // Gravity swung the tip down.
  KIMIA_REQUIRE(state.points[0].back().y < 1.6 - 0.02);
  // The root stays pinned to the rigid root.
  KIMIA_REQUIRE(kimia::test::near(state.points[0][0].x, rigid[0][0].x, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(state.points[0][0].y, rigid[0][0].y, 1e-12));
  // Length constraints hold every segment near its rest length.
  for (usize i = 0; i + 1 < state.points[0].size(); ++i) {
    const f64 len = dist(state.points[0][i], state.points[0][i + 1]);
    KIMIA_REQUIRE(len <= state.restLength[0][i] * settings.maxStretch + 1e-9);
    KIMIA_REQUIRE(len >= state.restLength[0][i] * 0.98 - 1e-9);
  }
  KIMIA_REQUIRE(report.maxStretchObserved <= settings.maxStretch + 1e-6);
  KIMIA_REQUIRE(!report.anyReset);
}

KIMIA_TEST(hair_simulation_collision_keeps_strands_out_of_the_sphere) {
  HairAsset asset;
  asset.strands.push_back(makeStrand(0.0, 6));
  // The strand drops straight through a sphere.
  for (usize i = 0; i < asset.strands[0].points.size(); ++i) {
    asset.strands[0].points[i] = Vec3{0.0, 1.7 - 0.04 * static_cast<f64>(i), 0.0};
  }
  std::vector<std::vector<Vec3>> rigid{asset.strands[0].points};
  HairSimState state;
  resetHairSim(rigid, asset, state);

  HairSimSettings settings;
  settings.stiffness = 0.0;
  settings.gravity = Vec3{0.0, -9.81, 0.0};
  kimia::HairCollisionSphere head;
  head.boneIndex = -1;
  head.centerBoneLocal = Vec3{0.0, 1.62, 0.0};
  head.radius = 0.08;
  settings.collisions.push_back(head);

  HairSimReport report;
  std::string error;
  for (usize frame = 0; frame < 90; ++frame) {
    KIMIA_REQUIRE(stepHairSim(rigid, 1.0 / 60.0, settings, state, report, error));
  }
  for (usize i = 1; i < state.points[0].size(); ++i) {
    const f64 d = dist(state.points[0][i], head.centerBoneLocal);
    KIMIA_REQUIRE(d >= head.radius + 0.0015 - 1e-6);
  }
}

KIMIA_TEST(hair_simulation_reset_after_teleport_and_nan_resistance) {
  HairAsset asset = makeHair();
  std::vector<std::vector<Vec3>> rigid{asset.strands[0].points, asset.strands[1].points};
  HairSimState state;
  resetHairSim(rigid, asset, state);

  HairSimSettings settings;
  HairSimReport report;
  std::string error;
  KIMIA_REQUIRE(stepHairSim(rigid, 1.0 / 60.0, settings, state, report, error));
  KIMIA_REQUIRE(!report.anyReset);

  // Teleport: the rigid root jumps far away; the strand snaps to it.
  std::vector<std::vector<Vec3>> moved = rigid;
  for (auto& strand : moved) {
    for (auto& p : strand) {
      p.x += 2.5;
    }
  }
  KIMIA_REQUIRE(stepHairSim(moved, 1.0 / 60.0, settings, state, report, error));
  KIMIA_REQUIRE(report.anyReset);
  KIMIA_REQUIRE(report.resetStrands == 2);
  KIMIA_REQUIRE(kimia::test::near(state.points[0][1].x, moved[0][1].x, 1e-12));

  // Non-finite timestep resets instead of poisoning the state.
  KIMIA_REQUIRE(stepHairSim(moved, kNan, settings, state, report, error));
  KIMIA_REQUIRE(report.anyReset);
  KIMIA_REQUIRE(kimia::test::near(state.points[1][2].x, moved[1][2].x, 1e-12));

  // A state that does not match the rigid input fails cleanly and resets.
  HairSimState mismatched;
  resetHairSim(rigid, asset, mismatched);
  mismatched.points[0].pop_back();
  KIMIA_REQUIRE(!stepHairSim(moved, 1.0 / 60.0, settings, mismatched, report, error));
  KIMIA_REQUIRE(!error.empty());
  KIMIA_REQUIRE(mismatched.points[0].size() == moved[0].size());
}

KIMIA_TEST(hair_render_strands_build_tapered_tubes_and_budget_clamps) {
  HairAsset asset = makeHair();  // 2 strands x 5 points
  std::vector<std::vector<Vec3>> world{asset.strands[0].points, asset.strands[1].points};

  HairRenderSettings settings;
  settings.mode = HairRenderMode::Strands;
  settings.radialSides = 3;
  HairBudget budget;
  MeshData mesh;
  HairRenderStatus status;
  std::string error;
  KIMIA_REQUIRE(buildHairMesh(asset, world, settings, budget, mesh, status, error));
  KIMIA_REQUIRE(mesh.isValid());
  KIMIA_REQUIRE(status.active == HairRenderMode::Strands);
  KIMIA_REQUIRE(status.strandsBuilt == 2);
  KIMIA_REQUIRE(status.segmentsBuilt == 8);
  KIMIA_REQUIRE(status.trianglesBuilt == 2 * 4 * 3 * 2);
  KIMIA_REQUIRE(mesh.positions.size() == 2 * 5 * 3);

  // Taper: the root ring is wider than the tip ring.
  const f64 rootSpread = dist(mesh.positions[0], mesh.positions[1]);
  const f64 tipSpread = dist(mesh.positions[12], mesh.positions[13]);
  KIMIA_REQUIRE(rootSpread > tipSpread);

  // Render budget drops overflow strands and says so.
  settings.maxStrands = 1;
  KIMIA_REQUIRE(buildHairMesh(asset, world, settings, budget, mesh, status, error));
  KIMIA_REQUIRE(status.strandsBuilt == 1);
  KIMIA_REQUIRE(!status.reason.empty());

  // Off switch: empty mesh, scene untouched.
  settings.mode = HairRenderMode::Off;
  MeshData before;
  KIMIA_REQUIRE(buildHairMesh(asset, world, settings, budget, before, status, error));
  KIMIA_REQUIRE(before.positions.empty());
  KIMIA_REQUIRE(status.active == HairRenderMode::Off);

  // Non-finite world data is rejected transactionally.
  MeshData sentinel;
  sentinel.positions.push_back(Vec3{9, 9, 9});
  auto poisoned = world;
  poisoned[0][2].y = kNan;
  KIMIA_REQUIRE(!buildHairMesh(asset, poisoned, settings, budget, sentinel, status, error));
  KIMIA_REQUIRE(sentinel.positions.size() == 1);
}

KIMIA_TEST(hair_card_fallback_is_distinct_and_labeled) {
  HairAsset asset;
  for (usize s = 0; s < 8; ++s) {
    asset.strands.push_back(makeStrand(0.01 * static_cast<f64>(s), 5));
  }
  std::vector<std::vector<Vec3>> world;
  for (const auto& strand : asset.strands) world.push_back(strand.points);

  HairBudget budget;
  MeshData mesh;
  HairRenderStatus status;
  std::string error;

  HairRenderSettings cards;
  cards.mode = HairRenderMode::CardsFallback;
  cards.cardClusters = 2;
  cards.cardSegments = 4;
  KIMIA_REQUIRE(buildHairMesh(asset, world, cards, budget, mesh, status, error));
  KIMIA_REQUIRE(status.active == HairRenderMode::CardsFallback);
  KIMIA_REQUIRE(status.trianglesBuilt == 2 * 4 * 2);
  KIMIA_REQUIRE(status.reason.find("not strand") != std::string::npos);

  HairRenderSettings strands;
  strands.mode = HairRenderMode::Strands;
  strands.radialSides = 3;
  MeshData strandMesh;
  KIMIA_REQUIRE(buildHairMesh(asset, world, strands, budget, strandMesh, status, error));
  KIMIA_REQUIRE(status.active == HairRenderMode::Strands);
  // Deliberately different geometry: far more triangles, per-strand topology.
  KIMIA_REQUIRE(strandMesh.triangleCount() != mesh.triangleCount());
  KIMIA_REQUIRE(strandMesh.triangleCount() > mesh.triangleCount());
}

KIMIA_TEST(hair_text_round_trip_validation_and_kchar_reference) {
  const Skeleton rig = kimia::makeFigureRig(1.7);
  HairAsset asset = makeHair();
  asset.strands[0].color = Vec3{0.3125, -0.5, 1234.5678};

  const std::string text = writeHairText(asset);
  HairAsset parsed;
  std::string error;
  KIMIA_REQUIRE(parseHairText(text, parsed, error, &rig));
  KIMIA_REQUIRE(parsed.name == asset.name);
  KIMIA_REQUIRE(parsed.attachmentBoneName == "Head");
  KIMIA_REQUIRE(parsed.attachmentBone == rig.findBone("Head"));
  KIMIA_REQUIRE(parsed.strands.size() == asset.strands.size());
  for (usize s = 0; s < asset.strands.size(); ++s) {
    KIMIA_REQUIRE(parsed.strands[s].points.size() == asset.strands[s].points.size());
    KIMIA_REQUIRE(kimia::test::near(parsed.strands[s].thicknessRoot,
                                    asset.strands[s].thicknessRoot, 1e-15));
    KIMIA_REQUIRE(kimia::test::near(parsed.strands[s].color.z,
                                    asset.strands[s].color.z, 1e-12));
    for (usize i = 0; i < asset.strands[s].points.size(); ++i) {
      KIMIA_REQUIRE(kimia::test::near(parsed.strands[s].points[i].x,
                                      asset.strands[s].points[i].x, 1e-15));
    }
  }
  // Writing the parsed asset again reproduces the same bytes.
  KIMIA_REQUIRE(writeHairText(parsed) == text);

  // Strict validation of malformed input.
  HairAsset rejected;
  KIMIA_REQUIRE(!parseHairText("nope 1\nend\n", rejected, error));
  KIMIA_REQUIRE(!parseHairText("khair 1\nname a\n", rejected, error));  // no end
  KIMIA_REQUIRE(!parseHairText("khair 1\npoint 0 0 0\nend\n", rejected, error));
  KIMIA_REQUIRE(!parseHairText(
      "khair 1\nstrand 1 0.5 1 1 1\nstrand 1 0.5 1 1 1\nend\n", rejected, error));
  KIMIA_REQUIRE(!parseHairText(
      "khair 1\nattach Nope\nstrand 1 0.5 1 1 1\npoint 0 0 0\npoint 0 1 0\n"
      "endstrand\nend\n",
      rejected, error, &rig));

  // A kchar hair reference is parsed as data and NEVER loaded: the parse
  // succeeds although the referenced file does not exist.
  kimia::assets::CharacterAsset character;
  character.header.name = "TestChar";
  character.skeleton = rig;
  kimia::assets::CharacterPart part;
  part.name = "Body";
  part.mesh.positions = {Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0, 1, 0}};
  part.mesh.normals = {Vec3{0, 0, 1}, Vec3{0, 0, 1}, Vec3{0, 0, 1}};
  part.mesh.indices = {0, 1, 2};
  character.parts.push_back(part);
  character.hairFile = "hair/missing-reference.khair";
  character.hairBone = "Head";

  const std::string kchar = kimia::assets::writeCharacterText(character);
  kimia::assets::CharacterAsset roundTrip;
  KIMIA_REQUIRE(kimia::assets::parseCharacterText(kchar, roundTrip, error));
  KIMIA_REQUIRE(roundTrip.hairFile == "hair/missing-reference.khair");
  KIMIA_REQUIRE(roundTrip.hairBone == "Head");
  // The hair file itself loads only on explicit request.
  HairAsset loaded;
  KIMIA_REQUIRE(!kimia::loadHairFile(roundTrip.hairFile, loaded, error));
  KIMIA_REQUIRE(error.find("cannot open") != std::string::npos);
}

}  // namespace
