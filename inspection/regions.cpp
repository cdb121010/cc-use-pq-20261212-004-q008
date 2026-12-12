#include "inspection/regions.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace plate {

std::string label(Severity s) {
    switch (s) {
    case Severity::Cold:
        return "COLD";
    case Severity::Hot:
        return "HOT";
    case Severity::AboveCeiling:
        return "ABOVE_CEILING";
    case Severity::InBand:
        return "IN_BAND";
    }
    throw std::invalid_argument("invalid severity");
}

namespace {
Severity classify(const Rule& rule, double t) {
    if (t > rule.ceiling)
        return Severity::AboveCeiling;
    if (t > rule.high)
        return Severity::Hot;
    if (t < rule.low)
        return Severity::Cold;
    return Severity::InBand;
}

class Survey {
    const Recipe& r;
    const Rule& rule;
    const Field& field;
    const double dx;
    const double dy;
    std::vector<unsigned char> seen;
    std::vector<int> pending;

    void include(Region& patch, int i) {
        int x = i % r.nx;
        int y = i / r.nx;
        patch.size++;
        patch.touchesPlate |= x == 0 || y == 0 || x + 1 == r.nx || y + 1 == r.ny;
        double distance = std::max(rule.low - field[i], field[i] - rule.high);
        if (patch.worst < 0 || distance > patch.departure ||
            (distance == patch.departure && i < patch.worst)) {
            patch.departure = distance;
            patch.worst = i;
        }
        patch.centerX += (x + 0.5) * dx;
        patch.centerY += (y + 0.5) * dy;
        patch.integral += distance * dx * dy;
    }

    void face(Region& patch, int x, int y, double length) {
        if (!rule.bounds.contains(x, y)) {
            patch.perimeter += length;
            return;
        }
        int i = r.id(x, y);
        if (classify(rule, field[i]) != patch.severity) {
            patch.perimeter += length;
            return;
        }
        if (!seen[i]) {
            seen[i] = 1;
            pending.push_back(i);
        }
    }

    Region measure(int first, Severity severity) {
        Region patch{severity, first};
        pending.clear();
        pending.push_back(first);
        seen[first] = 1;
        while (!pending.empty()) {
            int i = pending.back();
            pending.pop_back();
            include(patch, i);
            int x = i % r.nx;
            int y = i / r.nx;
            face(patch, x - 1, y, dy);
            face(patch, x + 1, y, dy);
            face(patch, x, y - 1, dx);
            face(patch, x, y + 1, dx);
        }
        patch.area = patch.size * dx * dy;
        patch.centerX /= patch.size;
        patch.centerY /= patch.size;
        return patch;
    }

public:
    Survey(const Recipe& recipe, const Rule& area, const Field& data)
        : r(recipe), rule(area), field(data), dx(r.width / r.nx),
          dy(r.height / r.ny), seen(r.size()) {
        if (data.size() != seen.size())
            throw std::invalid_argument("survey field extent");
    }

    std::vector<Region> collect() {
        std::vector<Region> out;
        auto box = rule.bounds;
        for (int y = box.bottom; y < box.top; ++y) {
            for (int x = box.left; x < box.right; ++x) {
                int i = r.id(x, y);
                if (seen[i])
                    continue;
                auto s = classify(rule, field[i]);
                if (s != Severity::InBand)
                    out.push_back(measure(i, s));
            }
        }
        // Report the most severe category first, then its largest integrated deviation.
        std::sort(out.begin(), out.end(), [](const Region& a, const Region& b) {
            if (a.severity != b.severity)
                return a.severity > b.severity;
            if (a.integral != b.integral)
                return a.integral > b.integral;
            return a.first < b.first;
        });
        return out;
    }
};
}

std::vector<Region> regions(const Recipe& r, const Rule& rule, const Field& data) {
    return Survey(r, rule, data).collect();
}

} // namespace plate
