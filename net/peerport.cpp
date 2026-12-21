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
** peerport.cpp is part of FF2Play project
**
** Reply port of a peer (suite sheet 0009)
****************************************************************************/

#include "net/peerport.h"

///
/// \brief PeerPort::decide
///
PeerPort::Decision PeerPort::decide(quint16 pAnnounced, quint16 pReply, quint16 pSender, bool pSharedAddress)
{
    if (pSender == pReply) return Decision::ACCEPT;
    // back to the announced port (the router of the peer stopped rewriting it), or a port learnt from the only
    // peer at this address
    if ((pSender == pAnnounced) || !pSharedAddress) return Decision::ADOPT;
    return Decision::REFUSE;
}
