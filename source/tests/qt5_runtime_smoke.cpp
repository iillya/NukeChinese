#include "../hook.cpp"

#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    g_guiThreadId.store(GetCurrentThreadId());
    g_translations.emplace("Node Graph", "节点图");
    g_translations.emplace("Parameters", "参数");
    g_matching.add(QStringLiteral("Node Graph"), QStringLiteral("节点图"));
    g_matching.add(QStringLiteral("Parameters"), QStringLiteral("参数"));
    g_matching.finalize();
    if (translated(QStringLiteral("Node Graph")) != QStringLiteral("节点图")) return 1;

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick 2.0\n"
                      "Text { property string hostLabel: \"Node Graph\"; text: hostLabel }",
                      QUrl());
    QPointer<QQuickItem> item = qobject_cast<QQuickItem*>(component.create());
    if (!item) return 2;
    if (item->property("text").toString() != QStringLiteral("Node Graph")) return 3;
    item->setProperty("hostLabel", QStringLiteral("Parameters"));
    if (item->property("text").toString() != QStringLiteral("Parameters") ||
        item->property("nuke_text_source").isValid()) return 4;
    g_enabled = false;
    if (item->property("text").toString() != QStringLiteral("Parameters")) return 5;
    delete item;
    g_guiThreadId.store(0);
    return 0;
}
