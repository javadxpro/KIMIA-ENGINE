#include <kimia/CinePost.h>
#include <kimia/Image.h>
#include <kimia/Mat4.h>
#include <kimia/Quat.h>
#include <kimia/Mesh.h>
#include <kimia/Pbr.h>
#include <kimia/Renderer.h>
#include <kimia_test.h>

#include <cmath>
#include <vector>

namespace {

using kimia::Image;
using kimia::Mat4;
using kimia::MeshData;
using kimia::RenderObject;
using kimia::RenderScene;
using kimia::SoftwareFrameBuffers;
using kimia::Vec2;
using kimia::Vec3;
using kimia::f64;
using kimia::i32;
using kimia::u8;
using kimia::u32;
using kimia::Quat;
using kimia::usize;

Image grayImage(i32 w, i32 h, u8 value) {
  Image img;
  img.width = w;
  img.height = h;
  img.channels = 3;
  img.pixels.assign(static_cast<usize>(w) * static_cast<usize>(h) * 3U, value);
  return img;
}

Image checkerImage(i32 cells) {
  Image img;
  img.width = cells;
  img.height = cells;
  img.channels = 3;
  img.pixels.resize(static_cast<usize>(cells) * static_cast<usize>(cells) * 3U);
  for (i32 y = 0; y < cells; ++y) {
    for (i32 x = 0; x < cells; ++x) {
      const u8 v = ((x + y) % 2 == 0) ? 210U : 90U;
      u8* p = img.at(x, y);
      p[0] = v;
      p[1] = v;
      p[2] = v;
    }
  }
  return img;
}

// A ground plane with a red cube over it — small enough to render in a
// test, big enough for shadows/reflections/motion to land on pixels.
struct GroundScene {
  MeshData plane = kimia::makePlane(24.0, 24.0);
  MeshData cube = kimia::makeCube(1.2);
  Image texture = checkerImage(8);
  RenderScene scene;

  GroundScene() {
    scene.view = Mat4::lookAt(Vec3{0.0, 5.0, 10.0}, Vec3{0.0, 0.0, -1.0}, Vec3{0.0, 1.0, 0.0});
    const f64 aspect = 96.0 / 72.0;
    scene.projection = Mat4::perspective(3.14159265358979323846 / 3.0, aspect, 0.1, 100.0);
    scene.cameraPosition = Vec3{0.0, 5.0, 10.0};
    scene.lightDirection = Vec3{-0.35, -0.8, -0.45};
    scene.lightColor = Vec3{1.1, 1.05, 0.95};
    scene.ambient = 0.35;
    RenderObject ground{&plane, Mat4{}, Vec3{1.0, 1.0, 1.0}, 0.85};
    ground.texture = &texture;
    scene.objects.push_back(ground);
    scene.objects.push_back(RenderObject{
        &cube, Mat4::translation(Vec3{-0.8, 1.2, -1.2}), Vec3{0.85, 0.2, 0.15}, 0.4});
  }
};

i32 luminance(const Image& img, i32 x, i32 y) {
  const u8* p = img.at(x, y);
  return static_cast<i32>(p[0]) + static_cast<i32>(p[1]) + static_cast<i32>(p[2]);
}

i32 countChangedBeyond(const Image& a, const Image& b, i32 threshold) {
  i32 changed = 0;
  for (i32 y = 0; y < a.height; ++y) {
    for (i32 x = 0; x < a.width; ++x) {
      if (std::abs(luminance(a, x, y) - luminance(b, x, y)) > threshold) ++changed;
    }
  }
  return changed;
}

}  // namespace

KIMIA_TEST(cine_noise_helpers_are_deterministic) {
  KIMIA_REQUIRE(kimia::cineHash2(7, -3) == kimia::cineHash2(7, -3));
  KIMIA_REQUIRE(kimia::cineHash2(0, 0) >= 0.0 && kimia::cineHash2(12345, -987) < 1.0);
  // At a lattice point value noise returns that cell's hash exactly.
  KIMIA_REQUIRE(kimia::valueNoise2(3.0, 4.0) == kimia::cineHash2(3, 4));
  const f64 f = kimia::fbm2(2.5, 9.1, 3);
  KIMIA_REQUIRE(f >= 0.0 && f <= 1.0);
  // The breakup factor stays in its clamp and actually varies in space.
  f64 lo = 1e9;
  f64 hi = -1e9;
  for (i32 i = -20; i <= 20; ++i) {
    const f64 v = kimia::proceduralDetailFactor(Vec3{i * 0.7, 0.0, i * 1.3}, Vec3{0.0, 1.0, 0.0});
    lo = std::min(lo, v);
    hi = std::max(hi, v);
    KIMIA_REQUIRE(v >= 0.6 && v <= 1.45);
  }
  KIMIA_REQUIRE(hi - lo > 0.05);
}

