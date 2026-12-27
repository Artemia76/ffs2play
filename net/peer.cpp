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
** Peer.cpp is part of FF2Play project
**
** This class purpose a dialog interface to manage account profils
** to connect severals FFS2Play networks servers
****************************************************************************/

#include "net/peer.h"

namespace
{
    /// Every peer, to find the ones sharing an address (sharesAddress) ; peers live in the main thread
    QList<const CPeer*>& peers()
    {
        // Never destroyed : a peer may still be destroyed after the static objects, when the program exits
        static QList<const CPeer*>* const Peers = new QList<const CPeer*>;
        return *Peers;
    }
}

///
/// \brief CPeer::CPeer
/// \param pServer
/// \param pExternalIP public IPv4 (may be null)
/// \param pExternalIP6 public IPv6 (may be null)
/// \param pPort
/// \param pCallSign
/// \param pDisabled
/// \param pLocal
/// \param pInternalIP
/// \param pParent
/// \param pP2PRate
/// \param pP2PRadius
///
CPeer::CPeer(UDPServer* pUDPServer,
        TCPServer* pTCPServer,
        QHostAddress pExternalIP,
        QHostAddress pExternalIP6,
        quint16 pPort,
        QString pCallSign,
        bool pDisabled,
        bool pLocal,
        const QVector<QHostAddress>* pInternalIP,
        QObject *pParent,
        int pP2PRate,
        int pP2PRadius,
        QString pTeam,
        bool pEnforceTCP) : QObject(pParent),
            CallSign(m_callSign),
            Disabled(m_disabled)
{
    m_callSign = pCallSign;
    m_UDPServer = pUDPServer;
    m_TCPServer = pTCPServer;
    m_externalIP = pExternalIP;
    m_externalIP6 = pExternalIP6;
    if (pInternalIP != nullptr)
    {
        m_internalIP = *pInternalIP;
    }
    m_port = pPort;
    peers().append(this);
    m_local = pLocal;
    // addresses probed in turn until the peer answers (contract p2p-peer.md)
    if (!m_externalIP6.isNull()) m_candidates.append(m_externalIP6);
    if (m_local) m_candidates.append(m_internalIP);
    else if (!m_externalIP.isNull()) m_candidates.append(m_externalIP);
    m_EP.clear();
    if (m_candidates.count() == 1) m_EP = m_candidates.first();
    m_disabled = true;
    m_sel_iplocal = 0;
    m_trySimpleAI = false;
    Disable(pDisabled);
    m_visible = false;
    m_spawnable = false;
    m_blockData = false;
    m_team = pTeam;
    P2PRadius = pP2PRadius;
    P2PRate = pP2PRate;
    m_TCPClient=nullptr;
    m_EnforceTCP=pEnforceTCP;
    if (!m_EnforceTCP)
    {
        m_PeerMode = UDP;
    }
    else
    {
        m_PeerMode = TCP_CLIENT;
        // TCP needs one address : IPv6 if both peers have it, else IPv4
        if (m_EP.isNull() && !m_candidates.isEmpty()) m_EP = m_candidates.first();
    }
    connect(&m_heartBeat, &QTimer::timeout, this, &CPeer::OnHeartBeat);
    connect(&m_timerCreateAI, &QTimer::timeout, this, &CPeer::OnTimerCreateAI);
    connect(m_TCPServer, &TCPServer::fireNewConnexion, this, &CPeer::OnNewTCPConnection);
}

///
/// \brief CPeer::isCandidate
/// \param pAddress
/// \return true if pAddress is one of the peer addresses
///
bool CPeer::isCandidate(const QHostAddress& pAddress) const
{
    for (const QHostAddress& Candidate : m_candidates)
    {
        // tolerant comparison : the dual stack socket gives IPv4 senders as ::ffff:a.b.c.d
        if (Candidate.isEqual(pAddress)) return true;
    }
    return false;
}

///
/// \brief CPeer::announcedPort
/// \param pAddress one of the peer addresses
/// \return
///
quint16 CPeer::announcedPort(const QHostAddress& pAddress) const
{
    // the router changes the port for IPv4 only, and not between two players of the same LAN
    if ((m_extPort != 0) && !m_local && !m_externalIP.isNull() && m_externalIP.isEqual(pAddress)) return m_extPort;
    return m_port;
}

///
/// \brief CPeer::replyPort
/// \param pAddress one of the peer addresses
/// \return
///
quint16 CPeer::replyPort(const QHostAddress& pAddress) const
{
    return m_learntPorts.value(normalized(pAddress), announcedPort(pAddress));
}

///
/// \brief CPeer::setExtPort
/// \param pPort public UDP port, 0 if unknown
///
void CPeer::setExtPort(quint16 pPort)
{
    if (pPort == m_extPort) return;
    m_extPort = pPort;
    // once online, a port learnt from the datagrams stays in use : it works, and it follows the next datagram
    if (!m_onLine) m_learntPorts.clear();
}

