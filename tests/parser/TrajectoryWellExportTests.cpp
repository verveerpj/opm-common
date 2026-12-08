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

#define BOOST_TEST_MODULE TrajectoryWellExportTests
#include <boost/test/unit_test.hpp>

#include <opm/input/eclipse/Schedule/WellTraj/TrajectoryWellExport.hpp>

#include <opm/input/eclipse/Deck/Deck.hpp>
#include <opm/input/eclipse/EclipseState/EclipseState.hpp>
#include <opm/input/eclipse/Parser/Parser.hpp>
#include <opm/input/eclipse/Python/Python.hpp>
#include <opm/input/eclipse/Schedule/MSW/Segment.hpp>
#include <opm/input/eclipse/Schedule/MSW/WellSegments.hpp>
#include <opm/input/eclipse/Schedule/Schedule.hpp>
#include <opm/input/eclipse/Schedule/Well/Connection.hpp>
#include <opm/input/eclipse/Schedule/Well/Well.hpp>
#include <opm/input/eclipse/Schedule/Well/WellConnections.hpp>

#include <cstddef>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

    /// The keywords are written with ten significant digits.
    constexpr auto tolerance = 1.0e-6; // percent

    /// Keywords of one report step.
    struct ReportStep
    {
        /// Keywords that define the trajectory wells, which the exported
        /// keywords replace.
        std::string trajectory{};

        /// Other keywords, which follow the trajectory keywords.
        std::string other{};
    };

    /// Deck with a 5x5x3 grid of 100x100x10 cells whose top is at depth
    /// 2000, in \p units.  Each report step is followed by a TSTEP.
    std::string deck(const std::vector<ReportStep>& steps, const std::string& units)
    {
        auto schedule = std::string{};
        for (const auto& step : steps) {
            schedule += step.trajectory + step.other + "TSTEP\n  10 /\n";
        }

        return "RUNSPEC\n" + units + R"(
START
  18 MAR 2026 /
OIL
WATER
DIMENS
  5 5 3 /
TABDIMS
/
EQLDIMS
/
WELLDIMS
  3 20 1 3 /
WSEGDIMS
  2 20 3 /
GRID
DXV
  5*100 /
DYV
  5*100 /
DZV
  3*10 /
DEPTHZ
  36*2000 /
EQUALS
  PERMX 100 /
  PERMY 100 /
  PERMZ  10 /
  PORO    0.3 /
/
PROPS
DENSITY
  800 1000 1 /
SOLUTION
EQUIL
  2010 200 2010 1.23 1995 0.0 1* 1* -5 /
SCHEDULE
)" + schedule + "END\n";
    }

    Opm::Schedule makeSchedule(const std::string& deck_string)
    {
        const auto parsed = Opm::Parser{}.parseString(deck_string);
        const auto es = Opm::EclipseState { parsed };

        return Opm::Schedule { parsed, es, std::make_shared<Opm::Python>() };
    }

    std::string exportedKeywords(const Opm::Schedule& schedule, const std::size_t report_step)
    {
        auto os = std::ostringstream{};
        Opm::writeTrajectoryWellKeywords(schedule, report_step, os);

        return os.str();
    }

    /// Replace the trajectory keywords of every report step by the keywords
    /// exported from \p schedule.
    std::vector<ReportStep> exportedSteps(const Opm::Schedule&           schedule,
                                          const std::vector<ReportStep>& steps)
    {
        auto exported = steps;
        for (std::size_t report_step = 0; report_step < exported.size(); ++report_step) {
            exported[report_step].trajectory = exportedKeywords(schedule, report_step);
        }

        return exported;
    }

    void checkConnections(const Opm::WellConnections& actual,
                          const Opm::WellConnections& expected,
                          const bool                  segmented)
    {
        BOOST_REQUIRE_EQUAL(actual.size(), expected.size());

        for (std::size_t i = 0; i < actual.size(); ++i) {
            BOOST_TEST_CONTEXT("Connection " << i) {
                const auto& a = actual[i];
                const auto& e = expected[i];

                BOOST_CHECK_EQUAL(a.global_index(), e.global_index());
                BOOST_CHECK_EQUAL(a.complnum(), e.complnum());
                BOOST_CHECK(a.state() == e.state());
                BOOST_CHECK_EQUAL(a.satTableId(), e.satTableId());
                BOOST_CHECK(a.dir() == e.dir());
                BOOST_CHECK_CLOSE(a.CF(), e.CF(), tolerance);
                BOOST_CHECK_CLOSE(a.Kh(), e.Kh(), tolerance);
                BOOST_CHECK_CLOSE(a.rw(), e.rw(), tolerance);
                BOOST_CHECK_CLOSE(a.skinFactor(), e.skinFactor(), tolerance);
                BOOST_CHECK_CLOSE(a.depth(), e.depth(), tolerance);

                if (segmented) {
                    BOOST_CHECK_EQUAL(a.segment(), e.segment());
                    BOOST_CHECK_CLOSE(a.thermalLength(), e.thermalLength(), tolerance);
                    BOOST_REQUIRE(a.perf_range().has_value());
                    BOOST_REQUIRE(e.perf_range().has_value());
                    BOOST_CHECK_CLOSE(a.perf_range()->first, e.perf_range()->first, tolerance);
                    BOOST_CHECK_CLOSE(a.perf_range()->second, e.perf_range()->second, tolerance);
                }
            }
        }
    }

    void checkSegments(const Opm::WellSegments& actual, const Opm::WellSegments& expected)
    {
        BOOST_REQUIRE_EQUAL(actual.size(), expected.size());
        BOOST_CHECK(actual.compPressureDrop() == expected.compPressureDrop());

        for (std::size_t i = 0; i < actual.size(); ++i) {
            const auto& a = actual[i];
            const auto& e = expected[i];

            BOOST_TEST_CONTEXT("Segment " << e.segmentNumber()) {
                BOOST_CHECK_EQUAL(a.segmentNumber(), e.segmentNumber());
                BOOST_CHECK_EQUAL(a.branchNumber(), e.branchNumber());
                BOOST_CHECK_EQUAL(a.outletSegment(), e.outletSegment());
                BOOST_CHECK_CLOSE(a.totalLength(), e.totalLength(), tolerance);
                BOOST_CHECK_CLOSE(a.depth(), e.depth(), tolerance);
                BOOST_CHECK_CLOSE(a.internalDiameter(), e.internalDiameter(), tolerance);
                BOOST_CHECK_CLOSE(a.roughness(), e.roughness(), tolerance);
                BOOST_CHECK_CLOSE(a.crossArea(), e.crossArea(), tolerance);
                BOOST_CHECK_CLOSE(a.volume(), e.volume(), tolerance);
                BOOST_CHECK_CLOSE(a.node_X(), e.node_X(), tolerance);
                BOOST_CHECK_CLOSE(a.node_Y(), e.node_Y(), tolerance);
                BOOST_CHECK_CLOSE(a.wallArea(), e.wallArea(), tolerance);
                BOOST_CHECK_CLOSE(a.wallVolumetricHeatCapacity(),
                                  e.wallVolumetricHeatCapacity(), tolerance);
                BOOST_CHECK_CLOSE(a.wallThermalConductivity(),
                                  e.wallThermalConductivity(), tolerance);
            }
        }
    }

    /// Check that all wells of all report steps have the properties that
    /// the exported keywords define.
    void checkSameWells(const Opm::Schedule& actual, const Opm::Schedule& expected)
    {
        BOOST_REQUIRE_EQUAL(actual.size(), expected.size());

        for (std::size_t report_step = 0; report_step < expected.size(); ++report_step) {
            for (const auto& name : expected.wellNames(report_step)) {
                BOOST_TEST_CONTEXT("Well " << name << " at report step " << report_step) {
                    const auto& a = actual.getWell(name, report_step);
                    const auto& e = expected.getWell(name, report_step);

                    BOOST_CHECK_EQUAL(a.groupName(), e.groupName());
                    BOOST_CHECK_EQUAL(a.getHeadI(), e.getHeadI());
                    BOOST_CHECK_EQUAL(a.getHeadJ(), e.getHeadJ());
                    BOOST_CHECK_CLOSE(a.getRefDepth(), e.getRefDepth(), tolerance);
                    BOOST_CHECK(a.getPreferredPhase() == e.getPreferredPhase());
                    BOOST_CHECK_EQUAL(a.pvt_table_number(), e.pvt_table_number());
                    BOOST_REQUIRE_EQUAL(a.isMultiSegment(), e.isMultiSegment());

                    checkConnections(a.getConnections(), e.getConnections(), e.isMultiSegment());

                    if (e.isMultiSegment()) {
                        checkSegments(a.getSegments(), e.getSegments());
                    }
                }
            }
        }
    }

} // Anonymous namespace