KIMIA_TEST(cine_wet_surface_has_dry_wet_and_puddle_states) {
  bool foundDry = false;
  bool foundWet = false;
  bool foundPuddle = false;
  for (f64 x = -40.0; x <= 40.0 && !(foundDry && foundWet && foundPuddle); x += 0.37) {
    for (f64 z = -40.0; z <= 40.0; z += 0.41) {
      const kimia::WetSurface w = kimia::wetSurfaceAt(x, z, 0.85, 1.0);
      if (w.roughness > 0.8 && w.puddle < 0.05) foundDry = true;
      if (w.puddle > 0.85 && w.roughness < 0.15) foundPuddle = true;
      if (w.roughness > 0.12 && w.roughness < 0.32 && w.puddle < 0.5) foundWet = true;
    }
  }
  KIMIA_REQUIRE(foundDry);
  KIMIA_REQUIRE(foundWet);
  KIMIA_REQUIRE(foundPuddle);
  // Wetness 0 is the authored scalar, untouched.
  const kimia::WetSurface dry = kimia::wetSurfaceAt(3.0, 4.0, 0.85, 0.0);
  KIMIA_REQUIRE(dry.roughness == 0.85 && dry.puddle == 0.0);
}

KIMIA_TEST(cine_height_fog_hugs_the_ground) {
  const f64 nearGround = kimia::heightFogFactor(30.0, 0.0, 0.02, 3.0);
  const f64 highUp = kimia::heightFogFactor(30.0, 6.0, 0.02, 3.0);
  KIMIA_REQUIRE(nearGround < highUp && highUp < 1.0);
  KIMIA_REQUIRE(kimia::heightFogFactor(0.0, 0.0, 0.02, 3.0) == 1.0);
  // Legacy mode (heightScale 0) is the exp2 curve the engine always had.
  const f64 legacy = kimia::heightFogFactor(30.0, 2.0, 0.02, 0.0);
  KIMIA_REQUIRE(std::abs(legacy - std::exp(-0.36)) < 1e-12);
  KIMIA_REQUIRE(std::abs(kimia::sunForwardScatter(Vec3{0.0, 0.0, -1.0}, Vec3{0.0, 0.0, -1.0}) - 1.0) < 1e-12);
  KIMIA_REQUIRE(kimia::sunForwardScatter(Vec3{1.0, 0.0, 0.0}, Vec3{0.0, 0.0, -1.0}) < 1e-9);
}

KIMIA_TEST(cine_clearcoat_peaks_at_grazing_and_perturb_tilts) {
  const Vec3 normal{0.0, 1.0, 0.0};
  const Vec3 lightDir = Vec3{0.0, 0.2, 0.98}.normalized();
  const Vec3 faceOn{0.0, 1.0, 0.0};
  const Vec3 grazing = Vec3{0.0, 0.2, -0.98}.normalized();
  // Grazing view: the lacquer Fresnel rises toward 1 and the coat
  // flashes; face-on it is a faint 4% sheen.
  const Vec3 coatFace = kimia::clearcoatRadiance(1.0, 0.4, normal, faceOn, lightDir, Vec3{1.0, 1.0, 1.0});
  const Vec3 coatGraze = kimia::clearcoatRadiance(1.0, 0.4, normal, grazing, lightDir, Vec3{1.0, 1.0, 1.0});
  const f64 lumFace = coatFace.x + coatFace.y + coatFace.z;
  const f64 lumGraze = coatGraze.x + coatGraze.y + coatGraze.z;
  KIMIA_REQUIRE(lumFace >= 0.0);
  KIMIA_REQUIRE(lumGraze > 3.0 * lumFace);
  const Vec3 none = kimia::clearcoatRadiance(0.0, 0.4, normal, grazing, lightDir, Vec3{1.0, 1.0, 1.0});
  KIMIA_REQUIRE(none.x == 0.0 && none.y == 0.0 && none.z == 0.0);

  const Vec3 tilted = kimia::perturbNormal(normal, Vec3{1.0, 0.0, 0.0}, Vec3{0.0, 0.0, 1.0}, 0.5, 0.0);
  KIMIA_REQUIRE(tilted.x > 0.3);
  KIMIA_REQUIRE(std::abs(tilted.length() - 1.0) < 1e-9);
  KIMIA_REQUIRE(kimia::dot(tilted, normal) < 1.0);
}

