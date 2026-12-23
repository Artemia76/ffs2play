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
** scmanager.cpp is part of FF2Play project
**
** This is the MS Flight Simulator and Prepar3D Connector
** It use the abastractive SimConnector
** **************************************************************************/

#include "scmanager.h"
#include "tools/singleton.h"
#include "tools/atcname.h"

#include <QCoreApplication>
#include <QtMath>

///
/// \brief CSCManager::CSCManager
/// \param parent
///
CSCManager::CSCManager(QObject* parent):
    SimConnector(parent),
    m_nextAIRequest(static_cast<quint32>(REQUEST_ID::AI_CREATE))
{
    m_log.log("SCManager : " + tr("FSX/Prepar3D Module loaded"));
#ifdef SIMCONNECT_MSFS2024
    m_listTimer.setSingleShot(true);
    m_listTimer.setInterval(30000);
    connect(&m_listTimer, &QTimer::timeout, this, [this]()
    {
        m_log.log("SCManager : aircraft list timed out", Qt::darkMagenta,LEVEL_NORMAL);
        endAircraftList(false);
    });
#endif
}

///
/// \brief CSCManager::~CSCManager
///
CSCManager::~CSCManager()
{
    close();
    m_log.log("SCManager : " + tr("FSX/Prepar3D Module unloaded"));
}

///
/// \brief CSCManager::open
/// SimConnect signals m_hEvent when messages are waiting: they are read by dispatch()
/// in the GUI thread, so no SimConnect call nor member of this class is shared between threads.
///
void CSCManager::open ()
{
    if (m_hSimConnect != nullptr) return;
    m_hEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if ((m_hEvent == nullptr) ||
        (SimConnect_Open (&m_hSimConnect,QCoreApplication::applicationName().toStdString().c_str(),nullptr,0, m_hEvent,0)<0))
    {
        m_hSimConnect = nullptr;
        if (m_hEvent != nullptr) CloseHandle(m_hEvent);
        m_hEvent = nullptr;
        m_log.log(tr("Connexion to FS failed."),Qt::darkMagenta);
        emit fireSimTimedOut();
        return;
    }
    m_notifier = std::make_unique<QWinEventNotifier>(m_hEvent);
    connect(m_notifier.get(), &QWinEventNotifier::activated, this, &CSCManager::dispatch);
    // Messages already waiting before the notifier was armed
    dispatch();
}

///
/// \brief CSCManager::close
///
void CSCManager::close ()
{
    if (m_notifier)
    {
        // close() may run inside the notifier activated() signal: destroy it later
        m_notifier->setEnabled(false);
        m_notifier.release()->deleteLater();
    }
    if (m_hSimConnect != nullptr)
    {
        SimConnect_Close(m_hSimConnect);
        m_hSimConnect = nullptr;
    }
    if (m_hEvent != nullptr)
    {
        CloseHandle(m_hEvent);
        m_hEvent = nullptr;
    }
    m_messageBuffer.clear();
    m_AIProcess.clear();
    m_record.clear();
#ifdef SIMCONNECT_MSFS2024
    m_listTimer.stop();
    m_objectList.clear();
    m_listPending.clear();
    m_listSendID.clear();
#endif
#ifdef SIMCONNECT_MSFS2024_CAMERA
    m_cameraTracking = false;
    m_cameraPending = false;
    m_cameraRefused = false;
    m_cameraInFlight = false;
#endif
    if (m_connected)
    {
        m_connected = false;
        m_log.log(tr("Disconnected from FS."));
        emit fireSimDisconnected();
    }
}

///
/// \brief CSCManager::dispatch
/// Read all the waiting SimConnect messages
///
void CSCManager::dispatch()
{
    SIMCONNECT_RECV* pData = nullptr;
    DWORD cbData = 0;
    // close() may be called while processing a message (simulator exit, slot connected to a signal)
    while ((m_hSimConnect != nullptr) && SUCCEEDED(SimConnect_GetNextDispatch(m_hSimConnect, &pData, &cbData)))
    {
        process(pData, cbData);
    }
}

///
/// \brief CSCManager::getVersion
/// \return
///
SimConnector::SIM_VERSION CSCManager::getVersion()
{
    if (!m_connected) return SimConnector::SIM_VERSION::UNKNOWN;
    switch (m_version.Major)
    {
        case 2:
            return SimConnector::SIM_VERSION::P3D_V2;
        case 3:
            return SimConnector::SIM_VERSION::P3D_V3;
        case 4:
            return SimConnector::SIM_VERSION::P3D_V4;
        case 5:
            return SimConnector::SIM_VERSION::P3D_V5;
        case 10:
            return SimConnector::SIM_VERSION::FSX;
        case 11:
            return SimConnector::SIM_VERSION::FS2020;
        case 12:
            return SimConnector::SIM_VERSION::FS2024;
        default:
            return SimConnector::SIM_VERSION::UNKNOWN;
    }
}

