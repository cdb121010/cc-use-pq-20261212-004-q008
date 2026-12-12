#include "platen/recipe.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>

namespace plate {

int Box::count() const {
    return (right - left) * (top - bottom);
}

bool Box::contains(int x, int y) const {
    return x >= left && x < right && y >= bottom && y < top;
}

bool Box::overlaps(const Box& b) const {
    return left < b.right && b.left < right && bottom < b.top && b.bottom < top;
}

double Ramp::at(double f) const {
    return from + (to - from) * f;
}

int Recipe::size() const {
    return nx * ny;
}

int Recipe::id(int x, int y) const {
    return y * nx + x;
}

double Recipe::duration(size_t completed) const {
    double t = 0;
    for (size_t i = 0; i < completed; ++i)
        t += stages.at(i).duration;
    return t;
}

static void require(bool ok, const std::string& message) {
    if (!ok)
        throw std::invalid_argument(message);
}

static void range(double value, double low, double high, const std::string& key) {
    require(std::isfinite(value) && value >= low && value <= high,
            key + " outside permitted range");
}

static void stockCheck(const Stock& s) {
    range(s.kx, 1e-5, 10000, "kx");
    range(s.ky, 1e-5, 10000, "ky");
    range(s.capacity, 1, 1e9, "capacity");
    range(s.initial, -273.15, 5000, "initial temperature");
}

static void uniqueName(std::set<std::string>& names, const std::string& name) {
    require(!name.empty() && name.size() <= 40, "invalid name length");
    require(name.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")
        == std::string::npos, "invalid name " + name);
    require(names.insert(name).second, "duplicate name " + name);
}

static void checkRamp(const Ramp& r, bool temp) {
    for (double v : {r.from, r.to}) {
        if (temp)
            range(v, -273.15, 5000, "bath");
        else
            range(v, -1e9, 1e9, "heat load");
    }
}

void Recipe::validate() const {
    require(nx >= 1 && ny >= 1 && nx <= 4096 && ny <= 4096 &&
            size() <= 1048576, "bad grid dimensions");
    for (double dim : {width, height, depth})
        range(dim, 1e-6, 100, "plate dimensions");
    stockCheck(base);
    range(control.step, 1e-8, 1e5, "maximum step");
    range(control.floor, 1e-10, control.step, "minimum step");
    range(control.tolerance, 1e-9, 10, "time tolerance");
    require(control.iterations > 0 && control.iterations <= 10000, "iteration limit");
    auto box = [&](Box b) {
        require(b.left >= 0 && b.bottom >= 0 && b.right <= nx && b.top <= ny &&
                b.left < b.right && b.bottom < b.top, "rectangle outside grid");
    };
    require(inserts.size() <= 256, "too many inserts");
    for (size_t i = 0; i < inserts.size(); ++i) {
        box(inserts[i].bounds);
        stockCheck(inserts[i].stock);
        for (size_t j = 0; j < i; ++j)
            require(!inserts[i].bounds.overlaps(inserts[j].bounds), "overlapping inserts");
    }
    require(!rules.empty() && rules.size() <= 128, "need 1..128 inspection zones");
    std::set<std::string> names;
    for (const auto& r : rules) {
        uniqueName(names, r.name);
        box(r.bounds);
        range(r.low, -273.15, 5000, "lower temperature");
        range(r.high, r.low, 5000, "upper temperature");
        range(r.ceiling, r.high, 10000, "ceiling");
        range(r.required, 1e-9, 1e8, "dwell");
    }
    require(!stages.empty() && stages.size() <= 256, "need 1..256 phases");
    bool observed = false;
    names.clear();
    for (const auto& stage : stages) {
        uniqueName(names, stage.name);
        observed |= stage.inspect;
        range(stage.duration, 1e-6, 1e5, "duration");
        require(stage.heaters.size() <= 256, "too many heaters");
        for (const auto& h : stage.heaters) {
            box(h.bounds);
            checkRamp(h.watts, false);
        }
        for (const auto& edge : stage.edges) {
            checkRamp(edge.drive, edge.mode != Mode::Flux);
            if (edge.mode == Mode::Film)
                range(edge.film, 1e-6, 1e8, "film coefficient");
        }
    }
    require(observed, "no inspection phase");
}

std::string digest(const std::string& bytes) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : bytes) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    std::ostringstream out;
    out << std::hex << std::setw(16) << std::setfill('0') << hash;
    return out.str();
}

