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
** tst_core.cpp is part of FF2Play project
**
** Unit tests for crypto, protobuf wire format and UPnP parsers
****************************************************************************/

#include <QtTest>
#include <QProtobufSerializer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QLineF>
#include <QTranslator>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <numeric>
#include <vector>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

#include "ffs2play.qpb.h"
#include "net/trajectory.h"
#include "net/peerport.h"
#include "net/stunclient.h"
#include "net/upnpclient.h"
#include "web/caddrrequest.h"
#include "tools/crypto.h"
#include "tools/simple_file_parser.h"
#include "tools/datagram.h"
#include "tools/fgpropertylist.h"
#include "sim/cameraview.h"
#include "sim/fgdatagram.h"
#include "tools/calculation.h"
#include "tools/atcname.h"
#include "web/updateinfo.h"
#include "disk/pluginpackage.h"

#if __has_include(<QtCore/private/qzipwriter_p.h>)
#include <QtCore/private/qzipwriter_p.h>
#else
#include <QtGui/private/qzipwriter_p.h>
#endif

class TestCore : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();

    void cslParserBadLines();
    void aesRoundTrip_data();
    void aesRoundTrip();
    void aesRejectsGarbage();
    void rsaEncrypt();

    void airDataRoundTrip();
    void airDataGoogleWireFormat();
    void stringArrayBase64();

    // Strings of the X-Plane link and peer datagrams (tools/datagram)
    void streamStringRoundTrip();
    void streamStringTruncatedUtf8();
    void streamCStringFixedField();

    void ssdpLocation();
    void igdDescription();
    void soapParsing();

    void addrRequestForcedLayer_data();
    void addrRequestForcedLayer();
    void addrRequestHttpError();

    void fgPropertyList();
    void fgPropertyListInclude();
    void fgPropertyListInvalid();
    void fgPropertyListRealAircraft();
    void fgDatagramPosition();
    void fgOrientationRoundTrip_data();
    void fgOrientationRoundTrip();
    void fgDatagramWriteRead();
    void fgPropertyListAliases();
    void fgDatagramProperties();
    void fgDatagramVelocity();
    void fgDatagramAirDataRoundTrip();

    // Callsigns drawn over MSFS 2024 (sim/cameraview)
    void cameraSight_data();
    void cameraSight();

    // Displayed trajectory of a peer (net/trajectory)
    void clockMeasure();
    void trajectorySmooth_data();
    void trajectorySmooth();
    void trajectoryManoeuvre_data();
    void trajectoryManoeuvre();
    void trajectoryLateDatagram();
    void trajectoryClockChange();
    void trajectoryAngles();
    void trajectoryAltitudeAndJump();
    void trajectoryStale();

    // Reply port of a peer whose router rewrites the source port (net/peerport, suite sheet 0009)
    void peerPortDecision_data();
    void peerPortDecision();

    // Public UDP port (net/stunclient)
    void stunParse();
    void stunClassify();
    void stunRounds_data();
    void stunRounds();

    // Translation chosen for the country of the user (intl/)
    void translationOfCountry_data();
    void translationOfCountry();

    // ATC type / model of MSFS (tools/atcname)
    void atcName_data();
    void atcName();

    // Update API of the portal (web/updateinfo) and plugin package (disk/pluginpackage)
    void updateParse();
    void updateParseInvalid();
    void updateOsRelease();
    void updateInstallCommand();
    void updateSha256();
    void updateIsNewer();
    void updateSkipName();
    void updateIsWanted();
    void updateQuery();
    void pluginPackageInstall();
    void pluginPackageRejected();
};

namespace
{
    /// Dual stack HTTP server answering like the portal : your_ip = address of the caller
    class FakePortal : public QTcpServer
    {
    public:
        QByteArray status = "200 OK";
        QByteArray lastRequest;
        explicit FakePortal()
        {
            connect(this, &QTcpServer::newConnection, this, [this]()
            {
                QTcpSocket* socket = nextPendingConnection();
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket]()
                {
                    lastRequest += socket->readAll();
                    const qsizetype end = lastRequest.indexOf("\r\n\r\n");
                    if (end < 0) return;
                    const QByteArray length = lastRequest.mid(lastRequest.indexOf("Content-Length: ") + 16).split('\r').first();
                    if (lastRequest.size() < end + 4 + length.toInt()) return;
                    socket->write("HTTP/1.0 " + status + "\r\nContent-Type: text/xml\r\n\r\n"
                                  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<info><your_ip>"
                                  + socket->peerAddress().toString().toLatin1() + "</your_ip></info>\n");
                    socket->disconnectFromHost();
                });
            });
        }
    };
}

void TestCore::addrRequestForcedLayer_data()
{
    QTest::addColumn<int>("protocol");
    QTest::addColumn<QString>("expected");
    QTest::newRow("IPv4") << int(QAbstractSocket::IPv4Protocol) << "127.0.0.1";
    QTest::newRow("IPv6") << int(QAbstractSocket::IPv6Protocol) << "::1";
}

void TestCore::addrRequestForcedLayer()
{
    QFETCH(int, protocol);
    QFETCH(QString, expected);
    FakePortal portal;
    QVERIFY(portal.listen(QHostAddress::Any, 0));
    if ((protocol == QAbstractSocket::IPv6Protocol) && !QTcpSocket().bind(QHostAddress::LocalHostIPv6, 0))
        QSKIP("no IPv6 loopback");

    CAddrRequest request;
    QSignalSpy finished(&request, &CAddrRequest::finished);
    const QByteArray content = "<FFS2Play><switch><data>addr</data></switch></FFS2Play>";
    request.execute(QUrl(QString("http://localhost:%1/action.php").arg(portal.serverPort())), content,
                    static_cast<QAbstractSocket::NetworkLayerProtocol>(protocol));
    QVERIFY(finished.wait(5000));
    QVERIFY2(request.errorString().isEmpty(), qPrintable(request.errorString()));
    // the layer is forced : the caller address seen by the server is of the requested family
    QVERIFY(request.yourIP().isEqual(QHostAddress(expected), QHostAddress::StrictConversion)
            || ((protocol == QAbstractSocket::IPv4Protocol) && request.yourIP().isEqual(QHostAddress(expected))));
    QVERIFY(portal.lastRequest.startsWith("POST /action.php HTTP/1.0\r\n"));
    QVERIFY(portal.lastRequest.contains(QString("Host: localhost:%1\r\n").arg(portal.serverPort()).toLatin1()));
    QVERIFY(portal.lastRequest.endsWith(content));
}

void TestCore::addrRequestHttpError()
{
    FakePortal portal;
    portal.status = "500 Internal Server Error";
    QVERIFY(portal.listen(QHostAddress::Any, 0));
    CAddrRequest request;
    QSignalSpy finished(&request, &CAddrRequest::finished);
    request.execute(QUrl(QString("http://localhost:%1/action.php").arg(portal.serverPort())), "<FFS2Play/>",
                    QAbstractSocket::IPv4Protocol);
    QVERIFY(finished.wait(5000));
    QVERIFY(request.yourIP().isNull());
    QVERIFY(!request.errorString().isEmpty());
}

void TestCore::initTestCase()
{
    QCoreApplication::setOrganizationName("FFS2P_Tests");
    QCoreApplication::setApplicationName("tst_core");
}

///
/// Truncated lines and accents of a CSL file : no access outside of the tokens
///
void TestCore::cslParserBadLines()
{
    QTemporaryDir Dir;
    QVERIFY(Dir.isValid());
    QFile File(Dir.filePath("xsb_aircraft.txt"));
    QVERIFY(File.open(QIODevice::WriteOnly));
    File.write("ICAO\nLIVERY A320 \"\xC3\xA9t\xC3\xA9\"\n");
    // continuation lines longer than the buffer : cut, and the rest of the file is ignored
    File.write((QByteArray(60000, 'a') + " \\\n").repeated(3) + "\nICAO B738\n");
    File.close();
    simple_file_parser Parser;
    QVERIFY(Parser.open(File.fileName().toStdString()));
    Parser.set_single_char_tokens(":");
    QCOMPARE(Parser.get_next_line(), size_t(1));
    QCOMPARE(Parser.get_token(0), std::string("ICAO"));
    QCOMPARE(Parser.get_token(1), std::string());
    QCOMPARE(Parser.get_token(100), std::string());
    QCOMPARE(Parser.get_next_line(), size_t(3));
    QCOMPARE(Parser.get_token(2), std::string("\xC3\xA9t\xC3\xA9"));
    QCOMPARE(Parser.get_next_line(), size_t(2));
    QCOMPARE(Parser.get_next_line(), size_t(0));
}

void TestCore::aesRoundTrip_data()
{
    QTest::addColumn<QString>("plain");
    QTest::newRow("empty") << QString();
    QTest::newRow("ascii") << QString("192.168.1.10");
    QTest::newRow("utf8") << QString::fromUtf8("Mot de passe éèà ✈");
    // Long input : the old implementation truncated the cipher at the first zero byte
    QTest::newRow("long") << QString("0123456789abcdef").repeated(64);
}

void TestCore::aesRoundTrip()
{
    QFETCH(QString, plain);
    CCrypto crypto;
    QCOMPARE(crypto.EncryptionKey().size(), 32);
    for (int i = 0; i < 50; ++i)
    {
        const QString cipher = crypto.EncryptToBase64(plain);
        QVERIFY(!cipher.isEmpty());
        QCOMPARE(crypto.DecryptFromBase64(cipher), plain);
    }
}

void TestCore::aesRejectsGarbage()
{
    CCrypto crypto;
    QCOMPARE(crypto.DecryptFromBase64(QString()), QString());
    QCOMPARE(crypto.DecryptFromBase64(QString("bm90IGVuY3J5cHRlZA==")), QString());
}

namespace
{
    struct PkeyDeleter { void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); } };
    struct X509Deleter { void operator()(X509* p) const { X509_free(p); } };
    struct BioDeleter { void operator()(BIO* p) const { BIO_free(p); } };
    struct CtxDeleter { void operator()(EVP_PKEY_CTX* p) const { EVP_PKEY_CTX_free(p); } };
}

void TestCore::rsaEncrypt()
{
    // Self signed certificate standing for the server one
    std::unique_ptr<EVP_PKEY, PkeyDeleter> key(EVP_RSA_gen(2048));
    QVERIFY(key);
    std::unique_ptr<X509, X509Deleter> cert(X509_new());
    X509_set_version(cert.get(), 2);
    ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1);
    X509_gmtime_adj(X509_getm_notBefore(cert.get()), 0);
    X509_gmtime_adj(X509_getm_notAfter(cert.get()), 3600);
    X509_set_pubkey(cert.get(), key.get());
    X509_NAME* name = X509_NAME_new();
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("ffs2play-test"), -1, -1, 0);
    X509_set_subject_name(cert.get(), name);
    X509_set_issuer_name(cert.get(), name);
    X509_NAME_free(name);
    QVERIFY(X509_sign(cert.get(), key.get(), EVP_sha256()) > 0);
    std::unique_ptr<BIO, BioDeleter> bio(BIO_new(BIO_s_mem()));
    QVERIFY(PEM_write_bio_X509(bio.get(), cert.get()) == 1);
    char* pemData = nullptr;
    const long pemLen = BIO_get_mem_data(bio.get(), &pemData);
    const QString pem = QString::fromLatin1(pemData, pemLen);

    CCrypto crypto;
    const QString encrypted = crypto.RSA_EncryptToBase64(pem, crypto.EncryptionKey());
    const QByteArray raw = QByteArray::fromBase64(encrypted.toLatin1());
    QCOMPARE(raw.size(), 256);

    // Decrypt with the private key, as the server does
    std::unique_ptr<EVP_PKEY_CTX, CtxDeleter> ctx(EVP_PKEY_CTX_new(key.get(), nullptr));
    QVERIFY(EVP_PKEY_decrypt_init(ctx.get()) > 0);
    QVERIFY(EVP_PKEY_CTX_set_rsa_padding(ctx.get(), RSA_PKCS1_PADDING) > 0);
    size_t outLen = 512;
    QByteArray out(512, '\0');
    QVERIFY(EVP_PKEY_decrypt(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &outLen,
                             reinterpret_cast<const unsigned char*>(raw.constData()), raw.size()) > 0);
    out.resize(static_cast<qsizetype>(outLen));
    QCOMPARE(out, crypto.EncryptionKey());

    QCOMPARE(crypto.RSA_EncryptToBase64(QString("not a certificate"), QByteArray("x")), QString());
}

