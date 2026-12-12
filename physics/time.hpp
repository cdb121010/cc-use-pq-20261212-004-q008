#pragma once
#include "physics/flux.hpp"
#include <functional>

namespace plate {

struct Work {
    size_t accepted = 0;
    size_t retries = 0;
    size_t iterations = 0;
    double minStep = 0;
    double maxError = 0;
    void merge(const Work& other);
};

using Visit = std::function<void(const Field&, const Field&, double, double)>;

struct Evolution {
    Field last;
    Work work;
    Balance heat;
};

class March {
    const Grid& g;
    const Flux& flux;
    Controls cfg;
    Field r;
    Field p;
    Field z;
    Field product;
    Field inverse;

    void multiply(const Field& x, double half, Field& y) const;
    double condition();
public:
    March(const Grid& mesh, const Flux& drive, Controls controls);
    bool step(const Field& start, double t, double dt, Field& out, Work& work);
    Evolution solve(const Field& initial, double duration, const Visit& visit = {});
};

} // namespace plate
