#include <kimia/Raytracer.h>
#include <kimia/World.h>
#include <kimia_test.h>

#include <cmath>
#include <string>

namespace {

using kimia::test::near;

using kimia::EntityData;
using kimia::MeshKind;
using kimia::Vec3;
using kimia::WorldData;
using kimia::f64;
using kimia::i32;
using kimia::u8;
using kimia::raytrace::RaytraceCamera;
using kimia::raytrace::RaytraceScene;
using kimia::raytrace::RaytraceSettings;
using kimia::raytrace::buildFromWorld;
using kimia::raytrace::render;

WorldData groundWorld() {
  WorldData world;
  kimia::buildEmptyWorldScene(world);
  return world;
}

WorldData ballWorld() {
  // The ball entity placed at (1, 0, 0) instead of the default rest spot:
  // against the default-rest world the image must change where the ball is.
  WorldData world = groundWorld();
  EntityData ball;
  ball.name = "Ball";
  ball.mesh = MeshKind::Sphere;
  ball.transform.position = Vec3{1.0, 0.12, 0.0};
  ball.transform.scale = Vec3{0.24, 0.24, 0.24};  // diameter; rendered as 0.12 radius
  ball.color = Vec3{0.95, 0.95, 0.92};
  ball.roughness = 0.3;
  world.scene.create(ball);
  return world;
}

WorldData blockWorld() {
  WorldData world = groundWorld();
  EntityData block;
  block.name = "Block_1";
  block.mesh = MeshKind::Cube;
  block.transform.position = Vec3{0.0, 1.0, 0.0};
  block.transform.scale = Vec3{2.0, 2.0, 2.0};
  block.color = Vec3{0.6, 0.6, 0.6};
  block.roughness = 0.5;
  world.scene.create(block);
  return world;
}

RaytraceSettings smallSettings() {
  RaytraceSettings settings;
  settings.width = 96;
  settings.height = 64;
  settings.samplesPerPixel = 8;
  settings.maxBounces = 2;
  return settings;
}

RaytraceCamera defaultCamera() {
  RaytraceCamera camera;
  camera.eye = Vec3{0.0, 3.6, 6.2};
  camera.target = Vec3{0.0, 0.2, 0.0};
  return camera;
}

kimia::Image renderWorld(const WorldData& world, const RaytraceSettings& settings,
                         const RaytraceCamera& camera) {
  RaytraceScene scene;
  std::string error;
  KIMIA_REQUIRE(buildFromWorld(world, scene, error));
  kimia::Image image;
  KIMIA_REQUIRE(render(scene, settings, camera, image));
  return image;
}

f64 luminance(const kimia::Image& image, i32 x, i32 y) {
  const u8* pixel = image.at(x, y);
  return 0.2126 * static_cast<f64>(pixel[0]) + 0.7152 * static_cast<f64>(pixel[1]) +
         0.0722 * static_cast<f64>(pixel[2]);
}

}  // namespace

KIMIA_TEST(raytrace_sky_and_floor_have_real_colors) {
  const WorldData world = groundWorld();
  const kimia::Image image = renderWorld(world, smallSettings(), defaultCamera());
  // Top of the frame is sky: blue dominates red.
  const u8* sky = image.at(image.width / 2, 2);
  KIMIA_REQUIRE(sky[2] > sky[0]);
  KIMIA_REQUIRE(sky[2] > sky[1]);
  // Bottom center is the lit green floor: green dominates.
  const u8* floor = image.at(image.width / 2, image.height - 3);
  KIMIA_REQUIRE(floor[1] > floor[0]);
  KIMIA_REQUIRE(floor[1] > floor[2]);
}

KIMIA_TEST(raytrace_is_deterministic) {
  const WorldData world = blockWorld();
  const RaytraceSettings settings = smallSettings();
  const kimia::Image first = renderWorld(world, settings, defaultCamera());
  const kimia::Image second = renderWorld(world, settings, defaultCamera());
  KIMIA_REQUIRE(first.pixels.size() == second.pixels.size());
  KIMIA_REQUIRE(first.pixels == second.pixels);  // byte-identical
}

