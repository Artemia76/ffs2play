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
** callsignoverlay.h is part of FF2Play project
**
** Callsigns of the pilots drawn over MSFS 2024, which keeps its nameplates for its own
** traffic. One small window per aircraft, which lets the mouse through.
****************************************************************************/

#ifndef CALLSIGNOVERLAY_H
#define CALLSIGNOVERLAY_H

#include <QObject>
#include <QTimer>
#include <QWidget>
#include <memory>
#include <unordered_map>

#include "sim/simbasemanager.h"

///
/// \brief Callsign of one aircraft
///
class CallSignLabel : public QWidget
{
public:
                    CallSignLabel();
    void            setText(const QString& pText);
protected:
    void            paintEvent(QPaintEvent* pEvent) override;
private:
    QString         m_text;
};

class CallSignOverlay : public QObject
{
    Q_OBJECT
public:
    explicit        CallSignOverlay(QObject* parent = nullptr);
                    ~CallSignOverlay() override;
private:
    struct Aircraft
    {
        QString     CallSign;
        double      Latitude = 0;
        double      Longitude = 0;
        double      Altitude = 0;       // metres
        bool        Placed = false;     // a position has been received
        std::unique_ptr<CallSignLabel> Label;
    };

    simbasemanager& m_simManager = simbasemanager::instance();
    std::unordered_map<uint, Aircraft> m_aircraft;
    /// Hides the callsigns when the camera is no longer received
    QTimer          m_hideTimer;
    bool            m_enabled = false;
    double          m_range = 0;        // metres

    void            hideAll();
    void            updateTracking();
private slots:
    void            onSettings();
    void            onAICreated(QString pTail, uint pObjectID);
    void            onAIUpdated(CAircraftState pState, uint pObjectID);
    void            onAIRemoved(uint pObjectID);
    void            onClosed();
    void            onCamera(CameraView pCamera);
};

#endif // CALLSIGNOVERLAY_H