///
/// \brief CSCManager::process
/// \param pData
/// \param cbData
///
///
void CSCManager::process(SIMCONNECT_RECV *pData, DWORD)
{
    switch (pData->dwID)
    {
        case SIMCONNECT_RECV_ID_OPEN:
        {
            OnRecvOpen (reinterpret_cast<SIMCONNECT_RECV_OPEN*>(pData));
            break;
        }
        case SIMCONNECT_RECV_ID_QUIT:
        {
            OnRecvQuit(pData);
            break;
        }
        case SIMCONNECT_RECV_ID_SYSTEM_STATE:
        {
            OnRecvSystemState(reinterpret_cast<SIMCONNECT_RECV_SYSTEM_STATE*>(pData));
            break;
        }
        case SIMCONNECT_RECV_ID_EXCEPTION:
        {
            OnRecvException(reinterpret_cast<SIMCONNECT_RECV_EXCEPTION*>(pData));
            break;
        }
        case SIMCONNECT_RECV_ID_EVENT:
        {
            OnRecvEvent (reinterpret_cast<SIMCONNECT_RECV_EVENT*>(pData));
            break;
        }
        case SIMCONNECT_RECV_ID_SIMOBJECT_DATA:
        {
            OnRecvSimObjectData(reinterpret_cast<SIMCONNECT_RECV_SIMOBJECT_DATA*>(pData));
            break;
        }
        case SIMCONNECT_RECV_ID_EVENT_FRAME:
        {
            OnRecvEventFrame(reinterpret_cast<SIMCONNECT_RECV_EVENT_FRAME*>(pData));
            break;
        }
        case SIMCONNECT_RECV_ID_EVENT_OBJECT_ADDREMOVE:
        {
            OnRecvEventObjectAddremove(reinterpret_cast<SIMCONNECT_RECV_EVENT_OBJECT_ADDREMOVE*>(pData));
            break;
        }
        case SIMCONNECT_RECV_ID_ASSIGNED_OBJECT_ID:
        {
            OnRecvAssignedObjectId(reinterpret_cast<SIMCONNECT_RECV_ASSIGNED_OBJECT_ID*>(pData));
            break;
        }
#ifdef SIMCONNECT_MSFS2024
        case SIMCONNECT_RECV_ID_ENUMERATE_SIMOBJECT_AND_LIVERY_LIST:
        {
            OnRecvSimObjectLiveryList(reinterpret_cast<SIMCONNECT_RECV_ENUMERATE_SIMOBJECT_AND_LIVERY_LIST*>(pData));
            break;
        }
#endif
#ifdef SIMCONNECT_MSFS2024_CAMERA
        case SIMCONNECT_RECV_ID_CAMERA_DATA:
        {
            OnRecvCameraData(reinterpret_cast<SIMCONNECT_RECV_CAMERA_DATA*>(pData));
            break;
        }
#endif
        default:
        {
#ifdef FFS_DEBUG
            m_log.log("SCManager : Get an unknown Event ID", Qt::darkMagenta,LEVEL_VERBOSE);
#endif
            break;
        }
    }
}

///
/// \brief CSCManager::InitSimConnect
///
void CSCManager::InitSimConnect()
{
    HRESULT hr;
    // Create event id for joyst
    hr = SimConnect_MapClientEventToSimEvent(m_hSimConnect,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::SLIDER),"");
    hr = SimConnect_MapClientEventToSimEvent(m_hSimConnect,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::XAXIS),"");
    hr = SimConnect_MapClientEventToSimEvent(m_hSimConnect,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::YAXIS),"");
    hr = SimConnect_MapClientEventToSimEvent(m_hSimConnect,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::RZAXIS),"");
    hr = SimConnect_MapClientEventToSimEvent(m_hSimConnect,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::HAT),"");
    // Create notification for freeze action to AI
    hr = SimConnect_MapClientEventToSimEvent(m_hSimConnect,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_LATLONG),"FREEZE_LATITUDE_LONGITUDE_SET");
    hr = SimConnect_MapClientEventToSimEvent(m_hSimConnect,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_ALTITUDE),"FREEZE_ALTITUDE_SET");
    hr = SimConnect_MapClientEventToSimEvent(m_hSimConnect,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_ATTITUDE),"FREEZE_ATTITUDE_SET");

    // Create notification for joystick events

    // Données périodiques
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "TITLE", nullptr, SIMCONNECT_DATATYPE_STRING256);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "ATC TYPE", nullptr, SIMCONNECT_DATATYPE_STRING256);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "ATC MODEL", nullptr, SIMCONNECT_DATATYPE_STRING256);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "CATEGORY", nullptr, SIMCONNECT_DATATYPE_STRING256);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "PLANE ALTITUDE", "feet", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GROUND ALTITUDE", "feet",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "VERTICAL SPEED", "feet per second",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "PLANE HEADING DEGREES TRUE", "degrees",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "Plane Longitude", "degrees",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "Plane Latitude", "degrees",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GROUND VELOCITY", "Knots",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "AIRSPEED TRUE", "Knots",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "FUEL TOTAL QUANTITY WEIGHT", "Pounds",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "FUEL TOTAL CAPACITY", "Gallons",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "FUEL WEIGHT PER GALLON", "Pounds",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "PLANE PITCH DEGREES", "degrees",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "PLANE BANK DEGREES", "degrees",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "G FORCE", "Gforce",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "TOTAL WEIGHT", "Pounds",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "REALISM", "Number",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "AMBIENT WIND VELOCITY", "Knots",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "AMBIENT WIND DIRECTION", "Degrees",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "AMBIENT PRECIP STATE", "Mask",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "SEA LEVEL PRESSURE", "Millibars",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "AIRSPEED INDICATED", "Knots",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "ELEVATOR POSITION", "Position",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "AILERON POSITION", "Position",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "RUDDER POSITION", "Position",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "SPOILERS HANDLE POSITION", "Position",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "BRAKE PARKING POSITION", "Position",SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "SIMULATION RATE", "Number",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "EXIT OPEN:0", "Percent",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "EXIT OPEN:1", "Percent",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "EXIT OPEN:2", "Percent",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "EXIT OPEN:3", "Percent",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "NUMBER OF ENGINES", "Number",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GENERAL ENG COMBUSTION:1", "Bool",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GENERAL ENG COMBUSTION:2", "Bool",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GENERAL ENG COMBUSTION:3", "Bool",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GENERAL ENG COMBUSTION:4", "Bool",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GENERAL ENG THROTTLE LEVER POSITION:1", "Percent",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GENERAL ENG THROTTLE LEVER POSITION:2", "Percent",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GENERAL ENG THROTTLE LEVER POSITION:3", "Percent",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "GENERAL ENG THROTTLE LEVER POSITION:4", "Percent",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PERIODIQUE, "TRANSPONDER CODE:1", "BCO16",SIMCONNECT_DATATYPE_INT32);

    // Définition de la méthode à apeller pour la récéption des données
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect, static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::PERIODIQUE), DEFINITION_ID::PERIODIQUE, SIMCONNECT_OBJECT_ID_USER, SIMCONNECT_PERIOD_VISUAL_FRAME, SIMCONNECT_DATA_REQUEST_FLAG_DEFAULT, 0, 0, 0);

    // Structure pour déplacer un AI
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "PLANE LATITUDE", "degrees", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "PLANE LONGITUDE", "degrees", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "PLANE ALTITUDE", "feet", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "PLANE PITCH DEGREES", "degrees", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "PLANE BANK DEGREES", "degrees", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "PLANE HEADING DEGREES TRUE", "degrees", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "ELEVATOR POSITION", "Position", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "AILERON POSITION", "Position", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "RUDDER POSITION", "Position", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "SPOILERS HANDLE POSITION", "Position", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "BRAKE PARKING POSITION", "Position", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "EXIT OPEN:0", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "EXIT OPEN:1", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "EXIT OPEN:2", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "EXIT OPEN:3", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GENERAL ENG COMBUSTION:1", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GENERAL ENG COMBUSTION:2", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GENERAL ENG COMBUSTION:3", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GENERAL ENG COMBUSTION:4", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GENERAL ENG THROTTLE LEVER POSITION:1", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GENERAL ENG THROTTLE LEVER POSITION:2", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GENERAL ENG THROTTLE LEVER POSITION:3", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GENERAL ENG THROTTLE LEVER POSITION:4", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "TRANSPONDER CODE:1", "BCO16", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "GEAR HANDLE POSITION", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "FLAPS HANDLE INDEX", "Number", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "LIGHT LANDING", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "LIGHT STROBE", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "LIGHT BEACON", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "LIGHT NAV", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "LIGHT RECOGNITION", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_MOVE, "SMOKE ENABLE", "Bool", SIMCONNECT_DATATYPE_INT32);

    // AI Update définition

    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_UPDATE, "PLANE ALTITUDE", "feet", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_UPDATE, "GROUND ALTITUDE", "feet", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_UPDATE, "Plane Longitude", "degrees", SIMCONNECT_DATATYPE_FLOAT64);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_UPDATE, "Plane Latitude", "degrees", SIMCONNECT_DATATYPE_FLOAT64);
    // MSFS 2024 : no aircraft.cfg gives the height of the model, the AI tells it
    if (m_version.Major == 12)
        hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::AI_UPDATE, "STATIC CG TO GROUND", "feet", SIMCONNECT_DATATYPE_FLOAT64);


    // Data events on change

    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PARKING_BRAKE,"BRAKE PARKING INDICATOR", "Bool",SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::OVERSPEED, "OVERSPEED WARNING", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::STALLING, "STALL WARNING", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::CRASH, "CRASH SEQUENCE", "enum", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::SLEW, "IS SLEW ACTIVE", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::PUSHBACK, "PUSHBACK STATE", "enum", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::ON_GROUND, "SIM ON GROUND", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::GEAR_HANDLE_POSITION, "GEAR HANDLE POSITION", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::FLAPS_HANDLE_PERCENT, "FLAPS HANDLE PERCENT", "Percent", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::FLAPS_HANDLE_INDEX, "FLAPS HANDLE INDEX", "Number", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::ALTIMETER_SETTING, "KOHLSMAN SETTING MB", "Millibars", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::LANDING_LIGHT, "LIGHT LANDING", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::STROBE_LIGHT, "LIGHT STROBE", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::BEACON_LIGHT, "LIGHT BEACON", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::NAV_LIGHT, "LIGHT NAV", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::RECOGNITION_LIGHT, "LIGHT RECOGNITION", "Bool", SIMCONNECT_DATATYPE_INT32);
    hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::SMOKE_ENABLE, "SMOKE ENABLE", "Bool", SIMCONNECT_DATATYPE_INT32);
    // Request data on change event
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::PARKING_BRAKE),DEFINITION_ID::PARKING_BRAKE,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::OVERSPEED),DEFINITION_ID::OVERSPEED,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::STALLING),DEFINITION_ID::STALLING,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::CRASH),DEFINITION_ID::CRASH,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::SLEW),DEFINITION_ID::SLEW,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::PUSHBACK),DEFINITION_ID::PUSHBACK,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::ON_GROUND),DEFINITION_ID::ON_GROUND,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::GEAR_HANDLE_POSITION),DEFINITION_ID::GEAR_HANDLE_POSITION,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::FLAPS_HANDLE_PERCENT),DEFINITION_ID::FLAPS_HANDLE_PERCENT,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::FLAPS_HANDLE_INDEX),DEFINITION_ID::FLAPS_HANDLE_INDEX,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::ALTIMETER_SETTING),DEFINITION_ID::ALTIMETER_SETTING,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::LANDING_LIGHT),DEFINITION_ID::LANDING_LIGHT,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::STROBE_LIGHT),DEFINITION_ID::STROBE_LIGHT,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::BEACON_LIGHT),DEFINITION_ID::BEACON_LIGHT,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::NAV_LIGHT),DEFINITION_ID::NAV_LIGHT,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::RECOGNITION_LIGHT),DEFINITION_ID::RECOGNITION_LIGHT,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::SMOKE_ENABLE),DEFINITION_ID::SMOKE_ENABLE,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);

