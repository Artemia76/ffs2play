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
** simconnector.h is part of FF2Play project
**
** This is the simulator abstractive class use to define a standard base for
** all simulators
****************************************************************************/

#ifndef SIMCONNECTOR_H
#define SIMCONNECTOR_H

#include <QObject>
#include <QSettings>
#include "sim/aircraftstate.h"
#include "sim/cameraview.h"
#include "tools/clogger.h"
#include "tools/datetime.h"
#include "tools/getappversion.h"

/// <summary>
/// Enumération des évenements du simulateur à traiter
/// </summary>
enum class SIM_EVENT_ID
{
    PAUSE,
    PARKING_BRAKE,
    SIMSTART,
    SIMSTOP,
    OVERSPEED,
    STALLING,
    CRASH,
    SLEW,
    PUSHBACK,
    ON_GROUND,
    GEAR_HANDLE_POSITION,
    FLAPS_HANDLE_PERCENT,
    FLAPS_HANDLE_INDEX,
    ALTIMETER_SETTING,
    LANDING_LIGHT,
    BEACON_LIGHT,
    STROBE_LIGHT,
    NAV_LIGHT,
    RECOGNITION_LIGHT,
    SMOKE_ENABLE,
    SLEW_ON,
    UNUSED = 0xFFFFFFF,
};

class SimEvent
{
public:
    SimEvent()
    {
        Time = Now();
    }

    SimEvent(SIM_EVENT_ID pEvt_ID, int pData )
    {
        Time = Now();
        Data = pData;
        Evt_Id = pEvt_ID;
    }

    SIM_EVENT_ID Evt_Id;
    int Data;
    datetime Time;
};

enum SimOption : unsigned int
{
    DisplayCallSign = 0x01,
    DisableAltCorr = 0x02,
    DisableTChat = 0x04,
    UseCSL = 0x08,
    UseAI = 0x10
};

///
/// \brief Base class of the simulator connectors
/// A connector and all its members live in the GUI thread : the incoming data is driven
/// by Qt events (UDP sockets, SimConnect Windows event), there is no worker thread.
///
class SimConnector : public QObject
{
    Q_OBJECT
friend  class simbasemanager;
public:
    explicit        SimConnector(QObject *parent = nullptr);
                    ~SimConnector() override = default;

    enum SIM_VERSION
    {
        FSX,
        FSX_STEAM,
        P3D_V2,
        P3D_V3,
        P3D_V4,
        P3D_V5,
        XPLANE,
        XPLANE_CSL,
        FLIGHTGEAR,
        FS2020,
        FS2024,
        UNKNOWN
    };
    Q_ENUM(SIM_VERSION)

    bool            isConnected();
protected:
    CLogger&        m_log = CLogger::instance();
    bool            m_connected;
    CAircraftState  m_state;
    QSettings       m_settings;
    quint32         m_options;
    sVersion        m_version;
    QColor          m_CallSignColor;
    QStringList     m_AIPaths;

    void            setOptionChange(SimOption pOption,bool pFlag);
    bool            getOption(SimOption pOption);
    void            setCallSignColor(const QColor& pColor);
    QColor          getCallSignColor();
    CAircraftState  getState();
virtual void            setAIPaths(const QStringList& pPaths);

virtual void            sendOptions()=0;
virtual void            open()=0;
virtual void            close()=0;
virtual SIM_VERSION     getVersion()=0;
virtual void            sendScrollingText(const QString& pMessage)=0;
virtual bool            createAI(AIResol& pAircraft,const QString& Tail,const CAircraftState& pData,bool pNonAIObject)=0;
virtual bool            removeAI(uint& pObjectID)=0;
virtual bool            updateAI(uint pObjectID, const CAircraftState& data)=0;
virtual void            freezeAI(uint pObjectID, bool pState)=0;
virtual void            sendCallSignColor()=0;
    /// Asks the simulator for the aircraft it can create (answer : fireSimObjectList)
    /// \return false if the simulator does not provide this list
virtual bool            requestAircraftList() { return false; }
    /// \return true if the simulator gives its camera (answers : fireSimCamera), MSFS 2024 only
virtual bool            hasCameraView() { return false; }
virtual void            setCameraTracking(bool) {}


signals:
    void            finished();
    void            fireSimVariableEvent(CAircraftState);
    void            fireSimEvent(SimEvent);
    void            fireSimAICreated(QString,uint);
    void            fireSimAIUpdated(CAircraftState, uint);
    void            fireSimAIRemoved(uint);
    void            fireSimEventFrame(float,float);
    void            fireSimConnected();
    void            fireSimDisconnected();
    void            fireSimTimedOut();
    /// Aircraft (title, livery) the simulator can create ; pComplete is false if the list is partial
    void            fireSimObjectList(QList<QPair<QString,QString>> pList, bool pComplete);
    void            fireSimCamera(CameraView);

public slots:
};

#endif // SIMCONNECTOR_H