BOOST_AUTO_TEST_CASE(Export_Reproduces_Multilateral_Multi_Segment_Well)
{
    // A vertical main branch through column (3,3) and a lateral in the X
    // direction through the middle layer, sharing cell (3,3,2).  The well
    // head, reference depth, segment depths and connection factors are
    // all derived from the trajectories.  FIELD units, so that lengths are
    // converted.
    const auto steps = std::vector<ReportStep> {
        { R"(WELSPECS
  'W1' 'G' 1* 1* 1* OIL /
/
WELTRAJ
-- WELL BRANCH   X      Y      TVD     MD
  'W1'    1     250    250    2000    2000 /
  'W1'    1     250    250    2030    2030 /
  'W1'    2     250    250    2015    2015 /
  'W1'    2     450    250    2015    2215 /
/
WELSEGS
  'W1'  1*  2000  1*  ABS  'HF-' /
    2    2     1      1     2005   1*  0.15 1.0e-5 /
    3    3     1      2     2015   1*  0.15 1.0e-5 /
    4    4     1      3     2025   1*  0.15 1.0e-5 /
    5    5     2      2     2040   1*  0.10 1.0e-5 /
    6    6     2      5     2115   1*  0.10 1.0e-5 /
    7    7     2      6     2190   1*  0.10 1.0e-5 /
/
COMPTRAJ
-- WELL BRANCH  TOP    BOT   REF NO STATE SAT   CF   DIAM   KH  SKIN
  'W1'    1    2000   2030   2*     1*    1*    1*  0.15   1*   0.5 /
  'W1'    2    2015   2215   2*     1*    1*    1*  0.10   1*   0.5 /
/
)" },
    };

    const auto original = makeSchedule(deck(steps, "FIELD"));
    BOOST_REQUIRE(original.getWell("W1", 0).isMultiSegment());

    const auto exported = makeSchedule(deck(exportedSteps(original, steps), "FIELD"));

    checkSameWells(exported, original);
}

