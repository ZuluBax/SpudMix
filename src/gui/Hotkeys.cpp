#include "Hotkeys.hpp"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>

namespace {
const QString kService = "org.freedesktop.portal.Desktop";
const QString kPath = "/org/freedesktop/portal/desktop";
const QString kIface = "org.freedesktop.portal.GlobalShortcuts";

// One entry of the a(sa{sv}) shortcut list the portal expects.
struct Shortcut {
    QString id;
    QVariantMap props;
};
QDBusArgument& operator<<(QDBusArgument& arg, const Shortcut& s) {
    arg.beginStructure();
    arg << s.id << s.props;
    arg.endStructure();
    return arg;
}
const QDBusArgument& operator>>(const QDBusArgument& arg, Shortcut& s) {
    arg.beginStructure();
    arg >> s.id >> s.props;
    arg.endStructure();
    return arg;
}
}  // namespace
Q_DECLARE_METATYPE(Shortcut)

Hotkeys::Hotkeys(QObject* parent) : QObject(parent) {
    qDBusRegisterMetaType<Shortcut>();
    qDBusRegisterMetaType<QList<Shortcut>>();
    auto bus = QDBusConnection::sessionBus();
    available_ = bus.isConnected() && bus.interface()->isServiceRegistered(kService);
    if (!available_) {
        setStatus(tr("Global shortcuts are not available on this desktop."));
        return;
    }
    bus.connect(kService, kPath, kIface, "Activated", this,
                SLOT(onActivated(QDBusObjectPath,QString,qulonglong,QVariantMap)));
    bus.connect(kService, kPath, kIface, "Deactivated", this,
                SLOT(onDeactivated(QDBusObjectPath,QString,qulonglong,QVariantMap)));
    setStatus(tr("Not set up yet."));
}

void Hotkeys::setStatus(const QString& s) {
    status_ = s;
    emit statusChanged();
}

// The portal answers on a predictable Request object path; we subscribe before
// calling, so the answer cannot arrive before we listen.
QString Hotkeys::requestPath(const QString& token) const {
    QString sender = QDBusConnection::sessionBus().baseService().mid(1).replace('.', '_');
    return QString("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
}

void Hotkeys::bindMacros(const QVariantList& macros) {
    if (!available_) return;
    pending_ = macros;
    if (!session_.isEmpty()) {
        bindNow();
        return;
    }
    auto bus = QDBusConnection::sessionBus();
    const QString token = "spudmix_session";
    bus.connect(kService, requestPath(token), "org.freedesktop.portal.Request", "Response", this,
                SLOT(onSessionResponse(uint,QVariantMap)));
    QDBusMessage msg = QDBusMessage::createMethodCall(kService, kPath, kIface, "CreateSession");
    msg << QVariantMap{{"handle_token", token}, {"session_handle_token", "spudmix"}};
    bus.asyncCall(msg);
    setStatus(tr("Connecting to the desktop…"));
}

void Hotkeys::onSessionResponse(uint response, const QVariantMap& results) {
    if (response != 0) {
        setStatus(tr("The desktop refused the shortcut session."));
        return;
    }
    session_ = results.value("session_handle").toString();
    bindNow();
}

void Hotkeys::bindNow() {
    QList<Shortcut> list;
    for (const QVariant& v : pending_) {
        const QVariantMap m = v.toMap();
        list.append({m.value("id").toString(), {{"description", "SpudMix: " + m.value("label").toString()}}});
    }
    auto bus = QDBusConnection::sessionBus();
    const QString token = "spudmix_bind";
    bus.connect(kService, requestPath(token), "org.freedesktop.portal.Request", "Response", this,
                SLOT(onBindResponse(uint,QVariantMap)));
    QDBusMessage msg = QDBusMessage::createMethodCall(kService, kPath, kIface, "BindShortcuts");
    msg << QVariant::fromValue(QDBusObjectPath(session_)) << QVariant::fromValue(list) << QString()
        << QVariantMap{{"handle_token", token}};
    bus.asyncCall(msg);
    setStatus(tr("Choose keys in the desktop's dialog…"));
}

void Hotkeys::onBindResponse(uint response, const QVariantMap& /*results*/) {
    setStatus(response == 0 ? tr("Shortcuts are set. Change them any time in System Settings → Shortcuts.")
                            : tr("Shortcut setup was cancelled."));
}

void Hotkeys::onActivated(const QDBusObjectPath& session, const QString& id, qulonglong, const QVariantMap&) {
    if (session.path() == session_) emit triggered(id, true);
}

void Hotkeys::onDeactivated(const QDBusObjectPath& session, const QString& id, qulonglong, const QVariantMap&) {
    if (session.path() == session_) emit triggered(id, false);
}