std::string sideName(int side) {
    static const std::array<std::string, 4> names{"west", "east", "south", "north"};
    return names.at(side);
}

namespace {
struct Line {
    std::istringstream in;

    explicit Line(const std::string& text) : in(text.substr(0, text.find('#'))) {}

    template<class T> T take() {
        T v{};
        if (!(in >> v))
            throw std::invalid_argument("missing or invalid value");
        return v;
    }

    void finish() {
        std::string extra;
        require(!(in >> extra), "unexpected extra field");
    }

    Box bounds() {
        return {take<int>(), take<int>(), take<int>(), take<int>()};
    }

    Stock material() {
        return {take<double>(), take<double>(), take<double>(), take<double>()};
    }

    Ramp ramp() {
        return {take<double>(), take<double>()};
    }

    Edge edge() {
        Edge e;
        auto kind = take<std::string>();
        if (kind == "bath")
            e.mode = Mode::Bath;
        else if (kind == "film") {
            e.mode = Mode::Film;
            e.film = take<double>();
        } else
            require(kind == "flux", "expected flux, bath or film");
        e.drive = ramp();
        return e;
    }
};

class Reader {
    Recipe recipe;
    std::set<std::string> once;
    std::set<int> sides;
    bool open = false;
public:
    void read(const std::string& text) {
        Line line(text);
        std::string key;
        if (!(line.in >> key))
            return;
        if (open) {
            auto& phase = recipe.stages.back();
            if (key == "end")
                open = false;
            else if (key == "edge") {
                auto name = line.take<std::string>();
                int index = 0;
                while (index < 4 && name != sideName(index))
                    ++index;
                require(index < 4 && sides.insert(index).second, "unknown or repeated edge");
                phase.edges[index] = line.edge();
            } else if (key == "power") {
                phase.heaters.push_back({line.bounds(), line.ramp()});
            } else
                throw std::invalid_argument("expected edge, power or end");
        } else if (key == "phase") {
            Phase p;
            p.name = line.take<std::string>();
            p.duration = line.take<double>();
            auto flag = line.take<std::string>();
            require(flag == "hold" || flag == "idle", "expected hold or idle");
            p.inspect = flag == "hold";
            recipe.stages.push_back(p);
            open = true;
            sides.clear();
        } else {
            require(recipe.stages.empty(), "header fields after phases");
            if (key != "insert" && key != "zone")
                require(once.insert(key).second, "duplicate " + key);
            if (key == "mesh") {
                recipe.nx = line.take<int>();
                recipe.ny = line.take<int>();
                recipe.width = line.take<double>();
                recipe.height = line.take<double>();
                recipe.depth = line.take<double>();
            } else if (key == "base") {
                recipe.base = line.material();
            } else if (key == "control") {
                recipe.control = {line.take<double>(), line.take<double>(),
                                  line.take<double>(), line.take<int>()};
            } else if (key == "insert") {
                recipe.inserts.push_back({line.bounds(), line.material()});
            } else if (key == "zone") {
                recipe.rules.push_back({line.take<std::string>(), line.bounds(),
                    line.take<double>(), line.take<double>(), line.take<double>(),
                    line.take<double>()});
            } else
                throw std::invalid_argument("unknown keyword " + key);
        }
        line.finish();
    }

    Recipe finish() {
        require(!open, "unterminated phase");
        for (auto key : {"mesh", "base", "control"})
            require(once.count(key) == 1, std::string("missing ") + key);
        recipe.validate();
        return std::move(recipe);
    }
};
}

Recipe parse(std::istream& input) {
    Reader reader;
    std::string raw;
    std::string line;
    size_t position = 0;
    while (std::getline(input, line)) {
        ++position;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        raw += line + "\n";
        require(raw.size() <= 1048576, "recipe too large");
        try {
            reader.read(line);
        } catch (const std::invalid_argument& e) {
            throw std::invalid_argument("line " + std::to_string(position) + ": " + e.what());
        }
    }
    require(input.eof() && !input.bad(), "recipe read failed");
    auto recipe = reader.finish();
    recipe.identity = digest(raw);
    return recipe;
}

Recipe load(const std::string& path) {
    std::ifstream input(path);
    if (!input)
        throw std::runtime_error("cannot open " + path);
    return parse(input);
}

} // namespace plate