///
/// \brief CPeer::isPortOfAnotherPeer
/// \param pAddress
/// \param pPort
/// \return true if another peer has pAddress and uses pPort
///
bool CPeer::isPortOfAnotherPeer(const QHostAddress& pAddress, quint16 pPort) const
{
    for (const CPeer* Peer : std::as_const(peers()))
    {
        if ((Peer != this) && ((Peer->announcedPort(pAddress) == pPort) || (Peer->replyPort(pAddress) == pPort))
            && Peer->isCandidate(pAddress)) return true;
    }
    return false;
}

///
/// \brief CPeer::sharesAddress
/// \param pAddress
/// \return true if another peer has pAddress among its addresses
///
bool CPeer::sharesAddress(const QHostAddress& pAddress) const
{
    for (const CPeer* Peer : std::as_const(peers()))
    {
        if ((Peer != this) && Peer->isCandidate(pAddress)) return true;
    }
    return false;
}

///
/// \brief CPeer::normalized
/// \param pAddress
/// \return IPv4-mapped IPv6 address converted to IPv4
///
QHostAddress CPeer::normalized(const QHostAddress& pAddress)
{
    bool IsIPv4 = false;
    const quint32 IPv4 = pAddress.toIPv4Address(&IsIPv4);
    return IsIPv4 ? QHostAddress(IPv4) : pAddress;
}

///
/// \brief CPeer::~CPeer
///
CPeer::~CPeer()
{
    peers().removeOne(this);
    disconnect(&m_heartBeat, &QTimer::timeout, this, &CPeer::OnHeartBeat);
    disconnect(&m_timerCreateAI, &QTimer::timeout, this, &CPeer::OnTimerCreateAI);
    if (m_TCPClient!=nullptr)
    {
       disconnect(m_TCPClient, &TCPClient::fireIncomingData, this, &CPeer::OnReceiveMessage);
       disconnect(m_TCPClient, &TCPClient::fireDisconnected, this, &CPeer::OnTCPClientDisconnected);
       m_TCPClient=nullptr;
    }
    Stop();
}
void CPeer::Disable(bool pFlag)
{
    if (m_disabled == pFlag) return;
    else
    {
        if (pFlag) Stop();
        else Start();
    }
}

///
/// \brief CPeer::Start
///
void CPeer::Start()
{
    if (!m_disabled) return;
    connect(m_UDPServer, &UDPServer::fireIncomingData, this, &CPeer::OnReceiveMessage);
    connect(&m_simManager, &simbasemanager::fireSimEvent, this, &CPeer::OnSimEvent);
    connect(&m_simManager, &simbasemanager::fireSimVariableEvent, this, &CPeer::OnSimStateChange);
    connect(&m_simManager, &simbasemanager::fireSimEventFrame, this, &CPeer::OnSimEventFrame);
    connect(&m_simManager, &simbasemanager::fireSimAICreated, this, &CPeer::OnSimAICreated);
    connect(&m_simManager, &simbasemanager::fireSimAIUpdated, this, &CPeer::OnSimAIUpdated);
    connect(&m_simManager, &simbasemanager::fireSimAIRemoved, this, &CPeer::OnSimAIRemoved);
    connect(&m_simManager, &simbasemanager::closed, this, &CPeer::OnSimClosed);
    m_heartBeat.start(5000);
    m_lastData = Now();
    m_lastStateEvent = m_lastData;
    m_counter = 0;
    m_counter_In = 0;
    m_counter_Out = 0;
    m_distance = -1;
    m_onLine = false;
    m_versionPending = false;
    m_sendInterval = milliseconds(5000);
    m_ecart = 0;
    m_objectID = 0;
    m_version = 0;
    m_spawned = 0;
    //m_Refresh = false;
    m_clock.reset();
    //m_PredictiveTime = 1000;
    m_settings.beginGroup("P2P");
    if (m_settings.value("P2PInfoEnable", true).toBool())
    {
        if (m_simManager.getVersion()!=SimConnector::SIM_VERSION::XPLANE)
            m_simManager.sendScrollingText(CallSign + tr(" is connected on P2P Network"));
    }
    m_settings.endGroup();
    m_disabled = false;
    m_trajectory.reset();
}

