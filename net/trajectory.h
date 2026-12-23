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
** trajectory.h is part of FF2Play project
**
** Displayed trajectory of a peer : position predicted between two datagrams
** (suite sheet 0008)
****************************************************************************/

#ifndef TRAJECTORY_H
#define TRAJECTORY_H

#include <array>
#include <chrono>
#include <deque>

#include "tools/datetime.h"

///
/// \brief Position and attitude (feet, degrees), speeds sent by the peer
///
struct TrajectoryPoint
{
    double Altitude = 0;
    double Latitude = 0;
    double Longitude = 0;
    double Heading = 0;
    double Pitch = 0;
    double Bank = 0;
    /// Knots, 0 if the peer does not send it
    double GroundSpeed = 0;
    /// Feet per minute, 0 if the peer does not send it
    double VerticalSpeed = 0;
};

///
/// \brief Clock of a peer, measured with its PING / PONG
/// The shortest ping gives the best measure, but only the recent ones are compared :
/// the clocks of two computers drift, and the network path may become longer
///
class CClockMeasure
{
public:
    using monotonic = std::chrono::steady_clock::time_point;

    void                    reset();
    /// \return offset (local clock - clock of the peer) of the best recent measure
    timespan                add(timespan pLatency, timespan pOffset, monotonic pNow);

private:
    struct Measure
    {
        monotonic           Time;
        timespan            Latency;
        timespan            Offset;
    };
    /// Latencies in ascending order : the best measure first
    std::deque<Measure>     m_measures;
};

///
/// \brief CTrajectory
/// The last datagrams give a model of the flight : turn at constant rate and speed,
/// constant climb. The displayed aircraft follows it, plus a gap which vanishes : at each
/// datagram the model changes, and the gap is set to keep the displayed position and speed.
/// Nothing here depends on the simulator : see tests/tst_core.cpp
///
class CTrajectory
{
public:
    using monotonic = std::chrono::steady_clock::time_point;

    enum class Result
    {
        ACCEPTED,
        /// Older than the last one : to be ignored
        LATE,
        /// The clock of the sender went back : history cleared, clock offset to be measured again
        RESTARTED
    };

    void                    reset();

    void                    setClockOffset(timespan pOffset);
    timespan                clockOffset() const;

    Result                  addPoint(datetime pSent, const TrajectoryPoint& pPoint, monotonic pNow);
    datetime                lastPointTime() const;

    void                    start(const TrajectoryPoint& pPoint, monotonic pNow);
    void                    retarget(datetime pLocal, monotonic pNow);
    const TrajectoryPoint&  advance(monotonic pNow);
    void                    setAltitude(double pAltitude);

private:
    struct Sample
    {
        datetime            Sent;
        TrajectoryPoint     Point;
    };
    ///
    /// \brief Value and its variation per second
    ///
    struct Motion
    {
        double              Value = 0;
        double              Speed = 0;
    };
    /// North and east (metres from the last datagram), altitude (feet), heading, pitch, bank (degrees)
    enum Axis { NORTH, EAST, ALTITUDE, HEADING, PITCH, BANK, AXES };
    using Motions = std::array<Motion, AXES>;

    void                    updateModel();
    Motions                 model(monotonic pNow) const;
    Motions                 displayed(monotonic pNow) const;
    TrajectoryPoint         toPoint(const Motions& pMotions) const;

    /// Datagrams of the last second, three at least
    std::deque<Sample>      m_samples;
    /// Milliseconds between the last two datagrams, at the clock of the sender
    double                  m_interval = 0;
    monotonic               m_lastArrival;

    /// Local clock - clock of the sender : value in use, and last measure
    double                  m_offset = 0;
    double                  m_measuredOffset = 0;
    bool                    m_offsetKnown = false;

    /// Model, from the last datagram
    bool                    m_hasModel = false;
    TrajectoryPoint         m_origin;
    /// Variation per second, at the time of the last datagram
    std::array<double, AXES> m_modelSpeed{};
    /// Degrees per second
    double                  m_turnRate = 0;
    /// Milliseconds elapsed since the last datagram was sent, at m_modelTime
    double                  m_age = 0;
    monotonic               m_modelTime;

    ///
    /// \brief Displayed value - value of the model, at a given time
    ///
    struct Gap
    {
        Motion              Start;
        monotonic           Time;
    };
    std::array<Gap, AXES>   m_gaps;
    /// Time constant of the gaps of heading, pitch and bank (seconds)
    double                  m_attitudeGap = 0.1;

    TrajectoryPoint         m_position;
    monotonic               m_lastRender;
};

#endif // TRAJECTORY_H
