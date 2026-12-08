#include "bridgeserver.h"
#include "appcatalog.h"

#include <QJsonDocument>
#include <QNetworkInterface>
#include <QPointer>
#include <QSysInfo>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

namespace {

constexpr qsizetype kMaxHeaderBytes = 4096;
constexpr qsizetype kMaxBodyBytes = 8192;

QByteArray statusText(int code) {
    switch (code) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    default: return "Internal Server Error";
    }
}

QHostAddress normalizeAddress(const QHostAddress &addr) {
    bool ok = false;
    const quint32 ipv4 = addr.toIPv4Address(&ok);
    if (ok && addr.protocol() == QAbstractSocket::IPv6Protocol) {
        return QHostAddress(ipv4);
    }
    return addr;
}

} // namespace

BridgeServer::BridgeServer(ActionRunner *runner, ContextProvider contextProvider, DeckProvider deckProvider,
                           QObject *parent)
    : QObject(parent),
      m_runner(runner),
      m_contextProvider(std::move(contextProvider)),
      m_deckProvider(std::move(deckProvider)) {
    connect(&m_server, &QTcpServer::newConnection, this, &BridgeServer::handleConnection);
    m_beaconTimer.setInterval(4000);
    connect(&m_beaconTimer, &QTimer::timeout, this, &BridgeServer::sendBeaconNow);
}

QString BridgeServer::machineName() const {
    return m_machineName.isEmpty() ? QSysInfo::machineHostName() : m_machineName;
}

QByteArray BridgeServer::buildBeaconPayload() const {
    QJsonObject obj;
    obj["service"] = "puck";
    obj["hostname"] = machineName();
    obj["port"] = static_cast<int>(m_server.serverPort());
    obj["version"] = "0.1.0";
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

void BridgeServer::sendBeaconNow() {
    if (!m_server.isListening() || m_beaconPort == 0) {
        return;
    }
    const QByteArray payload = buildBeaconPayload();
    if (m_server.serverAddress().isLoopback()) {
        m_beaconSocket.writeDatagram(payload, QHostAddress::LocalHost, m_beaconPort);
        return;
    }
    bool sentAny = false;
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning)
            || flags.testFlag(QNetworkInterface::IsLoopBack) || !flags.testFlag(QNetworkInterface::CanBroadcast)) {
            continue;
        }
        const QString name = iface.name().toLower();
        if (name.startsWith("docker") || name.startsWith("br-") || name.startsWith("veth") || name.startsWith("virbr")) {
            continue;
        }
        for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
            const QHostAddress ip = entry.ip();
            const QHostAddress bcast = entry.broadcast();
            if (ip.protocol() == QAbstractSocket::IPv4Protocol && !ip.isLoopback() && !bcast.isNull()) {
                m_beaconSocket.writeDatagram(payload, bcast, m_beaconPort);
                sentAny = true;
            }
        }
    }
    if (!sentAny) {
        m_beaconSocket.writeDatagram(payload, QHostAddress::Broadcast, m_beaconPort);
    }
}

