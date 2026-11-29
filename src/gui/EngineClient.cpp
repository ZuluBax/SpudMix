#include "EngineClient.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

namespace {
constexpr int kRetryMs = 1000;
constexpr qsizetype kMaxBuffer = 1024 * 1024;  // a sane engine never sends this much unterminated
}  // namespace

QString EngineClient::socketPath() {
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/spudmix/control.sock";
}

EngineClient::EngineClient(QObject* parent) : QObject(parent) {
    connect(&socket_, &QLocalSocket::connected, this, &EngineClient::onConnected);
    connect(&socket_, &QLocalSocket::disconnected, this, &EngineClient::onDisconnected);
    connect(&socket_, &QLocalSocket::readyRead, this, &EngineClient::onReadyRead);
    connect(&socket_, &QLocalSocket::errorOccurred, this, [this] {
        if (!retry_.isActive()) retry_.start();
    });
    retry_.setInterval(kRetryMs);
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &EngineClient::tryConnect);
    statusTimer_.setInterval(2000);
    connect(&statusTimer_, &QTimer::timeout, this, [this] { send({{"cmd", "engine_info"}, {"id", "status"}}); });
    tryConnect();
}

// Members are destroyed in reverse order, so socket_ (declared first) dies
// last, and closing it emits disconnected(). Without this, onDisconnected()
// would run on already-destroyed lists (found by AddressSanitizer).
EngineClient::~EngineClient() {
    socket_.disconnect(this);
    retry_.stop();
    statusTimer_.stop();
    socket_.abort();
}

void EngineClient::tryConnect() {
    if (socket_.state() != QLocalSocket::UnconnectedState) socket_.abort();
    socket_.connectToServer(socketPath());
}

void EngineClient::onConnected() {
    buffer_.clear();
    send({{"cmd", "get_state"}});
    send({{"cmd", "list_devices"}});
    send({{"cmd", "list_macros"}, {"id", "macros"}});
    refreshSettings();
    send({{"cmd", "subscribe"}, {"meters", true}});
    send({{"cmd", "engine_info"}, {"id", "status"}});
    statusTimer_.start();
    emit connectedChanged();
}

void EngineClient::onDisconnected() {
    statusTimer_.stop();
    audioStatus_.clear();
    emit audioStatusChanged();
    strips_.clear();
    buses_.clear();
    stripMeters_.clear();
    busMeters_.clear();
    inputDevices_.clear();
    outputDevices_.clear();
    emit devicesChanged();
    emit stateChanged();
    emit metersChanged();
    emit connectedChanged();
    retry_.start();
}

void EngineClient::onReadyRead() {
    buffer_ += socket_.readAll();
    if (buffer_.size() > kMaxBuffer && !buffer_.contains('\n')) {
        socket_.abort();  // protocol violation; reconnect cleanly
        return;
    }
    qsizetype newline;
    while ((newline = buffer_.indexOf('\n')) >= 0) {
        const QByteArray line = buffer_.left(newline);
        buffer_.remove(0, newline + 1);
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (doc.isObject()) handleMessage(doc.object());
    }
}

void EngineClient::handleMessage(const QJsonObject& message) {
    const QString event = message.value("event").toString();
    const QString id = message.value("id").toString();
    if (message.contains("macros")) {
        macros_ = message.value("macros").toArray().toVariantList();
        emit macrosChanged();
    }
    if (message.contains("profiles")) {
        profiles_ = message.value("profiles").toArray().toVariantList();
        emit settingsChanged();
    }
    if (id == "status") {
        audioStatus_ = message.value("audio").toObject().toVariantMap();
        emit audioStatusChanged();
        return;
    }
    if (id == "info") {
        info_ = message.toVariantMap();
        emit settingsChanged();
        return;
    }
    if (event == "profiles" || id == "profiles") return;
    // Replies to settings requests are routed by the "id" we sent.
    if (id == "vban" || event == "vban") {
        if (id == "vban") vban_ = message.toVariantMap();
        else send({{"cmd", "get_vban"}, {"id", "vban"}});
        emit settingsChanged();
    } else if (id == "remote") {
        remote_ = message.toVariantMap();
        emit settingsChanged();
    } else if (id == "midi" || event == "midi") {
        if (id == "midi") midi_ = message.toVariantMap();
        else send({{"cmd", "get_midi"}, {"id", "midi"}});
        emit settingsChanged();
    }
    if (message.value("ok").toBool(true) == false) {
        lastError_ = message.value("error").toString();
        emit lastErrorChanged();
        if (!id.isEmpty()) return;
    }
    if (event == "macros" || id == "macros" || id == "vban" || id == "remote" || id == "midi") return;
    if (event == "meters") {
        stripMeters_ = message.value("strips").toArray().toVariantList();
        busMeters_ = message.value("buses").toArray().toVariantList();
        emit metersChanged();
    } else if (event == "devices" || message.contains("devices")) {
        applyDevices(message.value("devices").toObject());
    } else if (event == "state" || message.contains("state")) {
        applyState(message.value("state").toObject());
    } else if (message.value("ok").toBool(true) == false) {
        lastError_ = message.value("error").toString();
        emit lastErrorChanged();
    }
}

