#pragma once
#include "platen/recipe.hpp"

namespace plate {

struct Extremes {
    double cold;
    double hot;
    int coldCell;
    int hotCell;
    double mean;
};

Extremes sample(const Recipe& r, Box area, const Field& data);

struct Zone {
    double streak = 0;
    double longest = 0;
    double total = 0;
    double firstPass = -1;
    double peak = -1e9;
    double peakTime = 0;
    int peakCell = -1;
    double excess = 0;
    double worstSpread = 0;
    std::string status(const Rule& rule) const;
};

class Inspection {
    const Recipe& recipe;
    void record(size_t i, const Extremes& obs, double time);
public:
    std::vector<Zone> history;
    Inspection(const Recipe& r, const Field& initial);
    void observe(const Field& a, const Field& b, double start, double dt, bool hold);
    bool passes() const;
};

} // namespace plate