KIMIA_TEST(raytrace_ball_changes_the_image) {
  const RaytraceSettings settings = smallSettings();
  RaytraceCamera camera;
  camera.eye = Vec3{0.0, 1.5, 3.0};  // close up: the ball is clearly visible
  camera.target = Vec3{0.0, 0.3, 0.0};
  // One world has the ball at the default rest spot, the other at (1, 0):
  // only the ball moved, so the images must differ where it is.
  const kimia::Image rest = renderWorld(groundWorld(), settings, camera);
  const kimia::Image withBall = renderWorld(ballWorld(), settings, camera);
  i32 different = 0;
  for (i32 y = 0; y < settings.height; ++y) {
    for (i32 x = 0; x < settings.width; ++x) {
      const u8* a = rest.at(x, y);
      const u8* b = withBall.at(x, y);
      if (std::abs(static_cast<i32>(a[0]) - static_cast<i32>(b[0])) +
              std::abs(static_cast<i32>(a[1]) - static_cast<i32>(b[1])) +
              std::abs(static_cast<i32>(a[2]) - static_cast<i32>(b[2])) >
          5) {
        ++different;
      }
    }
  }
  KIMIA_REQUIRE(different > 10);  // the ball visibly occupies the frame
}

KIMIA_TEST(raytrace_bvh_matches_bruteforce_exactly) {
  const WorldData world = ballWorld();
  RaytraceSettings settings;
  settings.width = 32;
  settings.height = 24;
  settings.samplesPerPixel = 2;
  settings.maxBounces = 1;
  RaytraceScene scene;
  std::string error;
  KIMIA_REQUIRE(buildFromWorld(world, scene, error));
  kimia::Image bvhImage;
  kimia::Image bruteImage;
  KIMIA_REQUIRE(render(scene, settings, defaultCamera(), false, bvhImage));
  KIMIA_REQUIRE(render(scene, settings, defaultCamera(), true, bruteImage));
  KIMIA_REQUIRE(bvhImage.pixels == bruteImage.pixels);
}

KIMIA_TEST(raytrace_block_casts_a_soft_shadow) {
  const WorldData world = blockWorld();
  RaytraceSettings settings;
  settings.width = 128;
  settings.height = 96;
  settings.samplesPerPixel = 16;
  settings.maxBounces = 2;
  settings.sunDirection = Vec3{0.45, 0.5, 0.45};  // 38 deg elevation, long shadows
  settings.sunIntensity = 4.0;
  settings.skyIntensity = 0.15;
  // Straight-down camera: image right = world +X, image up = world -Z.
  // Light travels toward +X+Z, so the 2x2x2 block casts its shadow toward
  // -X and -Z (image left and top). Measured: lit patch ~155 vs shadow
  // patch ~110 luminance.
  RaytraceCamera camera;
  camera.eye = Vec3{0.0, 6.0, 0.001};
  camera.target = Vec3{0.0, 0.0, 0.0};
  camera.up = Vec3{0.0, 0.0, -1.0};
  const kimia::Image image = renderWorld(world, settings, camera);

  auto meanLum = [&image](i32 x0, i32 x1, i32 y0, i32 y1) {
    f64 sum = 0.0;
    i32 count = 0;
    for (i32 y = y0; y < y1; ++y) {
      for (i32 x = x0; x < x1; ++x) {
        sum += luminance(image, x, y);
        ++count;
      }
    }
    return sum / static_cast<f64>(count);
  };
  const f64 shadowSide = meanLum(8, 40, 8, 34);  // floor in the shadow
  const f64 litSide = meanLum(88, 120, 8, 34);   // lit floor, same band
  KIMIA_REQUIRE(litSide > shadowSide * 1.25);
}

// --- Stage 24: the world's hour and weather light the render ---

