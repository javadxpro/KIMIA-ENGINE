#pragma once

#include <kimia/Vec.h>

#include <array>
#include <cmath>

namespace kimia::software_detail {

// Positions and UVs travel together across the near plane.
struct Corner {
  Vec4 at;
  Vec2 uv;
};

// A triangle clipped against one plane has at most four corners.
struct ClippedTriangle {
  std::array<Corner, 4> corners{};
  usize count = 0U;
};

inline ClippedTriangle clipNear(const Corner& a, const Corner& b, const Corner& c, f64 nearValue) {
  const std::array<Corner, 3> input{a, b, c};
  ClippedTriangle output;
  for (usize i = 0; i < input.size(); ++i) {
    const Corner cur = input[i];
    const Corner next = input[(i + 1U) % input.size()];
    const bool curIn = cur.at.z <= -nearValue;
    const bool nextIn = next.at.z <= -nearValue;
    if (curIn) output.corners[output.count++] = cur;
    if (curIn != nextIn) {
      const f64 denominator = cur.at.z - next.at.z;
      f64 t = 0.5;
      if (std::abs(denominator) > 1e-12) t = (cur.at.z + nearValue) / denominator;
      Corner cut;
      cut.at = cur.at + (next.at - cur.at) * t;
      cut.uv = Vec2{cur.uv.x + (next.uv.x - cur.uv.x) * t,
                    cur.uv.y + (next.uv.y - cur.uv.y) * t};
      output.corners[output.count++] = cut;
    }
  }
  return output;
}

}  // namespace kimia::software_detail
