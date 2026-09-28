// Loaded after the runtime hook to exercise a real, initially unpatched IAT.
#include <QtGui/QFontMetrics>

extern "C" __declspec(dllexport) int metricsClientWidth(
    const QFont* font, const QString* text) {
    return QFontMetrics(*font).horizontalAdvance(*text);
}