#ifdef SIMCONNECT_MSFS2024_CAMERA
    // m_connected is not set yet : getVersion() can not be used here
    if (m_version.Major == 12)
    {
        hr = SimConnect_AddToDataDefinition(m_hSimConnect,DEFINITION_ID::CAMERA_STATE, "CAMERA STATE", "number", SIMCONNECT_DATATYPE_INT32);
        hr = SimConnect_RequestDataOnSimObject(m_hSimConnect,static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::CAMERA_STATE),DEFINITION_ID::CAMERA_STATE,SIMCONNECT_OBJECT_ID_USER,SIMCONNECT_PERIOD_VISUAL_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_CHANGED);
    }
#endif

    // Subscribe to system events
    hr = SimConnect_SubscribeToSystemEvent(m_hSimConnect, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::PAUSE), "Pause");
    hr = SimConnect_SubscribeToSystemEvent(m_hSimConnect, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::SIMSTART), "SimStart");
    hr = SimConnect_SubscribeToSystemEvent(m_hSimConnect, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::SIMSTOP), "simstop");
    hr = SimConnect_SubscribeToSystemEvent(m_hSimConnect, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FRAME), "Frame");
    hr = SimConnect_SubscribeToSystemEvent(m_hSimConnect, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::ADDED_AIRCRAFT), "ObjectAdded");
    hr = SimConnect_SubscribeToSystemEvent(m_hSimConnect, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::REMOVED_AIRCRAFT), "ObjectRemoved");
    hr = SimConnect_RequestSystemState(m_hSimConnect, static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::SYSTEM), "sim");
}

///
/// \brief CSCManager::OnRecvOpen
/// \param data
///
void CSCManager::OnRecvOpen (SIMCONNECT_RECV_OPEN* data)
{
    m_log.log(tr("Connected to simulator."));
    m_version.Major = static_cast<int>(data->dwApplicationVersionMajor);
    m_version.Minor = static_cast<int>(data->dwApplicationVersionMinor);
#ifdef FFS_DEBUG
    m_log.log("SCManager : Application = " + QString::fromLocal8Bit(data->szApplicationName) +
              " Major = " + QString::number(m_version.Major) +
              " Minor = " + QString::number(m_version.Minor), Qt::darkBlue,LEVEL_NORMAL);
#endif
    InitSimConnect();
    // Keep connexion status
    m_connected = true;
    m_log.log(tr("Connected to FS."));
    emit fireSimConnected();
}