bool BridgeServer::constantTimeEquals(const QByteArray &a, const QByteArray &b) {
    if (a.size() != b.size()) {
        return false;
    }
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

bool BridgeServer::isAddressAllowed(const QHostAddress &addr) const {
    if (m_allowedCidrs.isEmpty()) {
        return true;
    }
    const QHostAddress normalized = normalizeAddress(addr);
    for (const QString &entry : m_allowedCidrs) {
        const QString trimmed = entry.trimmed();
        if (trimmed.isEmpty()) {
            continue;
        }
        if (trimmed.contains('/')) {
            const auto subnet = QHostAddress::parseSubnet(trimmed);
            if (!subnet.first.isNull() && normalized.isInSubnet(subnet)) {
                return true;
            }
        } else {
            QHostAddress exact(trimmed);
            if (!exact.isNull() && normalized == normalizeAddress(exact)) {
                return true;
            }
        }
    }
    return false;
}

bool BridgeServer::start(const QHostAddress &address, quint16 port, QString *errorOut) {
    if (m_server.isListening()) {
        return true;
    }
    if (m_secret.isEmpty() && !address.isLoopback()) {
        if (errorOut) {
            *errorOut = "Refusing to bind non-loopback address without a bridge secret";
        }
        return false;
    }
    if (!m_server.listen(address, port)) {
        if (errorOut) {
            *errorOut = m_server.errorString();
        }
        return false;
    }
    if (!address.isLoopback() && m_beaconPort > 0) {
        sendBeaconNow();
        m_beaconTimer.start();
    }
    emit runningChanged();
    return true;
}

void BridgeServer::stop() {
    if (!m_server.isListening()) {
        return;
    }
    m_beaconTimer.stop();
    m_server.close();
    emit runningChanged();
}

void BridgeServer::handleConnection() {
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        auto buffer = std::make_shared<QByteArray>();
        auto handled = std::make_shared<bool>(false);
        auto *timeout = new QTimer(socket);
        timeout->setSingleShot(true);

        connect(timeout, &QTimer::timeout, socket, [socket]() { socket->disconnectFromHost(); });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);

        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled, timeout]() {
            if (*handled) {
                return;
            }
            buffer->append(socket->read(kMaxHeaderBytes + kMaxBodyBytes + 128));
            const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
            if (headerEnd < 0) {
                if (buffer->size() > kMaxHeaderBytes) {
                    *handled = true;
                    sendJson(socket, 413, {{"ok", false}, {"error", "Headers too large"}});
                }
                return;
            }

            const QByteArray headerBlock = buffer->left(headerEnd);
            qsizetype contentLength = 0;
            const auto lines = headerBlock.split('\n');
            for (qsizetype i = 1; i < lines.size(); ++i) {
                const QByteArray line = lines[i].trimmed();
                const qsizetype colon = line.indexOf(':');
                if (colon > 0 && line.left(colon).trimmed().toLower() == "content-length") {
                    bool okLen = false;
                    contentLength = line.mid(colon + 1).trimmed().toLongLong(&okLen);
                    if (!okLen || contentLength < 0 || contentLength > kMaxBodyBytes) {
                        *handled = true;
                        sendJson(socket, 413, {{"ok", false}, {"error", "Invalid body size"}});
                        return;
                    }
                }
            }

            if (buffer->size() < headerEnd + 4 + contentLength) {
                return;
            }
            *handled = true;
            timeout->stop();
            processHttpRequest(socket, buffer->left(headerEnd + 4 + contentLength));
        });

        timeout->start(4000);
    }
}

void BridgeServer::sendJson(QTcpSocket *socket, int statusCode, const QJsonObject &body) {
    if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
        return;
    }
    const QByteArray json = QJsonDocument(body).toJson(QJsonDocument::Compact);
    sendBinary(socket, statusCode, "application/json; charset=utf-8", json,
               {{"Cache-Control", "no-store"}});
}

void BridgeServer::sendBinary(QTcpSocket *socket, int statusCode, const QByteArray &contentType,
                              const QByteArray &payload,
                              const QList<QPair<QByteArray, QByteArray>> &extraHeaders) {
    if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
        return;
    }
    QByteArray resp;
    resp.reserve(payload.size() + 256);
    resp += "HTTP/1.1 " + QByteArray::number(statusCode) + " " + statusText(statusCode) + "\r\n";
    resp += "Content-Type: " + contentType + "\r\n";
    resp += "Content-Length: " + QByteArray::number(payload.size()) + "\r\n";
    for (const auto &hdr : extraHeaders) {
        resp += hdr.first + ": " + hdr.second + "\r\n";
    }
    resp += "Connection: close\r\n\r\n";
    resp += payload;
    socket->write(resp);
    socket->flush();
    socket->disconnectFromHost();
}

