#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QDebug>
#include <QTimer>
#include "appmannager.h"



int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    QQmlApplicationEngine engine;

    // 打印 QML 加载错误（不再静默退出）
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, []() {
        qCritical() << "!!! QML 加载失败，请查看上方 QML 错误 !!!";
        QCoreApplication::exit(-1);
    }, Qt::QueuedConnection);

    engine.loadFromModule("mqttTest", "Main");

    // 立即检查是否加载成功
    if (engine.rootObjects().isEmpty()) {
        qCritical() << "!!! QML 根对象为空，加载失败 !!!";
        return -1;
    }

    return app.exec();
}
