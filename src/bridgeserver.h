#pragma once

#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTcpServer>
#include <QTimer>
#include <QUdpSocket>
#include <functional>

#include "actions.h"

// Lightweight HTTP/1.1 LAN server embedded directly inside the Qt event loop.
// Implements /health, /state, /deck, and /action (plus /v1/* aliases) with
// constant-time X-Puck-Key verification and CIDR IP allowlisting.
class BridgeServer : public QObject {
    Q_OBJECT

public:
    using ContextProvider = std::function<DesktopContext()>;
    using DeckProvider = std::function<QJsonObject()>;

    explicit BridgeServer(ActionRunner *runner, ContextProvider contextProvider, DeckProvider deckProvider,
                          QObject *parent = nullptr);

    bool start(const QHostAddress &address, quint16 port, QString *errorOut = nullptr);
    void stop();

    bool isListening() const { return m_server.isListening(); }
    quint16 serverPort() const { return m_server.serverPort(); }
    QString errorString() const { return m_server.errorString(); }

    void setSecret(const QString &secret) { m_secret = secret; }
    QString secret() const { return m_secret; }

    void setAllowedCidrs(const QStringList &cidrs) { m_allowedCidrs = cidrs; }
    QStringList allowedCidrs() const { return m_allowedCidrs; }

    void setMachineName(const QString &name) { m_machineName = name.trimmed(); }
    QString machineName() const;

    void setBeaconPort(quint16 port) { m_beaconPort = port; }
    QByteArray buildBeaconPayload() const;
    void sendBeaconNow();

    static bool constantTimeEquals(const QByteArray &a, const QByteArray &b);
    bool isAddressAllowed(const QHostAddress &addr) const;

signals:
    void runningChanged();
    void requestLogged(const QString &clientIp, const QString &action, const QString &arg, bool ok,
                       const QString &message);

private:
    void handleConnection();
    void processHttpRequest(class QTcpSocket *socket, const QByteArray &raw);
    void sendJson(class QTcpSocket *socket, int statusCode, const QJsonObject &body);
    void sendBinary(class QTcpSocket *socket, int statusCode, const QByteArray &contentType,
                    const QByteArray &payload, const QList<QPair<QByteArray, QByteArray>> &extraHeaders = {});

    QTcpServer m_server;
    QUdpSocket m_beaconSocket;
    QTimer m_beaconTimer;
    quint16 m_beaconPort = 8766;
    ActionRunner *m_runner = nullptr;
    ContextProvider m_contextProvider;
    DeckProvider m_deckProvider;
    QString m_secret;
    QString m_machineName;
    QStringList m_allowedCidrs;
};
