// spudmix: the SpudMix mixer window (Qt 6 / QML). Needs spudmix-engine running.
//
//   spudmix                       open the mixer
//   spudmix --screenshot out.png  render once, save a PNG and exit (used for QA)
//   spudmix --minimized           start minimised (the "start at login" entry uses this)
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName("SpudMix");
    QGuiApplication::setApplicationVersion(SPUDMIX_VERSION);
    // The desktop file name lets KDE/GNOME match the window to its menu entry
    // (and its icon). The window icon is the fallback when that match fails:
    // the installed theme icon, else the copy built into the program.
    QGuiApplication::setDesktopFileName("spudmix");
    QGuiApplication::setWindowIcon(QIcon::fromTheme("spudmix", QIcon(":/icons/spudmix.svg")));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption screenshot("screenshot", "Save a PNG of the window after 2 s and exit.", "file");
    parser.addOption(screenshot);
    const QCommandLineOption openFx("open-fx", "Open the effects panel of a strip/bus on start (QA).", "name");
    parser.addOption(openFx);
    const QCommandLineOption fxAdvanced("fx-advanced", "With --open-fx: show the advanced settings (QA).");
    parser.addOption(fxAdvanced);
    const QCommandLineOption minimized("minimized", "Start minimised to the taskbar (used when starting at login).");
    parser.addOption(minimized);
    const QCommandLineOption openSettings("open-settings", "Open the settings window on start (QA).");
    parser.addOption(openSettings);
    parser.process(app);

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{"openFxFor", parser.value(openFx)}, {"openSettings", parser.isSet(openSettings)},
                                  {"openFxAdvanced", parser.isSet(fxAdvanced)}});
    engine.loadFromModule("SpudMix", "Main");
    if (parser.isSet(minimized) && !parser.isSet(screenshot) && !engine.rootObjects().isEmpty()) {
        if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst())) window->showMinimized();
    }

    if (parser.isSet(screenshot) && !engine.rootObjects().isEmpty()) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
        const QString file = parser.value(screenshot);
        QTimer::singleShot(2000, &app, [window, file] {
            const bool saved = window != nullptr && window->grabWindow().save(file);
            QCoreApplication::exit(saved ? 0 : 1);
        });
    }
    return QGuiApplication::exec();
}
