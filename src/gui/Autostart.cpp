#include "Autostart.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
constexpr auto kMinimisedFlag = "--minimized";

QString configDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation); }

// Desktop Entry spec: quote an Exec argument that contains spaces or special
// characters, escaping ", `, $ and \ inside the quotes.
QString quoteExecArg(const QString& arg) {
    static const QString reserved = QStringLiteral(" \t\n\"'\\><~|&;$*?#()`");
    bool needs = arg.isEmpty();
    for (const QChar c : arg) needs = needs || reserved.contains(c);
    if (!needs) return arg;
    QString out = QStringLiteral("\"");
    for (const QChar c : arg) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') out += '\\';
        out += c;
    }
    return out + '"';
}
}  // namespace

Autostart::Autostart(QObject* parent) : QObject(parent) {}

QString Autostart::autostartFile() { return configDir() + "/autostart/spudmix.desktop"; }
QString Autostart::serviceFile() { return configDir() + "/systemd/user/spudmix-engine.service"; }
QString Autostart::serviceWantsLink() {
    return configDir() + "/systemd/user/default.target.wants/spudmix-engine.service";
}

QString Autostart::desktopEntry(const QString& program, bool minimised) {
    QString exec = quoteExecArg(program);
    if (minimised) exec += QStringLiteral(" ") + kMinimisedFlag;
    return QStringLiteral("[Desktop Entry]\n"
                          "Type=Application\n"
                          "Name=SpudMix\n"
                          "Comment=Open the SpudMix mixer when you log in\n"
                          "Exec=%1\n"
                          "Icon=spudmix\n"
                          "Terminal=false\n"
                          "X-GNOME-Autostart-enabled=true\n"
                          "X-KDE-autostart-phase=2\n")
        .arg(exec);
}

bool Autostart::windowAtLogin() const { return QFileInfo::exists(autostartFile()); }

bool Autostart::startMinimised() const {
    QFile f(autostartFile());
    if (!f.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray& line : f.readAll().split('\n')) {
        if (line.startsWith("Exec=")) return line.contains(kMinimisedFlag);
    }
    return false;
}

bool Autostart::engineServiceInstalled() const { return QFileInfo::exists(serviceFile()); }

bool Autostart::engineAtLogin() const {
    const QFileInfo link(serviceWantsLink());
    return link.isSymLink() || link.exists();
}

bool Autostart::fail(const QString& message) {
    lastError_ = message;
    emit changed();
    return false;
}

bool Autostart::setWindowAtLogin(bool on, bool minimised) {
    const QString path = autostartFile();
    if (!on) {
        if (QFileInfo::exists(path) && !QFile::remove(path)) return fail(tr("Could not remove %1").arg(path));
        lastError_.clear();
        emit changed();
        return true;
    }
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return fail(tr("Could not create %1").arg(QFileInfo(path).absolutePath()));
    // QSaveFile writes a temporary file and renames it, so a crash can never
    // leave a half-written autostart entry behind.
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return fail(tr("Could not write %1").arg(path));
    f.write(desktopEntry(QCoreApplication::applicationFilePath(), minimised).toUtf8());
    if (!f.commit()) return fail(tr("Could not save %1").arg(path));
    lastError_.clear();
    emit changed();
    return true;
}

bool Autostart::setEngineAtLogin(bool on) {
    if (!engineServiceInstalled()) {
        return fail(tr("The engine service is not installed. Run scripts/install.sh first."));
    }
    // enable/disable only changes what happens at the next login; it never
    // stops or starts the engine that is running now (so no sound cut).
    const int rc = QProcess::execute(QStringLiteral("systemctl"),
                                     {QStringLiteral("--user"), on ? QStringLiteral("enable") : QStringLiteral("disable"),
                                      QStringLiteral("spudmix-engine.service")});
    if (rc != 0) return fail(tr("systemctl could not %1 the engine (code %2)").arg(on ? tr("enable") : tr("disable")).arg(rc));
    lastError_.clear();
    emit changed();
    return true;
}
