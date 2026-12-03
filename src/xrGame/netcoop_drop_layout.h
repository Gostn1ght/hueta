#pragma once
#include <vector>
#include <cmath>

// Reserve separate positions before changing inventory ownership. This also
// covers a whole stack dropped in one frame, before the spatial index updates.
class NetcoopDropLayout
{
    struct Spot { Fvector position; float radius; };
    std::vector<Spot> spots_;
    u32 last_ = 0;
public:
    template<class Free>
    bool reserve(u32 now, float radius, const Fvector& origin, const Fvector& forward, Fvector& result, Free free)
    {
        if (now - last_ > 500) spots_.clear();
        last_ = now;
        if (!_valid(radius) || radius < 0.f) return false;
        // Keep the real bounding radius: clipping a rifle to0.7m allowed
        // overlap before its shell was even added to the spatial index.
        radius = _max(.04f, radius);
        if (radius > 3.f || spots_.size() >= 512) return false;
        const float reach = .65f + radius;
        const float phase = float((u32(spots_.size()) * 2654435761u) & 65535u) * (6.283185307f / 65536.f);
        bool found = false;
        float best = 1e10f;
        for (int candidate = 0; candidate < 96; ++candidate)
        {
            // A compact, non-lattice fan in front of the hands. Each drop
            // rotates the low-discrepancy samples, so equal items do not form
            // visible rows. Prefer a low nearby pile to a carpet of loot.
            const float spread = candidate ? 1.45f * std::sqrt(float(candidate) / 95.f) : 0.f;
            const float angle = phase + float(candidate) * 2.39996323f;
            const float across = spread * std::sin(angle);
            const float ahead = reach + spread * (1.f + std::cos(angle));
            Fvector point = origin;
            point.x += forward.x * ahead + forward.z * across;
            point.z += forward.z * ahead - forward.x * across;
            for (const Spot& spot : spots_)
            {
                const float dx = point.x - spot.position.x, dz = point.z - spot.position.z;
                const float separate = radius + spot.radius + .04f;
                const float lift2 = separate * separate - dx * dx - dz * dz;
                if (lift2 > 0.f) point.y = _max(point.y, spot.position.y + std::sqrt(lift2));
            }
            if (point.y > origin.y + 2.5f) continue;
            const float score = point.y - origin.y + .3f * (ahead - reach + std::abs(across));
            if (score >= best || !free(point, radius)) continue;
            best = score;
            result = point;
            found = true;
        }
        if (found) spots_.push_back({result, radius});
        return found;
    }
};
