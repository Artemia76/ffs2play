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
** cameraview.cpp is part of FF2Play project
**
** Place on the screen of an object of the world, seen by the camera of a simulator
****************************************************************************/

#include "sim/cameraview.h"

#include <cmath>
#include <numbers>

namespace
{
constexpr double EARTH_RADIUS = 6371000.0;

double radians(double pDegrees)
{
    return pDegrees * std::numbers::pi / 180.0;
}
}

std::optional<CameraSight> cameraSight(const CameraView& pCamera, double pLatitude, double pLongitude, double pAltitude,
                                       const QSizeF& pSize)
{
    if ((pCamera.Fov <= 0) || (pCamera.Fov >= 180) || pSize.isEmpty()) return std::nullopt;
    // Place seen from the camera, in metres : flat ground, corrected for the curvature of the Earth
    const double East = radians(std::remainder(pLongitude - pCamera.Longitude, 360.0)) * EARTH_RADIUS
                        * std::cos(radians(pCamera.Latitude));
    const double North = radians(pLatitude - pCamera.Latitude) * EARTH_RADIUS;
    const double Up = pAltitude - pCamera.Altitude - (East * East + North * North) / (2 * EARTH_RADIUS);

    // Same vector along the axes of the camera
    const double Heading = radians(pCamera.Heading), Pitch = radians(pCamera.Pitch), Bank = radians(pCamera.Bank);
    const double Level = East * std::sin(Heading) + North * std::cos(Heading);
    const double Side = East * std::cos(Heading) - North * std::sin(Heading);
    const double Depth = Level * std::cos(Pitch) + Up * std::sin(Pitch);
    const double Height = Up * std::cos(Pitch) - Level * std::sin(Pitch);
    if (Depth < 1) return std::nullopt;
    const double X = Side * std::cos(Bank) - Height * std::sin(Bank);
    const double Y = Height * std::cos(Bank) + Side * std::sin(Bank);

    const double Scale = pSize.height() / 2 / std::tan(radians(pCamera.Fov) / 2);
    CameraSight Sight;
    Sight.Position = QPointF(pSize.width() / 2 + X / Depth * Scale, pSize.height() / 2 - Y / Depth * Scale);
    Sight.Distance = std::sqrt(East * East + North * North + Up * Up);
    if ((Sight.Position.x() < 0) || (Sight.Position.x() > pSize.width()) ||
        (Sight.Position.y() < 0) || (Sight.Position.y() > pSize.height())) return std::nullopt;
    return Sight;
}