void EngineClient::applyState(const QJsonObject& state) {
    strips_ = state.value("strips").toArray().toVariantList();
    buses_ = state.value("buses").toArray().toVariantList();
    capabilities_ = state.value("capabilities").toObject().toVariantMap();
    denoiseAvailable_ = capabilities_.value("denoise").toBool();
    emit stateChanged();
}

void EngineClient::applyDevices(const QJsonObject& devices) {
    inputDevices_ = devices.value("inputs").toArray().toVariantList();
    outputDevices_ = devices.value("outputs").toArray().toVariantList();
    emit devicesChanged();
}

void EngineClient::send(const QJsonObject& request) {
    if (!connected()) return;  // changes made while the engine is down are dropped, not queued
    socket_.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
}

void EngineClient::setStripGain(int strip, double db) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"gain_db", db}});
}
void EngineClient::setStripMute(int strip, bool on) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"mute", on}});
}
void EngineClient::setStripSolo(int strip, bool on) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"solo", on}});
}
void EngineClient::setRoute(int strip, const QString& bus, bool on) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"routes", QJsonObject{{bus, on}}}});
}
void EngineClient::setBusGain(int bus, double db) {
    send({{"cmd", "set_bus"}, {"bus", bus}, {"gain_db", db}});
}
void EngineClient::setBusMute(int bus, bool on) {
    send({{"cmd", "set_bus"}, {"bus", bus}, {"mute", on}});
}
void EngineClient::setStripDevice(int strip, const QString& device) {
    send({{"cmd", "set_device"}, {"strip", strip}, {"device", device}});
}
void EngineClient::setBusDevice(int bus, const QString& device) {
    send({{"cmd", "set_device"}, {"bus", bus}, {"device", device}});
}
void EngineClient::command(const QVariantMap& request) {
    QJsonObject req = QJsonObject::fromVariantMap(request);
    const QString cmd = req.value("cmd").toString();
    // Settings changes reply with the new settings: route them like a refresh.
    if (cmd == "set_vban") req["id"] = "vban";
    else if (cmd == "set_remote" || cmd == "get_remote") req["id"] = "remote";
    else if (cmd == "get_midi") req["id"] = "midi";
    lastError_.clear();
    emit lastErrorChanged();
    send(req);
    if (cmd == "set_vban") send({{"cmd", "get_vban"}, {"id", "vban"}});
}

void EngineClient::refreshSettings() {
    send({{"cmd", "get_vban"}, {"id", "vban"}});
    send({{"cmd", "get_remote"}, {"id", "remote"}});
    send({{"cmd", "get_midi"}, {"id", "midi"}});
    send({{"cmd", "list_profiles"}, {"id", "profiles"}});
    send({{"cmd", "engine_info"}, {"id", "info"}});
}

void EngineClient::setStripEq(int strip, const QString& band, double db) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"eq", QJsonObject{{band, db}}}});
}
void EngineClient::setStripFx(int strip, const QString& effect, double amount) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"fx", QJsonObject{{effect, amount}}}});
}
void EngineClient::setBusEq(int bus, const QString& band, double db) {
    send({{"cmd", "set_bus"}, {"bus", bus}, {"eq", QJsonObject{{band, db}}}});
}
void EngineClient::setStripLimiter(int strip, bool on) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"limiter", on}});
}
void EngineClient::setStripFxParam(int strip, const QString& effect, const QString& key, double value) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"fx_adv", QJsonObject{{effect, QJsonObject{{key, value}}}}}});
}
void EngineClient::resetStripFx(int strip, const QString& effect) {
    send({{"cmd", "set_strip"}, {"strip", strip}, {"fx_adv", QJsonObject{{effect, QJsonValue::Null}}}});
}
void EngineClient::setBusEqBand(int bus, int band, const QString& field, const QVariant& value) {
    send({{"cmd", "set_bus"}, {"bus", bus},
          {"eq", QJsonObject{{QString::number(band), QJsonObject{{field, QJsonValue::fromVariant(value)}}}}}});
}
void EngineClient::setBusLimiter(int bus, bool on) {
    send({{"cmd", "set_bus"}, {"bus", bus}, {"limiter", on}});
}