KIMIA_TEST(raytrace_sky_follows_the_hour_and_the_rain) {
  kimia::WorldData world;
  kimia::raytrace::RaytraceSettings settings;

  // Midday: the sun is overhead, so the light travels straight down.
  world.profile.hour = 12.0;
  world.profile.rain = 0.0;
  kimia::raytrace::applyWorldSky(world, settings);
  KIMIA_REQUIRE(settings.sunDirection.y < -0.8);  // pointing down = sun up
  const kimia::f64 noonSun = settings.sunIntensity;
  const kimia::f64 noonSky = settings.skyIntensity;
  KIMIA_REQUIRE(near(noonSun, 2.2, 1e-12));
  KIMIA_REQUIRE(near(noonSky, 0.6, 1e-12));

  // Midnight: no sun at all, and only a dim sky (the floodlights).
  world.profile.hour = 0.0;
  kimia::raytrace::applyWorldSky(world, settings);
  KIMIA_REQUIRE(settings.sunIntensity == 0.0);
  // The floor is the SAME floodlight the editor reports as daylight, not a
  // second number that happens to be close to it.
  KIMIA_REQUIRE(near(settings.skyIntensity, kimia::kWorldNightLight, 1e-12));
  KIMIA_REQUIRE(settings.skyIntensity < noonSky);
  KIMIA_REQUIRE(settings.sunDirection.y > 0.8);  // "sun" below the horizon

  // Morning and evening put the sun on opposite sides of the sky.
  world.profile.hour = 8.0;
  kimia::raytrace::applyWorldSky(world, settings);
  const kimia::f64 morningX = settings.sunDirection.x;
  world.profile.hour = 16.0;
  kimia::raytrace::applyWorldSky(world, settings);
  KIMIA_REQUIRE(morningX * settings.sunDirection.x < 0.0);

  // Rain at midday: still daytime, but dimmer than a clear noon.
  world.profile.hour = 12.0;
  world.profile.rain = 1.0;
  kimia::raytrace::applyWorldSky(world, settings);
  KIMIA_REQUIRE(settings.sunIntensity < noonSun);
  KIMIA_REQUIRE(near(settings.sunIntensity, kimia::kSkySunPeak * (1.0 - kimia::kSkyRainDim), 1e-12));
  KIMIA_REQUIRE(settings.skyIntensity < noonSky);

  // The sun direction is always a unit vector, whatever the hour.
  for (kimia::f64 hour = 0.0; hour <= 24.0; hour += 3.0) {
    world.profile.hour = hour;
    kimia::raytrace::applyWorldSky(world, settings);
    KIMIA_REQUIRE(near(settings.sunDirection.length(), 1.0, 1e-12));
  }
}

