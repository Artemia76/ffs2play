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

// Peers coming and going : what the Whazzup of the portal does to CP2PManager.
// Neither simulator, nor portal, nor network : the UDP and TCP servers are not started.

#include <QtTest>
#include <QUdpSocket>

#include "net/p2pmanager.h"
#include "disk/aibaseparser.h"

class TestP2P : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void peersLeave_data();
    void peersLeave();
    void peersComeAndGo();
    void publicPort();
    void learntPortOfEachAddress();
    void cslModel_data();
    void cslModel();
private:
    static QVector<PeerData> whazzup(const QStringList& pCallSigns);
};

void TestP2P::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QCoreApplication::setOrganizationName("FFS2P_Tests");
    QCoreApplication::setApplicationName("tst_p2p");
    CP2PManager::instance().setCallsign("ME");
}

QVector<PeerData> TestP2P::whazzup(const QStringList& pCallSigns)
{
    QVector<PeerData> List;
    for (const QString& CallSign : pCallSigns)
    {
        PeerData Data;
        Data.CallSign = CallSign;
        Data.externalIP = QHostAddress("192.0.2.1");    // TEST-NET-1 : never a real host
        Data.Port = 54857;
        List.append(Data);
    }
    return List;
}

void TestP2P::peersLeave_data()
{
    QTest::addColumn<QStringList>("remaining");
    QTest::newRow("nobody") << QStringList{ "A", "B", "C", "D" };
    QTest::newRow("first") << QStringList{ "B", "C", "D" };
    QTest::newRow("second") << QStringList{ "A", "C", "D" };
    QTest::newRow("last") << QStringList{ "A", "B", "C" };
    QTest::newRow("first two") << QStringList{ "C", "D" };
    QTest::newRow("first and last") << QStringList{ "B", "C" };
    QTest::newRow("all but last") << QStringList{ "D" };
    QTest::newRow("all") << QStringList{};
}

void TestP2P::peersLeave()
{
    QFETCH(QStringList, remaining);
    CP2PManager& P2P = CP2PManager::instance();
    P2P.clear();
    // the user is always in the Whazzup, and is not a peer
    QStringList All{ "ME", "A", "B", "C", "D" };
    QVector<PeerData> List = whazzup(All);
    QSignalSpy Added(&P2P, &CP2PManager::firePeerAdd);
    P2P.whazzup_Update(List);
    QCOMPARE(Added.count(), 4);

    QSignalSpy Removed(&P2P, &CP2PManager::firePeerRemove);
    List = whazzup(QStringList{ "ME" } + remaining);
    P2P.whazzup_Update(List);
    QStringList Expected;
    for (const QString& CallSign : { "A", "B", "C", "D" })
        if (!remaining.contains(CallSign)) Expected.append(CallSign);
    QStringList Got;
    for (const QList<QVariant>& Signal : std::as_const(Removed)) Got.append(Signal.first().toString());
    QCOMPARE(Got, Expected);
}

///
/// Many updates with random peers : the list must follow the Whazzup
///
void TestP2P::peersComeAndGo()
{
    CP2PManager& P2P = CP2PManager::instance();
    P2P.clear();
    QSet<QString> Present;
    connect(&P2P, &CP2PManager::firePeerAdd, this, [&Present](const QString& pCallSign) { Present.insert(pCallSign); });
    connect(&P2P, &CP2PManager::firePeerRemove, this, [&Present](const QString& pCallSign) { Present.remove(pCallSign); });
    QRandomGenerator Random(42);
    for (int i = 0; i < 500; ++i)
    {
        QStringList Pilots;
        for (int p = 0; p < 12; ++p)
            if (Random.bounded(2) == 1) Pilots.append(QString("PILOT%1").arg(p));
        QVector<PeerData> List = whazzup(QStringList{ "ME" } + Pilots);
        P2P.whazzup_Update(List);
        QCOMPARE(Present, QSet<QString>(Pilots.cbegin(), Pilots.cend()));
    }
    P2P.disconnect(this);
    P2P.clear();
}