void BridgeServer::processHttpRequest(QTcpSocket *socket, const QByteArray &raw) {
    const qsizetype headerEnd = raw.indexOf("\r\n\r\n");
    const QByteArray headerBlock = raw.left(headerEnd);
    const QByteArray bodyBytes = raw.mid(headerEnd + 4);

    const auto lines = headerBlock.split('\n');
    if (lines.isEmpty()) {
        sendJson(socket, 400, {{"ok", false}, {"error", "Empty request"}});
        return;
    }
    const auto reqLine = lines.first().trimmed().split(' ');
    if (reqLine.size() < 2) {
        sendJson(socket, 400, {{"ok", false}, {"error", "Malformed request line"}});
        return;
    }

    const QString method = QString::fromLatin1(reqLine[0]).toUpper();
    QString rawPath = QString::fromLatin1(reqLine[1]);
    QString path = rawPath;
    QString queryStr;
    const qsizetype qPos = rawPath.indexOf('?');
    if (qPos >= 0) {
        path = rawPath.left(qPos);
        queryStr = rawPath.mid(qPos + 1);
    }
    while (path.size() > 1 && path.endsWith('/')) {
        path.chop(1);
    }

    QMap<QString, QByteArray> headers;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon > 0) {
            headers.insert(QString::fromLatin1(line.left(colon).trimmed()).toLower(), line.mid(colon + 1).trimmed());
        }
    }

    if (method == "GET" && (path == "/health" || path == "/v1/health")) {
        sendJson(socket, 200,
                 {{"ok", true}, {"service", "puck"}, {"version", "0.1.0"}, {"hostname", machineName()}});
        return;
    }

    const QHostAddress peer = socket->peerAddress();
    const QString peerStr = normalizeAddress(peer).toString();
    if (!isAddressAllowed(peer)) {
        sendJson(socket, 403, {{"ok", false}, {"error", "IP not allowed"}});
        return;
    }

    if (!m_secret.isEmpty()) {
        const QByteArray supplied = headers.value("x-puck-key");
        if (supplied.isEmpty() || !constantTimeEquals(supplied, m_secret.toUtf8())) {
            sendJson(socket, 401, {{"ok", false}, {"error", "Invalid X-Puck-Key"}});
            return;
        }
    }

    if (method == "GET" && (path == "/state" || path == "/v1/state")) {
        const DesktopContext ctx = m_contextProvider ? m_contextProvider() : DesktopContext{};
        QJsonObject winObj;
        winObj["class"] = ctx.windowClass;
        winObj["title"] = ctx.windowTitle;
        winObj["workspace"] = ctx.workspace;
        QJsonObject themeObj;
        themeObj["name"] = ctx.themeName;
        themeObj["colors"] = ctx.themeColors;
        sendJson(socket, 200,
                 {{"ok", true}, {"hostname", machineName()}, {"window", winObj}, {"theme", themeObj}});
        return;
    }

    if (method == "GET" && (path == "/deck" || path == "/v1/deck")) {
        const QJsonObject deck = m_deckProvider ? m_deckProvider() : QJsonObject{{"ok", true}};
        sendJson(socket, 200, deck);
        return;
    }

    if (method == "GET" && (path == "/skills" || path == "/v1/skills")) {
        QJsonArray arr;
        const auto skills = m_runner ? m_runner->skills() : QMap<QString, SkillProfile>{};
        for (auto it = skills.constBegin(); it != skills.constEnd(); ++it) {
            arr.append(it.value().toSummaryJson());
        }
        sendJson(socket, 200, {{"ok", true}, {"count", static_cast<int>(arr.size())}, {"skills", arr}});
        return;
    }

    if (method == "GET" && (path == "/apps" || path == "/v1/apps")) {
        const QString q = QUrlQuery(queryStr).queryItemValue("q", QUrl::FullyDecoded).trimmed();
        const AppCatalog *cat = m_runner ? m_runner->appCatalog() : nullptr;
        const QJsonArray arr = cat ? cat->toJson(q, q.isEmpty() ? 200 : 25) : QJsonArray{};
        sendJson(socket, 200, {{"ok", true}, {"count", static_cast<int>(arr.size())}, {"apps", arr}});
        return;
    }

    if (method == "GET" && (path == "/apps/icon" || path == "/v1/apps/icon")) {
        const QUrlQuery uq(queryStr);
        const QString id = uq.queryItemValue("id", QUrl::FullyDecoded).trimmed();
        bool okSize = false;
        int size = uq.queryItemValue("size").toInt(&okSize);
        if (!okSize) {
            size = 56;
        }
        size = std::clamp(size, 24, 96);
        const AppCatalog *cat = m_runner ? m_runner->appCatalog() : nullptr;
        if (id.isEmpty() || !cat) {
            sendJson(socket, 400, {{"ok", false}, {"error", "Missing 'id' parameter"}});
            return;
        }
        const QByteArray pixels = cat->renderIconRgb565A8(id, size);
        if (pixels.isEmpty()) {
            sendJson(socket, 404, {{"ok", false}, {"error", "Icon not found"}});
            return;
        }
        sendBinary(socket, 200, "application/octet-stream", pixels,
                   {{"Cache-Control", "max-age=300"},
                    {"X-Icon-Width", QByteArray::number(size)},
                    {"X-Icon-Height", QByteArray::number(size)},
                    {"X-Icon-Format", "rgb565a8"}});
        return;
    }

    if (method == "POST" && (path == "/action" || path == "/v1/action")) {
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(bodyBytes, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            sendJson(socket, 400, {{"ok", false}, {"error", "Malformed JSON body"}});
            return;
        }
        const QJsonObject obj = doc.object();
        const QString action = obj.value("action").toString().trimmed();
        const QString arg = obj.value("arg").toString().trimmed();
        if (action.isEmpty()) {
            sendJson(socket, 400, {{"ok", false}, {"error", "Missing 'action' field"}});
            return;
        }

        QPointer<QTcpSocket> sockPtr(socket);
        const DesktopContext ctx = m_contextProvider ? m_contextProvider() : DesktopContext{};
        m_runner->dispatch(action, arg, ctx, [this, sockPtr, peerStr, action, arg](const ActionResult &result) {
            emit requestLogged(peerStr, action, arg, result.ok, result.message);
            if (sockPtr) {
                sendJson(sockPtr, result.httpStatus, result.toJson());
            }
        });
        return;
    }

    sendJson(socket, 404, {{"ok", false}, {"error", "Unknown endpoint: " + path}});
}