KIMIA_TEST(raytrace_sky_and_the_world_editor_are_one_model) {
  // The renderer and the playing editor used to keep two copies of the day
  // model, and the copies disagreed: a different sunset, a different rain
  // attenuation and a different floodlight floor. This test walks the whole
  // clock and demands that the still and the pitch tell the same story.
  WorldData world;
  RaytraceSettings settings;
  kimia::WorldEditor editor;
  kimia::GameProfile profile;
  profile.name = "sky";
  for (kimia::f64 hour = 0.0; hour < 24.0; hour += 0.5) {
    profile.hour = hour;
    profile.rain = 0.0;
    profile.wetness = 0.0;
    editor.createWorld(profile);
    world.profile = editor.profile();
    kimia::raytrace::applyWorldSky(world, settings);
    const f64 clearSun = settings.sunIntensity;
    const f64 clearDaylight = editor.daylight();

    profile.rain = 1.0;
    editor.createWorld(profile);
    world.profile = editor.profile();
    kimia::raytrace::applyWorldSky(world, settings);

    // Night in the editor IS "no sun" in the renderer, and vice versa — the
    // old copies disagreed between 18:00 and 19:00, where the editor still
    // called it day while the renderer's sun had already set. The two exact
    // horizon hours are exempt: there the sun sits ON the horizon — zero
    // light, and still the start of the day, which is what the clock says.
    const bool atHorizon = hour == kimia::kWorldSunrise || hour == kimia::kWorldSunset;
    if (!atHorizon) {
      KIMIA_REQUIRE(editor.night() == (settings.sunIntensity == 0.0));
    }
    if (editor.night()) {
      KIMIA_REQUIRE(settings.sunIntensity == 0.0);
      // The floodlit floor is one number, not two close ones.
      KIMIA_REQUIRE(near(editor.daylight(), settings.skyIntensity, 1e-12));
      KIMIA_REQUIRE(near(editor.daylight(), kimia::kWorldNightLight, 1e-12));
    }
    // A downpour can only ever dim, and both consumers lose the SAME share of
    // the sunlight they had. (Two copies of "0.6" and "0.65" is exactly how
    // the still of a rainy match ended up brighter than the pitch.)
    KIMIA_REQUIRE(editor.daylight() <= clearDaylight + 1e-12);
    KIMIA_REQUIRE(settings.sunIntensity <= clearSun + 1e-12);
    if (clearSun > 0.0) {
      KIMIA_REQUIRE(near(settings.sunIntensity / clearSun, 1.0 - kimia::kSkyRainDim, 1e-12));
    }
    // Rain is also what the physics is told: the weather is not decoration.
    KIMIA_REQUIRE(editor.pitchWetness() >= 1.0 - 1e-12);
  }

  // The two boundaries themselves: the sun is on the horizon, so there is no
  // direct light, and only the floodlights remain.
  for (const kimia::f64 edge : {kimia::kWorldSunrise, kimia::kWorldSunset}) {
    profile.hour = edge;
    profile.rain = 0.0;
    editor.createWorld(profile);
    world.profile = editor.profile();
    kimia::raytrace::applyWorldSky(world, settings);
    KIMIA_REQUIRE(settings.sunIntensity == 0.0);
    KIMIA_REQUIRE(near(editor.daylight(), kimia::kWorldNightLight, 1e-12));
  }
  profile.hour = kimia::kWorldSunset;
  editor.createWorld(profile);
  KIMIA_REQUIRE(editor.night());  // the clock owns the instant itself
}

KIMIA_TEST(world_clock_text_never_prints_an_impossible_minute) {
  // 23:59:58 rounds to midnight, not to "23:60"; a 24-hour profile is 00:00,
  // not "24:00".
  KIMIA_REQUIRE(kimia::clockTextAt(0.0) == "00:00");
  KIMIA_REQUIRE(kimia::clockTextAt(9.0) == "09:00");
  KIMIA_REQUIRE(kimia::clockTextAt(19.5) == "19:30");
  KIMIA_REQUIRE(kimia::clockTextAt(23.5) == "23:30");
  KIMIA_REQUIRE(kimia::clockTextAt(23.9999) == "00:00");
  KIMIA_REQUIRE(kimia::clockTextAt(24.0) == "00:00");
  KIMIA_REQUIRE(kimia::clockTextAt(12.0 + 24.0) == "12:00");
}