///
/// \brief CSCManager::OnRecvQuit
/// \param data
///
void CSCManager::OnRecvQuit(SIMCONNECT_RECV*)
{
#ifdef FFS_DEBUG
    m_log.log("SCManager : Receive SIMCONNECT_RECV event", Qt::darkBlue,LEVEL_VERBOSE);
#endif
    // close() emits fireSimDisconnected
    close();
}

///
/// \brief CSCManager::OnRecvSystemState
/// \param data
///
void CSCManager::OnRecvSystemState(SIMCONNECT_RECV_SYSTEM_STATE* data)
{
#ifdef FFS_DEBUG
    m_log.log("SCManager : Receive SIMCONNECT_RECV_SYSTEM_STATE event", Qt::darkBlue,LEVEL_VERBOSE);
#endif
    SimEvent Event;
    switch (data->dwRequestID)
    {
        case static_cast<DWORD>(REQUEST_ID::PAUSE):
        {
            Event.Evt_Id = SIM_EVENT_ID::PAUSE;
            m_state.Pause=static_cast<bool>(Event.Data);
            break;
        }
        case static_cast<DWORD>(REQUEST_ID::SIMSTART):
        {
            Event.Evt_Id = SIM_EVENT_ID::SIMSTART;
            m_state.RunState=true;
            break;
        }
        case static_cast<DWORD>(REQUEST_ID::SIMSTOP):
        {
            Event.Evt_Id = SIM_EVENT_ID::SIMSTOP;
            m_state.RunState=false;
            break;
        }
        default:
        {
            Event.Evt_Id = SIM_EVENT_ID::UNUSED;
            break;
        }
    }
    emit fireSimEvent(Event);
}

///
/// \brief CSCManager::OnRecvException
/// \param data
///
void CSCManager::OnRecvException (SIMCONNECT_RECV_EXCEPTION* data)
{
#ifdef SIMCONNECT_MSFS2024_CAMERA
    if (m_cameraPending && (data->dwSendID == m_cameraSendID))
    {
        // Asked again later, reported once
        if (!m_cameraRefused) m_log.log("SCManager : camera refused by the simulator, exception = " +
                                        QString::number(data->dwException), Qt::darkMagenta,LEVEL_NORMAL);
        m_cameraRefused = true;
        m_cameraPending = false;
        return;
    }
#endif
    m_log.log("SCManager : "+ tr("Get a SimConnect exception = ") + QString::number(data->dwException) +
               tr(" Related method invoked = ") + m_record.value(data->dwSendID),
               Qt::red,LEVEL_NORMAL);
    m_record.remove(data->dwSendID);
#ifdef SIMCONNECT_MSFS2024
    // The simulator failed to build the aircraft list : keep what was received
    if (m_listSendID.contains(data->dwSendID)) endAircraftList(false);
#endif
}

///
/// \brief CSCManager::requestAircraftList
/// Only MSFS 2024 lists its aircraft : its files are packed, they cannot be parsed
/// \return false if the simulator does not provide the list
///
bool CSCManager::requestAircraftList()
{
#ifdef SIMCONNECT_MSFS2024
    if (getVersion() != SIM_VERSION::FS2024) return false;
    // A list is already on its way
    if (!m_listPending.isEmpty()) return true;
    m_objectList.clear();
    m_listSendID.clear();
    const QList<QPair<REQUEST_ID, SIMCONNECT_SIMOBJECT_TYPE>> Requests =
    {
        {REQUEST_ID::AIRCRAFT_LIST, SIMCONNECT_SIMOBJECT_TYPE_AIRCRAFT},
        {REQUEST_ID::HELICOPTER_LIST, SIMCONNECT_SIMOBJECT_TYPE_HELICOPTER},
        {REQUEST_ID::BALLOON_LIST, SIMCONNECT_SIMOBJECT_TYPE_HOT_AIR_BALLOON}
    };
    for (const auto& Request : Requests)
    {
        const DWORD RequestID = static_cast<DWORD>(Request.first);
        if (FAILED(SimConnect_EnumerateSimObjectsAndLiveries(m_hSimConnect, RequestID, Request.second))) continue;
        trace("SimConnect_EnumerateSimObjectsAndLiveries");
        DWORD SendID;
        SimConnect_GetLastSentPacketID(m_hSimConnect, &SendID);
        m_listSendID.insert(SendID);
        m_listPending.insert(RequestID);
    }
    if (m_listPending.isEmpty()) return false;
    m_listTimer.start();
    return true;
#else
    return false;
#endif
}

#ifdef SIMCONNECT_MSFS2024
///
/// \brief CSCManager::OnRecvSimObjectLiveryList
/// One page of the aircraft list
/// \param data
///
void CSCManager::OnRecvSimObjectLiveryList(SIMCONNECT_RECV_ENUMERATE_SIMOBJECT_AND_LIVERY_LIST* data)
{
    if (!m_listPending.contains(data->dwRequestID)) return;
    for (DWORD i = 0; i < data->dwArraySize; i++)
    {
        m_objectList.append(qMakePair(QString::fromUtf8(data->rgData[i].AircraftTitle),
                                      QString::fromUtf8(data->rgData[i].LiveryName)));
    }
#ifdef FFS_DEBUG
    m_log.log("SCManager : aircraft list " + QString::number(data->dwRequestID) + " page " +
              QString::number(data->dwEntryNumber + 1) + "/" + QString::number(data->dwOutOf) + " : " +
              QString::number(data->dwArraySize) + " entries", Qt::darkBlue,LEVEL_VERBOSE);
#endif
    if (data->dwEntryNumber + 1 >= data->dwOutOf) m_listPending.remove(data->dwRequestID);
    if (m_listPending.isEmpty()) endAircraftList(true);
    else m_listTimer.start();
}

///
/// \brief CSCManager::endAircraftList
/// \param pComplete false if some pages are missing
///
void CSCManager::endAircraftList(bool pComplete)
{
    m_listTimer.stop();
    m_listPending.clear();
    m_listSendID.clear();
    QList<QPair<QString,QString>> List;
    List.swap(m_objectList);
    emit fireSimObjectList(List, pComplete);
}
#endif

