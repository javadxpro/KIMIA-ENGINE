// A portability probe, not a second game runtime. Uses the real KIMIA Vec3.
#include <kimia/Vec.h>

namespace {
kimia::Vec3 position{};
unsigned int ticks = 0U;
}

extern "C" void reset() {
  position = kimia::Vec3{};
  ticks = 0U;
}

extern "C" void step(int horizontal, int vertical) {
  horizontal = horizontal < -1 ? -1 : (horizontal > 1 ? 1 : horizontal);
  vertical = vertical < -1 ? -1 : (vertical > 1 ? 1 : vertical);
  const kimia::Vec3 velocity{static_cast<double>(horizontal), static_cast<double>(vertical), 0.0};
  position += velocity * (1.0 / 120.0);
  if (position.x < -0.9) position.x = -0.9;
  if (position.x > 0.9) position.x = 0.9;
  if (position.y < -0.9) position.y = -0.9;
  if (position.y > 0.9) position.y = 0.9;
  ++ticks;
}

extern "C" double position_x() { return position.x; }
extern "C" double position_y() { return position.y; }
extern "C" unsigned int tick_count() { return ticks; }
