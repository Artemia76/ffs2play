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
** stunclient.h is part of FF2Play project
**
** Public UDP port of the P2P socket, seen by STUN servers (RFC 8489)
****************************************************************************/

#ifndef STUNCLIENT_H
#define STUNCLIENT_H

#include <QHostAddress>
#include <QList>
#include <QNetworkDatagram>
#include <QObject>
#include <QStringList>
#include <QTimer>

///
/// \brief Asks two STUN servers, from the P2P socket itself, which public port the router gives to this socket.
/// Repeated often enough to keep the router's mapping open. Suite sheet 0015, contract p2p-peer.md
///
class CStunClient : public QObject
{
    Q_OBJECT
public:
    enum class NatType
    {
        Unknown,        ///< less than two servers answered
        PortKept,       ///< public port = local port
        PortChanged,    ///< other port, the same for every destination : can be given to the peers
        Symmetric       ///< other port for each destination : no port to give
    };

    /// Public address and port of the socket seen by a server
    struct Endpoint
    {
        QHostAddress address;
        quint16 port = 0;
        bool isValid() const { return port != 0; }
        bool operator==(const Endpoint& pOther) const { return port == pOther.port && address == pOther.address; }
    };

    explicit            CStunClient(QObject* pParent = nullptr);
    /// Start with these servers ("host:port"), or stop with an empty list
    void                start(const QStringList& pServers, quint16 pLocalPort);
    void                stop();
    /// Local port changed : start again with the same servers
    void                setLocalPort(quint16 pLocalPort);
    /// Public port to give to the peers, 0 if unknown or useless (symmetric NAT)
    quint16             publicPort() const { return m_port; }
    NatType             natType() const { return m_type; }
    /// \return true if the datagram comes from a STUN server : not to be given to the peers
    bool                handle(const QNetworkDatagram& pDatagram);

    static QByteArray   buildRequest(const QByteArray& pTransaction);
    static Endpoint     parseResponse(const QByteArray& pData, const QByteArray& pTransaction);
    static NatType      classify(quint16 pLocalPort, const QList<Endpoint>& pSeen);

signals:
    void                sendDatagram(const QNetworkDatagram& pDatagram);
    /// NAT type or public port changed, or first round without any answer
    void                changed();

private:
    struct Server
    {
        QString         host;
        quint16         port = 0;
        QHostAddress    address;
        QByteArray      transaction;
        Endpoint        seen;
    };
    void                beginRound();
    void                sendRequests();
    void                resolve(qsizetype pIndex);
    void                request(const Server& pServer);
    void                endRound();
    void                setResult(NatType pType, quint16 pPort);

    QStringList         m_names;
    QList<Server>       m_servers;
    QTimer              m_roundTimer;
    QTimer              m_retryTimer;
    int                 m_tries;
    int                 m_silentRounds;
    bool                m_roundDone;
    bool                m_reported;
    quint32             m_generation;
    quint16             m_localPort;
    quint16             m_port;
    NatType             m_type;
};

#endif // STUNCLIENT_H
