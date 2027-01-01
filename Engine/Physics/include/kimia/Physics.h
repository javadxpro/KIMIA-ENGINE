#pragma once

#include <kimia/Time.h>
#include <kimia/MathUtils.h>
#include <kimia/Types.h>
#include <kimia/Vec.h>
#include <kimia/MeshBallGroundSimulation.h>
#include <kimia/MeshMassProperties.h>

#include <cmath>
#include <optional>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

namespace kimia {

// Gravity magnitude; pulls along -Y (acceleration vector is (0, -kGravity, 0)).
inline constexpr f64 kGravity = 9.81;

// Impacts slower than this (m/s) settle instead of bouncing: a body resting
// on a surface stops instead of micro-bouncing forever with high restitution.
inline constexpr f64 kContactRestitutionThreshold = 0.5;

// How far above a plane a body may sit and still count as touching it (metres).
// The discrete contact test is `distance <= 0`, and floating-point rounding is
// enough to leave a body that is resting on a SLOPE a fraction of a micron above
// it on some steps. Those steps then skip the contact, keep the tangential part
// of gravity, and the body creeps downhill while looking at rest. On flat ground
// the same residue is purely normal and disappears on the next contact, which is
// why this only showed up once slopes existed. 0.1 mm is far below anything the
// simulation resolves but far above the rounding noise it has to absorb.
inline constexpr f64 kContactSlop = 1e-4;

// Opt-in volume mass (kg, metres, kg/m^3). Zero density keeps the legacy
// zero-mass/immovable contract. Positive authored mass always wins.
inline f64 sphereMassFromSize(f64 radius, f64 density) {
  if (!std::isfinite(radius) || !std::isfinite(density) || radius <= 0.0 || density <= 0.0) return 0.0;
  const f64 mass = (4.0 / 3.0) * kPi * radius * radius * radius * density;
  return std::isfinite(mass) ? mass : 0.0;
}

inline f64 boxMassFromSize(const Vec3& half, f64 density) {
  if (!std::isfinite(half.x) || !std::isfinite(half.y) || !std::isfinite(half.z) || !std::isfinite(density) ||
      half.x <= 0.0 || half.y <= 0.0 || half.z <= 0.0 || density <= 0.0)
    return 0.0;
  const f64 mass = 8.0 * half.x * half.y * half.z * density;
  return std::isfinite(mass) ? mass : 0.0;
}

// Dynamic sphere body. Semi-implicit (symplectic) Euler integration.
struct SphereBody {
  Vec3 position{0.0, 0.0, 0.0};
  Vec3 velocity{0.0, 0.0, 0.0};
  f64 radius = 0.12;
  f64 mass = 1.0;  // positive manual mass wins; unchanged for existing callers
  f64 restitution = 0.40;
  f64 friction = 0.40;
  f64 rollingFriction = 0.22;
  // How strongly the world wind pushes this body while it is airborne
  // (0 = immune, 1 = full). A heavy accurate ball can be tuned below 1.
  f64 windFactor = 1.0;
  // Spin, in radians per second, as an axis-angle vector (stage 23). A ball
  // spinning about the Y axis curls sideways; about X it dips or floats.
  // Only the Magnus force reads it — the renderer does not roll the ball.
  Vec3 spin{0.0, 0.0, 0.0};
  // How much Magnus lift this ball gets (0 = immune). A heavy accurate ball
  // curls less than a light fantasy one.
  f64 magnusFactor = 1.0;
  u32 collisionCount = 0U;  // contacts resolved during the last step
  f64 density = 0.0;        // mass == 0 and density > 0 opts into volume mass
  f64 massKg() const { return mass > 0.0 ? mass : (mass == 0.0 ? sphereMassFromSize(radius, density) : 0.0); }
};

// A bounded horizontal spring/damper field. This is a gameplay force, not
// physical magnetism and not a contact: it never changes a body's position
// directly. Force is zero beyond `range` and fades smoothly to zero there.
// A moving target can supply its velocity for relative damping. Default is off.
struct SphereAttractor {
  Vec3 target{};
  Vec3 velocity{};
  f64 range = 0.0;
  f64 stiffness = 0.0; // N/m
  f64 damping = 0.0;   // N*s/m
  f64 maxForce = 0.0;  // N
};

// Magnus: F/m = kMagnusCoefficient * (spin x velocity). Tuned so a 6 m/s
// shot with 12 rad/s of side spin bends about a third of a metre over a
// 10 m flight — a visible curl, not a boomerang.
inline constexpr f64 kMagnusCoefficient = 0.06;

// A soaked surface keeps this share of its grip (see setWetness).
inline constexpr f64 kWetMinGrip = 0.35;

// Spin bleeds away in flight with this time constant (per second), and a
// ball that touches down loses most of it at once: grass kills spin.
inline constexpr f64 kSpinAirDecay = 0.35;
inline constexpr f64 kSpinGroundKeep = 0.25;

// Dynamic axis-aligned box body (a crate): falls, slides, stacks and gets
// knocked around. No rotation — boxes stay axis-aligned. Semi-implicit
// Euler like the sphere; contacts are solved with iterative sequential
// impulses plus positional correction.
struct DynamicBox {
  Vec3 position{0.0, 0.0, 0.0};
  Vec3 halfExtents{0.5, 0.5, 0.5};
  Vec3 velocity{0.0, 0.0, 0.0};
  f64 mass = 1.0;
  f64 restitution = 0.25;
  f64 friction = 0.50;
  f64 rollingFriction = 0.05;  // extra tangential deceleration while sliding
  u32 collisionCount = 0U;     // contacts resolved during the last step
  f64 density = 0.0;
  f64 massKg() const {
    return mass > 0.0 ? mass : (mass == 0.0 ? boxMassFromSize(halfExtents, density) : 0.0);
  }
};

// Static plane: every point p with dot(normal, p) == offset. `normal` is unit and
// points up out of the surface, so the signed distance of a point to the surface
// is dot(normal, p) - offset (positive = above the surface).
//
// The default is the horizontal ground at height `offset`, which is exactly what
// `addPlane(y)` built before slopes existed: every world file and every test that
// says "ground" keeps its old meaning, bit for bit.
//
// SCOPE (stage 48): a tilted plane is ground for spheres, dynamic boxes, the
// continuous sweep and the ray query — and, since stage 48, for characters
// whose slope is walkable (normal.y >= kCharacterMaxSlopeCos): the character
// controller snaps to plane height while grounded, so uphill/downhill/flat
// transitions are continuous. Steeper planes remain non-footing for
// characters (they fall past them) while staying raycast/sphere ground. The
// behaviour is locked by the slope tests in PhysicsTests so it cannot drift
// silently in either direction.
struct StaticPlane {
  Vec3 normal{0.0, 1.0, 0.0};
  f64 offset = 0.0;
  // True for the horizontal ground plane (always character footing).
  bool horizontal() const { return normal.y >= 1.0 - 1e-12; }
  f64 signedDistance(const Vec3& point) const { return dot(normal, point) - offset; }
};

// Static axis-aligned box.
struct StaticBox {
  Vec3 center{0.0, 0.0, 0.0};
  Vec3 halfExtents{0.5, 0.5, 0.5};
};

// How high a grounded character steps in one move: a kerb, a stair riser, the
// lip of a concrete block. Without it the only way over a 25 cm kerb is to
// jump, and a player walking the street pitch stops dead at it. The move is
// the classic three phases — up, across, drop back down — and it only commits
// if it lands the character further along than the plain wall-slide did, so it
// can never cost movement. It runs while onGround only: in mid-air a lump of
// concrete is a wall, which is what makes jumping feel like it has weight.
inline constexpr f64 kCharacterStepHeight = 0.35;

// Stage 48 slope support: a tilted plane is character footing only while its
// normal is shallow enough to stand and walk on (normal.y >= cos(limit)).
// 0.5 == 60 degrees from horizontal. Steeper planes stay raycast/sphere
// ground; characters fall past them rather than standing on a wall.
inline constexpr f64 kCharacterMaxSlopeCos = 0.5;

// How far a grounded character may snap onto a plane (up or down) in one
// move while staying glued to continuous support (slope ascent/descent,
// flat<->slope transitions, tread drops). Per-frame slope height changes are
// centimetres at any walkable speed, so this absorbs surface transitions
// only — never a fall (support further away does not snap).
inline constexpr f64 kCharacterGroundSnap = 0.5;

// How much of a character's foot must be over a surface for that surface to
// hold it up. The obvious rule — "the character's centre must be over the box"
// — cannot express stepping onto a kerb at all: the character reaches the kerb
// face with its centre 30 cm short of it, and a box can only advance a few
// millimetres per frame, so it would never be "on top". A real controller asks
// its physics engine "what is under my foot shape", and that is what this is:
// support is a footprint overlap, and any overlap at least this big counts.
inline constexpr f64 kCharacterGroundOverlap = 0.01;

// --- Duel physics (stage 39) ---
//
// A character has two ways to move, and the difference is who decides where the
// feet end up:
//
//   Animated  the authored plan wins. moveCharacter's desired velocity is the
//             movement, and another character is a wall (that is how every
//             world built before stage 39 behaves, and it stays bit for bit
//             what it was).
//   Physics   the authored plan is an INTENT and the contacts have the last
//             word: a shoulder charge moves you, a shove you survive is
//             shrugged off, a shove you do not leaves you sliding with someone
//             else's momentum for a few hundred milliseconds. The animation
//             layer keeps playing whatever clip it was playing — physics only
//             decides where the body goes, which is exactly the split FIFA-style
//             contact play is built on.
//
// The solver only exchanges momentum between a pair when BOTH are in Physics
// mode, so switching one team alone changes nothing about the other: a wall is
// still a wall. Mass defaults to the body's own size (see
// characterMassFromSize), which is why a bigger player walks through a smaller
// one with no content work at all.
enum class CharacterMotion {
  Animated,
  Physics,
};

// Kilograms per cubic metre of a player's box. A body 60 x 100 x 60 cm wide
// comes out at 72 kg: an adult, from the size alone. The number is deliberately
// low — the box is mostly air around a skeleton, and the alternative (a real
// 1000 kg/m^3 human density) would make every charge feel like a parked car.
inline constexpr f64 kCharacterDensity = 200.0;

// The kick, in m/s of sudden velocity, a character shrugs off without losing
// their feet. 1.0 m/s is a walk into a shoulder; a two-metre-per-second shove
// staggers for a third of a second and a hard one puts you on the ground.
inline constexpr f64 kCharacterBalance = 1.0;

// Seconds of lost control per m/s over that balance, and the cap. Under kControl
// the player keeps only this fraction of their intended speed while staggering.
inline constexpr f64 kCharacterStaggerPerSpeed = 0.35;
inline constexpr f64 kCharacterStaggerMax = 0.9;
inline constexpr f64 kCharacterStaggerControl = 0.15;

// How fast the turf takes a shove back off you (m/s per second), and how much
// of a shove survives as a bounce. High friction, low bounce: players do not
// ricochet like balls, they lurch.
inline constexpr f64 kCharacterKnockFriction = 4.5;
inline constexpr f64 kCharacterChargeRestitution = 0.3;

// How close is "touching". The character controller stops a body exactly at the
// face of whatever it walked into, so a duel never has a penetration to find —
// if contacts only resolved real overlaps, two players would lean on each other
// with nothing ever happening. A millimetre is far more than the floating-point
// hair those snaps leave behind and far less than a shoulder.
inline constexpr f64 kCharacterContactSkin = 1e-3;
// How much clearer than the overlap two bodies are left, so the same contact is
// never resolved twice in a row.
inline constexpr f64 kCharacterClearance = 1e-4;

// Mass a character of this size has, in kg. The box volume times the density —
// the roadmap's "weight from the object's dimensions", applied to people.
inline constexpr f64 characterMassFromSize(const Vec3& halfExtents) {
  return 8.0 * halfExtents.x * halfExtents.y * halfExtents.z * kCharacterDensity;
}

// Kinematic character: an axis-aligned capsule proxy the caller drives.
// Gravity owns the vertical velocity; the caller supplies the desired
// horizontal velocity. moveCharacter() collides and slides the body along
// static planes/boxes and dynamic boxes, lands it on top faces (onGround)
// and bumps its head on ceilings. Dynamic boxes are pushed by the caller
// layer, not here — here they are solid obstacles.
struct CharacterBody {
  Vec3 position{0.0, 0.0, 0.0};  // center; feet at position.y - halfExtents.y
  Vec3 halfExtents{0.3, 0.5, 0.3};
  Vec3 velocity{0.0, 0.0, 0.0};
  bool onGround = false;
  u32 collisionCount = 0U;  // faces touched during the last move
  // Which side this character plays for (stage 21). 0 = no team (the lone
  // player of a sandbox world); 1 and 2 are the two sides of a match. The
  // physics layer only carries the number — the rules live in the game.
  u32 team = 0U;
  // How high this character can step in one move (phase 4). See
  // kCharacterStepHeight; 0 restores exactly the pre-step behaviour, which is
  // what the older tests and any caller that wants a pure wall-slide ask for.
  f64 stepHeight = kCharacterStepHeight;
  // --- Duel physics (stage 39) ---
  // Mass in kg. 0 = derive it from halfExtents (see characterMassFromSize), so
  // a big defender outweighs a small winger without anyone typing a number.
  f64 mass = 0.0;
  CharacterMotion motion = CharacterMotion::Animated;
  // How much of a kick this body shrugs off, in m/s (see kCharacterBalance).
  f64 balance = kCharacterBalance;
  // Seconds of lost control left from the last heavy contact, and the velocity
  // the contacts gave this body (m/s, horizontal). `velocity` is what the
  // caller asked for plus this; the caller never writes it.
  f64 stagger = 0.0;
  Vec3 knock{0.0, 0.0, 0.0};
  // What the caller asked for on the last moveCharacter, kept because the
  // contact pass needs it: by the time the solver looks, `velocity` on the axis
  // of the hit has already been eaten by the slide that stopped the body. A duel
  // judged on that number would find nobody closing and shove nobody.
  Vec3 intended{0.0, 0.0, 0.0};

