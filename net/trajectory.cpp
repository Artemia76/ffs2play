/****************************************************************************
**
** Copyright (C) 2017 FSFranceSimulateur team.
** Contact: https://github.com/ffs2/ffs2play
**
** FFS2Play is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 3 of the License, or
** (at your option) any later version.
**
** FFS2Play is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** The license is as published by the Free Software
** Foundation and appearing in the file LICENSE.GPL3
** included in the packaging of this software. Please review the following
** information to ensure the GNU General Public License requirements will
** be met: https://www.gnu.org/licenses/gpl-3.0.html.
****************************************************************************/

/****************************************************************************
** trajectory.cpp is part of FF2Play project
**
** Displayed trajectory of a peer : position predicted between two datagrams
** (suite sheets 0008 and 0013)
****************************************************************************/

#include "net/trajectory.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace
{
    /// Datagrams used to compute the turn rate
    const size_t    SAMPLES = 3;
    /// Datagrams kept to check the speeds sent by the peer
    const double    HISTORY_MS = 1000;
    /// Speeds computed from the positions of this duration, when those of the peer are not used
    const double    SPEED_MS = 500;
    /// Time constant of the clock offset corrections
    const double    OFFSET_SMOOTHING_MS = 2000;
    /// Beyond, an older datagram means that the clock of the sender was changed
    const double    CLOCK_CHANGE_MS = 2000;
    /// Pings compared to measure the clock of the peer
    const seconds   CLOCK_WINDOW(60);
    /// Without datagram : end of the turn, then the aircraft slows down and stops
    const double    TURN_MS = 1500;
    const double    STALE_MS = 5000;
    const double    SLOWING_MS = 1000;
    /// The variations of pitch and bank do not last
    const double    ATTITUDE_S = 0.4;
    /// Time constants of the gap between the displayed aircraft and the model
    const double    POSITION_GAP_S = 0.2;
    /// Attitude : in proportion to the interval between datagrams, within these limits.
    /// Accurate with a fast peer, no abrupt roll with a slow one
    const double    ATTITUDE_GAP_RATIO = 0.55;
    const double    MIN_ATTITUDE_GAP_S = 0.035;
    const double    MAX_ATTITUDE_GAP_S = 0.1;
    /// Aircraft moved elsewhere : displayed there at once
    const double    JUMP_METRES = 1000;
    /// Degrees per second
    const double    MAX_TURN_RATE = 90;

    const double    METRES_PER_DEGREE = 111120;
    const double    RADIANS = std::numbers::pi / 180;
    const double    KNOT = 1852.0 / 3600;

    ///
    /// \brief milliseconds between two times of the same clock
    ///
    template <typename T> double elapsed(T pFrom, T pTo)
    {
        return duration<double, std::milli>(pTo - pFrom).count();
    }

    ///
    /// \brief shortest variation between two angles (degrees)
    ///
    double angle(double pFrom, double pTo)
    {
        return std::remainder(pTo - pFrom, 360.0);
    }

    struct Metres { double North, East; };

    ///
    /// \brief metres between two close points
    ///
    Metres metres(const TrajectoryPoint& pFrom, const TrajectoryPoint& pTo)
    {
        return { (pTo.Latitude - pFrom.Latitude) * METRES_PER_DEGREE,
                 angle(pFrom.Longitude, pTo.Longitude) * METRES_PER_DEGREE * std::max(0.01, std::cos(pFrom.Latitude * RADIANS)) };
    }
}

///
/// \brief CClockMeasure::reset
/// Peer disconnected, or its clock was changed
///
void CClockMeasure::reset()
{
    m_measures.clear();
}

///
/// \brief CClockMeasure::add
/// \param pLatency half of the ping
/// \param pOffset local clock - clock of the peer, measured by this ping
/// \param pNow
/// \return offset of the shortest ping of the last minute
///
timespan CClockMeasure::add(timespan pLatency, timespan pOffset, monotonic pNow)
{
    while (!m_measures.empty() && (pNow - m_measures.front().Time > CLOCK_WINDOW)) m_measures.pop_front();
    // an older and longer ping will never be the best one again
    while (!m_measures.empty() && (m_measures.back().Latency >= pLatency)) m_measures.pop_back();
    m_measures.push_back({ pNow, pLatency, pOffset });
    return m_measures.front().Offset;
}

///
/// \brief CTrajectory::reset
/// Forget the datagrams and the clock of the sender
///
void CTrajectory::reset()
{
    *this = CTrajectory();
}