#ifdef SIMCONNECT_MSFS2024_CAMERA
///
/// \brief CSCManager::hasCameraView
/// \return true with MSFS 2024 only
///
bool CSCManager::hasCameraView()
{
    return getVersion() == SIM_VERSION::FS2024;
}

///
/// \brief CSCManager::setCameraTracking
/// \param pState
///
void CSCManager::setCameraTracking(bool pState)
{
    m_cameraTracking = pState && hasCameraView();
}

///
/// \brief CSCManager::requestCamera
/// The camera is only read, never acquired : the player keeps its control
///
void CSCManager::requestCamera()
{
    if (!m_cameraTracking) return;
    // One request at a time, given up after a while ; less often when the simulator refuses
    if (m_cameraPending && !m_cameraTimer.hasExpired(500)) return;
    if (m_cameraRefused && !m_cameraTimer.hasExpired(5000)) return;
    m_cameraTimer.start();
    m_cameraPending = SUCCEEDED(SimConnect_CameraGet(m_hSimConnect, SIMCONNECT_POSITION_REFERENTIAL_WORLD));
    if (m_cameraPending) SimConnect_GetLastSentPacketID(m_hSimConnect, &m_cameraSendID);
}

///
/// \brief CSCManager::OnRecvCameraData
/// \param data
///
void CSCManager::OnRecvCameraData(SIMCONNECT_RECV_CAMERA_DATA* data)
{
    m_cameraPending = false;
    m_cameraRefused = false;
    if (!m_cameraTracking) return;
    const SIMCONNECT_DATA_CAMERA& Data = data->CameraData;
    CameraView Camera;
    Camera.Latitude = Data.Position.x;
    Camera.Longitude = Data.Position.y;
    Camera.Altitude = Data.Position.z;
    // The SDK declares pitch, bank, heading, but MSFS 12.2 fills pitch, heading, bank (suite sheet 0012).
    // SimConnect angles are positive nose down and to the left.
    Camera.Pitch = -static_cast<double>(Data.Pbh.Pitch);
    Camera.Heading = static_cast<double>(Data.Pbh.Bank);
    Camera.Bank = -static_cast<double>(Data.Pbh.Heading);
    Camera.Fov = qRadiansToDegrees(static_cast<double>(Data.Fov));
    Camera.InFlight = m_cameraInFlight;
    emit fireSimCamera(Camera);
}
#endif

///
/// \brief CSCManager::OnRecvEvent
/// \param data
///
void CSCManager::OnRecvEvent(SIMCONNECT_RECV_EVENT* data)
{
#ifdef FFS_DEBUG
    m_log.log("SCManager : Receive SIMCONNECT_RECV_EVENT event", Qt::darkBlue,LEVEL_VERBOSE);
#endif
    SimEvent Event;
    Event.Data = static_cast<int>(data->dwData);
    switch (data->uEventID)
    {
        case static_cast<DWORD>(EVENT_ID::PAUSE):
        {
            Event.Evt_Id = SIM_EVENT_ID::PAUSE;
            m_state.Pause=static_cast<bool>(Event.Data);
            break;
        }
        case static_cast<DWORD>(EVENT_ID::SIMSTART):
        {
            Event.Evt_Id = SIM_EVENT_ID::SIMSTART;
            m_state.RunState=true;
            break;
        }
        case static_cast<DWORD>(EVENT_ID::SIMSTOP):
        {
            Event.Evt_Id = SIM_EVENT_ID::SIMSTOP;
            m_state.RunState=false;
            break;
        }
        case static_cast<DWORD>(EVENT_ID::TEXT_SCROLL):
        {
            if(static_cast<SIMCONNECT_TEXT_RESULT>(data->dwData) == SIMCONNECT_TEXT_RESULT_TIMEOUT)
            {
                if (!m_messageBuffer.isEmpty()) m_messageBuffer.removeFirst();
                if (!m_messageBuffer.isEmpty()) sendText(m_messageBuffer.first());
            }
            break;
        }
        default:
        {
            Event.Evt_Id = SIM_EVENT_ID::UNUSED;
            break;
        }
    }
    emit fireSimEvent(Event);
}

