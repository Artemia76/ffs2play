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
** stunclient.cpp is part of FF2Play project
**
** Public UDP port of the P2P socket, seen by STUN servers (RFC 8489)
****************************************************************************/

#include "net/stunclient.h"

#include <QHostInfo>
#include <QRandomGenerator>
#include <QtEndian>

namespace
{
    constexpr int       ROUND_MS = 25000;       // shorter than the usual UDP timeout of the routers (30 s and more)
    constexpr int       RETRY_MS = 1000;
    constexpr int       MAX_TRIES = 3;
    constexpr int       MAX_SILENT_ROUNDS = 3;  // rounds without answer before the port is forgotten
    constexpr qsizetype MAX_SERVERS = 4;
    constexpr quint32   MAGIC_COOKIE = 0x2112A442;
    constexpr quint16   BINDING_REQUEST = 0x0001;
    constexpr quint16   BINDING_SUCCESS = 0x0101;
    constexpr quint16   MAPPED_ADDRESS = 0x0001;
    constexpr quint16   XOR_MAPPED_ADDRESS = 0x0020;
    constexpr qsizetype HEADER_SIZE = 20;
    constexpr qsizetype TRANSACTION_SIZE = 12;

    template <typename T> T read(const QByteArray& pData, qsizetype pPos)
    {
        return qFromBigEndian<T>(pData.constData() + pPos);
    }
}

///
/// \brief CStunClient::CStunClient
/// \param pParent
///
CStunClient::CStunClient(QObject* pParent) :
    QObject(pParent),
    m_tries(0),
    m_silentRounds(0),
    m_roundDone(true),
    m_reported(false),
    m_generation(0),
    m_localPort(0),
    m_port(0),
    m_type(NatType::Unknown)
{
    m_roundTimer.setInterval(ROUND_MS);
    m_retryTimer.setInterval(RETRY_MS);
    connect(&m_roundTimer, &QTimer::timeout, this, &CStunClient::beginRound);
    connect(&m_retryTimer, &QTimer::timeout, this, &CStunClient::sendRequests);
}

///
/// \brief CStunClient::start
/// \param pServers "host:port", empty to stop
/// \param pLocalPort port of the P2P socket
///
void CStunClient::start(const QStringList& pServers, quint16 pLocalPort)
{
    stop();
    m_names = pServers;
    m_localPort = pLocalPort;
    for (const QString& Name : pServers)
    {
        const qsizetype Colon = Name.lastIndexOf(':');
        Server Item;
        Item.host = Name.left(Colon).trimmed();
        Item.port = Colon > 0 ? Name.mid(Colon + 1).trimmed().toUShort() : 0;
        if (Item.host.isEmpty() || (Item.port == 0) || (m_servers.count() >= MAX_SERVERS)) continue;
        m_servers.append(Item);
    }
    if (m_servers.isEmpty()) return;
    m_roundTimer.start();
    beginRound();
}

///
/// \brief CStunClient::stop
///
void CStunClient::stop()
{
    ++m_generation;
    m_roundTimer.stop();
    m_retryTimer.stop();
    m_names.clear();
    m_servers.clear();
    m_silentRounds = 0;
    m_roundDone = true;
    m_reported = false;
    m_port = 0;
    m_type = NatType::Unknown;
}

///
/// \brief CStunClient::setLocalPort
/// \param pLocalPort
///
void CStunClient::setLocalPort(quint16 pLocalPort)
{
    const QStringList Names = m_names;
    start(Names, pLocalPort);
}

///
/// \brief CStunClient::beginRound
///
void CStunClient::beginRound()
{
    m_tries = 0;
    m_roundDone = false;
    for (Server& Item : m_servers)
    {
        Item.seen = Endpoint();
        Item.transaction.resize(TRANSACTION_SIZE);
        for (char& Byte : Item.transaction) Byte = static_cast<char>(QRandomGenerator::system()->bounded(256));
    }
    m_retryTimer.start();
    sendRequests();
}

///
/// \brief CStunClient::sendRequests
/// Requests to the servers that did not answer yet
///
void CStunClient::sendRequests()
{
    if (m_tries++ >= MAX_TRIES)
    {
        endRound();
        return;
    }
    for (qsizetype i = 0; i < m_servers.count(); ++i)
    {
        if (m_servers[i].seen.isValid()) continue;
        if (m_servers[i].address.isNull()) resolve(i);
        else request(m_servers[i]);
    }
}

///
/// \brief CStunClient::resolve
/// \param pIndex server whose IPv4 address is looked for (there is no port change to find in IPv6)
///
void CStunClient::resolve(qsizetype pIndex)
{
    const quint32 Generation = m_generation;
    QHostInfo::lookupHost(m_servers[pIndex].host, this, [this, pIndex, Generation](const QHostInfo& pInfo)
    {
        if ((Generation != m_generation) || !m_servers[pIndex].address.isNull()) return;
        const QList<QHostAddress> Addresses = pInfo.addresses();
        for (const QHostAddress& Address : Addresses)
        {
            if (Address.protocol() != QAbstractSocket::IPv4Protocol) continue;
            m_servers[pIndex].address = Address;
            if (!m_roundDone) request(m_servers[pIndex]);
            return;
        }
    });
}

///
/// \brief CStunClient::request
/// \param pServer
///
void CStunClient::request(const Server& pServer)
{
    emit sendDatagram(QNetworkDatagram(buildRequest(pServer.transaction), pServer.address, pServer.port));
}

