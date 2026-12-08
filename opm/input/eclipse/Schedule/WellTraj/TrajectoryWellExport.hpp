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

#ifndef OPM_TRAJECTORY_WELL_EXPORT_HPP
#define OPM_TRAJECTORY_WELL_EXPORT_HPP

#include <cstddef>
#include <iosfwd>

namespace Opm {

class Schedule;

/// Write keywords that define the trajectory wells of a report step
/// without the WELTRAJ and COMPTRAJ keywords.
///
/// Writes WELSPECS and COMPDAT keywords, and for multi-segment wells
/// WELSEGS and COMPSEGS keywords, for the wells that the COMPTRAJ and
/// WELSEGS keywords of the report step define or change, as these keywords
/// leave them.  Replacing the WELSPECS, WELTRAJ, WELSEGS and COMPTRAJ
/// keywords of those wells in the report step by the written keywords,
/// placed after the last of them, defines the same wells.  Values are given
/// in the run's unit system.
///
/// \param[in] schedule Run's schedule.
///
/// \param[in] report_step Report step whose trajectory wells to write.
///
/// \param[in,out] os Output stream.
void writeTrajectoryWellKeywords(const Schedule& schedule,
                                 std::size_t     report_step,
                                 std::ostream&   os);

/// Export the trajectory wells of all report steps.
///
/// Writes the keywords of writeTrajectoryWellKeywords() for each report
/// step that defines or changes trajectory wells, each preceded by a
/// comment naming the report step and its wells.
///
/// \param[in] schedule Run's schedule.
///
/// \param[in,out] os Output stream.
///
/// \return Number of report steps whose wells were written.
std::size_t exportTrajectoryWells(const Schedule& schedule, std::ostream& os);

} // namespace Opm

#endif // OPM_TRAJECTORY_WELL_EXPORT_HPP
