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
** Peer.Requests.cpp is part of FF2Play project
**
** This class purpose a dialog interface to manage account profils
** to connect severals FFS2Play networks servers
****************************************************************************/

#include "net/peer.h"
#include <QBuffer>

///
/// \brief CPeer::send
/// \param pOutput
///
void CPeer::send(const QByteArray &pOutput)
{
    //select remote or local mode
    QHostAddress Host = m_EP;
    if (Host.isNull() && !m_candidates.isEmpty())
    {
        // no answer yet : probe each address of the peer in turn
        if (m_sel_iplocal >= m_candidates.count()) m_sel_iplocal = 0;
        Host = m_candidates[m_sel_iplocal++];
    }
    // UDP : reply port, learnt from the peer's datagrams when its router rewrites the port (suite sheet 0009)
    QNetworkDatagram Output(pOutput,Host, m_replyPort);

    if (m_PeerMode==UDP)
            m_UDPServer->send(Output);
    else
    {
        if (m_TCPClient==nullptr)
        {
            // Create new TCP Client socket in case of caller mode (TCP_CLIENT)
            if (m_PeerMode==TCP_CLIENT)
            {
#ifdef FFS_DEBUG
                m_log.log("Peer [" + m_callSign + "] : Creating TCPClient socket",Qt::darkBlue,LEVEL_NORMAL);
#endif
                m_TCPClient = new TCPClient(this);
                m_TCPClient->connectToHost(m_EP, m_port);
                connect(m_TCPClient, &TCPClient::fireIncomingData, this, &CPeer::OnReceiveMessage);
                connect(m_TCPClient, &TCPClient::fireDisconnected, this, &CPeer::OnTCPClientDisconnected);
            }
        }
        else m_TCPClient->send(Output);
    }
}

///
/// \brief CPeer::sendChat
/// \param pMessage
///
void CPeer::sendChat(const QString &pMessage)
{
    QString Message=pMessage;
    if (!m_onLine) return;
    QByteArray Data;
    QDataStream stream(&Data,QIODevice::WriteOnly);
    if (Message.length()>255)
    {
        Message=Message.left(255);
    }
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << static_cast<quint8>(Protocol::CHAT);
    StringToStream(stream,pMessage);
    send(Data);
}

///
/// \brief CPeer::sendPing
///
void CPeer::sendPing()
{
    m_lastPing = Now();
    QByteArray Data;
    QDataStream stream(&Data,QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << static_cast<quint8>(Protocol::PING);
    send(Data);
    m_counter++;
#ifdef FFS_DEBUG
    // never answered : addresses probed and port, every minute (heartbeat 5 s)
    if ((!m_onLine) && (m_counter % 12 == 3))
    {
        QStringList Addresses;
        for (const QHostAddress& Candidate : std::as_const(m_candidates)) Addresses << Candidate.toString();
        m_log.log("Peer [" + m_callSign + "] : no answer to " + QString::number(m_counter) + " pings sent to " +
                   Addresses.join(" / ") + " port " + QString::number(m_replyPort),Qt::darkBlue,LEVEL_NORMAL);
    }
#endif
    if ((m_counter > 2) && m_onLine)
    {
#ifdef FFS_DEBUG
        if (m_counter > 2)
            m_log.log("Peer [" + m_callSign + "] : go offline = Timeout",Qt::darkBlue,LEVEL_NORMAL);
        else
            m_log.log("Peer [" + m_callSign + "] : go offline = Diconnected",Qt::darkBlue,LEVEL_NORMAL);
#endif
        m_onLine = false;
        m_version = 0;
        // probe again every address of the peer
        if ((m_PeerMode == UDP) && (m_candidates.count() > 1)) m_EP.clear();
        // its router may give another port next time : learnt again from its next datagram
        m_replyPort = m_port;
        m_miniPing = milliseconds(1000);
        m_trajectory.reset();
        spawnAI(false);
    }
}

///
/// \brief CPeer::sendPong
/// \param pTime
///
void CPeer::sendPong(const datetime& pTime)
{
    QByteArray Data;
    QDataStream stream(&Data,QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << static_cast<quint8>(Protocol::PONG);
    stream << static_cast<quint64>(toTimeStamp(pTime));
    send(Data);
}

///
/// \brief CPeer::sendVersion
///
void CPeer::sendVersion()
{
    QByteArray Data;
    QDataStream stream(&Data,QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << static_cast<quint8>(Protocol::VERSION);
    stream << PROTO_VERSION;
    StringToStream(stream,m_sendData.title());
    StringToStream(stream,m_sendData.type());
    StringToStream(stream,m_sendData.model());
    StringToStream(stream,m_sendData.category());
    send(Data);
}

///
/// \brief CPeer::requestVersion
///
void CPeer::requestVersion()
{
    QByteArray Data;
    QDataStream stream(&Data,QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << static_cast<quint8>(Protocol::REQ_VERSION);
    send(Data);
}

///
/// \brief CPeer::sendData
///
void CPeer::sendData()
{
    QByteArray Data;
    QDataStream stream(&Data,QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << static_cast<quint8>(Protocol::DATA);
    if (m_counter_Out == 255) m_counter_Out = 0;
    else m_counter_Out++;
    stream << m_counter_Out;
    ProtobufToStream(stream,m_sendData);
    send(Data);
}