  // The mass the solver uses. Reading it through here is what keeps "0 = my
  // size decides" from ever leaking into a caller that has to do arithmetic.
  f64 massKg() const { return mass > 0.0 ? mass : characterMassFromSize(halfExtents); }
};

// Falls faster than this are clamped so a slow frame cannot tunnel through
// a one-unit obstacle (6 m/s * 0.1 s = 0.6 m per host frame).
inline constexpr f64 kMaxCharacterFallSpeed = 6.0;

// Every world has a character with this id: the one the player drives.
inline constexpr u32 kPrimaryCharacter = 1U;

// --- Wind (stage 20.5-b2) ---
//
// A constant horizontal breeze blowing over the whole world. It is an
// ACCELERATION (m/s^2) applied to a dynamic sphere on every fixed step,
// exactly like gravity but sideways, scaled by the body's windFactor.
//
// Wind pushes a ball that is MOVING — in the air (a lofted football) or
// rolling along the ground (a putt drifting off line). A ball that has come
// to REST is immune: friction holds it, so a breeze can never creep a still
// ball across the course forever. On the ground the push is scaled by
// kWindGroundFactor, because the turf takes most of it.
//
// Wind is deterministic: the same wind and the same shot always land on the
// same spot, at any host frame rate.
//
// The vertical component is ignored: wind is horizontal by definition.
struct Wind {
  Vec3 acceleration{0.0, 0.0, 0.0};  // m/s^2, horizontal (y is ignored)