///
/// \brief CTrajectory::setClockOffset
/// \param pOffset local clock - clock of the sender
/// The first measure is used at once, the next ones progressively : a jump of the
/// clock would be displayed as a jump of the aircraft
///
void CTrajectory::setClockOffset(timespan pOffset)
{
    m_measuredOffset = static_cast<double>(pOffset.count());
    if (!m_offsetKnown) m_offset = m_measuredOffset;
    m_offsetKnown = true;
}

///
/// \brief CTrajectory::clockOffset
/// \return the offset in use
///
timespan CTrajectory::clockOffset() const
{
    return timespan(std::llround(m_offset));
}

///
/// \brief CTrajectory::addPoint
/// \param pSent time of the datagram, at the clock of the sender
/// \param pPoint
/// \param pNow
/// \return
///
CTrajectory::Result CTrajectory::addPoint(datetime pSent, const TrajectoryPoint& pPoint, monotonic pNow)
{
    Result Res = Result::ACCEPTED;
    if (!m_samples.empty())
    {
        const double Interval = elapsed(m_samples.back().Sent, pSent);
        if (Interval > 0)
        {
            m_interval = Interval;
            // never more than a quarter of the interval : the corrected times stay in order
            const double Step = (m_measuredOffset - m_offset) * std::min(1.0, Interval / OFFSET_SMOOTHING_MS);
            m_offset += std::clamp(Step, -Interval / 4, Interval / 4);
        }
        else if (Interval > -CLOCK_CHANGE_MS) return Result::LATE;
        else
        {
            // same local time as if the clock had not been changed, until the next measure
            m_offset += elapsed(m_lastArrival, pNow) - Interval;
            m_measuredOffset = m_offset;
            m_interval = 0;
            m_samples.clear();
            Res = Result::RESTARTED;
        }
    }
    m_samples.push_back({ pSent, pPoint });
    while ((m_samples.size() > SAMPLES) && (elapsed(m_samples.front().Sent, pSent) > HISTORY_MS)) m_samples.pop_front();
    m_lastArrival = pNow;
    return Res;
}

///
/// \brief CTrajectory::lastPointTime
/// \return time of the last datagram, at the local clock
///
datetime CTrajectory::lastPointTime() const
{
    return m_samples.empty() ? datetime() : m_samples.back().Sent + clockOffset();
}

///
/// \brief CTrajectory::start
/// \param pPoint first displayed position
/// \param pNow
///
void CTrajectory::start(const TrajectoryPoint& pPoint, monotonic pNow)
{
    m_position = pPoint;
    m_hasModel = false;
    m_lastRender = pNow;
}