KIMIA_TEST(raytrace_emissive_light_tints_surfaces) {
  // A red emissive panel on a wall is the scene's only light (sun off):
  // the wall NEXT to the panel must glow red from the bounce, and the far
  // wall corner must stay much darker. This is the colored-light look that
  // glowing blocks (lava, lamps) produce.
  using kimia::Image;
  using kimia::Vec3;
  using kimia::raytrace::RaytraceCamera;
  using kimia::raytrace::RaytraceScene;
  using kimia::raytrace::RaytraceSettings;
  using kimia::raytrace::render;

  RaytraceScene scene;
  const Vec3 white{0.85, 0.85, 0.85};
  // floor 12x8 at y=0
  scene.addTriangle(Vec3{-6.0, 0.0, -3.0}, Vec3{6.0, 0.0, -3.0}, Vec3{6.0, 0.0, 5.0}, white, 0.85, 0.0);
  scene.addTriangle(Vec3{-6.0, 0.0, -3.0}, Vec3{6.0, 0.0, 5.0}, Vec3{-6.0, 0.0, 5.0}, white, 0.85, 0.0);
  // back wall at z=-3, x in [-6,6], y in [0,4]
  scene.addTriangle(Vec3{-6.0, 0.0, -3.0}, Vec3{6.0, 0.0, -3.0}, Vec3{6.0, 4.0, -3.0}, white, 0.85, 0.0);
  scene.addTriangle(Vec3{-6.0, 0.0, -3.0}, Vec3{6.0, 4.0, -3.0}, Vec3{-6.0, 4.0, -3.0}, white, 0.85, 0.0);
  // red emissive panel on the wall, x in [-1,1], y in [1,2.5]
  const Vec3 dark{0.05, 0.05, 0.05};
  const Vec3 redGlow{2.4, 0.12, 0.05};
  scene.addTriangle(Vec3{-1.0, 1.0, -2.98}, Vec3{1.0, 1.0, -2.98}, Vec3{1.0, 2.5, -2.98}, dark, 0.9, 0.0,
                    redGlow);
  scene.addTriangle(Vec3{-1.0, 1.0, -2.98}, Vec3{1.0, 2.5, -2.98}, Vec3{-1.0, 2.5, -2.98}, dark, 0.9, 0.0,
                    redGlow);

  RaytraceSettings settings;
  settings.width = 96;
  settings.height = 72;
  settings.samplesPerPixel = 96;
  settings.maxBounces = 3;
  settings.sunIntensity = 0.0;
  settings.skyIntensity = 0.03;
  settings.sunAngularRadius = 0.0;

  RaytraceCamera camera;
  camera.eye = Vec3{0.0, 1.6, 3.5};
  camera.target = Vec3{0.0, 1.2, -3.0};
  camera.fovYDegrees = 60.0;

  Image image;
  KIMIA_REQUIRE(render(scene, settings, camera, image));
  KIMIA_REQUIRE(!image.isEmpty());

  // helper: max red value in a small patch
  auto patchMaxRed = [&image](i32 cx, i32 cy) {
    int best = 0;
    for (i32 y = cy - 2; y <= cy + 2; ++y) {
      for (i32 x = cx - 2; x <= cx + 2; ++x) {
        if (x < 0 || y < 0 || x >= image.width || y >= image.height) continue;
        best = std::max(best, static_cast<int>(image.at(x, y)[0]));
      }
    }
    return best;
  };
  auto patchMeanRed = [&image](i32 cx, i32 cy) {
    int sum = 0, n = 0;
    for (i32 y = cy - 2; y <= cy + 2; ++y) {
      for (i32 x = cx - 2; x <= cx + 2; ++x) {
        if (x < 0 || y < 0 || x >= image.width || y >= image.height) continue;
        sum += static_cast<int>(image.at(x, y)[0]);
        ++n;
      }
    }
    return n > 0 ? sum / n : 0;
  };

  // The panel itself (frame center) is bright red.
  const u8* center = image.at(image.width / 2, image.height / 2);
  KIMIA_REQUIRE(center[0] > 110);
  KIMIA_REQUIRE(center[0] > 2 * center[2]);

  // The wall just left of the panel catches the red bounce and is clearly
  // brighter than the far-left wall corner.
  const int nearWall = patchMaxRed(32, 31);
  const int farWall = patchMeanRed(3, 36);
  KIMIA_REQUIRE(nearWall > 2 * farWall + 6);
}