  bool active() const { return acceleration.x != 0.0 || acceleration.z != 0.0; }
  f64 speed() const;      // magnitude of the horizontal acceleration
  f64 direction() const;  // radians, 0 = blowing toward -Z, like the aim yaw
};

// A wind stronger than this is refused (clamped): beyond it a shot can no
// longer be aimed and the game stops being a game.
inline constexpr f64 kMaxWindAcceleration = 20.0;

// A ball slower than this (m/s) counts as at rest and ignores the wind.
inline constexpr f64 kWindRestSpeed = 0.05;
// How much of the wind reaches a ball that is touching the ground. The
// ground push is additionally capped at the friction deceleration the turf
// is already supplying, so no gale can accelerate a rolling ball for ever.
inline constexpr f64 kWindGroundFactor = 0.35;
// The hard ceiling on the ground push, as a fraction of the friction the
// surface supplies. Strictly below 1 so friction always wins in the end and
// a wind-blown ball comes to a stop instead of drifting for ever.
inline constexpr f64 kWindGroundGrip = 0.5;

// --- Broad phase (phase 4) ---
//
// Finding which dynamic bodies can possibly touch used to mean testing every
// pair: with N bodies that is N(N-1)/2 narrow-phase tests, and the solver
// re-derives them 21 times per fixed step (20 impulse iterations plus the
// friction pass). The broad phase answers "what is near this body" instead, so
// the work follows the local density rather than the body count.
//
// What it is: SWEEP AND PRUNE along X. Bodies are sorted by the low edge of
// their AABB; walking that order, a body is only compared with the ones whose
// low X edge is still behind its own high X edge, and each of those is then
// checked on Y and Z. A pair that survives is offered to the narrow phase.
//
// Why not a uniform grid, the more obvious choice: it was written first and
// measured (Tools/src/kimia_bench_physics.cpp). On a scattered field of 1000
// bodies it won big, but on the scene that matters for a street pitch — 100
// crates stacked in one heap — it came out slower than the linear scan it was
// meant to replace: every crate straddles several cells, so the hashing per
// body per collect bought fewer pair tests than it cost. Sweep and prune needs
// one sort of N and no hashing at all, and it beats the linear scan on both
// scenes. The numbers are in Documentation/Physics.md.
//
// The rule this whole mechanism is built on: the broad phase may only REJECT
// pairs the narrow phase would have rejected anyway. It never invents a
// contact and never drops one, so the contact list — and therefore the
// simulation — is unchanged, and setBroadPhaseEnabled(false) keeps the linear
// scan available as the reference the broad phase is measured against
// (Tests/src/PhysicsTests.cpp runs both and demands bit-identical bodies).
inline constexpr usize kBroadPhaseMinBodies = 16U;

// Builds a wind from a speed (m/s^2) and a direction (radians, 0 = toward -Z,
// matching WorldEditor::aimYaw). The speed is clamped to [0, kMaxWind...].
Wind makeWind(f64 speed, f64 direction);

// --- Surface material (phase 4) ---
//
// What the ground is MADE of, as far as the simulation is concerned: two
// multipliers over the body's own friction and restitution.
//
//   grip         scales how hard the ground holds a ball (asphalt 0.6 = a ball
//                rolls much further on it than on grass; sand 2.6 = it dies).
//   restitution  scales the bounce off the ground (metal 1.45 = lively,
//                sand 0.55 = a thud).
//
// The default is exactly {1.0, 1.0}: a world that never sets a material is
// bit-for-bit the world this engine had before materials existed, and the
// multipliers themselves are the only place the material shows up — the
// per-body friction and restitution keep owning everything else (so a heavy
// crate still lands hard on grass).
//
// Content names the material (grass / asphalt / concrete / metal / wood /
// rubber / sand) — see GameProfile.h — and hands the numbers down here through
// setSurfaceMaterial, so Physics stays free of game nouns and Profile stays
// free of physics.
struct SurfaceMaterial {
  f64 grip = 1.0;
  f64 restitution = 1.0;
};

// --- Continuous collision for fast spheres (phase 4) ---
//
// The fixed step is 1/120 s, so a ball at 30 m/s advances 25 cm per step. A goal
// post is 12 cm thick and a character is 60 cm wide: without a sweep, whether a
// shot hits the wood or passes straight through it comes down to WHERE the step
// boundaries happen to fall — the same shot scores or hits the post depending on
// the phase of the frame counter, which is the kind of bug that looks like
// random luck and is impossible to report honestly.
//
// So a sphere moving further than kCcdTriggerFraction * its radius in one step
// is swept: the segment it would travel is tested against every static box, every
// dynamic box (at its position when the step began) and the ground plane, and the
// earliest impact becomes the end of the movement, with the normal component of
// the velocity reflected. Up to kCcdMaxHits impacts are resolved per step, so a
// shot can hit the post and then the ground inside the same frame.
//
// Below the trigger the old discrete path runs unchanged, bit for bit, which is
// what keeps every slow world — and every existing test — where it was.
inline constexpr f64 kCcdTriggerFraction = 0.5;
inline constexpr u32 kCcdMaxHits = 3;
// How far off the surface the ball is parked after a sweep. Big enough that the
// discrete solver does not immediately re-resolve the same impact, small enough
// that nobody can see it.
inline constexpr f64 kCcdEpsilon = 1e-4;

// Fixed-timestep physics world: dynamic spheres and dynamic boxes vs static
// planes and AABBs, plus dynamic-vs-dynamic pairs (sphere-sphere, sphere-box,
// box-box). Fixed dt = 1/120 s; host-rate advance() uses an accumulator with
// a step cap (default 5) so a slow frame cannot spiral. Bodies are referenced
// by 1-based ids (0 is null); ids are never reused.
// Result of the deliberately restricted mesh experiment in PhysicsWorld.
// Unsupported means the world contains bodies/forces that this solver does
// not handle; it never silently ignores them or falls back to a box.
enum class MeshWorldStatus { Disabled, Ready, Advanced, UnsupportedScene, Invalid, Unresolved };

class PhysicsWorld {
 public:
  explicit PhysicsWorld(f64 fixedDt = 1.0 / 120.0, u32 maxStepsPerFrame = 5U);