BOOST_AUTO_TEST_CASE(Export_Reproduces_Segment_Pipe_Walls)
{
    // Pipe wall properties of the top segment, which the second segment
    // inherits, and of the third segment.
    const auto steps = std::vector<ReportStep> {
        { R"(WELSPECS
  'W1' 'G' 3 3 1* OIL /
/
WELTRAJ
  'W1' 1 250 250 2000 2000 /
  'W1' 1 250 250 2030 2030 /
/
WELSEGS
  'W1'  1*  2000  1*  ABS  'HF-'  1*  1*  1*  0.02  30.0  1.5 /
    2    2     1      1     2005   1*  0.15 1.0e-5 /
    3    3     1      2     2025   1*  0.15 1.0e-5  1*  1*  1*  1*  0.05  40.0  2.5 /
/
COMPTRAJ
  'W1' 1 2000 2030 2* 1* 1* 1* 0.15 1* 0 /
/
)" },
    };

    const auto original = makeSchedule(deck(steps, "FIELD"));
    BOOST_REQUIRE(original.getWell("W1", 0).getSegments()[2].wallArea() > 0.0);

    const auto exported = makeSchedule(deck(exportedSteps(original, steps), "FIELD"));

    checkSameWells(exported, original);
}

BOOST_AUTO_TEST_CASE(Export_Reproduces_Wells_Of_Several_Report_Steps)
{
    // The lateral of T1 is perforated in the second report step, adding to
    // the connection of the cell (2,2,2) it shares with the main branch.
    // C1 is defined by COMPDAT and is not exported.
    const auto steps = std::vector<ReportStep> {
        { R"(WELSPECS
  'T1' 'G' 1* 1* 1* OIL /
/
WELTRAJ
  'T1' 1 150 150 1990 1990 /
  'T1' 1 150 150 2040 2040 /
  'T1' 2 150 150 2015 2015 /
  'T1' 2 450 150 2015 2315 /
/
COMPTRAJ
  'T1' 1 2000 2030 2* 1* 1* 1* 0.25 1* 0 /
/
)", R"(WELSPECS
  'C1' 'G' 5 5 1* WATER /
/
COMPDAT
  'C1' 5 5 1 3 OPEN 1* 1* 0.25 1* 0 1* Z /
/
)" },
        { R"(COMPTRAJ
  'T1' 2 2015 2315 2* 1* 1* 1* 0.20 1* 1.0 /
/
)" },
    };

    const auto original = makeSchedule(deck(steps, "METRIC"));
    const auto exported_steps = exportedSteps(original, steps);

    for (const auto& step : exported_steps) {
        BOOST_CHECK(step.trajectory.find("'C1'") == std::string::npos);
    }

    checkSameWells(makeSchedule(deck(exported_steps, "METRIC")), original);
}