///
/// \brief CPeer::Stop
///
void CPeer::Stop()
{
    if (m_disabled) return;
    spawnAI(false);
    m_heartBeat.stop();
    disconnect(m_UDPServer, &UDPServer::fireIncomingData, this, &CPeer::OnReceiveMessage);
    disconnect(&m_simManager, &simbasemanager::fireSimEvent, this, &CPeer::OnSimEvent);
    disconnect(&m_simManager, &simbasemanager::fireSimVariableEvent, this, &CPeer::OnSimStateChange);
    disconnect(&m_simManager, &simbasemanager::fireSimEventFrame, this, &CPeer::OnSimEventFrame);
    disconnect(&m_simManager, &simbasemanager::fireSimAICreated, this, &CPeer::OnSimAICreated);
    disconnect(&m_simManager, &simbasemanager::fireSimAIUpdated, this, &CPeer::OnSimAIUpdated);
    disconnect(&m_simManager, &simbasemanager::fireSimAIRemoved, this, &CPeer::OnSimAIRemoved);
    disconnect(&m_simManager, &simbasemanager::closed, this, &CPeer::OnSimClosed);
    m_timerCreateAI.stop();

    m_settings.beginGroup("P2P");
    if (m_settings.value("P2PInfoEnable", true).toBool())
    {
        if (m_simManager.getVersion()!=SimConnector::SIM_VERSION::XPLANE)
            m_simManager.sendScrollingText(CallSign + tr(" leave from P2P Network"));
    }
    m_settings.endGroup();
    m_disabled = true;
    m_spawned = 0;
    m_PeerMode = UDP;
}

///
/// \brief CPeer::spawnAI
/// \param pFlag
///
void CPeer::spawnAI(bool pFlag)
{
    if (pFlag && (m_objectID == 0) && (m_spawned == 0))
    {
#ifdef FFS_DEBUG
        m_log.log("Peer [" + m_callSign + "] : Local request for Title solve = " + m_data.Title +
                " , Model = " + m_data.Model ,
                Qt::darkBlue,LEVEL_NORMAL);
#endif
        m_AIResolution = m_AIMapping.SolveTitle(m_data.Title,m_data.Model, m_data.Type);
        m_spawned = 2;
        createAI();
    }
    if ((!pFlag) && (m_spawned > 0))
    {
        m_spawned = 0;
        m_timerCreateAI.stop();
        if (m_objectID != 0)
        {
            if (m_simManager.removeAI(m_objectID))
            {
#ifdef FFS_DEBUG
                m_log.log("Peer [" + m_callSign + "] : Remove aircraft", Qt::darkBlue,LEVEL_NORMAL);
#endif
            }
            else m_log.log("Peer [" + m_callSign + "] : Error during removing of the aircraft", Qt::darkMagenta);
        }
    }
}

///
/// \brief CPeer::createAI
///
void CPeer::createAI()
{
    if (m_spawned == 2)
    {
        if (m_objectID != 0)
        {
            m_simManager.removeAI(m_objectID);
        }
        if (m_callSign.length()>12) m_tail = m_callSign.left(12);
        else m_tail = m_callSign;
        if (m_data.Category == "Helicopter") m_trySimpleAI = true;
        m_timerCreateAI.start(5000);
#ifdef FFS_DEBUG
        m_log.log("Peer [" + m_callSign + "] : Requesting creation of aircraft with Title = " + m_AIResolution.title()
            + " Model = " + m_AIResolution.model()
            , Qt::darkBlue,LEVEL_NORMAL);
#endif
        m_simManager.createAI(m_AIResolution, m_tail,m_data, m_trySimpleAI);
    }
}

///
/// \brief CPeer::trajectoryPoint
/// \param pState
/// \return position and attitude of pState
///
TrajectoryPoint CPeer::trajectoryPoint(const CAircraftState& pState)
{
    TrajectoryPoint Point;
    Point.Altitude = pState.Altitude;
    Point.Latitude = pState.Latitude;
    Point.Longitude = pState.Longitude;
    Point.Heading = pState.Heading;
    Point.Pitch = pState.Pitch;
    Point.Bank = pState.Bank;
    Point.GroundSpeed = pState.GroundSpeed;
    Point.VerticalSpeed = pState.Vario;
    return Point;
}

///
/// \brief CPeer::usesPrediction
/// Read each time : the simulator may be changed while the peer is connected
/// \return false with X-Plane and FlightGear, which get the raw positions
///
bool CPeer::usesPrediction()
{
    return m_simManager.getType() == SIM_TYPE::FSX;
}

///
/// \brief CPeer::refreshData
///
void CPeer::refreshData()
{
    if (!usesPrediction())
    {
        m_AIData = m_data;
        if (m_spawned >= 5)
        {
            m_spawned = 7;
            m_simManager.updateAI(m_objectID, m_AIData);
        }
        return;
    }
    if ((m_objectID == 0) || (m_version != PROTO_VERSION)) return;
    // if it is the first update, we initialize datas with raw position
    if (m_spawned == 5)
    {
        m_AIData = m_data;
        m_simManager.freezeAI(m_objectID, m_data.OnGround);
        m_trajectory.start(trajectoryPoint(m_data), steady_clock::now());
        m_spawned=6;
    }
    // We have fresh data and are ready to compute extrapolation
    if (m_spawned >=6)
    {
        m_trajectory.retarget(Now(), steady_clock::now());
        m_spawned = 7;
        if (m_data.OnGround != m_oldData.OnGround) m_simManager.freezeAI(m_objectID,m_data.OnGround);
    }
}

