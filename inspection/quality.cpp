#include "inspection/quality.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace plate {

Extremes sample(const Recipe& r, Box area, const Field& data) {
    int first = r.id(area.left, area.bottom);
    Extremes e{data.at(first), data.at(first), first, first, 0};
    long double sum = 0;
    for (int y = area.bottom; y < area.top; ++y) {
        for (int x = area.left; x < area.right; ++x) {
            int i = r.id(x, y);
            double v = data.at(i);
            if (v > e.hot) {
                e.hot = v;
                e.hotCell = i;
            }
            if (v < e.cold) {
                e.cold = v;
                e.coldCell = i;
            }
            sum += v;
        }
    }
    e.mean = static_cast<double>(sum / area.count());
    return e;
}

std::string Zone::status(const Rule& rule) const {
    if (peak > rule.ceiling)
        return "OVERHEAT";
    if (firstPass < 0)
        return "SHORT";
    return "PASS";
}

Inspection::Inspection(const Recipe& r, const Field& initial)
    : recipe(r), history(r.rules.size()) {
    for (size_t i = 0; i < history.size(); ++i)
        record(i, sample(r, r.rules[i].bounds, initial), 0);
}

void Inspection::record(size_t i, const Extremes& e, double time) {
    auto& z = history[i];
    if (e.hot > z.peak) {
        z.peak = e.hot;
        z.peakTime = time;
        z.peakCell = e.hotCell;
    }
    z.worstSpread = std::max(z.worstSpread, e.hot - e.cold);
}

namespace {

struct Window {
    double enter = 0;
    double leave = 1;

    // Intersection over cells, not a test of the spatial mean.
    void intersect(double v0, double v1, double low, double high) {
        if (v0 == v1) {
            if (v0 < low || v0 > high)
                leave = -1;
            return;
        }
        double a = (low - v0) / (v1 - v0);
        double b = (high - v0) / (v1 - v0);
        enter = std::max(enter, std::min(a, b));
        leave = std::min(leave, std::max(a, b));
    }

    void accumulate(Zone& zone, double start, double dt, double goal) const {
        if (leave <= enter) {
            zone.streak = 0;
            return;
        }
        if (enter > 0)
            zone.streak = 0;
        double span = dt * (leave - enter);
        double previous = zone.streak;
        zone.streak += span;
        zone.longest = std::max(zone.longest, zone.streak);
        zone.total += span;
        if (zone.firstPass < 0 && zone.streak + 1e-12 * goal >= goal) {
            zone.firstPass = start + enter * dt + std::min(span, goal - previous);
        }
        if (leave < 1)
            zone.streak = 0;
    }
};

double positiveMean(double a, double b) {
    if (a >= 0 && b >= 0)
        return (a + b) / 2;
    if (a <= 0 && b <= 0)
        return 0;
    double high = std::max(a, b);
    return 0.5 * high * high / std::abs(a - b);
}

}

void Inspection::observe(const Field& a, const Field& b, double start, double dt,
                         bool hold) {
    if (!(dt > 0))
        throw std::invalid_argument("invalid observation interval");
    for (size_t i = 0; i < history.size(); ++i) {
        const Rule& rule = recipe.rules[i];
        const auto rect = rule.bounds;
        record(i, sample(recipe, rect, b), start + dt);
        auto& zone = history[i];
        Window window;
        double over = 0;
        for (int y = rect.bottom; y < rect.top; ++y) {
            for (int x = rect.left; x < rect.right; ++x) {
                int id = recipe.id(x, y);
                double u = a.at(id);
                double v = b.at(id);
                over += positiveMean(u - rule.ceiling, v - rule.ceiling);
                if (hold)
                    window.intersect(u, v, rule.low, rule.high);
            }
        }
        zone.excess += over * dt / rect.count();
        if (hold)
            window.accumulate(zone, start, dt, rule.required);
        else
            zone.streak = 0;
    }
}

bool Inspection::passes() const {
    for (size_t i = 0; i < history.size(); ++i) {
        if (history[i].status(recipe.rules[i]) != "PASS")
            return false;
    }
    return true;
}

} // namespace plate
