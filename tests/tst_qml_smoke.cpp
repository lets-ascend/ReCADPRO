#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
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
        QTest::qWait(60);

        // Verify all 35 registered CAD tools instantiate cleanly on CadCanvasItem
        QQuickItem *canvas = nullptr;
        for (QQuickItem *child : win->contentItem()->childItems()) {
            if (child->metaObject()->className() == QByteArrayLiteral("CadCanvasItem")) {
                canvas = child;
                break;
            }
        }
        QVERIFY(canvas != nullptr);
        const QStringList tools = canvas->property("availableTools").toStringList();
        QCOMPARE(tools.size(), 35);
        for (const QString &t : tools) {
            canvas->setProperty("tool", t);
            QCOMPARE(canvas->property("tool").toString(), t);
            QVERIFY(!canvas->property("hint").toString().isEmpty());
        }

        const QImage grab = win->grabWindow();
        QVERIFY(!grab.isNull());
        QVERIFY(grab.width() >= 800);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
    }
};

QTEST_MAIN(TstQmlSmoke)
#include "tst_qml_smoke.moc"
