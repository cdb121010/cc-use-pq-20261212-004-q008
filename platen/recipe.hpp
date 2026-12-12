#pragma once

#include <array>
#include <cstddef>
#include <iosfwd>
#include <string>
#include <vector>

namespace plate {

using Field = std::vector<double>;
enum Side { West, East, South, North };
enum class Mode { Bath, Flux, Film };

struct Box {
    int left;
    int bottom;
    int right;
    int top;

    int count() const;
    bool contains(int x, int y) const;
    bool overlaps(const Box& other) const;
};

struct Stock {
    double kx;
    double ky;
    double capacity;
    double initial;
};

struct Insert {
    Box bounds;
    Stock stock;
};

struct Ramp {
    double from;
    double to;
    double at(double fraction) const;
};

struct Edge {
    Mode mode = Mode::Flux;
    Ramp drive{0, 0};
    double film = 0;
};

struct Heater {
    Box bounds;
    Ramp watts;
};

struct Phase {
    std::string name;
    double duration = 0;
    bool inspect = false;
    std::array<Edge, 4> edges{};
    std::vector<Heater> heaters;
};

struct Rule {
    std::string name;
    Box bounds;
    double low;
    double high;
    double required;
    double ceiling;
};

struct Controls {
    double step;
    double floor;
    double tolerance;
    int iterations;
};

struct Recipe {
    int nx = 0;
    int ny = 0;
    double width = 0;
    double height = 0;
    double depth = 0;
    Stock base{};
    Controls control{};
    std::vector<Insert> inserts;
    std::vector<Rule> rules;
    std::vector<Phase> stages;
    std::string identity;

    int size() const;
    int id(int x, int y) const;
    double duration(size_t completed) const;
    void validate() const;
};

Recipe parse(std::istream& input);
Recipe load(const std::string& path);
std::string digest(const std::string& data);
std::string sideName(int side);

} // namespace plate
