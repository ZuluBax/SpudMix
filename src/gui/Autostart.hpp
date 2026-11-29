// Autostart: "start when I log in" settings, shown in Settings > General.
//
//  - The mixer WINDOW uses the standard XDG autostart file
//    ~/.config/autostart/spudmix.desktop (KDE, GNOME and others read it).
//  - The audio ENGINE is the systemd user service spudmix-engine (installed by
//    scripts/install.sh); enabling it starts the engine at every login.
// Everything is per-user; no administrator rights are needed.
#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class Autostart : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool windowAtLogin READ windowAtLogin NOTIFY changed)
    Q_PROPERTY(bool startMinimised READ startMinimised NOTIFY changed)
    Q_PROPERTY(bool engineAtLogin READ engineAtLogin NOTIFY changed)
    Q_PROPERTY(bool engineServiceInstalled READ engineServiceInstalled NOTIFY changed)
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)

public:
    explicit Autostart(QObject* parent = nullptr);

    [[nodiscard]] bool windowAtLogin() const;
    [[nodiscard]] bool startMinimised() const;
    [[nodiscard]] bool engineAtLogin() const;
    [[nodiscard]] bool engineServiceInstalled() const;
    [[nodiscard]] QString lastError() const { return lastError_; }

    // Opens the mixer at login (optionally minimised), or stops doing so.
    Q_INVOKABLE bool setWindowAtLogin(bool on, bool minimised);
    // Starts the audio engine at login (systemctl --user enable/disable).
    Q_INVOKABLE bool setEngineAtLogin(bool on);

    // Paths (public for tests).
    [[nodiscard]] static QString autostartFile();
    [[nodiscard]] static QString serviceWantsLink();
    [[nodiscard]] static QString serviceFile();
    // The autostart file's text for this program.
    [[nodiscard]] static QString desktopEntry(const QString& program, bool minimised);

signals:
    void changed();

private:
    bool fail(const QString& message);
    QString lastError_;
};
