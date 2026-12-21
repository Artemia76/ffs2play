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
** peerport.h is part of FF2Play project
**
** Reply port of a peer (suite sheet 0009, contract p2p-peer.md) : a router that
** rewrites the source port of its player (symmetric NAT, CGNAT, VPN) is reached
** through the port its datagrams come from, not the port given by the portal.
****************************************************************************/

#ifndef PEERPORT_H
#define PEERPORT_H

#include <QtGlobal>

namespace PeerPort
{
    ///
    /// \brief What to do with a UDP datagram coming from one of the peer's addresses
    ///
    enum class Decision
    {
        ACCEPT,     ///< from the reply port in use
        ADOPT,      ///< accepted, its source port becomes the reply port
        REFUSE      ///< other port, and another peer has this address : can not tell them apart
    };

    ///
    /// \brief decide
    /// \param pAnnounced port of the peer given by the portal
    /// \param pReply reply port in use (pAnnounced until a datagram comes from another port)
    /// \param pSender source port of the datagram
    /// \param pSharedAddress another peer has the address of the datagram (players behind one public IP)
    /// \return decision for this datagram
    ///
    Decision decide(quint16 pAnnounced, quint16 pReply, quint16 pSender, bool pSharedAddress);
}

#endif // PEERPORT_H
