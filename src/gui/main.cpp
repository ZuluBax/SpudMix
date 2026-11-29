// spudmix: the SpudMix mixer window (Qt 6 / QML). Needs spudmix-engine running.
//
//   spudmix                       open the mixer
//   spudmix --screenshot out.png  render once, save a PNG and exit (used for QA)
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName("SpudMix");
    QGuiApplication::setApplicationVersion("0.2.0");
    QGuiApplication::setDesktopFileName("spudmix");

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption screenshot("screenshot", "Save a PNG of the window after 2 s and exit.", "file");
    parser.addOption(screenshot);
    const QCommandLineOption openFx("open-fx", "Open the effects panel of a strip/bus on start (QA).", "name");
    parser.addOption(openFx);
    const QCommandLineOption fxAdvanced("fx-advanced", "With --open-fx: show the advanced settings (QA).");
    parser.addOption(fxAdvanced);
    const QCommandLineOption openSettings("open-settings", "Open the settings window on start (QA).");
    parser.addOption(openSettings);
    parser.process(app);

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{"openFxFor", parser.value(openFx)}, {"openSettings", parser.isSet(openSettings)},
                                  {"openFxAdvanced", parser.isSet(fxAdvanced)}});
    engine.loadFromModule("SpudMix", "Main");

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
