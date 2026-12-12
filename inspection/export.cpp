#include "platen/run.hpp"
#include "inspection/regions.hpp"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace plate {
namespace fs = std::filesystem;

long peakMemory() {
    std::ifstream file("/proc/self/status");
    std::string line;
    while (std::getline(file, line)) {
        if (line.rfind("VmHWM:", 0) != 0)
            continue;
        std::istringstream value(line.substr(6));
        long result;
        std::string unit;
        if (value >> result >> unit && unit == "kB")
            return result;
    }
    throw std::runtime_error("Linux peak resident memory unavailable");
}

namespace {

void location(std::ostream& out, const Recipe& r, int index) {
    out << index % r.nx << ',' << index / r.nx;
}

void writeField(std::ostream& out, const Press& press) {
    const Recipe& r = press.plan();
    const State& state = press.state();
    out << "ix,iy,x_m,y_m,temperature_C\n";
    for (int j = 0; j < r.ny; ++j) {
        for (int i = 0; i < r.nx; ++i) {
            out << i << ',' << j << ','
                << (i + 0.5) * r.width / r.nx << ','
                << (j + 0.5) * r.height / r.ny << ','
                << state.temperature[r.id(i, j)] << '\n';
        }
    }
}

void writeEnergy(std::ostream& out, const Press& press) {
    const Recipe& r = press.plan();
    const State& state = press.state();
    out << "phase,start_s,end_s,heater_J";
    for (int i = 0; i < 4; ++i)
        out << ',' << sideName(i) << "_J";
    out << ",stored_J,defect_J,steps,retries,iterations,smallest_s,error_C\n";
    double start = 0;
    for (size_t i = 0; i < state.completed.size(); ++i) {
        const auto& result = state.completed[i];
        const Work& w = result.work;
        const auto& b = result.balance;
        out << r.stages[i].name << ',' << start << ',' << result.seconds
            << ',' << b.supply;
        for (double j : b.edge)
            out << ',' << j;
        out << ',' << b.stored << ',' << b.defect() << ',' << w.accepted
            << ',' << w.retries << ',' << w.iterations << ',' << w.minStep
            << ',' << w.maxError << '\n';
        start = result.seconds;
    }
}

void writeEndpoints(std::ostream& out, const Press& press) {
    const auto& r = press.plan();
    const auto& phases = press.state().completed;
    out << "phase,zone,t_s,min_C,max_C,mean_C,cold_x,cold_y,hot_x,hot_y\n";
    for (size_t i = 0; i < phases.size(); ++i) {
        const auto& stage = phases[i];
        for (size_t j = 0; j < stage.zones.size(); ++j) {
            const auto& obs = stage.zones[j];
            out << r.stages[i].name << ',' << r.rules[j].name << ','
                << stage.seconds << ',' << obs.cold << ',' << obs.hot << ','
                << obs.mean << ',';
            location(out, r, obs.coldCell);
            out << ',';
            location(out, r, obs.hotCell);
            out << '\n';
        }
    }
}

void writeZones(std::ostream& out, const Press& press) {
    const auto& r = press.plan();
    const auto& zones = press.state().history;
    out << "zone,status,required_s,longest_s,current_s,total_s,pass_at_s,"
           "peak_C,peak_s,peak_x,peak_y,excess_Ks,widest_K\n";
    for (size_t i = 0; i < zones.size(); ++i) {
        const auto& z = zones[i];
        const auto& rule = r.rules[i];
        out << rule.name << ',' << z.status(rule) << ',' << rule.required << ','
            << z.longest << ',' << z.streak << ',' << z.total << ',';
        if (z.firstPass >= 0)
            out << z.firstPass;
        out << ',' << z.peak << ',' << z.peakTime << ',';
        location(out, r, z.peakCell);
        out << ',' << z.excess << ',' << z.worstSpread << '\n';
    }
}

void writeRegions(std::ostream& out, const Press& press) {
    const auto& plan = press.plan();
    out << "zone,kind,cells,area_m2,perimeter_m,cx_m,cy_m,worst_x,worst_y,"
           "deviation_K,integral_Km2,plate_edge\n";
    for (const auto& rule : plan.rules) {
        for (const auto& part : regions(plan, rule, press.state().temperature)) {
            out << rule.name << ',' << label(part.severity) << ',' << part.size << ','
                << part.area << ',' << part.perimeter << ',' << part.centerX << ','
                << part.centerY << ',';
            location(out, plan, part.worst);
            out << ',' << part.departure << ',' << part.integral << ','
                << part.touchesPlate << '\n';
        }
    }
}

using Writer = void (*)(std::ostream&, const Press&);

void publish(const fs::path& file, Writer writer, const Press& press) {
    std::ofstream out(file);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << std::setprecision(17);
    writer(out, press);
    out.close();
}

}

void report(std::ostream& out, const Press& press) {
    const auto& r = press.plan();
    const auto& s = press.state();
    out << std::setprecision(12);
    out << "PLATE " << r.nx << 'x' << r.ny
        << " recipe=" << s.identity << " time_s=" << s.time() << '\n';
    for (size_t i = 0; i < s.completed.size(); ++i) {
        const Summary& row = s.completed[i];
        out << "PHASE " << r.stages[i].name << " end=" << row.seconds
            << " cold=" << row.plate.cold << " hot=" << row.plate.hot
            << " mean=" << row.plate.mean << " steps=" << row.work.accepted
            << " retries=" << row.work.retries << '\n';
    }
    for (size_t i = 0; i < s.history.size(); ++i) {
        const Zone& z = s.history[i];
        const Rule& rule = r.rules[i];
        out << "ZONE " << rule.name << " status=" << z.status(rule)
            << " longest=" << z.longest << " total=" << z.total
            << " pass_at=" << z.firstPass << " peak=" << z.peak
            << " at=" << z.peakTime << " cell=";
        location(out, r, z.peakCell);
        out << " excess=" << z.excess << " spread=" << z.worstSpread << '\n';
    }
    auto b = s.heat();
    out << "ENERGY input_J=" << b.supply << " boundary_J=" << b.net() - b.supply
        << " stored_J=" << b.stored << " defect_J=" << b.defect() << '\n';
    out << "RESULT " << press.verdict() << " phases=" << s.completed.size()
        << " iterations=" << s.work().iterations << '\n';
}

void exportRun(const Press& press, const std::string& directory) {
    fs::path final(directory);
    if (directory.empty() || fs::exists(final))
        throw std::invalid_argument("output directory must be new");
    fs::path temp = final;
    temp += ".writing";
    if (!fs::create_directory(temp))
        throw std::runtime_error("output staging directory busy");
    try {
        publish(temp / "temperature.csv", writeField, press);
        publish(temp / "energy.csv", writeEnergy, press);
        publish(temp / "endpoints.csv", writeEndpoints, press);
        publish(temp / "regions.csv", writeRegions, press);
        publish(temp / "zones.csv", writeZones, press);
        publish(temp / "report.txt", report, press);
        saveCheckpoint(press, (temp / "restart.plate").string());
        fs::rename(temp, final);
    } catch (...) {
        fs::remove_all(temp);
        throw;
    }
}

} // namespace plate
