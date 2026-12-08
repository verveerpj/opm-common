/*
  Copyright 2026 Equinor ASA.

  This file is part of the Open Porous Media project (OPM).

  OPM is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  OPM is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with OPM.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <opm/input/eclipse/Schedule/WellTraj/TrajectoryWellExport.hpp>

#include <opm/common/utility/TimeService.hpp>

#include <opm/input/eclipse/EclipseState/Phase.hpp>

#include <opm/input/eclipse/Schedule/MSW/Segment.hpp>
#include <opm/input/eclipse/Schedule/MSW/WellSegments.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/ScheduleState.hpp>
#include <opm/input/eclipse/Schedule/Well/Connection.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>
#include <opm/input/eclipse/Schedule/Well/WellEnums.hpp>

#include <opm/input/eclipse/Units/Dimension.hpp>
#include <opm/input/eclipse/Units/UnitSystem.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/chrono.h>
#include <fmt/format.h>
#include <fmt/ranges.h>

namespace {

    using Measure = Opm::UnitSystem::measure;

    /// Items of one record of a keyword.
    using Record = std::vector<std::string>;

    /// Item value with ten significant digits.  This keeps the keywords
    /// readable, while their rounding stays far below the accuracy of any
    /// input.
    std::string number(const double value)
    {
        return fmt::format("{:.10g}", value);
    }

    std::string quote(std::string_view value)
    {
        return fmt::format("'{}'", value);
    }

    /// Write records with aligned items, preceded by a comment naming the
    /// items.
    void writeRecords(std::ostream&              os,
                      const Record&              names,
                      const std::vector<Record>& records)
    {
        auto widths = std::vector<std::size_t>(names.size(), 0);
        const auto measure = [&widths](const Record& record)
        {
            for (std::size_t i = 0; i < record.size(); ++i) {
                widths[i] = std::max(widths[i], record[i].size());
            }
        };

        measure(names);
        std::ranges::for_each(records, measure);

        const auto write = [&os, &widths](std::string_view prefix,
                                          const Record&    record,
                                          std::string_view suffix)
        {
            os << prefix;
            for (std::size_t i = 0; i < record.size(); ++i) {
                os << record[i];
                if (i + 1 < record.size()) {
                    os << std::string(widths[i] - record[i].size() + 2, ' ');
                }
            }
            os << suffix << '\n';
        };

        write("-- ", names, "");
        for (const auto& record : records) {
            write("   ", record, " /");
        }
    }

    /// Trajectory wells captured in a report step, in order of definition.
    std::vector<const Opm::Well*> trajectoryWells(const Opm::ScheduleState& state)
    {
        auto wells = std::vector<const Opm::Well*>{};
        for (const auto& entry : state.trajectory_wells) {
            wells.push_back(entry.second.get());
        }

        std::ranges::sort(wells, {}, &Opm::Well::seqIndex);

        return wells;
    }

    class KeywordWriter
    {
    public:
        KeywordWriter(const Opm::UnitSystem& units, std::ostream& os)
            : units_ { units }
            , os_    { os }
        {}

        void welspecs(const std::vector<const Opm::Well*>& wells) const;
        void compdat(const std::vector<const Opm::Well*>& wells) const;
        void welsegs(const Opm::Well& well) const;
        void compsegs(const Opm::Well& well) const;

    private:
        const Opm::UnitSystem& units_;
        std::ostream& os_;

        std::string length(const double value) const
        {
            return number(this->units_.from_si(Measure::length, value));
        }

        std::string area(const double value) const
        {
            return number(this->units_.from_si(Measure::length,
                                               this->units_.from_si(Measure::length, value)));
        }

        std::string volume(const double value) const
        {
            return number(this->units_.from_si(Measure::geometric_volume, value));
        }

        std::string converted(const std::string& dimension, const double value) const
        {
            return number(this->units_.parse(dimension).convertSiToRaw(value));
        }

        /// Pipe wall items of a segment, if the well has pipe walls.
        Record pipeWall(const Opm::Segment& segment, bool thermal) const;
    };

    void KeywordWriter::welspecs(const std::vector<const Opm::Well*>& wells) const
    {
        const auto head = [](const int index)
        {
            return (index >= 0) ? std::to_string(index + 1) : std::string { "1*" };
        };

        auto records = std::vector<Record>{};
        for (const auto* well : wells) {
            auto phase = std::ostringstream{};
            phase << well->getPreferredPhase();

            records.push_back({
                quote(well->name()),
                quote(well->groupName()),
                head(well->getHeadI()),
                head(well->getHeadJ()),
                well->hasRefDepth() ? this->length(well->getRefDepth()) : "1*",
                quote(phase.str()),
                this->length(well->getDrainageRadius()),
                quote(Opm::WellGasInflowEquation2String(well->gas_inflow_equation())),
                quote(well->getAutomaticShutIn() ? "SHUT" : "STOP"),
                quote(well->getAllowCrossFlow() ? "YES" : "NO"),
                std::to_string(well->pvt_table_number()),
                "1*",
                std::to_string(well->fip_region_number()),
            });
        }

        this->os_ << "WELSPECS\n";
        writeRecords(this->os_,
                     { "WELL", "GROUP", "I", "J", "REF_DEPTH", "PHASE", "DRAINAGE",
                       "INFLOW", "SHUT_IN", "CROSSFLOW", "PVT", "DENSITY", "FIP" },
                     records);
        this->os_ << "/\n";
    }

    void KeywordWriter::compdat(const std::vector<const Opm::Well*>& wells) const
    {
        auto records = std::vector<Record>{};
        for (const auto* well : wells) {
            // COMPDAT numbers new connections in record order, so records in
            // order of completion number reproduce the completion numbers.
            auto connections = std::vector<const Opm::Connection*>{};
            for (const auto& connection : well->getConnections()) {
                connections.push_back(&connection);
            }

            std::ranges::stable_sort(connections, {}, &Opm::Connection::complnum);

            for (const auto* connection : connections) {
                const auto d_factor = connection->dFactor();

                records.push_back({
                    quote(well->name()),
                    std::to_string(connection->getI() + 1),
                    std::to_string(connection->getJ() + 1),
                    std::to_string(connection->getK() + 1),
                    std::to_string(connection->getK() + 1),
                    quote(Opm::Connection::State2String(connection->state())),
                    connection->getDefaultSatTabId()
                        ? "1*" : std::to_string(connection->satTableId()),
                    number(this->units_.from_si(Measure::transmissibility, connection->CF())),
                    this->length(2 * connection->rw()),
                    number(this->units_.from_si(Measure::effective_Kh, connection->Kh())),
                    number(connection->skinFactor()),
                    (d_factor == 0.0)
                        ? "1*" : number(this->units_.from_si(Measure::dfactor, d_factor)),
                    quote(Opm::Connection::Direction2String(connection->dir())),
                });
            }
        }

        this->os_ << "COMPDAT\n";
        writeRecords(this->os_,
                     { "WELL", "I", "J", "K1", "K2", "STATE", "SAT", "CF",
                       "DIAM", "KH", "SKIN", "D", "DIR" },
                     records);
        this->os_ << "/\n";
    }

    Record KeywordWriter::pipeWall(const Opm::Segment& segment, const bool thermal) const
    {
        if (! thermal) {
            return {};
        }

        return {
            this->area(segment.wallArea()),
            this->converted("Energy/Length*Length*Length*AbsoluteTemperature",
                            segment.wallVolumetricHeatCapacity()),
            this->converted("ThermalConductivity", segment.wallThermalConductivity()),
        };
    }

    void KeywordWriter::welsegs(const Opm::Well& well) const
    {
        const auto& segments = well.getSegments();
        const auto& top = segments.getFromSegmentNumber(1);

        // Pipe wall properties are only given for thermal simulations.
        const auto thermal = std::ranges::any_of(segments, [](const Opm::Segment& segment)
        {
            return (segment.wallArea() != 0.0)
                || (segment.wallVolumetricHeatCapacity() != 0.0)
                || (segment.wallThermalConductivity() != 0.0);
        });

        const auto wall_names = thermal
            ? Record { "WALL_AREA", "WALL_HEAT_CAPACITY", "WALL_CONDUCTIVITY" }
            : Record {};

        auto top_names = Record {
            "WELL", "DEPTH", "LENGTH", "VOLUME", "INFO", "PRESSURE", "MODEL", "X", "Y"
        };
        top_names.insert(top_names.end(), wall_names.begin(), wall_names.end());

        auto top_record = Record {
            quote(well.name()),
            this->length(top.depth()),
            this->length(top.totalLength()),
            this->volume(top.volume()),
            quote("ABS"),
            quote(Opm::WellSegments::CompPressureDropToString(segments.compPressureDrop())),
            "1*",
            this->length(top.node_X()),
            this->length(top.node_Y()),
        };
        const auto top_wall = this->pipeWall(top, thermal);
        top_record.insert(top_record.end(), top_wall.begin(), top_wall.end());

        auto names = Record {
            "SEG1", "SEG2", "BRANCH", "OUTLET", "LENGTH", "DEPTH",
            "DIAM", "ROUGH", "AREA", "VOLUME", "X", "Y"
        };
        names.insert(names.end(), wall_names.begin(), wall_names.end());

        auto records = std::vector<Record>{};
        for (const auto& segment : segments) {
            if (segment.segmentNumber() == 1) {
                continue;
            }

            auto record = Record {
                std::to_string(segment.segmentNumber()),
                std::to_string(segment.segmentNumber()),
                std::to_string(segment.branchNumber()),
                std::to_string(segment.outletSegment()),
                this->length(segment.totalLength()),
                this->length(segment.depth()),
                this->length(segment.internalDiameter()),
                this->length(segment.roughness()),
                this->area(segment.crossArea()),
                this->volume(segment.volume()),
                this->length(segment.node_X()),
                this->length(segment.node_Y()),
            };
            const auto wall = this->pipeWall(segment, thermal);
            record.insert(record.end(), wall.begin(), wall.end());

            records.push_back(std::move(record));
        }

        this->os_ << "WELSEGS\n";
        writeRecords(this->os_, top_names, { top_record });
        writeRecords(this->os_, names, records);
        this->os_ << "/\n";
    }

    void KeywordWriter::compsegs(const Opm::Well& well) const
    {
        const auto& segments = well.getSegments();

        // Records in connection order, which COMPSEGS defines for
        // multi-segment wells.
        auto records = std::vector<Record>{};
        for (const auto& connection : well.getConnections()) {
            const auto& range = connection.perf_range();
            if (! connection.attachedToSegment() || ! range.has_value()) {
                continue;
            }

            const auto branch =
                segments.getFromSegmentNumber(connection.segment()).branchNumber();

            records.push_back({
                std::to_string(connection.getI() + 1),
                std::to_string(connection.getJ() + 1),
                std::to_string(connection.getK() + 1),
                std::to_string(branch),
                this->length(range->first),
                this->length(range->second),
                "1*",
                "1*",
                this->length(connection.depth()),
                this->length(connection.thermalLength()),
                std::to_string(connection.segment()),
            });
        }

        this->os_ << "COMPSEGS\n"
                  << "   " << quote(well.name()) << " /\n";
        writeRecords(this->os_,
                     { "I", "J", "K", "BRANCH", "START", "END", "DIR",
                       "END_IJK", "DEPTH", "THERMAL", "SEGMENT" },
                     records);
        this->os_ << "/\n";
    }

} // Anonymous namespace

void Opm::writeTrajectoryWellKeywords(const Schedule&   schedule,
                                      const std::size_t report_step,
                                      std::ostream&     os)
{
    const auto wells = trajectoryWells(schedule[report_step]);
    if (wells.empty()) {
        return;
    }

    const auto writer = KeywordWriter { schedule.getUnits(), os };

    writer.welspecs(wells);
    writer.compdat(wells);

    for (const auto* well : wells) {
        if (well->isMultiSegment()) {
            writer.welsegs(*well);
        }
    }

    for (const auto* well : wells) {
        if (well->isMultiSegment()) {
            writer.compsegs(*well);
        }
    }
}

std::size_t Opm::exportTrajectoryWells(const Schedule& schedule, std::ostream& os)
{
    auto units = schedule.getUnits().getName();
    std::ranges::transform(units, units.begin(),
                           [](const unsigned char c) { return std::toupper(c); });

    os << "-- WELSPECS, COMPDAT, WELSEGS and COMPSEGS keywords that define the wells\n"
       << "-- given by WELTRAJ and COMPTRAJ.  For each report step below, replace the\n"
       << "-- WELSPECS, WELTRAJ, WELSEGS and COMPTRAJ keywords of the listed wells in\n"
       << "-- that report step by its keywords, placed after the last of them.\n"
       << "-- Values are in " << units << " units.\n";

    auto report_steps = std::size_t{0};
    for (std::size_t report_step = 0; report_step < schedule.size(); ++report_step) {
        const auto wells = trajectoryWells(schedule[report_step]);
        if (wells.empty()) {
            continue;
        }

        auto names = std::vector<std::string>{};
        std::ranges::transform(wells, std::back_inserter(names),
                               [](const Well* well) { return well->name(); });

        os << fmt::format("\n-- Report step {} ({:%Y-%m-%d}): {}\n", report_step,
                          fmt::gmtime(TimeService::to_time_t(schedule.simTime(report_step))),
                          fmt::join(names, ", "));

        writeTrajectoryWellKeywords(schedule, report_step, os);
        ++report_steps;
    }

    if (report_steps == 0) {
        os << "\n-- The run has no wells defined by WELTRAJ and COMPTRAJ.\n";
    }

    return report_steps;
}