  u32 addSphere(const SphereBody& body);
  bool removeSphere(u32 id);
  SphereBody* sphere(u32 id);
  const SphereBody* sphere(u32 id) const;

  // Installs/replaces a persistent field for this sphere. Invalid parameters
  // are rejected without changing the old field. clear/remove turn it off.
  bool setSphereAttractor(u32 id, const SphereAttractor& field);
  void clearSphereAttractor(u32 id);

  u32 addDynamicBox(const DynamicBox& body);
  bool removeDynamicBox(u32 id);
  DynamicBox* dynamicBox(u32 id);
  const DynamicBox* dynamicBox(u32 id) const;

  // Horizontal ground at height `y` (normal +Y). The only plane characters walk on.
  u32 addPlane(f64 y);
  // Sloped plane: dot(normal, point) == offset, `normal` normalised internally.
  // Returns 0 (an id no body ever gets) when `normal` is degenerate, so a bad
  // slope is a visible, testable refusal instead of a silently invented one.
  u32 addSlope(const Vec3& normal, f64 offset);
  u32 addBox(const Vec3& center, const Vec3& halfExtents);
  // Stage 55: removes one static box (and its ray-grid registration).
  // False when the id is not a live box. Ids are never reused, so a
  // removed box can never be mistaken for a later one; the solver walks
  // boxes_ in id order either way, so removal keeps every remaining
  // relative order — the precondition for incremental world sync to
  // reproduce a full rebuild's collision results.
  bool removeBox(u32 id);