///
/// \brief CStunClient::handle
/// \param pDatagram
/// \return true if it comes from a STUN server
///
bool CStunClient::handle(const QNetworkDatagram& pDatagram)
{
    bool FromServer = false;
    bool AllAnswered = true;
    for (Server& Item : m_servers)
    {
        // tolerant comparison : the dual stack socket gives IPv4 senders as ::ffff:a.b.c.d
        if (!Item.address.isNull() && (pDatagram.senderPort() == Item.port) && Item.address.isEqual(pDatagram.senderAddress()))
        {
            FromServer = true;
            const Endpoint Seen = parseResponse(pDatagram.data(), Item.transaction);
            if (Seen.isValid()) Item.seen = Seen;
        }
        AllAnswered = AllAnswered && Item.seen.isValid();
    }
    if (FromServer && AllAnswered && !m_roundDone) endRound();
    return FromServer;
}

///
/// \brief CStunClient::endRound
/// Every server answered, or no more try
///
void CStunClient::endRound()
{
    m_retryTimer.stop();
    m_roundDone = true;
    QList<Endpoint> Seen;
    for (Server& Item : m_servers)
    {
        if (Item.seen.isValid()) Seen.append(Item.seen);
        else Item.address.clear();      // looked for again : the server may have moved
    }
    if (Seen.isEmpty())
    {
        // the last port is kept for a while : a short network failure must not change the peers
        if ((++m_silentRounds >= MAX_SILENT_ROUNDS) || !m_reported) setResult(NatType::Unknown, 0);
        return;
    }
    m_silentRounds = 0;
    const NatType Type = classify(m_localPort, Seen);
    if (Type == NatType::Unknown)
    {
        // a single answer : says nothing new about a NAT already known as symmetric
        if (m_type == NatType::Symmetric) return;
        const quint16 Port = Seen.first().port;
        setResult(Port == m_port ? m_type : NatType::Unknown, Port);
        return;
    }
    setResult(Type, Type == NatType::Symmetric ? 0 : Seen.first().port);
}

///
/// \brief CStunClient::setResult
/// \param pType
/// \param pPort
///
void CStunClient::setResult(NatType pType, quint16 pPort)
{
    if (m_reported && (pType == m_type) && (pPort == m_port)) return;
    m_reported = true;
    m_type = pType;
    m_port = pPort;
    emit changed();
}

///
/// \brief CStunClient::buildRequest
/// \param pTransaction 12 random bytes
/// \return Binding request without attribute
///
QByteArray CStunClient::buildRequest(const QByteArray& pTransaction)
{
    QByteArray Request(8, 0);
    qToBigEndian<quint16>(BINDING_REQUEST, Request.data());
    qToBigEndian<quint32>(MAGIC_COOKIE, Request.data() + 4);
    return Request + pTransaction;
}

///
/// \brief CStunClient::parseResponse
/// \param pData
/// \param pTransaction transaction of the request
/// \return public IPv4 address and port, invalid if this is not the answer to the request
///
CStunClient::Endpoint CStunClient::parseResponse(const QByteArray& pData, const QByteArray& pTransaction)
{
    Endpoint Mapped;
    if (pData.size() < HEADER_SIZE) return Mapped;
    if ((read<quint16>(pData, 0) != BINDING_SUCCESS) || (read<quint32>(pData, 4) != MAGIC_COOKIE)) return Mapped;
    if (pData.mid(8, TRANSACTION_SIZE) != pTransaction) return Mapped;
    const qsizetype End = HEADER_SIZE + read<quint16>(pData, 2);
    if (End > pData.size()) return Mapped;
    for (qsizetype Pos = HEADER_SIZE; Pos + 4 <= End;)
    {
        const quint16 Type = read<quint16>(pData, Pos);
        const qsizetype Length = read<quint16>(pData, Pos + 2);
        const qsizetype Value = Pos + 4;
        if (Value + Length > End) return Endpoint();
        // family 1 : IPv4
        if (((Type == XOR_MAPPED_ADDRESS) || (Type == MAPPED_ADDRESS)) && (Length == 8) && (pData.at(Value + 1) == 1))
        {
            const bool Xor = Type == XOR_MAPPED_ADDRESS;
            const quint16 Port = read<quint16>(pData, Value + 2) ^ (Xor ? quint16(MAGIC_COOKIE >> 16) : quint16(0));
            const quint32 Address = read<quint32>(pData, Value + 4) ^ (Xor ? MAGIC_COOKIE : 0u);
            Mapped = Endpoint{QHostAddress(Address), Port};
            // MAPPED-ADDRESS (old servers) only if there is nothing better : some routers rewrite it
            if (Xor) return Mapped;
        }
        Pos = Value + ((Length + 3) & ~qsizetype(3));
    }
    return Mapped;
}

///
/// \brief CStunClient::classify
/// \param pLocalPort
/// \param pSeen public address and port seen by each server that answered
/// \return
///
CStunClient::NatType CStunClient::classify(quint16 pLocalPort, const QList<Endpoint>& pSeen)
{
    if (pSeen.count() < 2) return NatType::Unknown;
    for (const Endpoint& Item : pSeen)
    {
        if (!(Item == pSeen.first())) return NatType::Symmetric;
    }
    return pSeen.first().port == pLocalPort ? NatType::PortKept : NatType::PortChanged;
}
