// EngineClient: the GUI's connection to spudmix-engine's control socket.
//
// Exposes the mixer state and live meters to QML as plain lists, and turns
// button/fader actions into control-protocol commands. If the engine is not
// running (or restarts), it keeps retrying once a second; the GUI never
// touches audio itself, so closing it never interrupts sound.
#pragma once

#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class EngineClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QVariantList strips READ strips NOTIFY stateChanged)
    Q_PROPERTY(QVariantList buses READ buses NOTIFY stateChanged)
    Q_PROPERTY(QVariantList stripMeters READ stripMeters NOTIFY metersChanged)
    Q_PROPERTY(QVariantList busMeters READ busMeters NOTIFY metersChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QVariantList inputDevices READ inputDevices NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList outputDevices READ outputDevices NOTIFY devicesChanged)
    Q_PROPERTY(bool denoiseAvailable READ denoiseAvailable NOTIFY stateChanged)
    // Effect limits from the engine (ranges, units, EQ band types).
    Q_PROPERTY(QVariantMap capabilities READ capabilities NOTIFY stateChanged)
    Q_PROPERTY(QVariantList macros READ macros NOTIFY macrosChanged)
    Q_PROPERTY(QVariantMap vban READ vban NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap remote READ remote NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap midi READ midi NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap info READ info NOTIFY settingsChanged)
    // Sample rate, delay and engine CPU for the status bar; refreshed every 2 s.
    Q_PROPERTY(QVariantMap audioStatus READ audioStatus NOTIFY audioStatusChanged)

public:
    explicit EngineClient(QObject* parent = nullptr);
    ~EngineClient() override;

    [[nodiscard]] bool connected() const { return socket_.state() == QLocalSocket::ConnectedState; }
    [[nodiscard]] QVariantList strips() const { return strips_; }
    [[nodiscard]] QVariantList buses() const { return buses_; }
    [[nodiscard]] QVariantList stripMeters() const { return stripMeters_; }
    [[nodiscard]] QVariantList busMeters() const { return busMeters_; }
    [[nodiscard]] QString lastError() const { return lastError_; }
    [[nodiscard]] QVariantList inputDevices() const { return inputDevices_; }
    [[nodiscard]] QVariantList outputDevices() const { return outputDevices_; }
    [[nodiscard]] bool denoiseAvailable() const { return denoiseAvailable_; }
    [[nodiscard]] QVariantMap capabilities() const { return capabilities_; }
    [[nodiscard]] QVariantList macros() const { return macros_; }
    [[nodiscard]] QVariantMap vban() const { return vban_; }
    [[nodiscard]] QVariantMap remote() const { return remote_; }
    [[nodiscard]] QVariantMap midi() const { return midi_; }
    [[nodiscard]] QVariantList profiles() const { return profiles_; }
    [[nodiscard]] QVariantMap info() const { return info_; }
    [[nodiscard]] QVariantMap audioStatus() const { return audioStatus_; }

    Q_INVOKABLE void setStripGain(int strip, double db);
    Q_INVOKABLE void setStripMute(int strip, bool on);
    Q_INVOKABLE void setStripSolo(int strip, bool on);
    Q_INVOKABLE void setRoute(int strip, const QString& bus, bool on);
    Q_INVOKABLE void setBusGain(int bus, double db);
    Q_INVOKABLE void setBusMute(int bus, bool on);
    Q_INVOKABLE void setStripDevice(int strip, const QString& device);  // "" = none
    Q_INVOKABLE void setBusDevice(int bus, const QString& device);
    Q_INVOKABLE void setStripEq(int strip, const QString& band, double db);
    Q_INVOKABLE void setStripFx(int strip, const QString& effect, double amount);
    Q_INVOKABLE void setBusEq(int bus, const QString& band, double db);
    Q_INVOKABLE void setStripLimiter(int strip, bool on);
    // One advanced setting, e.g. ("comp", "ratio", 4). Makes the effect custom.
    Q_INVOKABLE void setStripFxParam(int strip, const QString& effect, const QString& key, double value);
    // Back to the settings that follow the knob.
    Q_INVOKABLE void resetStripFx(int strip, const QString& effect);
    // One field of a bus EQ band (band 1..6; field type/freq/gain/q).
    Q_INVOKABLE void setBusEqBand(int bus, int band, const QString& field, const QVariant& value);
    Q_INVOKABLE void setBusLimiter(int bus, bool on);
    // Generic command (macros, VBAN, MIDI, remote). Errors appear in lastError.
    Q_INVOKABLE void command(const QVariantMap& request);
    Q_INVOKABLE void refreshSettings();  // re-reads VBAN, remote and MIDI settings

    static QString socketPath();

signals:
    void connectedChanged();
    void stateChanged();
    void metersChanged();
    void lastErrorChanged();
    void devicesChanged();
    void macrosChanged();
    void settingsChanged();
    void audioStatusChanged();

private:
    void tryConnect();
    void onConnected();
    void onDisconnected();
    void onReadyRead();
    void handleMessage(const QJsonObject& message);
    void applyState(const QJsonObject& state);
    void applyDevices(const QJsonObject& devices);
    void send(const QJsonObject& request);

    QLocalSocket socket_;
    QTimer retry_;
    QTimer statusTimer_;
    QByteArray buffer_;
    QVariantList strips_;
    QVariantList buses_;
    QVariantList stripMeters_;
    QVariantList busMeters_;
    QString lastError_;
    QVariantList inputDevices_;
    QVariantList outputDevices_;
    bool denoiseAvailable_ = false;
    QVariantMap capabilities_;
    QVariantList macros_;
    QVariantMap vban_;
    QVariantMap remote_;
    QVariantMap midi_;
    QVariantList profiles_;
    QVariantMap info_;
    QVariantMap audioStatus_;
};
