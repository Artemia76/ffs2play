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
** cameraview.h is part of FF2Play project
**
** Place on the screen of an object of the world, seen by the camera of a simulator
****************************************************************************/

#ifndef CAMERAVIEW_H
#define CAMERAVIEW_H

#include <QPointF>
#include <QSizeF>
#include <optional>

///
/// \brief Camera of the simulator
///
struct CameraView
{
    double  Latitude = 0;       ///< degrees
    double  Longitude = 0;      ///< degrees
    double  Altitude = 0;       ///< metres
    double  Heading = 0;        ///< degrees true, clockwise
    double  Pitch = 0;          ///< degrees, positive up
    double  Bank = 0;           ///< degrees, positive to the right
    double  Fov = 0;            ///< vertical field of view, degrees
    bool    InFlight = false;   ///< false in the menus, the world map, the hangar...
};

///
/// \brief A place seen by the camera
///
struct CameraSight
{
    QPointF Position;           ///< pixels, from the top left corner of the view
    double  Distance = 0;       ///< metres
};

/// \brief Projects a place on the view
/// \param pAltitude metres
/// \param pSize size of the view, pixels
/// \return nothing if the place is behind the camera or out of the view
std::optional<CameraSight> cameraSight(const CameraView& pCamera, double pLatitude, double pLongitude, double pAltitude,
                                       const QSizeF& pSize);

#endif // CAMERAVIEW_H
