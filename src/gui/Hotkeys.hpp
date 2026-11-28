// Hotkeys: global keyboard shortcuts for macro buttons, via the desktop's
// GlobalShortcuts portal (org.freedesktop.portal.GlobalShortcuts).
//
// On Wayland, apps are not allowed to grab keys themselves; the desktop (KDE on
// Bazzite) owns shortcuts. bindMacros() offers one shortcut per macro, and KDE
// asks the user which keys to use. When a key is pressed/released, the portal
// tells us and we emit triggered(); QML forwards that to the engine.
#pragma once

#include <QDBusObjectPath>
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class Hotkeys : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    explicit Hotkeys(QObject* parent = nullptr);
    [[nodiscard]] QString status() const { return status_; }
    [[nodiscard]] bool available() const { return available_; }
    Q_INVOKABLE void bindMacros(const QVariantList& macros);

signals:
    void statusChanged();
    void triggered(const QString& macroId, bool pressed);

private slots:
    void onSessionResponse(uint response, const QVariantMap& results);
    void onBindResponse(uint response, const QVariantMap& results);
    void onActivated(const QDBusObjectPath& session, const QString& id, qulonglong timestamp, const QVariantMap& options);
    void onDeactivated(const QDBusObjectPath& session, const QString& id, qulonglong timestamp, const QVariantMap& options);

private:
    void setStatus(const QString& s);
    QString requestPath(const QString& token) const;
    void bindNow();

    bool available_ = false;
    QString status_;
    QString session_;
    QVariantList pending_;
};