  // --- Raycasting (stage 30) ---
  //
  // A shot is a ray, not a projectile: at rifle speed a bullet crosses a
  // 40 m arena in a few milliseconds, so simulating its flight would just
  // be an expensive way of drawing a straight line. Everything a shooter
  // needs is "what does this line hit first".
  struct RayHit {
    bool hit = false;
    f64 distance = 0.0;  // along the ray, in meters
    Vec3 point{0.0, 0.0, 0.0};
    Vec3 normal{0.0, 0.0, 0.0};
    // What was struck. Exactly one of these is set when `hit` is true.
    u32 character = 0U;  // character id, 0 = not a character
    u32 box = 0U;        // static box id, 0 = not a box
    bool ground = false;
  };

  // Casts `direction` (need not be normalised) from `origin` up to
  // `maxDistance`, returning the NEAREST hit. `ignoreCharacter` skips the
  // shooter so nobody shoots themselves in the foot; the optional list
  // skips additional character proxies (e.g. eliminated fighters).
  RayHit raycast(const Vec3& origin, const Vec3& direction, f64 maxDistance, u32 ignoreCharacter = 0U,
                 const std::vector<u32>& ignoredCharacters = {}) const;

  // --- Characters (stage 21: N of them) ---
  //
  // Characters have their OWN 1-based id space (they are kinematic, not
  // solver bodies, and keeping them separate leaves every sphere/box id
  // exactly where it was). Ids are never reused. Character 1 always
  // exists, so the single-character API below keeps working unchanged:
  // character() is character 1, and a world that never adds another one
  // behaves exactly as it did before.
  u32 addCharacter(const CharacterBody& body);
  bool removeCharacter(u32 id);
  // What motion a NEWLY added character gets (see CharacterMotion). The game
  // sets this once from its profile so every player spawned later — team-mates,
  // opponents, a substitution — inherits the duel instead of every spawn site
  // having to remember it. Setting it also applies it to the characters that
  // already exist, so one call is the whole switch.
  void setCharacterMotionDefault(CharacterMotion mode);
  CharacterMotion characterMotionDefault() const { return characterMotionDefault_; }
  CharacterBody* characterById(u32 id);
  const CharacterBody* characterById(u32 id) const;
  usize characterCount() const { return characters_.size(); }
  // The character ids in ascending (creation) order — a deterministic walk
  // for the game layer and for serialization.
  std::vector<u32> characterIds() const;

  // The first character (id kPrimaryCharacter). The one-player API.
  CharacterBody* character() { return characterById(kPrimaryCharacter); }
  const CharacterBody* character() const { return characterById(kPrimaryCharacter); }

  // The world wind (see Wind). Off by default, so every existing world and
  // every existing test behaves exactly as before.
  void setWind(const Wind& wind) { wind_ = wind; }
  const Wind& wind() const { return wind_; }

