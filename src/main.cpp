#include <QCommandLineParser>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QTimer>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(FabCADPlugin)

#ifndef FAB_VERSION
#define FAB_VERSION "0.3.0"
#endif

int main(int argc, char *argv[])
{
#ifdef FAB_DEVICE
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "epaper");
#endif

    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("FabCAD"));
    QGuiApplication::setOrganizationName(QStringLiteral("FabCAD"));
    QGuiApplication::setApplicationVersion(QStringLiteral(FAB_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("2D Parametric CAD & Fabrication Studio for reMarkable Paper Pro"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption demoOpt(QStringLiteral("demo"), QStringLiteral("Load parametric fabrication demo drawing."));
    QCommandLineOption shotOpt(QStringLiteral("screenshot"),
                               QStringLiteral("Render window to <path> and exit (verification helper)."),
                               QStringLiteral("path"));
    QCommandLineOption presetOpt(QStringLiteral("ui-preset"),
                                 QStringLiteral("Optional UI state for screenshot (drawers|keypad|export)."),
                                 QStringLiteral("preset"));
    parser.addOption(demoOpt);
    parser.addOption(shotOpt);
    parser.addOption(presetOpt);
    parser.process(app);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("fabStartWithDemo"), parser.isSet(demoOpt));
    engine.rootContext()->setContextProperty(QStringLiteral("fabUiPreset"), parser.value(presetOpt));

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
        Qt::QueuedConnection);
    engine.loadFromModule("FabCAD", "Main");

    if (parser.isSet(shotOpt)) {
        const QString outPath = parser.value(shotOpt);
        QTimer::singleShot(350, &app, [&engine, outPath] {
            const auto roots = engine.rootObjects();
            if (auto *win = roots.isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(roots.first())) {
                win->grabWindow().save(outPath, "PNG");
            }
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