BOOST_AUTO_TEST_CASE(Export_Precedes_Later_Keywords_Of_The_Report_Step)
{
    // WPIMULT follows COMPTRAJ in the report step, scaling connection
    // (2,2,2) immediately and all connections at the end of the report
    // step.  The exported keywords replace COMPTRAJ only, so they must not
    // include these factors.
    const auto steps = std::vector<ReportStep> {
        { R"(WELSPECS
  'T1' 'G' 2 2 1* OIL /
/
WELTRAJ
  'T1' 1 150 150 1990 1990 /
  'T1' 1 150 150 2040 2040 /
/
COMPTRAJ
  'T1' 1 2000 2030 2* 1* 1* 1* 0.25 1* 0 /
/
)", R"(WPIMULT
  'T1' 2.0 2 2 2 /
  'T1' 3.0 /
/
)" },
    };

    const auto original = makeSchedule(deck(steps, "METRIC"));
    const auto exported = makeSchedule(deck(exportedSteps(original, steps), "METRIC"));

    checkSameWells(exported, original);
}

BOOST_AUTO_TEST_CASE(Export_Writes_Report_Steps_With_Trajectory_Wells)
{
    const auto welspecs = std::string { R"(WELSPECS
  'T1' 'G' 2 2 1* OIL /
/
)" };

    const auto trajectory = welspecs + R"(WELTRAJ
  'T1' 1 150 150 1990 1990 /
  'T1' 1 150 150 2040 2040 /
/
)";

    const auto comptraj = std::string { R"(COMPTRAJ
  'T1' 1 2000 2030 2* 1* 1* 1* 0.25 1* 0 /
/
)" };

    // Wells of the first and third report step, not of the second.
    {
        const auto schedule = makeSchedule(deck({ { trajectory + comptraj }, {}, { comptraj } },
                                                "METRIC"));
        auto os = std::ostringstream{};
        BOOST_CHECK_EQUAL(Opm::exportTrajectoryWells(schedule, os), std::size_t{2});
    }

    // Wells defined by COMPDAT are not exported.
    {
        const auto schedule = makeSchedule(deck({ { welspecs + R"(COMPDAT
  'T1' 2 2 1 3 OPEN 1* 1* 0.25 1* 0 1* Z /
/
)" } }, "METRIC"));
        auto os = std::ostringstream{};
        BOOST_CHECK_EQUAL(Opm::exportTrajectoryWells(schedule, os), std::size_t{0});
    }
}