///
/// \brief CTrajectory::updateModel
/// Speeds and turn rate from the last datagrams
///
void CTrajectory::updateModel()
{
    const TrajectoryPoint& Last = m_samples.back().Point;
    const auto Seconds = [this](size_t pFrom, size_t pTo) { return elapsed(m_samples[pFrom].Sent, m_samples[pTo].Sent) / 1000; };
    const size_t End = m_samples.size() - 1;
    const double Interval = Seconds(End - 1, End);

    // datagrams much older than the last two ones say nothing about the current turn
    size_t First = End - std::min(End, SAMPLES - 1);
    while ((End - First > 1) && (Seconds(First, End) > static_cast<double>(SAMPLES) * Interval)) ++First;
    double Turn = 0;
    for (size_t i = First; i < End; i++) Turn += angle(m_samples[i].Point.Heading, m_samples[i + 1].Point.Heading);
    m_turnRate = std::clamp(Turn / Seconds(First, End), -MAX_TURN_RATE, MAX_TURN_RATE);

    // speed : the one sent is accurate, the one of the positions suffers from the errors of time.
    // They differ when the peer sends nothing, or if its simulation is accelerated, paused, or moves the aircraft
    size_t Recent = 0;
    while ((End - Recent > 1) && (Seconds(Recent, End) * 1000 > SPEED_MS)) ++Recent;
    double Length = 0, RecentLength = 0;
    for (size_t i = 0; i < End; i++)
    {
        const Metres Step = metres(m_samples[i].Point, m_samples[i + 1].Point);
        Length += std::hypot(Step.North, Step.East);
        if (i >= Recent) RecentLength += std::hypot(Step.North, Step.East);
    }
    const Metres Step = metres(m_samples[End - 1].Point, Last);
    const double StepLength = std::hypot(Step.North, Step.East);
    const double MeanSpeed = Length / Seconds(0, End);
    double Speed = Last.GroundSpeed * KNOT;
    if (std::fabs(Speed - MeanSpeed) > std::max(3.0, 0.15 * MeanSpeed)) Speed = RecentLength / Seconds(Recent, End);
    if (StepLength < 0.001) Speed = 0;
    // direction of the last step, which is the one of the middle of the step
    const double Track = std::atan2(Step.East, Step.North) + m_turnRate * RADIANS * Interval / 2;
    m_modelSpeed[NORTH] = Speed * std::cos(Track);
    m_modelSpeed[EAST] = Speed * std::sin(Track);

    // same choice for the climb rate
    const double MeanClimb = (Last.Altitude - m_samples.front().Point.Altitude) / Seconds(0, End);
    const double Climb = Last.VerticalSpeed / 60;
    m_modelSpeed[ALTITUDE] = ((Last.VerticalSpeed != 0) && (std::fabs(Climb - MeanClimb) < std::max(20.0, 0.15 * std::fabs(MeanClimb)))) ?
                                 Climb : (Last.Altitude - m_samples[Recent].Point.Altitude) / Seconds(Recent, End);

    m_modelSpeed[HEADING] = m_turnRate;
    m_modelSpeed[PITCH] = angle(m_samples[End - 1].Point.Pitch, Last.Pitch) / Interval;
    m_modelSpeed[BANK] = angle(m_samples[End - 1].Point.Bank, Last.Bank) / Interval;
    m_origin = Last;

    // shortest recent interval : a lost datagram does not change it
    double Shortest = Interval;
    for (size_t i = First; i < End; i++) Shortest = std::min(Shortest, Seconds(i, i + 1));
    m_attitudeGap = std::clamp(ATTITUDE_GAP_RATIO * Shortest, MIN_ATTITUDE_GAP_S, MAX_ATTITUDE_GAP_S);
}

///
/// \brief CTrajectory::model
/// \param pNow
/// \return the flight predicted from the last datagram
///
CTrajectory::Motions CTrajectory::model(monotonic pNow) const
{
    // the time slows down before the datagrams are considered as lost for good
    const double Slowing = std::max(STALE_MS, 2 * m_interval) - SLOWING_MS;
    double Time = m_age + elapsed(m_modelTime, pNow);
    double Pace = 1;
    if (Time > Slowing)
    {
        const double Part = std::min(1.0, (Time - Slowing) / SLOWING_MS);
        Time = Slowing + (Part - Part * Part / 2) * SLOWING_MS;
        Pace = 1 - Part;
    }
    Time /= 1000;

    // turn, then straight line
    const double Turning = std::min(Time, TURN_MS / 1000);
    const double Rate = m_turnRate * RADIANS;
    const double Angle = Rate * Turning;
    const bool Curved = std::fabs(Rate) > 1e-5;
    const double Along = Curved ? std::sin(Angle) / Rate : Turning;
    const double Across = Curved ? (1 - std::cos(Angle)) / Rate : 0;
    const double North = m_modelSpeed[NORTH], East = m_modelSpeed[EAST];
    const double EndNorth = North * std::cos(Angle) - East * std::sin(Angle);
    const double EndEast = East * std::cos(Angle) + North * std::sin(Angle);

    Motions Result;
    Result[NORTH] = { North * Along - East * Across + EndNorth * (Time - Turning), EndNorth * Pace };
    Result[EAST] = { East * Along + North * Across + EndEast * (Time - Turning), EndEast * Pace };
    Result[ALTITUDE] = { m_origin.Altitude + m_modelSpeed[ALTITUDE] * Time, m_modelSpeed[ALTITUDE] * Pace };
    Result[HEADING] = { m_origin.Heading + m_turnRate * Turning, (Time > Turning) ? 0 : m_turnRate };
    // before the datagram (error of clock), the damping would amplify the variation
    const double Damping = std::exp(-std::max(0.0, Time) / ATTITUDE_S);
    const double Variation = (Time > 0) ? ATTITUDE_S * (1 - Damping) : Time;
    Result[PITCH] = { m_origin.Pitch + m_modelSpeed[PITCH] * Variation, m_modelSpeed[PITCH] * Damping };
    Result[BANK] = { m_origin.Bank + m_modelSpeed[BANK] * Variation, m_modelSpeed[BANK] * Damping };
    return Result;
}

