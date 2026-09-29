#include "../hook.cpp"

#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (argc != 2) return 6;
    g_plugInDir = QString::fromLocal8Bit(argv[1]);
    if (!loadOfficialQtTranslator(&app)) return 7;
    syncOfficialQtTranslator(&app);
    if (!g_officialQtTranslatorInstalled ||
        QCoreApplication::translate("QDialogButtonBox", "OK") != QStringLiteral("确定") ||
        QCoreApplication::translate("Nuke", "Cache") != QStringLiteral("Cache")) return 8;
    g_guiThreadId.store(GetCurrentThreadId());
    g_translations.emplace("Node Graph", "节点图");
    g_translations.emplace("Parameters", "参数");
    g_matching.add(QStringLiteral("Node Graph"), QStringLiteral("节点图"));
    g_matching.add(QStringLiteral("Parameters"), QStringLiteral("参数"));
    g_matching.finalize();
    if (translated(QStringLiteral("Node Graph")) != QStringLiteral("节点图")) return 1;
    NukeTemplates::Catalog numbered;
    numbered.addNumbered(QStringLiteral("Locator %1"), QStringLiteral("定位器 %1"));
    if (numbered.translate(QStringLiteral("Locator 078")) != QStringLiteral("定位器 078") ||
        !numbered.translate(QStringLiteral("Locator 078 extra")).isEmpty()) return 10;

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
    syncOfficialQtTranslator(&app);
    if (QCoreApplication::translate("QDialogButtonBox", "OK") != QStringLiteral("OK")) return 9;
    if (item->property("text").toString() != QStringLiteral("Parameters")) return 5;
    delete item;
    g_guiThreadId.store(0);
    return 0;
}
