#include "World.hpp"
#include <cmath>
#include <numbers>

namespace gf
{
    std::array<Vec2, 4> Transform::corners(Rect area, float alpha) const
    {
        const auto origin = previous + (position - previous) * alpha;
        const auto center = previousPivot + (pivot - previousPivot) * alpha;
        const auto stretch = previousScale + (scale - previousScale) * alpha;
        const float arc = std::remainder(rotation - previousRotation, 2 * std::numbers::pi_v<float>);
        const float angle = previousRotation + arc * alpha;
        const float cosine = std::cos(angle), sine = std::sin(angle);
        std::array<Vec2, 4> points{{{area.x, area.y}, {area.right(), area.y},
            {area.right(), area.top()}, {area.x, area.top()}}};
        for (auto& point : points)
        {
            const auto local = point - center;
            const float x = local.x * stretch.x, y = local.y * stretch.y;
            point = origin + center + Vec2{cosine * x - sine * y, sine * x + cosine * y};
        }
        return points;
    }
}