///
/// \brief CSCManager::OnRecvSimObjectData
/// \param data
///
void CSCManager::OnRecvSimObjectData (SIMCONNECT_RECV_SIMOBJECT_DATA* data)
{
    switch (data->dwRequestID)
    {
        case static_cast<DWORD>(REQUEST_ID::PERIODIQUE):
        {
#ifdef FFS_DEBUG
            m_log.log("SCManager : OnRecvSimObjectData Periodic", Qt::darkBlue,LEVEL_VERBOSE);
#endif
            UserState* Data =  reinterpret_cast<UserState*>(&data->dwData);
            m_state.TimeStamp = Now();
            m_state.AileronPos = Data->AileronPos;
            m_state.AmbiantPrecipState = Data->AmbiantPrecipState;
            m_state.AmbiantWindDirection = Data->AmbiantWindDirection;
            m_state.AmbiantWindVelocity = Data->AmbiantWindVelocity;
            m_state.Category = Data->Category;
            m_state.Door1Pos = Data->Door1Pos;
            m_state.Door2Pos = Data->Door2Pos;
            m_state.Door3Pos = Data->Door3Pos;
            m_state.Door4Pos = Data->Door4Pos;
            m_state.ElevatorPos = Data->ElevatorPos;
            m_state.Fuel = Data->FuelQty;
            m_state.GForce = Data->GForce;
            m_state.GroundAltitude = Data->GndAltitude;
            m_state.GroundSpeed = Data->GndSpeed;
            m_state.IASSpeed = Data->IASSpeed;
            m_state.Latitude = Data->Latitude;
            m_state.Longitude = Data->Longitude;
            // MSFS : "TT:ATCCOM.AC_MODEL C172.0.text" -> "C172"
            m_state.Model = atcName(QString::fromUtf8(Data->Model));
            m_state.NumEngine = Data->NumEngine;
            m_state.Altitude = Data->PlaneAltitude;
            m_state.Bank = Data->PlaneBank;
            m_state.Heading = Data->PlaneHeading;
            m_state.Pitch = Data->PlanePitch;
            m_state.Weight = Data->PlaneWeight;
            m_state.Realism = static_cast<int>(Data->Realism);
            m_state.RudderPos = Data->RudderPos;
            m_state.SeaLevelPressure = Data->SeaLevelPressure;
            m_state.TASSpeed = Data->TASSpeed;
            m_state.StateEng1 = Data->StateEng1;
            m_state.StateEng2 = Data->StateEng2;
            m_state.StateEng3 = Data->StateEng3;
            m_state.StateEng4 = Data->StateEng4;
            m_state.ThrottleEng1 = Data->ThrottleEng1;
            m_state.ThrottleEng2 = Data->ThrottleEng2;
            m_state.ThrottleEng3 = Data->ThrottleEng3;
            m_state.ThrottleEng4 = Data->ThrottleEng4;
            m_state.TimeFactor = static_cast<int>(Data->TimeFactor);
            m_state.Title = Data->Title;
            m_state.TotalFuelCapacity = Data->TotalFuelCapacity;
            m_state.Squawk = Data->Squawk;
            m_state.Type = atcName(QString::fromUtf8(Data->Type));
            m_state.Vario = Data->Vario*60;
            emit fireSimVariableEvent(m_state);
            break;
        }
#ifdef SIMCONNECT_MSFS2024_CAMERA
        case static_cast<DWORD>(REQUEST_ID::CAMERA_STATE):
        {
            // Cockpit, outside, drone and showcase views ; others are the menus, the world map, the hangar...
            const DWORD State = data->dwData;
            m_cameraInFlight = ((State >= 2) && (State <= 8)) || ((State >= 15) && (State <= 18)) ||
                               ((State >= 20) && (State <= 26));
            break;
        }
#endif
        default:
        {
            if (data->dwRequestID >= static_cast<DWORD>(REQUEST_ID::AI_UPDATE))
            {
#ifdef FFS_DEBUG
                m_log.log("SCManager : OnRecvSimObjectData AIUpdate ObjectID = " + QString::number(data->dwRequestID-static_cast<DWORD>(REQUEST_ID::AI_UPDATE)), Qt::darkBlue,LEVEL_VERBOSE);
#endif
                AIUpdateStruct* Data =  reinterpret_cast<AIUpdateStruct*>(&data->dwData);
                CAircraftState AIData;
                AIData.Altitude = Data->AvionAltitude;
                AIData.GroundAltitude = Data->SolAltitude;
                AIData.Longitude = Data->Longitude;
                AIData.Latitude = Data->Latitude;
                if (m_version.Major == 12) AIData.StaticCGHeight = Data->StaticCGHeight;
                emit fireSimAIUpdated(AIData,data->dwObjectID);
            }
            else
            {
                SimEvent Event;
                Event.Data = static_cast<int>(data->dwData);
                switch (data->dwRequestID)
                {
                    case static_cast<DWORD>(REQUEST_ID::PARKING_BRAKE):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::PARKING_BRAKE;
                        m_state.ParkingBrake=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::ALTIMETER_SETTING):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::ALTIMETER_SETTING;
                        m_state.AltimeterSetting=Event.Data;
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::BEACON_LIGHT):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::BEACON_LIGHT;
                        m_state.BeaconLight=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::CRASH):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::CRASH;
                        m_state.Crash=static_cast<bool>(Event.Data==11);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::FLAPS_HANDLE_INDEX):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::FLAPS_HANDLE_INDEX;
                        m_state.FlapsIndex=Event.Data;
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::FLAPS_HANDLE_PERCENT):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::FLAPS_HANDLE_PERCENT;
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::GEAR_HANDLE_POSITION):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::GEAR_HANDLE_POSITION;
                        m_state.GearPos=Event.Data;
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::LANDING_LIGHT):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::LANDING_LIGHT;
                        m_state.LandingLight=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::NAV_LIGHT):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::NAV_LIGHT;
                        m_state.NavLight=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::ON_GROUND):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::ON_GROUND;
                        m_state.OnGround=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::OVERSPEED):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::OVERSPEED;
                        m_state.OverSpeed=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::PUSHBACK):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::PUSHBACK;
                        m_state.Pushback=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::RECOGNITION_LIGHT):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::RECOGNITION_LIGHT;
                        m_state.RecoLight=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::SLEW):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::SLEW_ON;
                        m_state.Slew=static_cast<bool>(Event.Data);
                        break;
                    }
                    case static_cast<DWORD>(REQUEST_ID::SMOKE_ENABLE):
                    {
                        Event.Evt_Id = SIM_EVENT_ID::SMOKE_ENABLE;
                        m_state.Smoke=static_cast<bool>(Event.Data);
                        break;
                    }
                    default:
                    {
                        Event.Evt_Id = SIM_EVENT_ID::UNUSED;
                        break;
                    }
                }
                emit fireSimEvent(Event);
            }
            break;
        }
    }
}

///
/// \brief CSCManager::OnRecvEventFrame
/// \param data
///
void CSCManager::OnRecvEventFrame(SIMCONNECT_RECV_EVENT_FRAME* data)
{
    emit fireSimEventFrame(data->fFrameRate, data->fSimSpeed);
#ifdef SIMCONNECT_MSFS2024_CAMERA
    requestCamera();
#endif
}

///
/// \brief CSCManager::OnRecvEventObjectAddremove
/// \param data
///
void CSCManager::OnRecvEventObjectAddremove(SIMCONNECT_RECV_EVENT_OBJECT_ADDREMOVE* data)
{
    switch(data->uEventID)
    {
        case static_cast<DWORD>(EVENT_ID::ADDED_AIRCRAFT):
        {
#ifdef FFS_DEBUG
            m_log.log("SCManager : Object as been created type = " + QString::number(data->eObjType)
                    + tr(" with n°") + QString::number(data->dwData)
                   ,Qt::darkBlue,LEVEL_NORMAL);
#endif
            break;
        }
        case static_cast<DWORD>(EVENT_ID::REMOVED_AIRCRAFT):
        {
#ifdef FFS_DEBUG
            m_log.log("SCManager : Object as been removed type = " + QString::number(data->eObjType)
                    + " with n°" + QString::number(data->dwData)
                   ,Qt::darkBlue,LEVEL_NORMAL);
#endif
            emit fireSimAIRemoved(data->dwData);
            break;
        }
    }
}