KIMIA_TEST(cine_noise_breaks_up_flat_ground) {
  GroundScene fixture;
  Image plain;
  KIMIA_REQUIRE(kimia::renderSoftware(fixture.scene, 96, 72, Vec3{0.4, 0.45, 0.5}, plain));
  fixture.scene.proceduralNoise = 1.0;
  Image noisy;
  KIMIA_REQUIRE(kimia::renderSoftware(fixture.scene, 96, 72, Vec3{0.4, 0.45, 0.5}, noisy));
  KIMIA_REQUIRE(countChangedBeyond(plain, noisy, 24) > 30);
}

KIMIA_TEST(cine_shadow_map_casts_a_soft_shadow) {
  GroundScene fixture;
  Image unshadowed;
  KIMIA_REQUIRE(kimia::renderSoftware(fixture.scene, 96, 72, Vec3{0.4, 0.45, 0.5}, unshadowed));
  fixture.scene.softwareShadows = true;
  fixture.scene.shadowSoftness = 2.5;
  Image shadowed;
  KIMIA_REQUIRE(kimia::renderSoftware(fixture.scene, 96, 72, Vec3{0.4, 0.45, 0.5}, shadowed));
  // The cube's shadow must darken a patch of ground measurably.
  i32 darker = 0;
  for (i32 y = 0; y < 72; ++y) {
    for (i32 x = 0; x < 96; ++x) {
      if (luminance(shadowed, x, y) < luminance(unshadowed, x, y) - 40) ++darker;
    }
  }
  KIMIA_REQUIRE(darker > 40);
}

KIMIA_TEST(cine_planar_reflection_tints_the_ground) {
  GroundScene fixture;
  fixture.scene.objects[0].reflectivity = 0.85;
  Image plain;
  KIMIA_REQUIRE(kimia::renderSoftware(fixture.scene, 96, 72, Vec3{0.4, 0.45, 0.5}, plain));
  fixture.scene.planarReflection = true;
  Image reflected;
  KIMIA_REQUIRE(kimia::renderSoftware(fixture.scene, 96, 72, Vec3{0.4, 0.45, 0.5}, reflected));
  KIMIA_REQUIRE(countChangedBeyond(plain, reflected, 30) > 20);
}

KIMIA_TEST(cine_ssao_flat_depth_leaves_the_image_untouched) {
  // A featureless wall at constant depth occludes nothing: every
  // hemisphere sample floats in front of the same plane.
  Image img = grayImage(48, 48, 060);
  const std::vector<f64> depth(static_cast<usize>(48) * 48U, 0.9);
  const Mat4 view = Mat4::lookAt(Vec3{0.0, 0.0, 5.0}, Vec3{0.0, 0.0, 0.0}, Vec3{0.0, 1.0, 0.0});
  const Mat4 proj = Mat4::perspective(3.14159265358979323846 / 3.0, 1.0, 0.1, 100.0);
  const Mat4 viewProj = proj * view;
  const Image before = img;
  kimia::applySsao(img, depth, viewProj, viewProj.inverse(), Vec3{0.0, 0.0, 5.0}, 0.8, 0.3);
  KIMIA_REQUIRE(img.pixels == before.pixels);
}