KIMIA_TEST(raytrace_water_refraction_shifts_the_floor_pattern) {
  // Striped floor, half of it covered by a thin water quad (transmission 1,
  // ior 1.33). Seen through the water the stripe pattern must LATERALLY
  // SHIFT versus the dry render (Snell bending), on top of the image simply
  // changing.
  using kimia::Image;
  using kimia::Vec3;
  using kimia::raytrace::RaytraceCamera;
  using kimia::raytrace::RaytraceScene;
  using kimia::raytrace::RaytraceSettings;
  using kimia::raytrace::render;

  auto buildScene = [](bool withWater) {
    RaytraceScene scene;
    // 16 vertical stripes of 0.5m across x in [-4,4], floor z in [-4,4].
    for (int i = 0; i < 16; ++i) {
      const f64 x0 = -4.0 + 0.5 * i;
      const Vec3 color = (i % 2 == 0) ? Vec3{0.75, 0.75, 0.75} : Vec3{0.08, 0.08, 0.08};
      scene.addTriangle(Vec3{x0, 0.0, -4.0}, Vec3{x0 + 0.5, 0.0, -4.0}, Vec3{x0 + 0.5, 0.0, 4.0},
                        color, 0.8, 0.0);
      scene.addTriangle(Vec3{x0, 0.0, -4.0}, Vec3{x0 + 0.5, 0.0, 4.0}, Vec3{x0, 0.0, 4.0}, color,
                        0.8, 0.0);
    }
    if (withWater) {
      // Thin water sheet at y=0.55 over the central stripes.
      const Vec3 tint{0.55, 0.75, 0.85};
      scene.addTriangle(Vec3{-2.0, 0.55, -3.0}, Vec3{2.0, 0.55, -3.0}, Vec3{2.0, 0.55, 3.0}, tint,
                        0.02, 0.0, Vec3{0.0, 0.0, 0.0}, 1.0, 1.33);
      scene.addTriangle(Vec3{-2.0, 0.55, -3.0}, Vec3{2.0, 0.55, 3.0}, Vec3{-2.0, 0.55, 3.0}, tint,
                        0.02, 0.0, Vec3{0.0, 0.0, 0.0}, 1.0, 1.33);
    }
    return scene;
  };

  RaytraceSettings settings;
  settings.width = 96;
  settings.height = 72;
  settings.samplesPerPixel = 48;
  settings.maxBounces = 3;
  settings.sunDirection = Vec3{0.3, 0.9, 0.3};
  settings.sunIntensity = 0.9;
  settings.skyIntensity = 0.5;
  settings.sunAngularRadius = 0.02;

  RaytraceCamera camera;
  camera.eye = Vec3{0.0, 2.4, 2.8};
  camera.target = Vec3{0.0, 0.0, -0.8};
  camera.fovYDegrees = 55.0;

  Image dry;
  Image wet;
  KIMIA_REQUIRE(render(buildScene(false), settings, camera, dry));
  KIMIA_REQUIRE(render(buildScene(true), settings, camera, wet));

  // The images differ where the water is.
  f64 mse = 0.0;
  for (kimia::usize i = 0; i < dry.pixels.size(); ++i) {
    const f64 d = static_cast<f64>(dry.pixels[i]) - static_cast<f64>(wet.pixels[i]);
    mse += d * d;
  }
  mse /= static_cast<f64>(dry.pixels.size());
  KIMIA_REQUIRE(mse > 12.0);

  // The bright stripe centroid inside the water zone shifts laterally.
  auto brightCentroidX = [](const Image& image) {
    f64 sumX = 0.0;
    f64 sumW = 0.0;
    for (i32 y = 34; y < 52; ++y) {
      for (i32 x = 24; x < 72; ++x) {
        const u8* p = image.at(x, y);
        const f64 v = (static_cast<f64>(p[0]) + static_cast<f64>(p[1]) + static_cast<f64>(p[2])) / 3.0;
        if (v > 110.0) {
          sumX += static_cast<f64>(x);
          sumW += 1.0;
        }
      }
    }
    return sumW > 0.0 ? sumX / sumW : -1.0;
  };
  const f64 dryX = brightCentroidX(dry);
  const f64 wetX = brightCentroidX(wet);
  KIMIA_REQUIRE(dryX > 0.0 && wetX > 0.0);
  KIMIA_REQUIRE(std::abs(wetX - dryX) >= 0.8);
}