  // Wetness (stage 24): 0 = dry, 1 = as slick as this engine ever gets. A
  // wet surface keeps kWetMinGrip of its friction, so the ball runs on
  // further but never slides for ever. Dry (the default) is bit-identical
  // to the engine before this existed.
  void setWetness(f64 wetness);
  // Continuous collision for fast spheres, on by default (see kCcdTriggerFraction
  // for why). Off, the world is the discrete one it used to be — which is what
  // the CCD tests use to show what the sweep is buying.
  void setCcdEnabled(bool enabled) { ccd_ = enabled; }
  bool ccdEnabled() const { return ccd_; }
  // The material the ground is made of. Two multipliers, see SurfaceMaterial:
  // the default {1.0, 1.0} is the pre-material behaviour exactly.
  void setSurfaceMaterial(const SurfaceMaterial& material) { surface_ = material; }
  const SurfaceMaterial& surfaceMaterial() const { return surface_; }
  f64 wetness() const { return wetness_; }
  // The multiplier wetness applies to contact friction: 1 when dry.
  f64 gripFactor() const;

  // Teleports the character to `position`, zeroing velocity and ground state.
  void resetCharacter(const Vec3& position);
  void resetCharacter(u32 id, const Vec3& position);

  // Moves the character for dt seconds toward the desired horizontal
  // velocity (the y component is ignored — gravity owns the vertical).
  // Characters are solid to each other: a mover is blocked by, and slides
  // along, every OTHER character as well as the level geometry.
  void moveCharacter(f64 dt, const Vec3& desiredVelocity);
  void moveCharacter(u32 id, f64 dt, const Vec3& desiredVelocity);

  // --- Duel physics (stage 39) ---
  //
  // How one character moves. Animated (the default everywhere) is the authored
  // plan: contacts never move it and it is a wall to everybody else. Physics
  // means the desired velocity is an intent and the contacts have the last
  // word. False when there is no such character.
  bool setCharacterMotion(u32 id, CharacterMotion mode);
  // The same for every character at once — what the game does from a profile,
  // because a duel needs both sides in it: one team shoving and one team being
  // furniture is worse than no duel at all.
  void setCharacterMotionAll(CharacterMotion mode);
  CharacterMotion characterMotion(u32 id) const;

  // Shoves a body. `impulse` is kg*m/s, so mass decides how much each player
  // moves and a 90 kg defender and a 60 kg winger react differently to the same
  // number. Returns the speed the body gained (m/s) — 0.0 for a body in
  // Animated mode, which is how a caller learns the authored plan won.
  f64 nudgeCharacter(u32 id, const Vec3& impulse);
  // True while a body is still picking itself up (loses most of its intended
  // speed in moveCharacter until this clears).
  bool characterStaggered(u32 id) const;
  // The mass the solver uses for this body: the size-derived one unless the
  // content set an explicit number. 0.0 when there is no such character.
  f64 characterMass(u32 id) const;

  // Exchanges momentum and separation between every PAIR of characters that are
  // both in Physics mode, heavier bodies moving less. Called at the end of
  // every fixed step, so it runs after all the characters have been told where
  // they want to go; exposed so a test can drive one pass of it directly.
  // Pairs are visited in ascending id order, which is the only reason the
  // result is reproducible — replay and netplay both depend on it.
  void resolveCharacterContacts();

  // Starts a jump of the given height (meters, feet apex) when the character
  // stands on something: v = sqrt(2 g h). Returns true when the jump began.
  bool characterJump(f64 height);
  bool characterJump(u32 id, f64 height);
  // The same jump asked for as a take-off speed instead of a height, for a
  // caller that owns the number in m/s (the character motor). One formula
  // still decides how high a jump of a given speed goes: the physics.
  bool characterJumpSpeed(f64 takeOffSpeed);
  bool characterJumpSpeed(u32 id, f64 takeOffSpeed);

  // Highest Y (starting from center.y, capped at maxHeight) at which a sphere
  // of this radius at (center.x, ?, center.z) does NOT strictly overlap any
  // static or dynamic box. Used to spawn a ball safely above objects that
  // were placed on its spawn point. Returns the input y when nothing overlaps.
  f64 resolveSpawnHeight(const Vec3& center, f64 radius, f64 maxHeight) const;

  void clear();

  // Isolated, opt-in integration of ONE prepared dynamic triangle mesh, ONE
  // sphere and ONE plane into the fixed-step world. It is deliberately NOT a
  // general world collider: stationary axis-aligned boxes and at most one
  // dynamic AABB are supported. There must be no characters (including the
  // default primary), other spheres, attractors, wind, wetness or non-default
  // surface multipliers. The dynamic box's rollingFriction and the sphere's
  // rollingFriction and magnusFactor must be zero. Unsupported scenes are refused both at
  // configuration and each subsequent step; no feature is silently ignored.
  // The sphere is simulated with solid-sphere rotational inertia. settings'
  // plane is replaced by the world's plane, and sphere/plane material comes
  // from SphereBody. Explicit kinematic obstacles in settings move at their
  // prescribed velocities and cannot be stopped or deflected by contacts;
  // they are not linked to world characters or dynamic boxes. Their positions
  // advance only on successful fixed steps. Callers own shell/model assets and may discard them after
  // success (the world holds a copy). Reconfiguration is atomic on failure.
  MeshWorldStatus configureMeshExperiment(u32 sphereId, const PreparedMeshShell& shell,
                                           const TriangleMeshPose& modelPose,
                                           const MeshBallGroundSettings& settings = {});
  // Disabling drops the experiment's pending accumulator time, preventing a
  // refused step from being replayed through the unrelated legacy solver.
  void disableMeshExperiment();
  MeshWorldStatus meshExperimentStatus() const { return meshExperimentStatus_; }
  const RigidContactBody* meshExperimentBody() const;
  bool meshExperimentModelPose(TriangleMeshPose& model) const;
  bool setMeshExperimentVelocity(const Vec3& linear, const Vec3& angular);
  const MeshBallGroundReport* meshExperimentReport() const;
  // Positions of explicitly configured kinematic obstacles at the current
  // world time; static boxes owned by the world are not included.
  const std::vector<MeshKinematicObstacle>* meshExperimentObstacles() const;
  // Set a configured kinematic obstacle's prescribed velocity for future
  // fixed steps. Never teleports it; a failed step keeps its position intact.
  bool setMeshExperimentObstacleVelocity(usize index, const Vec3& velocity);