///
/// \brief CPeer::updateAI
/// Called at each frame of the simulator
///
void CPeer::updateAI()
{
    if (!usesPrediction())
    {
        return;
    }
    if ((m_objectID != 0) && (m_version == PROTO_VERSION))
    {
        if (m_spawned >=5)
        {
            m_AIData.AileronPos = m_data.AileronPos;
            m_AIData.ElevatorPos = m_data.ElevatorPos;
            m_AIData.RudderPos = m_data.RudderPos;
            m_AIData.SpoilerPos = m_data.SpoilerPos;
            m_AIData.ParkingBrakePos = m_data.ParkingBrakePos;
            m_AIData.Door1Pos = m_data.Door1Pos;
            m_AIData.Door2Pos = m_data.Door2Pos;
            m_AIData.Door3Pos = m_data.Door3Pos;
            m_AIData.Door4Pos = m_data.Door4Pos;
            m_AIData.StateEng1 = m_data.StateEng1;
            m_AIData.StateEng2 = m_data.StateEng2;
            m_AIData.StateEng3 = m_data.StateEng3;
            m_AIData.StateEng4 = m_data.StateEng4;
            m_AIData.ThrottleEng1 = m_data.ThrottleEng1;
            m_AIData.ThrottleEng2 = m_data.ThrottleEng2;
            m_AIData.ThrottleEng3 = m_data.ThrottleEng3;
            m_AIData.ThrottleEng4 = m_data.ThrottleEng4;
            m_AIData.Squawk = m_data.Squawk;
            m_AIData.GearPos =m_data.GearPos;
            m_AIData.FlapsIndex = m_data.FlapsIndex;
            m_AIData.LandingLight = m_data.LandingLight;
            m_AIData.StrobeLight =m_data.StrobeLight;
            m_AIData.BeaconLight = m_data.BeaconLight;
            m_AIData.NavLight = m_data.NavLight;
            m_AIData.RecoLight = m_data.RecoLight;
            m_AIData.Smoke = m_data.Smoke;
            // If we have enougth data (new + old) we start run interpolation
            if (m_spawned >=7)
            {
                const TrajectoryPoint& Point = m_trajectory.advance(steady_clock::now());
                m_AIData.Altitude = Point.Altitude;
                m_AIData.Latitude = Point.Latitude;
                m_AIData.Longitude = Point.Longitude;
                m_AIData.Heading = Point.Heading;
                m_AIData.Pitch = Point.Pitch;
                m_AIData.Bank = Point.Bank;
            }
            if (m_data.OnGround && (!m_simManager.getOption(DisableAltCorr)))
            {
                // Mise à jour de l'altitude sol de référence
                m_old_GND_AI = m_AISimData.GroundAltitude;
                // MSFS 2024 lists no height for its models : the AI gives its own
                const double CGHeight = (m_AIResolution.cgHeight() == 0.0) ? m_AISimData.StaticCGHeight : m_AIResolution.cgHeight();
                m_AIData.Altitude = m_AISimData.GroundAltitude + CGHeight;
                m_trajectory.setAltitude(m_AIData.Altitude);
            }
            if (m_spawned >= 7)
            {
                m_simManager.updateAI(m_objectID, m_AIData);
            }
        }
    }
}

///
/// \brief CPeer::resetAI
///
void CPeer::resetAI()
{
    if (m_spawned >=3)
    {
        spawnAI(false);
    }
}

///
/// \brief CPeer::GetSignal
/// \return
///
int CPeer::GetSignal()
{
    if (m_disabled) return 4;
    else if (m_onLine)
    {
        int latence = static_cast<int>(m_latence.count());
        if (latence < 200) return 3;
        else if ((latence >= 200) && (latence < 500)) return 2;
        else return 1;
    }
    else return 0;
}

void CPeer::SetTxRate(int pTxRate)
{
    P2PRate = pTxRate;
}

void CPeer::SetAIRadius(int pAIRadius)
{
    P2PRadius = pAIRadius;
}

PeerConnexionState CPeer::GetConnexionState ()
{
    PeerConnexionState State;
    State.IP = m_EP;
    State.Port = ((m_PeerMode == UDP) && !m_EP.isNull()) ? replyPort(m_EP) : m_port;
    State.Ping = m_latence.count();
    State.RcvCnt = m_counter_In;
    State.SndCnt = m_counter_Out;
    State.Mode = m_PeerMode;
    return State;
}
