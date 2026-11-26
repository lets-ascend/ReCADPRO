#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QTest>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(FabCADPlugin)

class TstQmlSmoke : public QObject
{
    Q_OBJECT
private slots:
    void loadsMainWindowWithZeroWarnings()
    {
        QStringList warnings;
        QQmlApplicationEngine engine;
        engine.setOutputWarningsToStandardError(false);
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&warnings](const QList<QQmlError> &list) {
            for (const QQmlError &e : list)
                warnings.append(e.toString());
        });
        engine.rootContext()->setContextProperty(QStringLiteral("fabStartWithDemo"), true);
        engine.loadFromModule("FabCAD", "Main");

        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));

        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(win != nullptr);
        QTest::qWait(80);
        const QImage grab = win->grabWindow();
        QVERIFY(!grab.isNull());
        QVERIFY(grab.width() >= 800);
    }
};

QTEST_MAIN(TstQmlSmoke)
#include "tst_qml_smoke.moc"
