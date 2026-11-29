// Unit tests for the "start when I log in" settings. Uses a throwaway
// XDG_CONFIG_HOME, so it never touches the real ~/.config or systemd.
#include "Autostart.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>
#include <cstdlib>

namespace {
int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

QString readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void testWindowAtLogin(const QString& configHome) {
    Autostart a;
    CHECK(Autostart::autostartFile() == configHome + "/autostart/spudmix.desktop");
    CHECK(!a.windowAtLogin() && !a.startMinimised());

    CHECK(a.setWindowAtLogin(true, false));
    CHECK(a.windowAtLogin() && !a.startMinimised());
    const QString text = readAll(Autostart::autostartFile());
    CHECK(text.startsWith("[Desktop Entry]\n"));
    CHECK(text.contains("Exec=" + QCoreApplication::applicationFilePath() + "\n"));
    CHECK(text.contains("Icon=spudmix\n") && text.contains("Type=Application\n"));

    CHECK(a.setWindowAtLogin(true, true));  // switch to minimised
    CHECK(a.windowAtLogin() && a.startMinimised());
    CHECK(readAll(Autostart::autostartFile()).contains(" --minimized\n"));

    CHECK(a.setWindowAtLogin(false, false));  // off removes the file
    CHECK(!a.windowAtLogin() && !QFile::exists(Autostart::autostartFile()));
    CHECK(a.setWindowAtLogin(false, false));  // turning off twice is fine
}

void testExecQuoting() {
    // A program path with a space must be quoted, or the desktop would run "/opt/My".
    const QString entry = Autostart::desktopEntry("/opt/My Apps/spudmix", true);
    CHECK(entry.contains("Exec=\"/opt/My Apps/spudmix\" --minimized\n"));
    const QString odd = Autostart::desktopEntry("/opt/a$b\"c/spudmix", false);
    CHECK(odd.contains("Exec=\"/opt/a\\$b\\\"c/spudmix\"\n"));
    CHECK(Autostart::desktopEntry("/usr/bin/spudmix", false).contains("Exec=/usr/bin/spudmix\n"));
}

void testEngineAtLogin(const QString& configHome) {
    Autostart a;
    CHECK(!a.engineServiceInstalled() && !a.engineAtLogin());
    // Without the service installed it refuses (and never runs systemctl).
    CHECK(!a.setEngineAtLogin(true));
    CHECK(a.lastError().contains("not installed"));
    // An enabled service is a symlink in default.target.wants.
    QDir().mkpath(configHome + "/systemd/user/default.target.wants");
    QFile svc(configHome + "/systemd/user/spudmix-engine.service");
    CHECK(svc.open(QIODevice::WriteOnly));
    svc.close();
    CHECK(a.engineServiceInstalled() && !a.engineAtLogin());
    CHECK(QFile::link(svc.fileName(), Autostart::serviceWantsLink()));
    CHECK(a.engineAtLogin());
}
}  // namespace

int main(int argc, char* argv[]) {
    QTemporaryDir dir;
    if (!dir.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
    QCoreApplication app(argc, argv);
    testWindowAtLogin(dir.path());
    testExecQuoting();
    testEngineAtLogin(dir.path());
    if (failures == 0) std::puts("All autostart tests passed.");
    return failures == 0 ? 0 : 1;
}