  // One fixed step (fixedDt() seconds).
  void step();

  // Host-rate advance: accumulator-fed, capped at maxStepsPerFrame steps.
  // Returns how many fixed steps ran this frame. In mesh experiment mode a
  // failed step stays pending and is not counted; inspect meshExperimentStatus
  // and retry after fixing it (advance(0) retries). Backlog is still subject to
  // the normal max-step discard on recovery.
  u32 advance(f64 hostSeconds);

  // --- Broad phase statistics (phase 4) ---
  //
  // How much work the contact search actually did. "The broad phase works" is
  // a claim; a pair count before and after is a measurement. Candidate pairs
  // are what the broad phase offered the narrow phase; pair tests are the exact
  // tests performed (those candidates plus the parts that are still brute
  // force: dynamic-vs-static and sphere-vs-plane).
  struct Stats {
    u64 steps = 0U;
    u64 candidatePairs = 0U;      // pairs the broad phase offered
    u64 pairTests = 0U;           // narrow-phase tests actually run
    u64 broadPhaseRebuilds = 0U;  // broad-phase sorts (one per collect)
    u64 ccdSweeps = 0U;           // fast spheres that were swept this world
    u64 ccdHits = 0U;             // impacts the sweep resolved
  };
  const Stats& stats() const { return stats_; }
  void resetStats() { stats_ = Stats{}; }

  // Sweep and prune (the default) or the linear scan it replaced. Both produce
  // the same simulation; the switch exists so that equivalence is a test, and
  // so a pathological scene can be compared against the reference.
  void setBroadPhaseEnabled(bool enabled) { broadPhaseEnabled_ = enabled; }
  bool broadPhaseEnabled() const { return broadPhaseEnabled_; }

  f64 fixedDt() const { return fixedDt_; }
  f64 time() const { return time_; }
  u64 stepCount() const { return steps_; }
  usize sphereCount() const { return spheres_.size(); }
  usize dynamicBoxCount() const { return dynamicBoxes_.size(); }
  usize planeCount() const { return planes_.size(); }
  usize boxCount() const { return boxes_.size(); }

 private:
  struct Contact {
    bool sphereA = false;   // A is a dynamic sphere (else a dynamic box)
    bool sphereB = false;   // B is a dynamic sphere; false = dynamic box
    bool staticB = false;   // B is a static plane or box (A is never static)
    bool ground = false;    // B is the ground plane, so the surface material applies
    bool embedded = false;  // sphere center inside a box: position-only fix
    // NOTE: collectContacts builds these positionally. The order above — and
    // `ground` sitting before `embedded` — is what the literals there assume.
    u32 idA = 0U;
    u32 idB = 0U;
    Vec3 normal{0.0, 0.0, 0.0};  // points from A toward B
    f64 penetration = 0.0;
    f64 restitution = 0.0;
  };

  void collectContacts(std::vector<Contact>& contacts) const;
  // Fills candidates_ with the dynamic-dynamic pairs whose AABBs overlap
  // (ascending by id, each pair offered once). Returns false when the sweep was
  // not worth running, leaving candidates_ empty; the caller then walks every
  // pair — which is what this did before the broad phase existed.
  bool collectDynamicPairs() const;
  void addPair(u32 idA, u32 idB) const;
  void resolvePair(const Contact& contact, bool countContacts);
  void applyPairFriction(const Contact& contact);
  bool characterSupported(const CharacterBody& character, u32 selfId) const;
  // Character-controller helpers (phase 4). `characterBlocked` answers "would
  // the box be inside anything solid at this position?"; `characterGroundBelow`
  // looks for the highest surface under the footprint, at most maxDrop below
  // the feet, and reports where those feet would rest. `stepUp` is the
  // up-across-down attempt described at kCharacterStepHeight.
  bool characterBlocked(const CharacterBody& character, u32 selfId, const Vec3& position) const;
  bool characterGroundBelow(const CharacterBody& character, u32 selfId, const Vec3& position, f64 maxDrop,
                            f64& outFeet) const;
  // Stage 48: highest walkable support top (horizontal + tilted planes,
  // boxes, dynamic boxes, other characters) under the footprint with its top
  // inside [feet - maxDown, feet + maxUp] at `position`. `characterGroundBelow`
  // is this with maxUp ~ 0; support checks use a hairline window both ways.
  bool characterSupportAt(const CharacterBody& character, u32 selfId, const Vec3& position, f64 maxUp,
                          f64 maxDown, f64& outTop) const;
  // Plane-only variant (horizontal + walkable tilted) for the grounded snap
  // in moveCharacter: continuous surfaces only, so box stepping keeps its
  // up-across-down path untouched.
  bool characterPlaneSupportAt(const Vec3& position, f64 feetY, f64 maxUp, f64 maxDown, f64& outTop) const;
  // `startPosition` is where the move began (before the wall-slide), so the
  // step attempt replays the same dt from the same place rather than adding a
  // second helping of movement on top of the slide.
  bool characterStepUp(CharacterBody& character, u32 selfId, f64 dt, const Vec3& desiredVelocity,
                       const Vec3& startPosition) const;
  void characterCollideAndSlide(CharacterBody& character, u32 selfId, f64 dt) const;
  void characterResolveVertical(CharacterBody& character, u32 selfId, f64 dt) const;