///
/// \brief CSCManager::OnRecvAssignedObjectId
/// \param data
///
void CSCManager::OnRecvAssignedObjectId(SIMCONNECT_RECV_ASSIGNED_OBJECT_ID* data)
{
    if (m_AIProcess.contains(data->dwRequestID))
    {
        // Removed before the signal : a slot may add or remove requests
        const QString Tail = m_AIProcess.take(data->dwRequestID);
#ifdef FFS_DEBUG
        m_log.log("SCManager : Receive SIMCONNECT_RECV_ASSIGNED_OBJECT_ID Request = " + QString::number(data->dwRequestID) +
                   " , Name = " + Tail +
                   " , Object_ID = " + QString::number(data->dwObjectID),
                   Qt::darkBlue,LEVEL_NORMAL);
#endif
        SimConnect_AIReleaseControl(m_hSimConnect,data->dwObjectID, static_cast<SIMCONNECT_DATA_REQUEST_ID>(REQUEST_ID::AI_RELEASE));
        trace("SimConnect_AIReleaseControl");
        /*SimConnect_TransmitClientEvent(m_hSimConnect ,data->dwObjectID, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_ATTITUDE), 1,SIMCONNECT_GROUP_PRIORITY_HIGHEST, SIMCONNECT_EVENT_FLAG_GROUPID_IS_PRIORITY);
        trace("SimConnect_TransmitClientEvent");
        SimConnect_TransmitClientEvent(m_hSimConnect ,data->dwObjectID, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_LATLONG), 1,SIMCONNECT_GROUP_PRIORITY_HIGHEST, SIMCONNECT_EVENT_FLAG_GROUPID_IS_PRIORITY);
        trace("SimConnect_TransmitClientEvent");
        SimConnect_TransmitClientEvent(m_hSimConnect ,data->dwObjectID, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_ALTITUDE), 1,SIMCONNECT_GROUP_PRIORITY_HIGHEST, SIMCONNECT_EVENT_FLAG_GROUPID_IS_PRIORITY);
        trace("SimConnect_TransmitClientEvent");*/
        emit fireSimAICreated(Tail,data->dwObjectID);
        SimConnect_RequestDataOnSimObject(m_hSimConnect, static_cast<SIMCONNECT_DATA_REQUEST_ID>(static_cast<uint>(REQUEST_ID::AI_UPDATE) + data->dwObjectID),DEFINITION_ID::AI_UPDATE,data->dwObjectID,SIMCONNECT_PERIOD_SIM_FRAME,SIMCONNECT_DATA_REQUEST_FLAG_DEFAULT,0,0,0);
        trace("SimConnect_RequestDataOnSimObject");
    }
    else
    {
        m_log.log("SCManager : " + tr("Receive SIMCONNECT_RECV_ASSIGNED_OBJECT_ID with unknown request ID  = ") + QString::number(data->dwRequestID), Qt::darkMagenta);
    }
}

///
/// \brief CSCManager::sendScrollingText
/// \param pMessage
///
void CSCManager::sendScrollingText(const QString& pMessage)
{
    if(m_connected)
    {
        m_messageBuffer.append(pMessage);
        if (m_messageBuffer.count()<2) sendText(pMessage);
    }
}

///
/// \brief CSCManager::sendText
/// \param pMessage
///
void CSCManager::sendText(const QString &pMessage)
{
    if(m_connected)
    {
        QByteArray array = pMessage.toLocal8Bit();
        // Size in bytes of the local 8 bit string, null terminator included
        HRESULT result = SimConnect_Text(m_hSimConnect,SIMCONNECT_TEXT_TYPE_SCROLL_WHITE,m_timeToScroll,static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::TEXT_SCROLL), static_cast<DWORD>(array.size()+1),array.data());
        trace("SimConnect_Text");
        if (result < 0)
        {
            m_log.log("SCManager: " + tr("Send Text Failed"),Qt::darkMagenta);
        }
    }
}

///
/// \brief CSCManager::createAI
/// \param pAircraft
/// \param pTail
/// \param pData
/// \param pNonAIObject
/// \return
///
bool CSCManager::createAI(AIResol &pAircraft, const QString &pTail, const CAircraftState &pData,bool pNonAIObject)
{
    if (m_connected)
    {
#ifdef FFS_DEBUG
        m_log.log("SCManager : Create_AI Title = "+ pAircraft.title() + tr(" ; Tail = ")+pTail + " ; NonAIObject=" + QString::number(pNonAIObject), Qt::darkBlue,LEVEL_NORMAL);
#endif
        SIMCONNECT_DATA_INITPOSITION data;
        data.Altitude = pData.Altitude;
        data.Latitude = pData.Latitude;
        data.Longitude = pData.Longitude;
        data.Heading = pData.Heading;
        data.Pitch = pData.Pitch;
        data.Bank = pData.Bank;
        data.OnGround = pData.OnGround;
        data.Airspeed = static_cast<unsigned long>(pData.IASSpeed);
        // Monotonic request ID: an ID still waiting for its object must not be reused
        const quint32 index = m_nextAIRequest;
        if (++m_nextAIRequest >= static_cast<quint32>(REQUEST_ID::AI_UPDATE))
            m_nextAIRequest = static_cast<quint32>(REQUEST_ID::AI_CREATE);
        m_AIProcess.insert(index,pTail);
        HRESULT result;
#ifdef SIMCONNECT_MSFS2024
        // MSFS 2024 : the livery listed with the title is kept in the path of the resolution
        if (getVersion() == SIM_VERSION::FS2024)
        {
            if (!pNonAIObject)
            {
                result = SimConnect_AICreateNonATCAircraft_EX1(m_hSimConnect,
                                                               pAircraft.title().toUtf8().constData(),
                                                               pAircraft.path().toUtf8().constData(),
                                                               pTail.toStdString().c_str(),
                                                               data,
                                                               static_cast<SIMCONNECT_DATA_REQUEST_ID>(index));
                trace("SimConnect_AICreateNonATCAircraft_EX1");
            }
            else
            {
                result = SimConnect_AICreateSimulatedObject_EX1(m_hSimConnect,
                                                                pAircraft.title().toUtf8().constData(),
                                                                pAircraft.path().toUtf8().constData(),
                                                                data,
                                                                static_cast<SIMCONNECT_DATA_REQUEST_ID>(index));
                trace("SimConnect_AICreateSimulatedObject_EX1");
            }
            return result>=0;
        }
#endif
        if (!pNonAIObject)
        {
            result = SimConnect_AICreateNonATCAircraft(m_hSimConnect,
                                                        pAircraft.title().toUtf8().constData(),
                                                        pTail.toStdString().c_str(),
                                                        data,
                                                        static_cast<SIMCONNECT_DATA_REQUEST_ID>(index));
            trace("SimConnect_AICreateNonATCAircraft");
        }
        else
        {
            result = SimConnect_AICreateSimulatedObject(m_hSimConnect,
                                                           pAircraft.title().toUtf8().constData(),
                                                           data,
                                                           static_cast<SIMCONNECT_DATA_REQUEST_ID>(index));
            trace("SimConnect_AICreateSimulatedObject");
        }
        if (result>=0) return true;
    }
    return false;
}

