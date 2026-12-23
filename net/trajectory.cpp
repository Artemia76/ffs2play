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
** (suite sheet 0008)
****************************************************************************/

#include "net/trajectory.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
    /// Datagrams used to compute the speed
    const size_t    SAMPLES = 3;
    /// The displayed aircraft reaches the prediction after this number of datagrams
    const double    PREDICTION = 3;
    /// Time constant of the clock offset corrections
    const double    OFFSET_SMOOTHING_MS = 2000;
    /// Beyond, an older datagram means that the clock of the sender was changed
    const double    CLOCK_CHANGE_MS = 2000;
    /// Pings compared to measure the clock of the peer
    const seconds   CLOCK_WINDOW(60);
    /// Without datagram, the aircraft stops
    const double    STALE_MS = 5000;

    struct Field
    {
        double TrajectoryPoint::*   Value;
        /// Cyclic value (degrees)
        bool                        Angle;
    };
    const std::array<Field, 6> FIELDS =
    {{
        { &TrajectoryPoint::Altitude, false },
        { &TrajectoryPoint::Latitude, false },
        { &TrajectoryPoint::Longitude, true },
        { &TrajectoryPoint::Heading, true },
        { &TrajectoryPoint::Pitch, true },
        { &TrajectoryPoint::Bank, true }
    }};

    ///
    /// \brief milliseconds between two times of the same clock
    ///
    template <typename T> double elapsed(T pFrom, T pTo)
    {
        return duration<double, std::milli>(pTo - pFrom).count();
    }

    ///
    /// \brief shortest variation between two values of a field
    ///
    double delta(const Field& pField, double pFrom, double pTo)
    {
        return pField.Angle ? std::remainder(pTo - pFrom, 360.0) : pTo - pFrom;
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
    if (m_samples.size() > SAMPLES) m_samples.pop_front();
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
    m_speed = TrajectoryPoint();
    m_lastRender = pNow;
}

///
/// \brief CTrajectory::retarget
/// Aim at the position predicted from the last datagrams
/// \param pLocal local time
/// \param pNow same instant, monotonic clock
///
void CTrajectory::retarget(datetime pLocal, monotonic pNow)
{
    if ((m_samples.size() < 2) || (m_interval <= 0)) return;
    const Sample& Last = m_samples.back();
    // datagrams much older than the last two ones say nothing about the current speed
    auto First = m_samples.begin();
    while ((m_samples.end() - First > 2) && (elapsed(First->Sent, Last.Sent) > PREDICTION * m_interval)) ++First;
    const double Count = static_cast<double>(m_samples.end() - First);

    double MeanTime = 0;
    for (auto It = First; It != m_samples.end(); ++It) MeanTime += elapsed(Last.Sent, It->Sent) / Count;
    double Variance = 0;
    for (auto It = First; It != m_samples.end(); ++It) Variance += std::pow(elapsed(Last.Sent, It->Sent) - MeanTime, 2);

    // the displayed position is the one of the last frame
    const double Age = elapsed(Last.Sent, pLocal) - m_offset - elapsed(m_lastRender, pNow);
    const double Span = PREDICTION * m_interval;
    for (const Field& F : FIELDS)
    {
        // least squares line through the datagrams, values relative to the last one
        double MeanValue = 0;
        for (auto It = First; It != m_samples.end(); ++It)
            MeanValue += delta(F, Last.Point.*F.Value, It->Point.*F.Value) / Count;
        double Covariance = 0;
        for (auto It = First; It != m_samples.end(); ++It)
            Covariance += (elapsed(Last.Sent, It->Sent) - MeanTime) * (delta(F, Last.Point.*F.Value, It->Point.*F.Value) - MeanValue);
        const double Slope = Covariance / Variance;
        const double Target = MeanValue + Slope * (Age + Span - MeanTime);
        m_speed.*F.Value = (delta(F, m_position.*F.Value, Last.Point.*F.Value) + Target) / Span;
        // shortest way, when the target is on the other side
        if (F.Angle) m_speed.*F.Value = std::remainder(m_speed.*F.Value * Span, 360.0) / Span;
    }
}

///
/// \brief CTrajectory::advance
/// \param pNow
/// \return position to display
/// Uses the time really elapsed : the frame rate given by the simulator ignores the
/// frozen frames, the aircraft was late then jumped forward at the next datagram
///
const TrajectoryPoint& CTrajectory::advance(monotonic pNow)
{
    const double Step = elapsed(m_lastRender, pNow);
    m_lastRender = pNow;
    if ((Step <= 0) || (elapsed(m_lastArrival, pNow) > std::max(STALE_MS, 2 * m_interval))) return m_position;
    for (const Field& F : FIELDS)
    {
        m_position.*F.Value += m_speed.*F.Value * Step;
        if (F.Angle) m_position.*F.Value = std::remainder(m_position.*F.Value, 360.0);
    }
    // 0 - 360, the other angles are in -180 - 180
    if (m_position.Heading < 0) m_position.Heading += 360;
    return m_position;
}

///
/// \brief CTrajectory::setAltitude
/// \param pAltitude altitude corrected by the caller (aircraft on the ground)
///
void CTrajectory::setAltitude(double pAltitude)
{
    m_position.Altitude = pAltitude;
}