void TestCore::airDataRoundTrip()
{
    AirData data;
    data.setTimestamp(1234567890123LL);
    data.setTitle(QString::fromUtf8("Airbus A320 Air France ✈"));
    data.setLatitude(49.4567);
    data.setLongitude(-1.2345);
    data.setIasSpeed(142.5);
    data.setDoor1Pos(100);
    data.setOnGround(true);
    data.setSpoilerPos(0.25);
    data.setSquawkMode(2);

    const QByteArray wire = ProtobufSerialize(data);
    QVERIFY(!wire.isEmpty());
    AirData parsed;
    QVERIFY(ProtobufParse(parsed, wire));
    QCOMPARE(parsed, data);

    // ProtobufToStream writes the same bytes after any header
    QByteArray buffer;
    QDataStream stream(&buffer, QIODevice::WriteOnly);
    stream << static_cast<quint8>(42);
    ProtobufToStream(stream, data);
    QCOMPARE(buffer.mid(1), wire);
}

void TestCore::airDataGoogleWireFormat()
{
    // Bytes as produced by google protobuf (field number order), i.e. by the
    // X-Plane plugin and by FFS2Play Qt5 clients
    const QByteArray wire = QByteArray::fromHex(
        "0801"                  // 1  timestamp = 1
        "120141"                // 2  title = "A"
        "31000000000000f03f"    // 6  altitude = 1.0
        "7064"                  // 14 squawk = 100
        "e00101"                // 28 on_ground = true
        "f902000000000000e03f"  // 47 spoiler_pos = 0.5
    );
    AirData data;
    {
        QProtobufSerializer serializer;
        const bool ok = data.deserialize(&serializer, wire);
        QVERIFY2(ok, qPrintable(serializer.lastErrorString()));
    }
    QCOMPARE(data.timestamp(), 1);
    QCOMPARE(data.title(), QString("A"));
    QCOMPARE(data.altitude(), 1.0);
    QCOMPARE(data.squawk(), 100);
    QCOMPARE(data.onGround(), true);
    QCOMPARE(data.spoilerPos(), 0.5);

    // Field order may differ, but a re-encode must parse back identically
    AirData reparsed;
    QVERIFY(ProtobufParse(reparsed, ProtobufSerialize(data)));
    QCOMPARE(reparsed, data);
}

void TestCore::stringArrayBase64()
{
    StringArray ips;
    ips.setValues({"192.168.1.10", "10.0.0.2"});
    const QByteArray encoded = ProtobufSerialize(ips).toBase64();
    // Same bytes as google protobuf : two length delimited strings with tag 1
    QCOMPARE(QByteArray::fromBase64(encoded),
             QByteArray::fromHex("0a0c3139322e3136382e312e3130") + QByteArray::fromHex("0a0831302e302e302e32"));
    StringArray decoded;
    QVERIFY(ProtobufParse(decoded, QByteArray::fromBase64(encoded)));
    QCOMPARE(decoded.values(), ips.values());
}

void TestCore::streamStringRoundTrip()
{
    const QString Text = QStringLiteral("F-GABC é 飞机");
    QByteArray Data;
    {
        QDataStream Out(&Data, QIODevice::WriteOnly);
        StringToStream(Out, Text);
    }
    QCOMPARE(static_cast<quint8>(Data.at(0)), static_cast<quint8>(Text.toUtf8().size()));
    QDataStream In(&Data, QIODevice::ReadOnly);
    QCOMPARE(StringFromStream(In), Text);
    QVERIFY(In.atEnd());
}

void TestCore::streamStringTruncatedUtf8()
{
    // 254 ASCII bytes + a 2 bytes character : 256 bytes, beyond the one byte length
    const QString Text = QString(254, QLatin1Char('a')) + QStringLiteral("é");
    QByteArray Data;
    {
        QDataStream Out(&Data, QIODevice::WriteOnly);
        StringToStream(Out, Text);
    }
    // The length byte matches the written bytes and the UTF-8 sequence is not cut
    QCOMPARE(static_cast<quint8>(Data.at(0)), quint8(254));
    QCOMPARE(Data.size(), 1 + 254);
    QDataStream In(&Data, QIODevice::ReadOnly);
    QCOMPARE(StringFromStream(In), QString(254, QLatin1Char('a')));
}

void TestCore::streamCStringFixedField()
{
    // Null padded field and full field without terminator
    QByteArray Data("ABC\0\0\0\0\0WXYZ", 12);
    QDataStream In(&Data, QIODevice::ReadOnly);
    QCOMPARE(CStringFromStream(In, 8), QStringLiteral("ABC"));
    QCOMPARE(CStringFromStream(In, 4), QStringLiteral("WXYZ"));
}

void TestCore::ssdpLocation()
{
    const QByteArray answer =
        "HTTP/1.1 200 OK\r\n"
        "CACHE-CONTROL: max-age=120\r\n"
        "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n"
        "USN: uuid:1234::urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n"
        "Location: http://192.168.1.1:5000/rootDesc.xml\r\n"
        "SERVER: Linux UPnP/1.1 MiniUPnPd/2.2\r\n\r\n";
    QCOMPARE(CUPnPClient::parseSsdpLocation(answer), QUrl("http://192.168.1.1:5000/rootDesc.xml"));
    QVERIFY(!CUPnPClient::parseSsdpLocation("NOTIFY * HTTP/1.1\r\nLOCATION: http://x/\r\n\r\n").isValid());
    QVERIFY(!CUPnPClient::parseSsdpLocation("HTTP/1.1 200 OK\r\n\r\n").isValid());
}

void TestCore::igdDescription()
{
    const QByteArray xml = R"(<?xml version="1.0"?>
<root xmlns="urn:schemas-upnp-org:device-1-0">
  <device>
    <deviceType>urn:schemas-upnp-org:device:InternetGatewayDevice:1</deviceType>
    <serviceList>
      <service>
        <serviceType>urn:schemas-upnp-org:service:Layer3Forwarding:1</serviceType>
        <controlURL>/ctl/L3F</controlURL>
      </service>
    </serviceList>
    <deviceList>
      <device>
        <deviceType>urn:schemas-upnp-org:device:WANDevice:1</deviceType>
        <deviceList>
          <device>
            <deviceType>urn:schemas-upnp-org:device:WANConnectionDevice:1</deviceType>
            <serviceList>
              <service>
                <serviceType>urn:schemas-upnp-org:service:WANPPPConnection:1</serviceType>
                <controlURL>/ctl/PPP</controlURL>
              </service>
              <service>
                <serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>
                <controlURL>/ctl/IPConn</controlURL>
              </service>
            </serviceList>
          </device>
        </deviceList>
      </device>
    </deviceList>
  </device>
</root>)";
    const CUPnPClient::IGDService service =
        CUPnPClient::parseDescription(xml, QUrl("http://192.168.1.1:5000/rootDesc.xml"));
    QVERIFY(service.isValid());
    QCOMPARE(service.serviceType, QString("urn:schemas-upnp-org:service:WANIPConnection:1"));
    QCOMPARE(service.controlUrl, QUrl("http://192.168.1.1:5000/ctl/IPConn"));

    // URLBase takes precedence over the description location
    QByteArray withBase = xml;
    withBase.replace("<device>", "<URLBase>http://10.0.0.1:49000/</URLBase><device>");
    QCOMPARE(CUPnPClient::parseDescription(withBase, QUrl("http://192.168.1.1:5000/rootDesc.xml")).controlUrl,
             QUrl("http://10.0.0.1:49000/ctl/IPConn"));

    QVERIFY(!CUPnPClient::parseDescription("<root/>", QUrl("http://192.168.1.1/")).isValid());
}

void TestCore::soapParsing()
{
    const QByteArray envelope = CUPnPClient::soapEnvelope(
        "urn:schemas-upnp-org:service:WANIPConnection:1", "AddPortMapping",
        {{"NewExternalPort", "54857"}, {"NewPortMappingDescription", "FFS2P_UDP_54857"}});
    QCOMPARE(CUPnPClient::soapValue(envelope, "NewExternalPort"), QString("54857"));
    QVERIFY(envelope.contains("<u:AddPortMapping xmlns:u=\"urn:schemas-upnp-org:service:WANIPConnection:1\">"));

    const QByteArray answer = R"(<?xml version="1.0"?>
<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/">
<s:Body><u:GetExternalIPAddressResponse xmlns:u="urn:schemas-upnp-org:service:WANIPConnection:1">
<NewExternalIPAddress>82.64.12.34</NewExternalIPAddress>
</u:GetExternalIPAddressResponse></s:Body></s:Envelope>)";
    QCOMPARE(CUPnPClient::soapValue(answer, "NewExternalIPAddress"), QString("82.64.12.34"));

    const QByteArray fault = R"(<?xml version="1.0"?>
<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/"><s:Body><s:Fault>
<faultcode>s:Client</faultcode><faultstring>UPnPError</faultstring>
<detail><UPnPError xmlns="urn:schemas-upnp-org:control-1-0">
<errorCode>718</errorCode><errorDescription>ConflictInMappingEntry</errorDescription>
</UPnPError></detail></s:Fault></s:Body></s:Envelope>)";
    QCOMPARE(CUPnPClient::soapValue(fault, "errorCode").toInt(), 718);
}

namespace
{
bool writeTextFile(const QString& pPath, const QByteArray& pContent)
{
    QDir().mkpath(QFileInfo(pPath).absolutePath());
    QFile File(pPath);
    return File.open(QIODevice::WriteOnly) && File.write(pContent) == pContent.size();
}
}