///
/// \brief CSCManager::removeAI
/// \param pObjectID
/// \return
///
bool CSCManager::removeAI(uint& pObjectID)
{
#ifdef FFS_DEBUG
    m_log.log("SCManager : removeAI called object ID = " + QString::number(pObjectID), Qt::darkBlue,LEVEL_NORMAL);
#endif
    if (m_connected)
    {
        SimConnect_AIRemoveObject(m_hSimConnect,pObjectID,static_cast<SIMCONNECT_DATA_REQUEST_ID>((static_cast<uint>(REQUEST_ID::AI_UPDATE) + pObjectID)));
        pObjectID = 0;
        trace("SimConnect_AIRemoveObject");
        return true;
    }
    m_log.log("SCManager : " + tr("Delete Aircrfaft failed"),Qt::darkMagenta);
    return false;
}

///
/// \brief CSCManager::updateAI
/// \param pObjectID
/// \param pData
/// \return
///
bool CSCManager::updateAI(uint pObjectID, const CAircraftState& pData)
{
#ifdef FFS_DEBUG
    m_log.log("SCManager : updateAI called", Qt::darkBlue,LEVEL_VERBOSE);
#endif
    if (m_connected && (pObjectID>0))
    {
        AIMoveStruct MoveData;
        MoveData.AileronPos = pData.AileronPos;
        MoveData.Altitude = pData.Altitude;
        MoveData.Bank = pData.Bank;
        MoveData.BeaconLight = pData.BeaconLight;
        MoveData.Door1Pos = pData.Door1Pos;
        MoveData.Door2Pos = pData.Door2Pos;
        MoveData.Door3Pos = pData.Door3Pos;
        MoveData.Door4Pos = pData.Door4Pos;
        MoveData.ElevatorPos = pData.ElevatorPos;
        MoveData.FlapsIndex = pData.FlapsIndex;
        MoveData.GearPos = pData.GearPos;
        MoveData.Heading = pData.Heading;
        MoveData.LandingLight = pData.LandingLight;
        MoveData.Latitude = pData.Latitude;
        MoveData.Longitude = pData.Longitude;
        MoveData.NavLight = pData.NavLight;
        MoveData.ParkingBrakePos = pData.ParkingBrakePos;
        MoveData.Pitch = pData.Pitch;
        MoveData.RecoLight = pData.RecoLight;
        MoveData.RudderPos = pData.RudderPos;
        MoveData.Smoke = pData.Smoke;
        MoveData.SpoilerPos = pData.SpoilerPos;
        MoveData.Squawk = pData.Squawk;
        MoveData.StateEng1 = pData.StateEng1;
        MoveData.StateEng2 = pData.StateEng2;
        MoveData.StateEng3 = pData.StateEng3;
        MoveData.StateEng4 = pData.StateEng4;
        MoveData.StrobeLight = pData.StrobeLight;
        MoveData.ThrottleEng1 = pData.ThrottleEng1;
        MoveData.ThrottleEng2 = pData.ThrottleEng2;
        MoveData.ThrottleEng3 = pData.ThrottleEng3;
        MoveData.ThrottleEng4 = pData.ThrottleEng4;
        SimConnect_SetDataOnSimObject(m_hSimConnect,
            static_cast<SIMCONNECT_DATA_DEFINITION_ID>(DEFINITION_ID::AI_MOVE),
            pObjectID,
            SIMCONNECT_DATA_SET_FLAG_DEFAULT,
            0,
            sizeof(AIMoveStruct),
            &MoveData);
        trace("SimConnect_SetDataOnSimObject");
        return true;
    }
    return false;
}

///
/// \brief CSCManager::freezeAI
/// \param pObjectID
/// \param pState
///
void CSCManager::freezeAI(uint pObjectID, bool pState)
{
#ifdef FFS_DEBUG
    m_log.log("SCManager : freezeAI called", Qt::darkBlue,LEVEL_VERBOSE);
#endif
    if (m_connected && (pObjectID > 0))
    {
        if (pState)
        {
            /*SimConnect_TransmitClientEvent(m_hSimConnect ,pObjectID, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_LATLONG), 1,SIMCONNECT_GROUP_PRIORITY_HIGHEST, SIMCONNECT_EVENT_FLAG_GROUPID_IS_PRIORITY);
            trace("SimConnect_TransmitClientEvent");
            SimConnect_TransmitClientEvent(m_hSimConnect ,pObjectID, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_ALTITUDE), 1,SIMCONNECT_GROUP_PRIORITY_HIGHEST, SIMCONNECT_EVENT_FLAG_GROUPID_IS_PRIORITY);
            trace("SimConnect_TransmitClientEvent");*/
        }
        else
        {
            /*SimConnect_TransmitClientEvent(m_hSimConnect ,pObjectID, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_LATLONG), 0,SIMCONNECT_GROUP_PRIORITY_HIGHEST, SIMCONNECT_EVENT_FLAG_GROUPID_IS_PRIORITY);
            trace("SimConnect_TransmitClientEvent");
            SimConnect_TransmitClientEvent(m_hSimConnect ,pObjectID, static_cast<SIMCONNECT_CLIENT_EVENT_ID>(EVENT_ID::FREEZE_ALTITUDE), 0,SIMCONNECT_GROUP_PRIORITY_HIGHEST, SIMCONNECT_EVENT_FLAG_GROUPID_IS_PRIORITY);
            trace("SimConnect_TransmitClientEvent");*/
        }
    }

}

///
/// \brief CSCManager::trace
/// \param pMessage
///
void CSCManager::trace(const QString &pMessage)
{
    DWORD id;
    SimConnect_GetLastSentPacketID(m_hSimConnect,&id);
    m_record.insert(id,pMessage);
    if (m_record.count()>100)
    {
        m_record.erase(m_record.begin());
    }
}