///
/// Public port of the Whazzup used for the public IPv4, and followed without creating the peer again
///
void TestP2P::publicPort()
{
    CP2PManager& P2P = CP2PManager::instance();
    P2P.clear();
    QSignalSpy Added(&P2P, &CP2PManager::firePeerAdd);
    QSignalSpy Removed(&P2P, &CP2PManager::firePeerRemove);
    QVector<PeerData> List = whazzup({ "ME", "A" });
    for (const int Port : { 0, 26620, 31000, 0 })
    {
        List[1].ExtPort = quint16(Port);
        P2P.whazzup_Update(List);
        QCOMPARE(P2P.getPeerConnexionState("A").Port, quint32(Port ? Port : 54857));
    }
    QCOMPARE(Added.count(), 1);
    QCOMPARE(Removed.count(), 0);
    P2P.clear();
}

///
/// The port learnt from the IPv4 datagrams of a peer must not be used for its IPv6 address
///
void TestP2P::learntPortOfEachAddress()
{
    QUdpSocket Free, Peer6, Peer4;
    if (!Peer6.bind(QHostAddress::LocalHostIPv6, 0)) QSKIP("no IPv6 on this machine");
    QVERIFY(Peer4.bind(QHostAddress::LocalHost, 0));
    QVERIFY(Free.bind(QHostAddress::Any, 0));
    const quint16 Port = Free.localPort();
    Free.close();
    QSettings Settings;
    Settings.setValue("P2P/Port", Port);
    Settings.setValue("P2P/UPNPEnable", false);
    Settings.sync();
    CP2PManager& P2P = CP2PManager::instance();
    P2P.init(true);
    P2P.setPublicIPv6(QHostAddress("2001:db8::1"));
    QVector<PeerData> List = whazzup({ "ME", "A" });
    List[1].externalIP = QHostAddress(QHostAddress::LocalHost);
    List[1].externalIP6 = QHostAddress(QHostAddress::LocalHostIPv6);
    List[1].Port = Peer6.localPort();
    P2P.whazzup_Update(List);

    const QByteArray Ping(1, char(Protocol::PING));
    Peer6.writeDatagram(Ping, QHostAddress::LocalHostIPv6, Port);
    QTRY_COMPARE(P2P.getPeerConnexionState("A").IP, QHostAddress(QHostAddress::LocalHostIPv6));
    QTRY_VERIFY(Peer6.hasPendingDatagrams());
    Peer6.receiveDatagram();
    // IPv4 datagram from a port changed by the router : answered at the IPv6 address, still to its own port
    Peer4.writeDatagram(Ping, QHostAddress::LocalHost, Port);
    QTRY_VERIFY(Peer6.hasPendingDatagrams());
    QCOMPARE(P2P.getPeerConnexionState("A").Port, quint32(Peer6.localPort()));
    P2P.init(false);
}

///
/// Type given to the X-Plane plugin when the CSL packages do not have the one of the peer : never empty
///
void TestP2P::cslModel_data()
{
    QTest::addColumn<QString>("model");
    QTest::addColumn<QString>("expected");
    QTest::newRow("helicopter") << "R22" << "R22";
    QTest::newRow("lower case") << " s76 " << "S76";
    QTest::newRow("two characters") << "J3" << "J3";
    QTest::newRow("empty") << "" << "C172";
    QTest::newRow("MSFS key") << "ATCCOM.AC_MODEL_C172.0.text" << "C172";
    QTest::newRow("name") << "Baron 58" << "C172";
}

void TestP2P::cslModel()
{
    QFETCH(QString, model);
    QFETCH(QString, expected);
    QCOMPARE(AIBaseParser::cslModel(model), expected);
}

QTEST_GUILESS_MAIN(TestP2P)
#include "tst_p2p.moc"