void TestCore::fgPropertyList()
{
    QTemporaryDir Dir;
    QVERIFY(Dir.isValid());
    const QString SetFile = Dir.filePath("Aircraft/dr400/dr400-set.xml");
    QVERIFY(writeTextFile(SetFile, R"(<?xml version="1.0"?>
<PropertyList>
  <sim>
    <description>Robin DR400</description>
    <author>Someone</author>
    <model><path>Aircraft/dr400/Models/dr400.xml</path></model>
    <tags>
      <tag>ga</tag>
      <tag>piston</tag>
      <tag>single-engine</tag>
    </tags>
  </sim>
  <aircraft><icao><type>DR40</type></icao></aircraft>
</PropertyList>
)"));
    CFGPropertyList Props;
    QVERIFY(Props.read(SetFile));
    QCOMPARE(Props.value("sim/model/path"), QStringLiteral("Aircraft/dr400/Models/dr400.xml"));
    QCOMPARE(Props.value("aircraft/icao/type"), QStringLiteral("DR40"));
    QCOMPARE(Props.value("sim/description"), QStringLiteral("Robin DR400"));
    QCOMPARE(Props.values("sim/tags/tag"), QStringList({"ga", "piston", "single-engine"}));
    QVERIFY(Props.value("sim/missing").isEmpty());
}

void TestCore::fgPropertyListInclude()
{
    QTemporaryDir Dir;
    QVERIFY(Dir.isValid());
    // Root include relative to the file, node include relative to a parent folder
    const QString SetFile = Dir.filePath("Aircraft/c172p/c172p-set.xml");
    QVERIFY(writeTextFile(SetFile, R"(<?xml version="1.0"?>
<PropertyList include="c172p-common.xml">
  <sim>
    <description>Cessna 172P floats</description>
    <tags include="Aircraft/Generic/tags.xml"/>
  </sim>
</PropertyList>
)"));
    QVERIFY(writeTextFile(Dir.filePath("Aircraft/c172p/c172p-common.xml"), R"(<?xml version="1.0"?>
<PropertyList>
  <sim>
    <description>Cessna 172P</description>
    <model><path>Aircraft/c172p/Models/c172p.xml</path></model>
  </sim>
  <aircraft><icao><type>C172</type></icao></aircraft>
</PropertyList>
)"));
    QVERIFY(writeTextFile(Dir.filePath("Aircraft/Generic/tags.xml"), R"(<?xml version="1.0"?>
<PropertyList><tag>seaplane</tag></PropertyList>
)"));
    CFGPropertyList Props;
    QVERIFY(Props.read(SetFile));
    QCOMPARE(Props.value("sim/model/path"), QStringLiteral("Aircraft/c172p/Models/c172p.xml"));
    QCOMPARE(Props.value("aircraft/icao/type"), QStringLiteral("C172"));
    // The including file overrides the included one
    QCOMPARE(Props.value("sim/description"), QStringLiteral("Cessna 172P floats"));
    QCOMPARE(Props.values("sim/tags/tag"), QStringList({"seaplane"}));
}

void TestCore::fgPropertyListInvalid()
{
    QTemporaryDir Dir;
    QVERIFY(Dir.isValid());
    CFGPropertyList Props;
    QVERIFY(!Props.read(Dir.filePath("missing-set.xml")));
    const QString Other = Dir.filePath("other-set.xml");
    QVERIFY(writeTextFile(Other, "<?xml version=\"1.0\"?><root><a>1</a></root>"));
    QVERIFY(!Props.read(Other));
    // A file including itself stops at the maximum depth
    const QString Loop = Dir.filePath("loop-set.xml");
    QVERIFY(writeTextFile(Loop, R"(<?xml version="1.0"?>
<PropertyList include="loop-set.xml"><sim><model><path>Loop.xml</path></model></sim></PropertyList>
)"));
    QVERIFY(Props.read(Loop));
    QCOMPARE(Props.value("sim/model/path"), QStringLiteral("Loop.xml"));
    QCOMPARE(Props.values("sim/model/path").size(), CFGPropertyList::MaxIncludeDepth + 1);
}

void TestCore::fgPropertyListRealAircraft()
{
    // Only with a FlightGear installation : FG_ROOT=<...>/fgdata_2024_1
    const QString Root = qEnvironmentVariable("FG_ROOT");
    if (Root.isEmpty()) QSKIP("FG_ROOT not set");
    CFGPropertyList Props;
    QVERIFY(Props.read(Root + "/Aircraft/c172p/c172p-set.xml", {Root}));
    QCOMPARE(Props.value("sim/model/path"), QStringLiteral("Aircraft/c172p/Models/c172p.xml"));
    QCOMPARE(Props.value("aircraft/icao/type"), QStringLiteral("C172"));
    QVERIFY(!Props.value("sim/description").isEmpty());
    qInfo() << "description =" << Props.value("sim/description") << ", author =" << Props.value("sim/author")
            << ", tags =" << Props.values("sim/tags/tag");
    // c172p-main.xml : lights in generic int, doors in generic float
    const simgear::FGGenericMap Map = simgear::FGGenericMap::fromPropertyList(Props);
    QCOMPARE(Map.LandingLight, quint16(10305));
    QCOMPARE(Map.BeaconLight, quint16(10312));
    QCOMPARE(Map.StrobeLight, quint16(10313));
    QCOMPARE(Map.NavLight, quint16(10314));
    QCOMPARE(Map.Doors[0], quint16(10200));
    QCOMPARE(Map.Doors[1], quint16(10201));
    QCOMPARE(Map.Doors[2], quint16(10202));
    QCOMPARE(Map.Doors[3], quint16(10218));
    // Propeller : engine[2]/rpm, not engine[3] to [7] (gear data)
    QCOMPARE(Map.RpmRelays[0], quint16(322));
    QCOMPARE(Map.RpmRelays[1], quint16(0));
}

void TestCore::fgDatagramPosition()
{
    // Multiplayer position message as sent by FlightGear (mpmessages.hxx), XDR big endian
    QByteArray Data;
    QDataStream Out(&Data, QIODevice::WriteOnly);
    Out.setByteOrder(QDataStream::BigEndian);
    Out << quint32(simgear::MSG_MAGIC) << quint32(simgear::PROTO_VER) << quint32(7) << quint32(0) << quint32(100) << quint32(5001);
    Out.writeRawData("TEST\0\0\0\0", 8);
    QByteArray Model("Aircraft/c172p/Models/c172p.xml");
    Model.resize(96, '\0');
    Out.writeRawData(Model.constData(), Model.size());
    Out.setFloatingPointPrecision(QDataStream::DoublePrecision);
    Out << 12.5 << 0.25 << 4201000.0 << 187000.0 << 4790000.0;
    Out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    for (int i = 1; i <= 15; i++) Out << static_cast<float>(i) / 10.0f;
    Out << quint32(0); // pad
    QCOMPARE(Data.size(), 232);
    // A V1 property (4 bytes id) : surface-positions/elevator-pos-norm
    Out << quint16(0) << quint16(102) << 0.5f;

    QDataStream In(&Data, QIODevice::ReadOnly);
    simgear::FGDatagram Datagram;
    Datagram.Read(In);
    QVERIFY(Datagram.IsSane());
    simgear::FGPos Pos;
    QVERIFY(Datagram.GetPos(Pos));
    QCOMPARE(QString(Pos.ModelName), QStringLiteral("Aircraft/c172p/Models/c172p.xml"));
    QCOMPARE(Pos.Time, 12.5);
    QCOMPARE(Pos.Position[2], 4790000.0);
    QCOMPARE(Pos.Orientation[0], 0.1f);
    QCOMPARE(Pos.AngularAccel[2], 1.5f);
    QVERIFY(In.atEnd());
    QCOMPARE(In.status(), QDataStream::Ok);
}

void TestCore::fgOrientationRoundTrip_data()
{
    QTest::addColumn<double>("Lon");
    QTest::addColumn<double>("Lat");
    QTest::addColumn<double>("Heading");
    QTest::addColumn<double>("Pitch");
    QTest::addColumn<double>("Bank");
    QTest::newRow("LFPG level north") << 2.55 << 49.01 << 0.0 << 0.0 << 0.0;
    QTest::newRow("LFPG climbing turn") << 2.55 << 49.01 << 265.0 << -8.0 << 25.0;
    QTest::newRow("southern hemisphere") << -70.6 << -33.4 << 123.0 << 4.0 << -30.0;
    QTest::newRow("date line") << 179.5 << 10.0 << 359.0 << -15.0 << 60.0;
}

void TestCore::fgOrientationRoundTrip()
{
    QFETCH(double, Lon);
    QFETCH(double, Lat);
    QFETCH(double, Heading);
    QFETCH(double, Pitch);
    QFETCH(double, Bank);
    float AngleAxis[3];
    EulerToFGOrientation(Lon, Lat, Heading, Pitch, Bank, AngleAxis);
    double H, P, B;
    FGOrientationToEuler(Lon, Lat, AngleAxis, H, P, B);
    double DeltaH = std::fmod(H - Heading + 540.0, 360.0) - 180.0;
    QVERIFY2(std::abs(DeltaH) < 0.01, qPrintable(QString::number(H)));
    QVERIFY2(std::abs(P - Pitch) < 0.01, qPrintable(QString::number(P)));
    QVERIFY2(std::abs(B - Bank) < 0.01, qPrintable(QString::number(B)));
}

void TestCore::fgDatagramWriteRead()
{
    CAircraftState State;
    State.Latitude = 49.0097;
    State.Longitude = 2.5479;
    State.Altitude = 1500.0;
    State.Heading = 90.0;
    State.Pitch = -5.0;  // nose up
    State.Bank = -20.0;  // right wing down
    State.TASSpeed = 110.0;
    simgear::FGDatagram Out;
    Out.SetIdentity("fgp76-long-callsign", "Aircraft/c172p/Models/c172p.xml");
    QVERIFY(Out.SetAirData(State));
    QByteArray Data;
    QDataStream OutStream(&Data, QIODevice::WriteOnly);
    Out.Write(OutStream);

    QDataStream InStream(&Data, QIODevice::ReadOnly);
    simgear::FGDatagram In;
    In.Read(InStream);
    QVERIFY(In.IsSane());
    simgear::FGHeader Header;
    QVERIFY(In.GetHeader(Header));
    QCOMPARE(Header.MsgId, simgear::POS_DATA_ID);
    QCOMPARE(static_cast<qsizetype>(Header.MsgLen), Data.size());
    QCOMPARE(QString(Header.CallSign), QStringLiteral("fgp76-l"));
    CAircraftState Result;
    QVERIFY(In.GetAirData(Result));
    QCOMPARE(Result.Title, QStringLiteral("Aircraft/c172p/Models/c172p.xml"));
    QVERIFY(std::abs(Result.Latitude - State.Latitude) < 1e-6);
    QVERIFY(std::abs(Result.Longitude - State.Longitude) < 1e-6);
    QVERIFY(std::abs(Result.Altitude - State.Altitude) < 0.1);
    QVERIFY(std::abs(Result.Heading - State.Heading) < 0.01);
    QVERIFY(std::abs(Result.Pitch - State.Pitch) < 0.01);
    QVERIFY(std::abs(Result.Bank - State.Bank) < 0.01);
    QVERIFY(std::abs(Result.TASSpeed - State.TASSpeed) < 0.01);
}

void TestCore::fgPropertyListAliases()
{
    QTemporaryDir Dir;
    QVERIFY(Dir.isValid());
    // As the c172p : generic properties aliased to the aircraft properties
    const QString SetFile = Dir.filePath("Aircraft/c172p/c172p-set.xml");
    QVERIFY(writeTextFile(SetFile, R"(<?xml version="1.0"?>
<PropertyList>
  <sim>
    <multiplay>
      <generic>
        <float n="0" alias="/sim/model/door-positions/rightDoor/position-norm-effective"/>
        <float n="1" alias="/sim/model/door-positions/leftDoor/position-norm-effective"/>
        <float n="3" alias="/sim/model/door-positions/leftWindow/position-norm"/>
        <int n="4" alias="/sim/model/c172p/lighting/taxi"/>
        <int n="5" alias="/sim/model/c172p/lighting/landing"/>
        <int n="12" alias="/sim/model/c172p/lighting/beacon/enabled"/>
        <int n="13" alias="/sim/model/c172p/lighting/strobes/enabled"/>
        <bool alias="/controls/lighting/nav-lights"/>
        <bool alias="/controls/panel/glass"/>
        <string n="0" alias="/sim/model/immat"/>
      </generic>
    </multiplay>
  </sim>
  <engines><engine n="2"><rpm alias="/engines/active-engine/rpm"/></engine></engines>
</PropertyList>
)"));
    CFGPropertyList Props;
    QVERIFY(Props.read(SetFile));
    const QHash<QString, QString> Aliases = Props.aliases();
    QCOMPARE(Aliases.value("sim/multiplay/generic/float"), QStringLiteral("sim/model/door-positions/rightDoor/position-norm-effective"));
    QCOMPARE(Aliases.value("sim/multiplay/generic/int[12]"), QStringLiteral("sim/model/c172p/lighting/beacon/enabled"));
    // Without n, the rank among the elements of the same name
    QCOMPARE(Aliases.value("sim/multiplay/generic/bool"), QStringLiteral("controls/lighting/nav-lights"));
    QCOMPARE(Aliases.value("sim/multiplay/generic/bool[1]"), QStringLiteral("controls/panel/glass"));
    QCOMPARE(Aliases.value("engines/engine[2]/rpm"), QStringLiteral("engines/active-engine/rpm"));

    const simgear::FGGenericMap Map = simgear::FGGenericMap::fromPropertyList(Props);
    QCOMPARE(Map.LandingLight, quint16(10305));
    QCOMPARE(Map.BeaconLight, quint16(10312));
    QCOMPARE(Map.StrobeLight, quint16(10313));
    QCOMPARE(Map.NavLight, quint16(simgear::BOOLARRAY_BASE_1));
    QCOMPARE(Map.RecoLight, quint16(0));
    // The window is not a door
    QCOMPARE(Map.Doors[0], quint16(10200));
    QCOMPARE(Map.Doors[1], quint16(10201));
    QCOMPARE(Map.Doors[2], quint16(0));
    // engine[2]/rpm copies the engine rpm : the model reads it
    QCOMPARE(Map.RpmRelays[0], quint16(322));
    QCOMPARE(Map.RpmRelays[1], quint16(0));
    QVERIFY(!Map.isEmpty());
    QVERIFY(simgear::FGGenericMap().isEmpty());
}

namespace
{
/// Position message of FlightGear without properties : level, at 0 N 0 E
QByteArray fgPositionMessage(quint32 pPad, const float pVelocity[3] = nullptr, const float pOrientation[3] = nullptr)
{
    QByteArray Data;
    QDataStream Out(&Data, QIODevice::WriteOnly);
    Out.setByteOrder(QDataStream::BigEndian);
    Out << quint32(simgear::MSG_MAGIC) << quint32(simgear::PROTO_VER) << quint32(7) << quint32(0) << quint32(100) << quint32(5001);
    Out.writeRawData("TEST\0\0\0\0", 8);
    QByteArray Model("Aircraft/c172p/Models/c172p.xml");
    Model.resize(96, '\0');
    Out.writeRawData(Model.constData(), Model.size());
    Out.setFloatingPointPrecision(QDataStream::DoublePrecision);
    Out << 12.5 << 0.1;
    double X, Y, Z;
    GeodToCart(0.0, 0.0, 1000.0, X, Y, Z);
    Out << X << Y << Z;
    Out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    for (int i = 0; i < 3; i++) Out << (pOrientation ? pOrientation[i] : 0.0f);
    for (int i = 0; i < 3; i++) Out << (pVelocity ? pVelocity[i] : 0.0f);
    for (int i = 0; i < 9; i++) Out << 0.0f;
    Out << pPad;
    return Data;
}

quint32 fgShortInt(quint16 pId, qint16 pValue)
{
    return (quint32(pId) << 16) | quint16(pValue);
}
}

void TestCore::fgDatagramProperties()
{
    // As FlightGear 2024.1 sends them (captured from fgfs, c172p) : 2017.2 protocol
    QByteArray Data = fgPositionMessage(simgear::V2_PAD_MAGIC);
    QDataStream Out(&Data, QIODevice::WriteOnly | QIODevice::Append);
    Out.setByteOrder(QDataStream::BigEndian);
    Out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    Out << fgShortInt(10, 2);                                   // protocol-version
    Out << fgShortInt(100, 720);                                // left aileron 0.022 (norm)
    Out << fgShortInt(102, -16384);                             // elevator -0.5 : nose up
    Out << fgShortInt(104, 21845);                              // flaps 2/3
    Out << fgShortInt(201, 32767);                              // gear[0] down
    Out << fgShortInt(210, 5110);                               // gear[1] compressed
    Out << fgShortInt(302, 23000);                              // engine[0] 2300 rpm
    Out << quint32(904) << qint32(0);                           // V1 bool (not short encoded)
    Out << quint32(906) << 12345.0f;                            // V1 float
    Out << fgShortInt(1005, 1000);                              // nav-lights 1.0
    Out << fgShortInt(1500, 7000);                              // transponder code
    Out << fgShortInt(1503, 5);                                 // transponder altitude mode
    Out << quint32(10200) << 0.82f;                             // generic float[0] : right door
    Out << quint32(10312) << qint32(1);                         // generic int[12] : beacon
    Out << fgShortInt(1101, 5);                                 // livery : 5 characters, no padding
    Out.writeRawData("4X-CH", 5);
    Out << quint32(10100) << quint32(2);                        // V1 string : one word per character
    Out << qint32('F') << qint32('G') << qint32(0) << qint32(0);
    Out << quint32(simgear::BOOLARRAY_BASE_1) << quint32(0x5);  // bool[0] and bool[2]
    Out << fgShortInt(13000, 1);                                // fallback-model-index

    QDataStream In(&Data, QIODevice::ReadOnly);
    simgear::FGDatagram Datagram;
    Datagram.Read(In);
    QVERIFY(Datagram.IsSane());
    QVERIFY(In.atEnd());
    QCOMPARE(Datagram.PropertyValue(10), 2.0);
    QVERIFY(std::abs(Datagram.PropertyValue(100) - 720.0 / 32767.0) < 1e-6);
    QCOMPARE(Datagram.PropertyValue(906), 12345.0);
    QVERIFY(Datagram.HasProperty(904));
    QCOMPARE(Datagram.Properties().value(1101).string_value, QByteArray("4X-CH"));
    QCOMPARE(Datagram.Properties().value(10100).string_value, QByteArray("FG"));
    QCOMPARE(Datagram.PropertyValue(simgear::BOOLARRAY_BASE_1), 1.0);
    QCOMPARE(Datagram.PropertyValue(simgear::BOOLARRAY_BASE_1 + 1), 0.0);
    QCOMPARE(Datagram.PropertyValue(simgear::BOOLARRAY_BASE_1 + 2), 1.0);
    // Read after the unpadded string
    QCOMPARE(Datagram.PropertyValue(13000), 1.0);

    simgear::FGGenericMap Map;
    Map.BeaconLight = 10312;
    Map.Doors[0] = 10200;
    CAircraftState State;
    State.NumEngine = 1;
    QVERIFY(Datagram.GetAirData(State, Map));
    QVERIFY(std::abs(State.AileronPos - 0.022) < 0.001);
    QVERIFY(std::abs(State.ElevatorPos - 0.5) < 0.001);
    QCOMPARE(State.FlapsIndex, 2);
    QCOMPARE(State.GearPos, 1);
    QVERIFY(State.OnGround);
    QCOMPARE(State.StateEng1, 1);
    QCOMPARE(State.NavLight, 1);
    QCOMPARE(State.BeaconLight, 1);
    QCOMPARE(State.LandingLight, 0);
    QCOMPARE(State.Door1Pos, 82);
    QCOMPARE(State.Squawk, 7000);
    QCOMPARE(State.SquawkMode, 3);

    // An unknown property ends the reading, as in FlightGear
    QByteArray Bad = fgPositionMessage(0);
    QDataStream BadOut(&Bad, QIODevice::WriteOnly | QIODevice::Append);
    BadOut.setByteOrder(QDataStream::BigEndian);
    BadOut.setFloatingPointPrecision(QDataStream::SinglePrecision);
    BadOut << quint32(102) << 0.25f << quint32(9999) << 1.0f << quint32(103) << 0.5f;
    QDataStream BadIn(&Bad, QIODevice::ReadOnly);
    simgear::FGDatagram BadDatagram;
    BadDatagram.Read(BadIn);
    QVERIFY(BadDatagram.IsSane());
    QCOMPARE(BadDatagram.PropertyValue(102), 0.25);
    QVERIFY(!BadDatagram.HasProperty(103));
}

void TestCore::fgDatagramVelocity()
{
    // At 0 N 0 E, heading north, nose up 10 degrees, 50 m/s forward in the body frame
    float Orientation[3];
    EulerToFGOrientation(0.0, 0.0, 0.0, -10.0, 0.0, Orientation);
    const float Velocity[3] = {50.0f, 0.0f, 0.0f};
    QByteArray Data = fgPositionMessage(0, Velocity, Orientation);
    QDataStream In(&Data, QIODevice::ReadOnly);
    simgear::FGDatagram Datagram;
    Datagram.Read(In);
    CAircraftState State;
    QVERIFY(Datagram.GetAirData(State));
    QVERIFY2(std::abs(State.Pitch + 10.0) < 0.01, qPrintable(QString::number(State.Pitch)));
    const double Climb = 50.0 * std::sin(10.0 * M_PI / 180.0) * 196.8503937;
    QVERIFY2(std::abs(State.Vario - Climb) < 1.0, qPrintable(QString::number(State.Vario)));
    const double Ground = 50.0 * std::cos(10.0 * M_PI / 180.0) / SG_KT_TO_MPS;
    QVERIFY2(std::abs(State.GroundSpeed - Ground) < 0.1, qPrintable(QString::number(State.GroundSpeed)));
    QVERIFY(std::abs(State.TASSpeed - 50.0 / SG_KT_TO_MPS) < 0.1);
}

void TestCore::fgDatagramAirDataRoundTrip()
{
    CAircraftState State;
    State.Latitude = 49.0097;
    State.Longitude = 2.5479;
    State.Altitude = 2500.0;
    State.Heading = 135.0;
    State.Pitch = -3.0;
    State.Bank = 15.0;
    State.GroundSpeed = 120.0;
    State.Vario = -700.0;
    State.IASSpeed = 115.0;
    State.AileronPos = -0.3;
    State.ElevatorPos = 0.2;
    State.RudderPos = 0.1;
    State.SpoilerPos = 0.5;
    State.FlapsIndex = 1;
    State.GearPos = 1;
    State.OnGround = false;
    State.LandingLight = 1;
    State.BeaconLight = 1;
    State.StrobeLight = 0;
    State.NavLight = 1;
    State.Door1Pos = 0;
    State.Door2Pos = 100;
    State.Squawk = 4521;
    State.SquawkMode = 3;
    simgear::FGGenericMap Map;
    Map.LandingLight = 10305;
    Map.BeaconLight = 10312;
    Map.StrobeLight = 10313;
    Map.NavLight = simgear::BOOLARRAY_BASE_1 + 3;
    Map.Doors[0] = 10200;
    Map.Doors[1] = 10201;

    simgear::FGDatagram Out;
    Out.SetIdentity("F-GP76", "Aircraft/c172p/Models/c172p.xml");
    QVERIFY(Out.SetAirData(State, Map));
    QByteArray Data;
    QDataStream OutStream(&Data, QIODevice::WriteOnly);
    Out.Write(OutStream);
    QVERIFY(Data.size() > static_cast<qsizetype>(simgear::POS_MSG_LEN));

    QDataStream InStream(&Data, QIODevice::ReadOnly);
    simgear::FGDatagram In;
    In.Read(InStream);
    QVERIFY(In.IsSane());
    QVERIFY(InStream.atEnd());
    simgear::FGHeader Header;
    QVERIFY(In.GetHeader(Header));
    // FlightGear checks the length of the message
    QCOMPARE(static_cast<qsizetype>(Header.MsgLen), Data.size());
    for (auto it = Out.Properties().constBegin(); it != Out.Properties().constEnd(); ++it)
        QVERIFY2(std::abs(In.PropertyValue(it.key(), -1.0) - Out.PropertyValue(it.key())) < 1e-6, qPrintable(QString::number(it.key())));
    // FlightGear elevator positive nose down
    QVERIFY(std::abs(In.PropertyValue(simgear::FGProp::Elevator) + 0.2) < 1e-6);
    QCOMPARE(In.PropertyValue(simgear::FGProp::TransponderAltitude), 2500.0);

    CAircraftState Result;
    QVERIFY(In.GetAirData(Result, Map));
    QVERIFY(std::abs(Result.GroundSpeed - State.GroundSpeed) < 0.01);
    QVERIFY(std::abs(Result.Vario - State.Vario) < 0.5);
    QVERIFY(std::abs(Result.AileronPos - State.AileronPos) < 1e-6);
    QVERIFY(std::abs(Result.ElevatorPos - State.ElevatorPos) < 1e-6);
    QVERIFY(std::abs(Result.RudderPos - State.RudderPos) < 1e-6);
    QVERIFY(std::abs(Result.SpoilerPos - State.SpoilerPos) < 1e-6);
    QCOMPARE(Result.FlapsIndex, State.FlapsIndex);
    QCOMPARE(Result.GearPos, State.GearPos);
    QCOMPARE(Result.LandingLight, 1);
    QCOMPARE(Result.BeaconLight, 1);
    QCOMPARE(Result.StrobeLight, 0);
    QCOMPARE(Result.NavLight, 1);
    QCOMPARE(Result.Door1Pos, 0);
    QCOMPARE(Result.Door2Pos, 100);
    QCOMPARE(Result.Squawk, 4521);
    QCOMPARE(Result.SquawkMode, 3);
    QCOMPARE(Result.IASSpeed, 115.0);

    // Engines : only the engines of the model, and the rpm relays
    State.StateEng1 = 1;
    State.ThrottleEng1 = 50;
    Map.EngineCount = 1;
    Map.EngineType = 0;
    Map.RpmRelays[0] = 322;
    simgear::FGDatagram Piston;
    Piston.SetIdentity("F-GP76", "Aircraft/c172p/Models/c172p.xml");
    QVERIFY(Piston.SetAirData(State, Map));
    QCOMPARE(Piston.PropertyValue(simgear::FGProp::EngineRpm), 1550.0);
    QCOMPARE(Piston.PropertyValue(322), 1550.0);
    QVERIFY(!Piston.HasProperty(312));
    QVERIFY(!Piston.HasProperty(332));
    State.StateEng1 = 0;
    QVERIFY(Piston.SetAirData(State, Map));
    QCOMPARE(Piston.PropertyValue(322), 0.0);
    State.StateEng1 = 1;
    State.StateEng2 = 1;
    State.ThrottleEng2 = 100;
    simgear::FGGenericMap JetMap;
    JetMap.EngineCount = 2;
    JetMap.EngineType = 1;
    simgear::FGDatagram Jet;
    Jet.SetIdentity("F-GP76", "Aircraft/A320/Models/a320.xml");
    QVERIFY(Jet.SetAirData(State, JetMap));
    QCOMPARE(Jet.PropertyValue(simgear::FGProp::EngineN1), 60.0);
    QCOMPARE(Jet.PropertyValue(simgear::FGProp::EngineN1 + 10), 100.0);
    QVERIFY(!Jet.HasProperty(simgear::FGProp::EngineRpm));

    // Transponder in standby : no code, no altitude
    State.SquawkMode = 1;
    simgear::FGDatagram Standby;
    Standby.SetIdentity("F-GP76", "Aircraft/c172p/Models/c172p.xml");
    QVERIFY(Standby.SetAirData(State));
    QCOMPARE(Standby.PropertyValue(simgear::FGProp::TransponderId), double(simgear::FGProp::TransponderNone));
    QCOMPARE(Standby.PropertyValue(simgear::FGProp::TransponderAltitude), double(simgear::FGProp::TransponderNone));
}

void TestCore::atcName_data()
{
    QTest::addColumn<QString>("value");
    QTest::addColumn<QString>("expected");
    QTest::newRow("type key") << "TT:ATCCOM.ATC_NAME CESSNA.0.text" << "CESSNA";
    QTest::newRow("model key") << "TT:ATCCOM.AC_MODEL C172.0.text" << "C172";
    QTest::newRow("model key underscore") << "TT:ATCCOM.AC_MODEL_B738.0.text" << "B738";
    QTest::newRow("key without TT") << "ATCCOM.AC_MODEL A320.0.text" << "A320";
    QTest::newRow("literal") << "$$:Cessna" << "Cessna";
    QTest::newRow("plain") << " C172 " << "C172";
    QTest::newRow("plain with dot") << "Cessna 172P (160 hp)" << "Cessna 172P (160 hp)";
    QTest::newRow("empty") << "" << "";
}

void TestCore::atcName()
{
    QFETCH(QString, value);
    QFETCH(QString, expected);
    QCOMPARE(::atcName(value), expected);
}

void TestCore::updateParse()
{
    const QByteArray Json = R"({"app":"ffs2play","channel":"beta","update_available":true,"mandatory":true,
        "latest":{"version":"2.5.0","prerelease":true,"published":"2026-11-01T12:00:00Z","notes":"## Notes",
                  "page_url":"https://github.com/Artemia76/ffs2play/releases/tag/2.5.0","requires":{"ffs2play":"2.4.3"}},
        "asset":{"name":"ffs2play_2.5.0-1+debian13_amd64.deb","url":"https://example.org/p.deb","size":1234,
                 "sha256":"ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef0123456789","format":"deb"},
        "alternatives":[{"name":"ffs2play-2.5.0-x86_64.AppImage","url":"https://example.org/a","size":9,"format":"appimage"}],
        "reason":null,"future_field":1})";
    SUpdateInfo Info;
    QVERIFY(UpdateInfo::parse(Json, Info));
    QVERIFY(Info.Available);
    QVERIFY(Info.Mandatory);
    QVERIFY(Info.Prerelease);
    QCOMPARE(Info.Version, QString("2.5.0"));
    QCOMPARE(Info.RequiredClient, QString("2.4.3"));
    QVERIFY(Info.HasAsset);
    QCOMPARE(Info.Asset.Format, QString("deb"));
    QCOMPARE(Info.Asset.Size, qint64(1234));
    QCOMPARE(Info.Asset.Sha256, QString("abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789"));
    QCOMPARE(Info.Alternatives.size(), 1);
    QVERIFY(Info.Alternatives.first().Sha256.isEmpty());
    QVERIFY(Info.Reason.isEmpty());

    // no package for this system
    SUpdateInfo None;
    QVERIFY(UpdateInfo::parse(R"({"app":"xffs2play","update_available":true,"mandatory":false,
        "latest":{"version":"2.2.0-beta1"},"asset":null,"alternatives":[],"reason":"client_too_old"})", None));
    QVERIFY(!None.HasAsset);
    QCOMPARE(None.Reason, QString("client_too_old"));
}

void TestCore::updateParseInvalid()
{
    SUpdateInfo Info;
    QVERIFY(!UpdateInfo::parse("", Info));
    QVERIFY(!UpdateInfo::parse("<html>", Info));
    QVERIFY(!UpdateInfo::parse(R"({"error":"catalog_unavailable"})", Info));
    QVERIFY(!UpdateInfo::parse(R"({"error":"invalid_parameter","field":"os"})", Info));
    // update without version : not usable
    QVERIFY(UpdateInfo::parse(R"({"update_available":true,"latest":null})", Info));
    QVERIFY(!Info.Available);
}

void TestCore::updateOsRelease()
{
    QTemporaryFile File;
    QVERIFY(File.open());
    File.write("# comment\nNAME=\"Linux Mint\"\nID=linuxmint\nVERSION_ID=\"22.1\"\nID_LIKE='ubuntu debian'\nBROKEN\n");
    File.close();
    const SOsRelease Release = UpdateInfo::readOsRelease(File.fileName());
    QCOMPARE(Release.Id, QString("linuxmint"));
    QCOMPARE(Release.VersionId, QString("22.1"));
    QCOMPARE(Release.IdLike, QString("ubuntu debian"));
    QVERIFY(UpdateInfo::readOsRelease("/does/not/exist").Id.isEmpty());
}

void TestCore::updateInstallCommand()
{
    QCOMPARE(UpdateInfo::installCommand("deb", "/tmp/p.deb", false), QStringList({"apt-get", "install", "-y", "/tmp/p.deb"}));
    QCOMPARE(UpdateInfo::installCommand("rpm", "/tmp/p.rpm", false), QStringList({"dnf", "install", "-y", "/tmp/p.rpm"}));
    QCOMPARE(UpdateInfo::installCommand("rpm", "/tmp/p.rpm", true).first(), QString("zypper"));
    QVERIFY(UpdateInfo::installCommand("rpm", "/tmp/p.rpm", true).contains("--allow-unsigned-rpm"));
    QCOMPARE(UpdateInfo::installCommand("arch", "/tmp/p.pkg.tar.zst", false).first(), QString("pacman"));
    QVERIFY(UpdateInfo::installCommand("tgz", "/tmp/p.tar.gz", false).isEmpty());
}

void TestCore::updateSha256()
{
    QTemporaryFile File;
    QVERIFY(File.open());
    File.write("abc");
    File.close();
    // FIPS 180-2 test vector
    QVERIFY(UpdateInfo::checkSha256(File.fileName(), "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"));
    QVERIFY(!UpdateInfo::checkSha256(File.fileName(), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ae"));
    QVERIFY(!UpdateInfo::checkSha256(File.fileName(), ""));
    QVERIFY(!UpdateInfo::checkSha256("/does/not/exist", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

void TestCore::updateIsNewer()
{
    QVERIFY(UpdateInfo::isNewer("2.5.0", "2.4.3"));
    QVERIFY(UpdateInfo::isNewer("3.0.0", "2.9.9"));
    QVERIFY(UpdateInfo::isNewer("2.10.0", "2.9.0"));
    QVERIFY(!UpdateInfo::isNewer("2.4.3", "2.4.3"));
    // the major version is compared too (bug of the former check)
    QVERIFY(!UpdateInfo::isNewer("2.9.0", "3.0.0"));
}

void TestCore::updateSkipName()
{
    SUpdateInfo Info;
    Info.Version = "2.7.0";
    Info.Prerelease = true;
    const QString Beta = UpdateInfo::skipName(Info);
    // the beta becomes the release : same version, offered again
    Info.Prerelease = false;
    QVERIFY(UpdateInfo::skipName(Info) != Beta);
    // same value as before 2.7.0 : a version skipped with an older FFS2Play stays skipped
    QCOMPARE(UpdateInfo::skipName(Info), QString("2.7.0"));
}

void TestCore::updateIsWanted()
{
    SUpdateInfo Release, Beta, Mandatory;
    Beta.Prerelease = true;
    Mandatory.Mandatory = true;
    QVERIFY(UpdateInfo::isWanted(Release, true, false));
    QVERIFY(!UpdateInfo::isWanted(Release, false, false));
    QVERIFY(UpdateInfo::isWanted(Release, false, true));    // the beta channel includes the releases
    QVERIFY(!UpdateInfo::isWanted(Beta, true, false));
    QVERIFY(UpdateInfo::isWanted(Beta, true, true));
    QVERIFY(UpdateInfo::isWanted(Mandatory, false, false));
}

void TestCore::updateQuery()
{
    const QUrlQuery Client = UpdateInfo::query("ffs2play", "2.4.3", true);
    QCOMPARE(Client.queryItemValue("app"), QString("ffs2play"));
    QCOMPARE(Client.queryItemValue("version"), QString("2.4.3"));
    QCOMPARE(Client.queryItemValue("channel"), QString("beta"));
    QCOMPARE(Client.queryItemValue("os"), UpdateInfo::osName());
    QVERIFY(Client.hasQueryItem("format"));
    const QUrlQuery Plugin = UpdateInfo::query("xffs2play", "2.0.5", false, "2.5.0");
    QCOMPARE(Plugin.queryItemValue("channel"), QString("stable"));
    QCOMPARE(Plugin.queryItemValue("client_version"), QString("2.5.0"));
    QVERIFY(!Plugin.hasQueryItem("format"));
}

namespace
{
    /// Plugin package as built by the xffs2play CI : xffs2play/64/<os>.xpl and resources
    QString writePluginZip(const QString& pFolder, const QByteArray& pMarker, const QString& pExtraEntry = QString())
    {
        const QString Path = pFolder + "/xffs2play_9_9_9.zip";
        QZipWriter Zip(Path);
        Zip.addDirectory("xffs2play");
        Zip.addFile("xffs2play/64/lin.xpl", pMarker);
        Zip.addFile("xffs2play/64/win.xpl", pMarker);
        Zip.addFile("xffs2play/Resources/related.txt", "related");
        if (!pExtraEntry.isEmpty()) Zip.addFile(pExtraEntry, "evil");
        Zip.close();
        return Path;
    }

    QByteArray readAll(const QString& pPath)
    {
        QFile File(pPath);
        return File.open(QIODevice::ReadOnly) ? File.readAll() : QByteArray();
    }
}

void TestCore::pluginPackageInstall()
{
    QTemporaryDir Dir;
    QVERIFY(Dir.isValid());
    const QString Plugins = Dir.path() + "/X-Plane 12/Resources/plugins";
    QVERIFY(QDir().mkpath(Plugins + "/xffs2play/Resources/CSL"));
    QFile Old(Plugins + "/xffs2play/64/lin.xpl");
    QVERIFY(QDir().mkpath(Plugins + "/xffs2play/64"));
    QVERIFY(Old.open(QIODevice::WriteOnly));
    Old.write("old");
    Old.close();
    // remains of an interrupted update
    QVERIFY(QDir().mkpath(Plugins + "/xffs2play.old/64"));

    const QString Zip = writePluginZip(Dir.path(), "new");
    QString Error;
    QVERIFY2(PluginPackage::install(Zip, Plugins, Error), qPrintable(Error));
    QCOMPARE(readAll(Plugins + "/xffs2play/64/lin.xpl"), QByteArray("new"));
    QCOMPARE(readAll(Plugins + "/xffs2play/Resources/related.txt"), QByteArray("related"));
    // the old folder is replaced, not merged : the former bundled CSL disappear
    QVERIFY(!QFileInfo::exists(Plugins + "/xffs2play/Resources/CSL"));
    QVERIFY(!QFileInfo::exists(Plugins + "/xffs2play.old"));
    QVERIFY(!QFileInfo::exists(Plugins + "/xffs2play.new"));

    // first installation (no plugin yet)
    const QString Other = Dir.path() + "/X-Plane 11/Resources/plugins";
    QVERIFY(QDir().mkpath(Other));
    QVERIFY2(PluginPackage::install(Zip, Other, Error), qPrintable(Error));
    QCOMPARE(readAll(Other + "/xffs2play/64/win.xpl"), QByteArray("new"));
}

void TestCore::pluginPackageRejected()
{
    QTemporaryDir Dir;
    QVERIFY(Dir.isValid());
    const QString Plugins = Dir.path() + "/plugins";
    QVERIFY(QDir().mkpath(Plugins + "/xffs2play/64"));
    QFile Old(Plugins + "/xffs2play/64/lin.xpl");
    QVERIFY(Old.open(QIODevice::WriteOnly));
    Old.write("old");
    Old.close();
    QString Error;

    // path traversal : nothing written outside, installed plugin untouched
    const QString Evil = writePluginZip(Dir.path(), "new", "xffs2play/../../evil.txt");
    QVERIFY(!PluginPackage::install(Evil, Plugins, Error));
    QVERIFY(!Error.isEmpty());
    QVERIFY(!QFileInfo::exists(Dir.path() + "/evil.txt"));
    QCOMPARE(readAll(Plugins + "/xffs2play/64/lin.xpl"), QByteArray("old"));
    QVERIFY(!QFileInfo::exists(Plugins + "/xffs2play.new"));

    // not a plugin package
    const QString Wrong = Dir.path() + "/other.zip";
    {
        QZipWriter Zip(Wrong);
        Zip.addFile("README.txt", "nothing");
        Zip.close();
    }
    QVERIFY(!PluginPackage::install(Wrong, Plugins, Error));
    QVERIFY(!PluginPackage::install(Dir.path() + "/missing.zip", Plugins, Error));
    QCOMPARE(readAll(Plugins + "/xffs2play/64/lin.xpl"), QByteArray("old"));
}

namespace
{
    using steady = CTrajectory::monotonic;
    steady at(double pMs) { return steady(duration_cast<steady::duration>(duration<double, std::milli>(pMs))); }
    datetime wall(double pMs) { return datetime(milliseconds(1700000000000LL + std::llround(pMs))); }
}

void TestCore::clockMeasure()
{
    CClockMeasure Clock;
    // drift of 50 ppm during one hour, a ping every 5 s of 20 to 60 ms, exact when it is the shortest
    double Worst = 0;
    quint32 Seed = 1;
    for (int Second = 0; Second <= 3600; Second += 5)
    {
        Seed = Seed * 1103515245u + 12345u;
        const int Extra = (Second == 0) ? 0 : static_cast<int>((Seed >> 16) % 40);
        const double Real = 1000 + Second * 0.05;
        const timespan Used = Clock.add(milliseconds(20 + Extra), milliseconds(std::llround(Real) + Extra / 2), at(Second * 1000.0));
        Worst = std::max(Worst, std::fabs(static_cast<double>(Used.count()) - Real));
    }
    QVERIFY2(Worst < 12, qPrintable(QString::number(Worst)));

    // a single very long ping changes nothing
    Clock.reset();
    QCOMPARE(Clock.add(milliseconds(20), milliseconds(500), at(0)), milliseconds(500));
    QCOMPARE(Clock.add(milliseconds(900), milliseconds(1300), at(5000)), milliseconds(500));
    QCOMPARE(Clock.add(milliseconds(21), milliseconds(502), at(10000)), milliseconds(500));
    // longer network path : used once the old measures are forgotten, even beyond one second
    for (int Time = 15000; Time <= 70000; Time += 5000) Clock.add(milliseconds(1200), milliseconds(510), at(Time));
    QCOMPARE(Clock.add(milliseconds(1200), milliseconds(511), at(75000)), milliseconds(511));
}

void TestCore::trajectorySmooth_data()
{
    QTest::addColumn<double>("Fps");
    QTest::addColumn<double>("SlowFps");
    QTest::addColumn<double>("Freeze");
    QTest::addColumn<double>("Jitter");
    QTest::addColumn<double>("ClockStep");
    QTest::addColumn<double>("MaxError");

    QTest::newRow("60 fps") << 60.0 << 60.0 << 0.0 << 0.0 << 0.0 << 1.0;
    QTest::newRow("144 fps") << 144.0 << 144.0 << 0.0 << 0.0 << 0.0 << 1.0;
    QTest::newRow("25 to 60 fps") << 60.0 << 25.0 << 0.0 << 0.0 << 0.0 << 1.0;
    QTest::newRow("freeze of 500 ms") << 60.0 << 60.0 << 500.0 << 0.0 << 0.0 << 1.0;
    QTest::newRow("jitter of 16 ms") << 60.0 << 60.0 << 0.0 << 16.0 << 0.0 << 5.0;
    // 120 m/s : 100 ms of clock error are 12 m, reached without jump
    QTest::newRow("clock +100 ms") << 60.0 << 60.0 << 0.0 << 0.0 << 100.0 << 13.0;
    QTest::newRow("clock -100 ms") << 60.0 << 60.0 << 0.0 << 0.0 << -100.0 << 13.0;
}

///
/// \brief Aircraft at 120 m/s : a datagram every 200 ms, received 40 ms later
///
void TestCore::trajectorySmooth()
{
    QFETCH(double, Fps);
    QFETCH(double, SlowFps);
    QFETCH(double, Freeze);
    QFETCH(double, Jitter);
    QFETCH(double, ClockStep);
    QFETCH(double, MaxError);
    const double Latency = 40, Speed = 0.12, MetresPerDegree = 111120;
    const double SenderClock = -3600000;      // clock of the sender one hour late
    const auto Position = [&](double pMs) { TrajectoryPoint P; P.Latitude = 45 + Speed * pMs / MetresPerDegree; return P; };

    CTrajectory Trajectory;
    Trajectory.setClockOffset(milliseconds(3600000));
    quint32 Seed = 1;
    double NextSent = 0, Previous = 0, Time = 0, ErrorMax = 0, RateMin = 10, RateMax = 0;
    bool Started = false, ClockChanged = false, Frozen = false;
    while (Time < 60000)
    {
        double Frame = 1000 / ((static_cast<int>(Time / 4000) % 2) ? SlowFps : Fps);
        if (!Frozen && (Time > 20000) && (Freeze > 0)) { Frame = Freeze; Frozen = true; }
        Time += Frame;
        if (!ClockChanged && (Time > 30000))
        {
            Trajectory.setClockOffset(milliseconds(3600000 + std::llround(ClockStep)));
            ClockChanged = true;
        }
        for (; NextSent + Latency <= Time; NextSent += 200)
        {
            Seed = Seed * 1103515245u + 12345u;
            const double Shift = Jitter * ((Seed >> 16) & 0x7fff) / 32768.0;
            QCOMPARE(Trajectory.addPoint(wall(NextSent + Shift + SenderClock), Position(NextSent), at(Time)), CTrajectory::Result::ACCEPTED);
            if (!Started) Trajectory.start(Position(NextSent), at(Time));
            Started = true;
            Trajectory.retarget(wall(Time), at(Time));
        }
        if (!Started) continue;
        const double Displayed = (Trajectory.advance(at(Time)).Latitude - 45) * MetresPerDegree;
        if (Time > 5000)
        {
            ErrorMax = std::max(ErrorMax, std::fabs(Displayed - Speed * Time));
            RateMin = std::min(RateMin, (Displayed - Previous) / Frame / Speed);
            RateMax = std::max(RateMax, (Displayed - Previous) / Frame / Speed);
        }
        Previous = Displayed;
    }
    const QString Message = QString("error %1 m, speed %2 to %3").arg(ErrorMax).arg(RateMin).arg(RateMax);
    QVERIFY2(ErrorMax < MaxError, qPrintable(Message));
    QVERIFY2((RateMin > 0.9) && (RateMax < 1.1), qPrintable(Message));
}

namespace
{
    ///
    /// \brief Real flight of a peer at 120 m/s, one state per millisecond (metres, radians)
    ///
    struct FlightState { double North = 0, East = 0, Up = 0, ClimbRate = 0, Heading = 0, Bank = 0; };
    const double FLIGHT_SPEED = 120, FLIGHT_METRES_PER_DEGREE = 111120, FLIGHT_LATITUDE = 45;

    std::vector<FlightState> flight(bool pTurn, bool pClimb, int pDuration)
    {
        const std::array<double, 6> Banks = { 0, 35, -35, 0, 20, -45 };
        const std::array<double, 4> Climbs = { 0, 8, -8, 0 };
        std::vector<FlightState> States;
        FlightState S;
        double BankDegrees = 0;
        for (int Time = 0; Time < pDuration; Time++)
        {
            States.push_back(S);
            const double Dt = 0.001;
            // roll of 15 degrees per second at most, climb rate reached progressively
            const double WantedBank = pTurn ? Banks[(Time / 4000) % Banks.size()] : 0;
            BankDegrees += std::clamp((WantedBank - BankDegrees) * 2, -15.0, 15.0) * Dt;
            S.Bank = BankDegrees * std::numbers::pi / 180;
            S.ClimbRate += ((pClimb ? Climbs[(Time / 5000) % Climbs.size()] : 0) - S.ClimbRate) * Dt;
            S.Heading += 9.81 * std::tan(S.Bank) / FLIGHT_SPEED * Dt;
            S.North += FLIGHT_SPEED * std::cos(S.Heading) * Dt;
            S.East += FLIGHT_SPEED * std::sin(S.Heading) * Dt;
            S.Up += S.ClimbRate * Dt;
        }
        return States;
    }

    FlightState stateAt(const std::vector<FlightState>& pFlight, double pMs)
    {
        const size_t Index = static_cast<size_t>(pMs);
        const FlightState& A = pFlight[Index];
        const FlightState& B = pFlight[Index + 1];
        const double Part = pMs - static_cast<double>(Index);
        const auto Mix = [&](double FlightState::* F) { return A.*F + (B.*F - A.*F) * Part; };
        return { Mix(&FlightState::North), Mix(&FlightState::East), Mix(&FlightState::Up),
                 Mix(&FlightState::ClimbRate), Mix(&FlightState::Heading), Mix(&FlightState::Bank) };
    }

    double eastDegree() { return FLIGHT_METRES_PER_DEGREE * std::cos(FLIGHT_LATITUDE * std::numbers::pi / 180); }

    TrajectoryPoint toPoint(const FlightState& pState, bool pSpeeds)
    {
        TrajectoryPoint P;
        P.Latitude = FLIGHT_LATITUDE + pState.North / FLIGHT_METRES_PER_DEGREE;
        P.Longitude = 2 + pState.East / eastDegree();
        P.Altitude = 3000 + pState.Up / 0.3048;
        P.Heading = std::fmod(pState.Heading * 180 / std::numbers::pi + 3600, 360.0);
        P.Bank = pState.Bank * 180 / std::numbers::pi;
        if (pSpeeds)
        {
            P.GroundSpeed = FLIGHT_SPEED * 3600 / 1852;
            P.VerticalSpeed = pState.ClimbRate / 0.3048 * 60;
        }
        return P;
    }

    double percentile99(std::vector<double> pValues)
    {
        std::sort(pValues.begin(), pValues.end());
        return pValues[pValues.size() * 99 / 100];
    }
}

void TestCore::trajectoryManoeuvre_data()
{
    QTest::addColumn<bool>("Turn");
    QTest::addColumn<bool>("Climb");
    QTest::addColumn<int>("Interval");
    QTest::addColumn<double>("Loss");
    QTest::addColumn<double>("NetJitter");
    QTest::addColumn<double>("StampJitter");
    QTest::addColumn<bool>("Speeds");
    QTest::addColumn<double>("MeanError");
    QTest::addColumn<double>("SpeedJump");
    QTest::addColumn<double>("BankError");
    QTest::addColumn<double>("RollJump");

    //                                          turn     climb    ms     loss    net     stamp   speeds   error m, speed jump m/s, bank error deg, roll jump deg/s
    QTest::newRow("straight 200 ms")         << false << false << 200 << 0.0 <<  5.0 << 16.0 << true  <<  0.30 <<  1.00 <<  1.00 <<  1.00;
    QTest::newRow("straight 50 ms")          << false << false <<  50 << 0.0 <<  5.0 << 16.0 << true  <<  0.20 <<  1.00 <<  1.00 <<  1.00;
    QTest::newRow("climb 200 ms")            << false << true  << 200 << 0.0 <<  5.0 << 16.0 << true  <<  0.45 <<  1.00 <<  1.00 <<  1.00;
    QTest::newRow("turn 200 ms exact time")  << true  << false << 200 << 0.0 <<  5.0 <<  0.0 << true  <<  0.15 <<  0.20 <<  5.50 << 10.20;
    QTest::newRow("turn 50 ms exact time")   << true  << false <<  50 << 0.0 <<  5.0 <<  0.0 << true  <<  0.05 <<  0.10 <<  1.70 << 12.50;
    QTest::newRow("manoeuvre 200 ms")        << true  << true  << 200 << 0.0 <<  5.0 << 16.0 << true  <<  0.45 <<  1.00 <<  5.50 << 10.20;
    QTest::newRow("manoeuvre 100 ms")        << true  << true  << 100 << 0.0 <<  5.0 << 16.0 << true  <<  0.35 <<  1.00 <<  3.00 << 13.00;
    QTest::newRow("manoeuvre 50 ms")         << true  << true  <<  50 << 0.0 <<  5.0 << 16.0 << true  <<  0.30 <<  1.00 <<  1.70 << 12.00;
    QTest::newRow("200 ms, 10 % lost")       << true  << true  << 200 << 0.1 << 30.0 << 16.0 << true  <<  0.50 <<  1.00 <<  7.00 << 11.00;
    QTest::newRow("50 ms, 10 % lost")        << true  << true  <<  50 << 0.1 << 30.0 << 16.0 << true  <<  0.35 <<  1.00 <<  2.20 << 14.00;
    QTest::newRow("200 ms, no speed sent")   << true  << true  << 200 << 0.0 <<  5.0 << 16.0 << false <<  0.90 <<  2.50 <<  5.50 << 10.20;
    QTest::newRow("50 ms, no speed sent")    << true  << true  <<  50 << 0.0 <<  5.0 << 16.0 << false <<  0.50 <<  2.50 <<  1.70 << 12.00;
}

///
/// \brief Turns and climbs, datagrams lost, received late or with an inaccurate time
///
void TestCore::trajectoryManoeuvre()
{
    QFETCH(bool, Turn);
    QFETCH(bool, Climb);
    QFETCH(int, Interval);
    QFETCH(double, Loss);
    QFETCH(double, NetJitter);
    QFETCH(double, StampJitter);
    QFETCH(bool, Speeds);
    QFETCH(double, MeanError);
    QFETCH(double, SpeedJump);
    QFETCH(double, BankError);
    QFETCH(double, RollJump);
    const int Duration = 60000;
    const double Latency = 40, Frame = 1000.0 / 60;
    const std::vector<FlightState> Flight = flight(Turn, Climb, Duration + 1000);
    quint32 Seed = 1;
    const auto Random = [&]() { Seed = Seed * 1103515245u + 12345u; return ((Seed >> 16) & 0x7fff) / 32768.0; };

    struct Datagram { double Arrival, Stamp; FlightState State; };
    std::vector<Datagram> Datagrams;
    for (int Sent = 0; Sent < Duration; Sent += Interval)
    {
        const double Lost = Random(), Net = Random(), Stamp = Random();
        if (Lost < Loss) continue;
        Datagrams.push_back({ Sent + Latency + Net * NetJitter, Sent + (Stamp - 0.5) * StampJitter, Flight[static_cast<size_t>(Sent)] });
    }
    std::stable_sort(Datagrams.begin(), Datagrams.end(), [](const Datagram& A, const Datagram& B) { return A.Arrival < B.Arrival; });

    CTrajectory Trajectory;
    Trajectory.setClockOffset(milliseconds(0));
    std::vector<double> Errors, Jumps, Banks, Rolls;
    std::array<std::array<double, 3>, 3> Last{};
    std::array<double, 3> LastBank{};
    size_t Next = 0;
    bool Started = false;
    for (double Time = Frame; Time < Duration; Time += Frame)
    {
        for (; (Next < Datagrams.size()) && (Datagrams[Next].Arrival <= Time); Next++)
        {
            const TrajectoryPoint Point = toPoint(Datagrams[Next].State, Speeds);
            if (Trajectory.addPoint(wall(Datagrams[Next].Stamp), Point, at(Time)) != CTrajectory::Result::ACCEPTED) continue;
            if (!Started) Trajectory.start(Point, at(Time));
            Started = true;
            Trajectory.retarget(wall(Time), at(Time));
        }
        if (!Started) continue;
        const TrajectoryPoint Shown = Trajectory.advance(at(Time));
        const FlightState Real = stateAt(Flight, Time);
        Last[0] = Last[1];
        Last[1] = Last[2];
        Last[2] = { (Shown.Latitude - FLIGHT_LATITUDE) * FLIGHT_METRES_PER_DEGREE - Real.North,
                    (Shown.Longitude - 2) * eastDegree() - Real.East, (Shown.Altitude - 3000) * 0.3048 - Real.Up };
        LastBank = { LastBank[1], LastBank[2], Shown.Bank - Real.Bank * 180 / std::numbers::pi };
        if (Time < 3000) continue;
        Errors.push_back(std::hypot(Last[2][0], Last[2][1], Last[2][2]));
        std::array<double, 3> Jump{};
        for (size_t i = 0; i < 3; i++) Jump[i] = (Last[2][i] - 2 * Last[1][i] + Last[0][i]) / Frame * 1000;
        Jumps.push_back(std::hypot(Jump[0], Jump[1], Jump[2]));
        Banks.push_back(std::fabs(LastBank[2]));
        Rolls.push_back(std::fabs(LastBank[2] - 2 * LastBank[1] + LastBank[0]) / Frame * 1000);
    }
    const double Mean = std::accumulate(Errors.begin(), Errors.end(), 0.0) / static_cast<double>(Errors.size());
    const double Jump99 = percentile99(Jumps), Bank99 = percentile99(Banks), Roll99 = percentile99(Rolls);
    const QString Message = QString("mean error %1 m, 99 % %2 m ; speed jump 99 % %3 m/s ; bank error 99 % %4 degrees ; roll jump 99 % %5 degrees/s")
                                .arg(Mean, 0, 'f', 2).arg(percentile99(Errors), 0, 'f', 2).arg(Jump99, 0, 'f', 2).arg(Bank99, 0, 'f', 2).arg(Roll99, 0, 'f', 2);
    qInfo("%s", qPrintable(Message));
    QVERIFY2(Mean < MeanError, qPrintable(Message));
    QVERIFY2(Jump99 < SpeedJump, qPrintable(Message));
    QVERIFY2(Bank99 < BankError, qPrintable(Message));
    QVERIFY2(Roll99 < RollJump, qPrintable(Message));
}

void TestCore::trajectoryLateDatagram()
{
    CTrajectory Trajectory;
    Trajectory.setClockOffset(milliseconds(50));
    TrajectoryPoint Point;
    QCOMPARE(Trajectory.addPoint(wall(0), Point, at(0)), CTrajectory::Result::ACCEPTED);
    QCOMPARE(Trajectory.addPoint(wall(400), Point, at(400)), CTrajectory::Result::ACCEPTED);
    QCOMPARE(Trajectory.addPoint(wall(200), Point, at(410)), CTrajectory::Result::LATE);
    QCOMPARE(Trajectory.addPoint(wall(400), Point, at(420)), CTrajectory::Result::LATE);
    QCOMPARE(Trajectory.lastPointTime(), wall(450));
    QCOMPARE(Trajectory.addPoint(wall(600), Point, at(600)), CTrajectory::Result::ACCEPTED);
}

void TestCore::trajectoryClockChange()
{
    // clock of the sender set back by one minute : not rejected until it catches up
    CTrajectory Trajectory;
    Trajectory.setClockOffset(milliseconds(0));
    TrajectoryPoint Point;
    Trajectory.addPoint(wall(0), Point, at(0));
    Trajectory.addPoint(wall(200), Point, at(200));
    QCOMPARE(Trajectory.addPoint(wall(400 - 60000), Point, at(400)), CTrajectory::Result::RESTARTED);
    QCOMPARE(Trajectory.lastPointTime(), wall(400));
    QCOMPARE(Trajectory.addPoint(wall(600 - 60000), Point, at(600)), CTrajectory::Result::ACCEPTED);
    QCOMPARE(Trajectory.lastPointTime(), wall(600));
    // large correction : the local times stay in order
    Trajectory.setClockOffset(milliseconds(50000));
    QCOMPARE(Trajectory.addPoint(wall(800 - 60000), Point, at(800)), CTrajectory::Result::ACCEPTED);
    QVERIFY(Trajectory.lastPointTime() > wall(600));
}

void TestCore::trajectoryAngles()
{
    // turn through the north, over the 180th meridian : 10 degrees and 0.01 degree per second
    CTrajectory Trajectory;
    Trajectory.setClockOffset(milliseconds(0));
    for (int Time = 0; Time <= 4000; Time += 20)
    {
        if (Time % 200 == 0)
        {
            TrajectoryPoint Point;
            Point.Heading = std::fmod(340 + Time / 100.0, 360.0);
            Point.Longitude = std::remainder(179.98 + Time / 100000.0, 360.0);
            Trajectory.addPoint(wall(Time), Point, at(Time));
            if (Time == 0) Trajectory.start(Point, at(Time));
            Trajectory.retarget(wall(Time), at(Time));
        }
        const TrajectoryPoint& Shown = Trajectory.advance(at(Time));
        QVERIFY((Shown.Heading >= 0) && (Shown.Heading < 360));
        QVERIFY(std::fabs(std::remainder(Shown.Heading - 340 - Time / 100.0, 360.0)) < 3);
        QVERIFY(std::fabs(std::remainder(Shown.Longitude - 179.98 - Time / 100000.0, 360.0)) < 0.003);
    }
}

void TestCore::trajectoryAltitudeAndJump()
{
    // on the ground the caller gives the altitude ; after the take-off, the one of the peer is reached without jump
    CTrajectory Trajectory;
    Trajectory.setClockOffset(milliseconds(0));
    TrajectoryPoint Point;
    Point.Altitude = 110;
    Point.Latitude = 45;
    double Previous = 100;
    for (int Time = 0; Time <= 4000; Time += 20)
    {
        if (Time % 200 == 0)
        {
            Trajectory.addPoint(wall(Time), Point, at(Time));
            if (Time == 0) Trajectory.start(Point, at(Time));
            Trajectory.retarget(wall(Time), at(Time));
        }
        double Altitude = Trajectory.advance(at(Time)).Altitude;
        if (Time < 2000)
        {
            Trajectory.setAltitude(100);
            Altitude = 100;
        }
        QVERIFY2((Altitude >= Previous - 0.001) && (Altitude - Previous < 0.8), qPrintable(QString::number(Altitude - Previous)));
        Previous = Altitude;
    }
    QVERIFY(std::fabs(Previous - 110) < 0.1);

    // aircraft moved elsewhere by its pilot : displayed there at once
    Point.Latitude = 46;
    Trajectory.addPoint(wall(4200), Point, at(4200));
    Trajectory.addPoint(wall(4400), Point, at(4400));
    Trajectory.retarget(wall(4400), at(4400));
    QVERIFY(std::fabs(Trajectory.advance(at(4400)).Latitude - 46) < 0.0001);
}

void TestCore::trajectoryStale()
{
    CTrajectory Trajectory;
    Trajectory.setClockOffset(milliseconds(0));
    TrajectoryPoint Point;
    Trajectory.addPoint(wall(0), Point, at(0));
    Trajectory.start(Point, at(0));
    Point.Altitude = 10;
    Trajectory.addPoint(wall(200), Point, at(200));
    Trajectory.retarget(wall(200), at(200));
    const double Moving = Trajectory.advance(at(4000)).Altitude;
    QVERIFY(Moving > 100);
    // no more datagram : slowed down, then stopped without jump
    double Previous = Moving, Step = 50 * 0.02;
    for (int Time = 4020; Time <= 5300; Time += 20)
    {
        const double Altitude = Trajectory.advance(at(Time)).Altitude;
        QVERIFY((Altitude - Previous > -0.01) && (Altitude - Previous < Step + 0.01));
        Step = Altitude - Previous;
        Previous = Altitude;
    }
    QVERIFY(std::fabs(Trajectory.advance(at(6000)).Altitude - Previous) < 0.001);
    QVERIFY(std::fabs(Trajectory.advance(at(20000)).Altitude - Previous) < 0.001);
}

void TestCore::translationOfCountry_data()
{
    QTest::addColumn<QString>("Locale");
    QTest::addColumn<QString>("Expected");
    QTest::newRow("France") << "fr_FR" << "Attention";
    QTest::newRow("Canada, French") << "fr_CA" << "Attention";
    QTest::newRow("Belgium, French") << "fr_BE" << "Attention";
    QTest::newRow("Switzerland, French") << "fr_CH" << "Attention";
    QTest::newRow("Canada, English") << "en_CA" << QString();
    QTest::newRow("Spain") << "es_ES" << "Advertencia";
    QTest::newRow("Mexico") << "es_MX" << "Advertencia";
}

void TestCore::translationOfCountry()
{
    QFETCH(QString, Locale);
    QFETCH(QString, Expected);
    QTranslator Translator;
    // same call as main.cpp, on the files embedded in the application
    const bool Loaded = Translator.load(QLocale(Locale), "ffs2play", "_", TRANSLATIONS_DIR);
    QCOMPARE(Loaded, !Expected.isEmpty());
    QCOMPARE(Translator.translate("DialogProfils", "Warning"), Expected);
}

void TestCore::peerPortDecision_data()
{
    QTest::addColumn<int>("Announced");
    QTest::addColumn<int>("Reply");
    QTest::addColumn<int>("Sender");
    QTest::addColumn<bool>("Shared");
    QTest::addColumn<int>("Expected");
    const int Accept = int(PeerPort::Decision::ACCEPT), Adopt = int(PeerPort::Decision::ADOPT), Refuse = int(PeerPort::Decision::REFUSE);
    QTest::newRow("announced port") << 54857 << 54857 << 54857 << false << Accept;
    QTest::newRow("announced port, shared address") << 54857 << 54857 << 54857 << true << Accept;
    // NDR755 on 2026-12-21 : 54857 rewritten to 26620 by its router
    QTest::newRow("rewritten port learnt") << 54857 << 54857 << 26620 << false << Adopt;
    QTest::newRow("learnt port") << 54857 << 26620 << 26620 << false << Accept;
    QTest::newRow("router gives another port") << 54857 << 26620 << 31000 << false << Adopt;
    QTest::newRow("back to the announced port") << 54857 << 26620 << 54857 << false << Adopt;
    QTest::newRow("back to the announced port, shared address") << 54857 << 26620 << 54857 << true << Adopt;
    // two players behind one public IP : the port of the other one must not be taken
    QTest::newRow("other player behind the same IP") << 54857 << 54857 << 54858 << true << Refuse;
    QTest::newRow("learnt port, shared address") << 54857 << 26620 << 26620 << true << Accept;
}

void TestCore::peerPortDecision()
{
    QFETCH(int, Announced);
    QFETCH(int, Reply);
    QFETCH(int, Sender);
    QFETCH(bool, Shared);
    QFETCH(int, Expected);
    QCOMPARE(int(PeerPort::decide(quint16(Announced), quint16(Reply), quint16(Sender), Shared)), Expected);
}

namespace
{
    /// Binding answer with one address attribute : 192.0.2.1 is the address of the RFC 5769 test vectors
    QByteArray stunAnswer(const QByteArray& pTransaction, quint16 pPort, bool pXor = true)
    {
        const quint16 Port = pPort ^ (pXor ? 0x2112 : 0);
        const quint32 Address = 0xC0000201u ^ (pXor ? 0x2112A442u : 0u);
        QByteArray Answer = QByteArray::fromHex("0101000c2112a442") + pTransaction
                          + QByteArray::fromHex(pXor ? "002000080001" : "000100080001");
        Answer.resize(Answer.size() + 6);
        qToBigEndian(Port, Answer.data() + Answer.size() - 6);
        qToBigEndian(Address, Answer.data() + Answer.size() - 4);
        return Answer;
    }
}

void TestCore::stunParse()
{
    // RFC 5769 2.2 : IPv4 response, with SOFTWARE before XOR-MAPPED-ADDRESS
    const QByteArray Id = QByteArray::fromHex("b7e7a701bc34d686fa87dfae");
    const QByteArray Rfc = QByteArray::fromHex(
        "0101003c2112a442b7e7a701bc34d686fa87dfae"
        "8022000b7465737420766563746f7220" "002000080001a147e112a643"
        "000800142b91f599fd9e90c38c7489f92af9ba53f06be7d7" "80280004c07d4c96");
    const CStunClient::Endpoint Seen = CStunClient::parseResponse(Rfc, Id);
    QCOMPARE(Seen.address, QHostAddress("192.0.2.1"));
    QCOMPARE(Seen.port, quint16(32853));

    QCOMPARE(CStunClient::parseResponse(stunAnswer(Id, 26620), Id).port, quint16(26620));
    QCOMPARE(CStunClient::parseResponse(stunAnswer(Id, 26620, false), Id).port, quint16(26620));
    QCOMPARE(CStunClient::buildRequest(Id), QByteArray::fromHex("000100002112a442") + Id);

    QVERIFY(!CStunClient::parseResponse(Rfc, QByteArray(12, 'x')).isValid());
    QByteArray BadCookie = Rfc;
    BadCookie[4] = 0;
    QVERIFY(!CStunClient::parseResponse(BadCookie, Id).isValid());
    QVERIFY(!CStunClient::parseResponse(CStunClient::buildRequest(Id), Id).isValid());
    // cut anywhere : no crash, no address
    for (qsizetype Size = 0; Size < Rfc.size(); ++Size)
        QVERIFY(!CStunClient::parseResponse(Rfc.left(Size), Id).isValid());
    // attribute longer than the message
    QByteArray TooLong = stunAnswer(Id, 26620);
    TooLong[23] = 0x40;
    QVERIFY(!CStunClient::parseResponse(TooLong, Id).isValid());
}

void TestCore::stunClassify()
{
    using Nat = CStunClient::NatType;
    const QHostAddress A("192.0.2.1"), B("192.0.2.2");
    QCOMPARE(CStunClient::classify(54857, {}), Nat::Unknown);
    QCOMPARE(CStunClient::classify(54857, {{A, 26620}}), Nat::Unknown);
    QCOMPARE(CStunClient::classify(54857, {{A, 54857}, {A, 54857}}), Nat::PortKept);
    QCOMPARE(CStunClient::classify(54857, {{A, 26620}, {A, 26620}}), Nat::PortChanged);
    QCOMPARE(CStunClient::classify(54857, {{A, 26620}, {A, 26621}}), Nat::Symmetric);
    QCOMPARE(CStunClient::classify(54857, {{A, 26620}, {B, 26620}}), Nat::Symmetric);
}

void TestCore::stunRounds_data()
{
    QTest::addColumn<int>("First");     // port given by each server, 0 : no answer
    QTest::addColumn<int>("Second");
    QTest::addColumn<int>("Type");
    QTest::addColumn<int>("Public");
    using Nat = CStunClient::NatType;
    QTest::newRow("kept") << 54857 << 54857 << int(Nat::PortKept) << 54857;
    QTest::newRow("changed") << 26620 << 26620 << int(Nat::PortChanged) << 26620;
    QTest::newRow("symmetric") << 26620 << 26621 << int(Nat::Symmetric) << 0;
    QTest::newRow("one server") << 0 << 26620 << int(Nat::Unknown) << 26620;
    QTest::newRow("no server") << 0 << 0 << int(Nat::Unknown) << 0;
}

void TestCore::stunRounds()
{
    QFETCH(int, First);
    QFETCH(int, Second);
    QFETCH(int, Type);
    QFETCH(int, Public);
    QUdpSocket Client, Servers[2];
    QVERIFY(Client.bind(QHostAddress::Any, 0));     // dual stack, as the P2P socket
    QStringList Names;
    const int Ports[2] = { First, Second };
    for (int i = 0; i < 2; ++i)
    {
        QVERIFY(Servers[i].bind(QHostAddress::LocalHost, 0));
        Names << "127.0.0.1:" + QString::number(Servers[i].localPort());
        connect(&Servers[i], &QUdpSocket::readyRead, this, [&Server = Servers[i], Port = Ports[i]]()
        {
            while (Server.hasPendingDatagrams())
            {
                const QNetworkDatagram Request = Server.receiveDatagram();
                if (Port != 0) Server.writeDatagram(Request.makeReply(stunAnswer(Request.data().mid(8, 12), quint16(Port))));
            }
        });
    }
    CStunClient Stun;
    int NotStun = 0;
    connect(&Stun, &CStunClient::sendDatagram, &Client, [&Client](const QNetworkDatagram& pData) { Client.writeDatagram(pData); });
    connect(&Client, &QUdpSocket::readyRead, &Stun, [&]()
    {
        while (Client.hasPendingDatagrams()) if (!Stun.handle(Client.receiveDatagram())) ++NotStun;
    });
    QSignalSpy Changed(&Stun, &CStunClient::changed);
    Stun.start(Names, 54857);
    QTRY_COMPARE_WITH_TIMEOUT(Changed.count(), 1, 6000);
    QCOMPARE(int(Stun.natType()), Type);
    QCOMPARE(int(Stun.publicPort()), Public);
    QCOMPARE(NotStun, 0);

    // a datagram of a peer is left to the peers, even if it looks like an answer
    QUdpSocket Peer;
    Peer.writeDatagram(stunAnswer(QByteArray(12, 'x'), 1), QHostAddress::LocalHost, Client.localPort());
    QTRY_COMPARE(NotStun, 1);
    QCOMPARE(int(Stun.publicPort()), Public);
    Stun.stop();
    QCOMPARE(int(Stun.publicPort()), 0);
}

void TestCore::cameraSight_data()
{
    // Place : metres to the east, to the north and up from the camera ; view of 2000 x 1000 pixels
    QTest::addColumn<double>("East");
    QTest::addColumn<double>("North");
    QTest::addColumn<double>("Up");
    QTest::addColumn<double>("Heading");
    QTest::addColumn<double>("Pitch");
    QTest::addColumn<double>("Bank");
    QTest::addColumn<double>("Fov");
    QTest::addColumn<bool>("Visible");
    QTest::addColumn<QPointF>("Expected");
    QTest::newRow("ahead") << 0. << 100. << 0. << 0. << 0. << 0. << 90. << true << QPointF(1000, 500);
    QTest::newRow("looking east") << 100. << 0. << 0. << 90. << 0. << 0. << 90. << true << QPointF(1000, 500);
    QTest::newRow("negative heading") << -100. << 0. << 0. << -90. << 0. << 0. << 90. << true << QPointF(1000, 500);
    QTest::newRow("to the right") << 50. << 100. << 0. << 0. << 0. << 0. << 90. << true << QPointF(1250, 500);
    QTest::newRow("above") << 0. << 100. << 50. << 0. << 0. << 0. << 90. << true << QPointF(1000, 250);
    QTest::newRow("looking up") << 0. << 100. << 100. << 0. << 45. << 0. << 90. << true << QPointF(1000, 500);
    QTest::newRow("banked to the right") << 50. << 100. << 0. << 0. << 0. << 90. << 90. << true << QPointF(1000, 250);
    QTest::newRow("zoomed twice") << 50. << 100. << 0. << 0. << 0. << 0. << 53.130102 << true << QPointF(1500, 500);
    QTest::newRow("behind") << 0. << -100. << 0. << 0. << 0. << 0. << 90. << false << QPointF();
    QTest::newRow("out of the view") << 300. << 100. << 0. << 0. << 0. << 0. << 90. << false << QPointF();
    QTest::newRow("no field of view") << 0. << 100. << 0. << 0. << 0. << 0. << 0. << false << QPointF();
}

void TestCore::cameraSight()
{
    QFETCH(double, East);
    QFETCH(double, North);
    QFETCH(double, Up);
    QFETCH(double, Heading);
    QFETCH(double, Pitch);
    QFETCH(double, Bank);
    QFETCH(double, Fov);
    QFETCH(bool, Visible);
    QFETCH(QPointF, Expected);
    CameraView Camera;
    // on the equator, across the 180th meridian
    Camera.Longitude = 179.9999;
    Camera.Altitude = 1000;
    Camera.Heading = Heading;
    Camera.Pitch = Pitch;
    Camera.Bank = Bank;
    Camera.Fov = Fov;
    const double Degree = 6371000.0 * std::numbers::pi / 180.0;
    double Longitude = Camera.Longitude + East / Degree;
    if (Longitude > 180) Longitude -= 360;
    const auto Sight = ::cameraSight(Camera, North / Degree, Longitude, 1000 + Up, QSizeF(2000, 1000));
    QCOMPARE(Sight.has_value(), Visible);
    if (!Visible) return;
    QVERIFY2(QLineF(Sight->Position, Expected).length() < 0.1,
             qPrintable(QString("%1 %2").arg(Sight->Position.x()).arg(Sight->Position.y())));
    QVERIFY(qAbs(Sight->Distance - std::sqrt(East * East + North * North + Up * Up)) < 0.01);
}

QTEST_GUILESS_MAIN(TestCore)
#include "tst_core.moc"
