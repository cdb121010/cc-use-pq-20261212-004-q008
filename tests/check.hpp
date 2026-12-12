#pragma once
#include "platen/run.hpp"
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>

inline void check(bool condition, const std::string& message) {
    if (!condition)
        throw std::runtime_error(message);
}

inline void near(double actual, double expected, double tolerance,
                 const std::string& what) {
    if (!(std::abs(actual - expected) <= tolerance)) {
        std::ostringstream out;
        out.precision(16);
        out << what << ": got " << actual << " expected " << expected;
        throw std::runtime_error(out.str());
    }
}

template<class Action>
void rejects(Action action, const std::string& match) {
    try {
        action();
    } catch (const std::exception& e) {
        check(std::string(e.what()).find(match) != std::string::npos,
              std::string("wrong diagnostic: ") + e.what());
        return;
    }
    throw std::runtime_error("expected rejection " + match);
}

inline plate::Recipe fixture(int nx, int ny) {
    plate::Recipe r;
    r.nx = nx;
    r.ny = ny;
    r.width = 1;
    r.height = 1;
    r.depth = 1;
    r.base = {2, 1, 5, 20};
    r.control = {0.01, 1e-9, 1e-6, 500};
    r.rules.push_back({"all", {0, 0, nx, ny}, 0, 80, 0.01, 90});
    plate::Phase p;
    p.duration = 0.1;
    p.name = "first";
    p.inspect = true;
    r.stages.push_back(p);
    r.validate();
    return r;
}