///
/// \brief CTrajectory::displayed
/// \param pNow
/// \return model and gap. The gap is a critically damped spring : it vanishes without
/// jump of position or speed
///
CTrajectory::Motions CTrajectory::displayed(monotonic pNow) const
{
    Motions Result = model(pNow);
    for (size_t i = 0; i < AXES; i++)
    {
        const double Rate = 1 / ((i >= HEADING) ? m_attitudeGap : POSITION_GAP_S);
        const double Time = elapsed(m_gaps[i].Time, pNow) / 1000;
        const double Slope = m_gaps[i].Start.Speed + Rate * m_gaps[i].Start.Value;
        const double Damping = std::exp(-Rate * Time);
        const double Value = (m_gaps[i].Start.Value + Slope * Time) * Damping;
        Result[i].Value += Value;
        Result[i].Speed += Slope * Damping - Rate * Value;
    }
    return Result;
}

///
/// \brief CTrajectory::toPoint
/// \param pMotions
/// \return the same position, in degrees and feet
///
TrajectoryPoint CTrajectory::toPoint(const Motions& pMotions) const
{
    TrajectoryPoint Point = m_origin;
    Point.Latitude += pMotions[NORTH].Value / METRES_PER_DEGREE;
    Point.Longitude = std::remainder(m_origin.Longitude + pMotions[EAST].Value / METRES_PER_DEGREE /
                                         std::max(0.01, std::cos(m_origin.Latitude * RADIANS)), 360.0);
    Point.Altitude = pMotions[ALTITUDE].Value;
    // 0 - 360, the other angles are in -180 - 180
    Point.Heading = std::remainder(pMotions[HEADING].Value, 360.0);
    if (Point.Heading < 0) Point.Heading += 360;
    Point.Pitch = std::remainder(pMotions[PITCH].Value, 360.0);
    Point.Bank = std::remainder(pMotions[BANK].Value, 360.0);
    return Point;
}

///
/// \brief CTrajectory::retarget
/// New model from the last datagrams, without jump of the displayed aircraft
/// \param pLocal local time
/// \param pNow same instant, monotonic clock
///
void CTrajectory::retarget(datetime pLocal, monotonic pNow)
{
    if ((m_samples.size() < 2) || (m_interval <= 0)) return;
    const bool First = !m_hasModel;
    Motions Shown;
    if (!First)
    {
        Shown = displayed(pNow);
        m_position = toPoint(Shown);
    }
    updateModel();
    m_age = m_offsetKnown ? elapsed(m_samples.back().Sent, pLocal) - m_offset : elapsed(m_lastArrival, pNow);
    m_modelTime = pNow;
    m_hasModel = true;

    const Motions Model = model(pNow);
    const Metres Position = metres(m_origin, m_position);
    const std::array<double, AXES> Gaps =
    {
        Position.North - Model[NORTH].Value,
        Position.East - Model[EAST].Value,
        m_position.Altitude - Model[ALTITUDE].Value,
        angle(Model[HEADING].Value, m_position.Heading),
        angle(Model[PITCH].Value, m_position.Pitch),
        angle(Model[BANK].Value, m_position.Bank)
    };
    const bool Jump = std::hypot(Gaps[NORTH], Gaps[EAST]) > JUMP_METRES;
    for (size_t i = 0; i < AXES; i++)
    {
        // first model : the aircraft was not moving yet, it takes its speed at once
        m_gaps[i].Start = Jump ? Motion() : Motion{ Gaps[i], First ? 0 : Shown[i].Speed - Model[i].Speed };
        m_gaps[i].Time = pNow;
    }
}

///
/// \brief CTrajectory::advance
/// \param pNow
/// \return position to display
///
const TrajectoryPoint& CTrajectory::advance(monotonic pNow)
{
    m_lastRender = pNow;
    if (m_hasModel) m_position = toPoint(displayed(pNow));
    return m_position;
}

///
/// \brief CTrajectory::setAltitude
/// \param pAltitude altitude corrected by the caller (aircraft on the ground)
/// The altitude of the model is reached progressively afterwards
///
void CTrajectory::setAltitude(double pAltitude)
{
    m_position.Altitude = pAltitude;
    if (!m_hasModel) return;
    const Motion Model = model(m_lastRender)[ALTITUDE];
    m_gaps[ALTITUDE].Start = { pAltitude - Model.Value, -Model.Speed };
    m_gaps[ALTITUDE].Time = m_lastRender;
}