KIMIA_TEST(cine_ssao_darkens_a_real_corner) {
  // Ground meeting a back wall: the inside corner crowds its own
  // hemisphere, so SSAO must darken the seam against the plain render.
  GroundScene fixture;
  const Mat4 wallModel = Mat4::translation(Vec3{0.0, 6.0, -6.0}) *
                         Quat::fromAxisAngle(Vec3{1.0, 0.0, 0.0}, -3.14159265358979323846 / 2.0).toMat4() *
                         Mat4::scaling(Vec3{1.0, 1.0, 0.5});
  RenderObject wall{&fixture.plane, wallModel, Vec3{0.9, 0.9, 0.92}, 0.9};
  wall.texture = &fixture.texture;
  fixture.scene.objects.push_back(wall);
  SoftwareFrameBuffers buffers;
  Image plain;
  KIMIA_REQUIRE(kimia::renderSoftware(fixture.scene, 96, 72, Vec3{0.4, 0.45, 0.5}, plain, &buffers));
  KIMIA_REQUIRE(buffers.depth.size() == 96U * 72U);
  Image occluded = plain;
  const Mat4 viewProj = fixture.scene.projection * fixture.scene.view;
  kimia::applySsao(occluded, buffers.depth, viewProj, viewProj.inverse(),
                     fixture.scene.cameraPosition, 0.9, 1.2);
  i32 maxDarkening = 0;
  for (i32 y = 25; y < 69; ++y) {
    for (i32 x = 28; x < 68; ++x) {
      const i32 d = luminance(plain, x, y) - luminance(occluded, x, y);
      if (d > maxDarkening) maxDarkening = d;
    }
  }
  KIMIA_REQUIRE(maxDarkening > 40);
}

KIMIA_TEST(cine_bloom_feeds_only_on_hdr_excess) {
  Image img = grayImage(32, 32, 120);
  std::vector<Vec3> excess(static_cast<usize>(32) * 32U, Vec3{0.0, 0.0, 0.0});
  const Image before = img;
  kimia::applyBloom(img, excess, 1.0);
  KIMIA_REQUIRE(img.pixels == before.pixels);
  excess[16U * 32U + 16U] = Vec3{48.0, 24.0, 12.0};
  kimia::applyBloom(img, excess, 1.0);
  KIMIA_REQUIRE(luminance(img, 16, 16) > luminance(img, 0, 0) + 30);
}

KIMIA_TEST(cine_motion_blur_smears_along_velocity) {
  const i32 w = 64;
  const i32 h = 32;
  Image img;
  img.width = w;
  img.height = h;
  img.channels = 3;
  img.pixels.assign(static_cast<usize>(w) * static_cast<usize>(h) * 3U, 0);
  for (i32 y = 0; y < h; ++y) {
    for (i32 x = w / 2; x < w; ++x) {
      u8* p = img.at(x, y);
      p[0] = p[1] = p[2] = 255U;
    }
  }
  const std::vector<f64> depth(static_cast<usize>(w) * static_cast<usize>(h), 0.5);
  const std::vector<Vec2> velocity(static_cast<usize>(w) * static_cast<usize>(h), Vec2{8.0, 0.0});
  kimia::applyMotionBlur(img, depth, velocity, 9);
  // Just left of the edge the black must have smeared up; far left not.
  KIMIA_REQUIRE(luminance(img, w / 2 - 2, h / 2) > 150);
  KIMIA_REQUIRE(luminance(img, 1, h / 2) < 30);
}

KIMIA_TEST(cine_buffers_fill_and_defaults_stay_off) {
  GroundScene fixture;
  SoftwareFrameBuffers buffers;
  fixture.scene.motionBlur = true;
  fixture.scene.cameraVelocity = Vec3{3.0, 0.0, 0.0};
  Image img;
  KIMIA_REQUIRE(kimia::renderSoftware(fixture.scene, 96, 72, Vec3{0.4, 0.45, 0.5}, img, &buffers));
  KIMIA_REQUIRE(buffers.depth.size() == 96U * 72U);
  KIMIA_REQUIRE(buffers.velocity.size() == 96U * 72U);
  i32 moving = 0;
  for (const Vec2& v : buffers.velocity) {
    if (std::abs(v.x) > 0.05 || std::abs(v.y) > 0.05) ++moving;
  }
  KIMIA_REQUIRE(moving > 100);
  // With every cine flag off the excess buffer stays zero (no bloom feed).
  KIMIA_REQUIRE(buffers.excess.size() == 96U * 72U);
  for (const Vec3& e : buffers.excess) {
    KIMIA_REQUIRE(e.x == 0.0 && e.y == 0.0 && e.z == 0.0);
  }
}
