#pragma once
#include "physics/time.hpp"
#include "inspection/quality.hpp"

namespace plate {

struct Summary {
    Work work;
    Balance balance;
    std::vector<Extremes> zones;
    Extremes plate;
    double seconds;
};

struct State {
    std::string identity;
    Field temperature;
    std::vector<Summary> completed;
    std::vector<Zone> history;
    double time() const;
    Work work() const;
    Balance heat() const;
};

class Press {
    Recipe recipe;
    Grid grid;
    State current;

    State initial() const;
    Summary summarize(const Evolution& result, double stop) const;
public:
    explicit Press(Recipe input);
    const State& state() const;
    const Recipe& plan() const;
    void check(const State& state) const;
    void restore(State saved);
    void advance();
    void until(size_t target);
    std::string verdict() const;
};

void writeState(std::ostream& out, const State& state);
State readState(std::istream& in, const Recipe& recipe);
void report(std::ostream& out, const Press& press);
void exportRun(const Press& press, const std::string& directory);
void saveCheckpoint(const Press& press, const std::string& path);
void resume(Press& press, const std::string& path);
long peakMemory();

} // namespace plate