  struct MeshExperiment {
    u32 sphereId = 0U;
    PreparedMeshShell shell;
    RigidContactBody body;
    MeshBallGroundSettings settings;
    MeshBallGroundReport report;
  };
  bool meshExperimentSceneSupported(u32 sphereId) const;
  MeshWorldStatus stepMeshExperiment(MeshExperiment& experiment, bool commit);
  std::optional<MeshExperiment> meshExperiment_;
  MeshWorldStatus meshExperimentStatus_ = MeshWorldStatus::Disabled;

  f64 fixedDt_;
  FixedTimeStep accumulator_;
  std::map<u32, SphereBody> spheres_;
  std::map<u32, SphereAttractor> sphereAttractors_;
  std::map<u32, DynamicBox> dynamicBoxes_;
  std::map<u32, StaticPlane> planes_;
  std::map<u32, StaticBox> boxes_;
  // Stage 54: a uniform XZ grid over the static boxes, consulted by
  // raycast() only. boxes_ stays the source of truth (the solver walks it
  // in id order); the grid just lists which box ids overlap each cell, so
  // a ray tests its neighbourhood instead of every box in the world
  // (measured 358 us/ray brute-force at 5000 boxes — the foot-IK ground
  // probes alone blew a 60 fps frame budget at football scale). Boxes
  // spanning more cells than the grid's per-box cap live in
  // oversizedBoxes_ and are tested by every ray, exactly as brute force
  // tested them. Maintained by addBox()/clear(), the only two writers of
  // boxes_; raycast() evaluates grid candidates in ascending id order, so
  // its answers (including tie-breaking) are identical to the old scan.
  std::unordered_map<u64, std::vector<u32>> rayGrid_;
  std::vector<u32> oversizedBoxes_;
  // Grid bookkeeping for addBox/removeBox, kept symmetric so removal
  // recomputes exactly the cells registration used.
  void gridRegisterBox(u32 id, const Vec3& center, const Vec3& halfExtents);
  void gridDeregisterBox(u32 id, const Vec3& center, const Vec3& halfExtents);
  std::map<u32, CharacterBody> characters_;
  // Stage 39: the motion new characters inherit. Animated, so a world that
  // never asked for a duel spawns exactly the bodies it always spawned.
  CharacterMotion characterMotionDefault_ = CharacterMotion::Animated;
  u32 nextCharacterId_ = kPrimaryCharacter;
  // Moves one sphere through this step, sweeping it against the static world
  // when it is fast enough. Returns the impacts resolved.
  u32 moveSphereContinuous(SphereBody& body);
  // Earliest impact of a segment against the ground plane: false when it misses.
  bool sweepSpherePlane(const Vec3& from, const Vec3& delta, f64 radius, f64& time, Vec3& normal) const;
  // Earliest impact against every static and dynamic box, at their current
  // positions. Conservative at box corners (the box is expanded by the radius
  // rather than rounded), never optimistic: it cannot let a ball through.
  bool sweepSphereBoxes(const Vec3& from, const Vec3& delta, f64 radius, f64& time, Vec3& normal) const;

  Wind wind_;
  f64 wetness_ = 0.0;
  SurfaceMaterial surface_;
  bool ccd_ = true;
  u32 nextId_ = 1U;
  f64 time_ = 0.0;
  u64 steps_ = 0U;

  bool broadPhaseEnabled_ = true;

  // The sweep is a cache rebuilt from the bodies on every collect, never state:
  // `mutable` for the same reason Scene's name index is (a const query may fill
  // it, and it can always be thrown away and rebuilt). The containers keep their
  // capacity across collects, so a steady frame does not allocate here. Same for
  // the counters, which exist to be reported, not to change behaviour.
  struct Proxy {  // one dynamic body's AABB, in ascending id order
    u32 id = 0U;
    bool sphere = false;
    Vec3 center{0.0, 0.0, 0.0};
    Vec3 half{0.0, 0.0, 0.0};
  };
  mutable std::vector<Proxy> proxies_;
  mutable std::vector<u32> sweepOrder_;                  // proxy indices, sorted by low X edge
  mutable std::vector<std::pair<u32, u32>> candidates_;  // ascending by id
  mutable Stats stats_;
};

}  // namespace kimia
