#pragma once

#include <thread>

// Ordinary Qt calls below must travel through the patched executable/DLL IAT.
// The raw scope supplies an independent Qt result, not a call to the wrapper.
struct FontMetricsSnapshot {
    int advance;
    qreal advanceF;
    QSize size;
    QSizeF sizeF;
    QRect bounds, tight, wrapped;
    QRectF boundsF, tightF, wrappedF;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    int optionAdvance;
    qreal optionAdvanceF;
    QRect optionBounds, optionTight;
    QRectF optionBoundsF, optionTightF;
#endif
    bool operator==(const FontMetricsSnapshot& other) const {
        return advance == other.advance && advanceF == other.advanceF &&
            size == other.size && sizeF == other.sizeF &&
            bounds == other.bounds && tight == other.tight && wrapped == other.wrapped &&
            boundsF == other.boundsF && tightF == other.tightF && wrappedF == other.wrappedF
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            && optionAdvance == other.optionAdvance && optionAdvanceF == other.optionAdvanceF &&
            optionBounds == other.optionBounds && optionTight == other.optionTight &&
            optionBoundsF == other.optionBoundsF && optionTightF == other.optionTightF
#endif
            ;
    }
};

static FontMetricsSnapshot measureFontMetrics(const QFont& font, const QString& text) {
    QFontMetrics integer(font);
    QFontMetricsF fractional(font);
    FontMetricsSnapshot result{
        integer.horizontalAdvance(text), fractional.horizontalAdvance(text),
        integer.size(0, text), fractional.size(0, text),
        integer.boundingRect(text), integer.tightBoundingRect(text),
        integer.boundingRect(QRect(3, 5, 400, 90), Qt::AlignRight, text),
        fractional.boundingRect(text), fractional.tightBoundingRect(text),
        fractional.boundingRect(QRectF(3, 5, 400, 90), Qt::AlignRight, text)
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        , integer.horizontalAdvance(text, QTextOption()),
        fractional.horizontalAdvance(text, QTextOption()),
        integer.boundingRect(text, QTextOption()), integer.tightBoundingRect(text, QTextOption()),
        fractional.boundingRect(text, QTextOption()), fractional.tightBoundingRect(text, QTextOption())
#endif
    };
    return result;
}

template<class Check>
static void runFontMetricsIatChecks(QApplication& app, Check& check) {
    using NukeFontMetricsHooks::RawMeasurementScope;
    const QString source = QStringLiteral("MetricsIatSource");
    const QString chinese = QStringLiteral("统一中文尺寸测量与实际导入表回归，长译文用于验证实际布局结果");
    const QString unknown = QStringLiteral("__unreviewed_metrics_4701__");
    const QFont font = app.font();
    const QFontMetrics integer(font);
    const QFontMetricsF fractional(font);
    g_translations[source.toStdString()] = chinese.toUtf8().toStdString();
    g_dictionaryGeneration.fetch_add(1, std::memory_order_release);
    g_enabled = true;
    FontMetricsSnapshot rawSource{}, rawChinese{}, rawUnknown{};
    int prefix = 0;
    qreal prefixF = 0;
    {
        RawMeasurementScope raw;
        rawSource = measureFontMetrics(font, source);
        rawChinese = measureFontMetrics(font, chinese);
        rawUnknown = measureFontMetrics(font, unknown);
        prefix = integer.horizontalAdvance(source, 5);
        prefixF = fractional.horizontalAdvance(source, 5);
        {
            RawMeasurementScope nested;
            check(measureFontMetrics(font, source) == rawSource,
                  "nested raw metrics scope retains native measurements");
        }
        check(measureFontMetrics(font, source) == rawSource,
              "nested raw metrics scope does not end its outer bypass");
    }
    const FontMetricsSnapshot guiResult = measureFontMetrics(font, source);
    if (rawSource == rawChinese || !(guiResult == rawChinese)) {
        std::cout << "metrics_detail source/chinese/actual_advance=" << rawSource.advance << '/'
                  << rawChinese.advance << '/' << guiResult.advance << " equal_fields="
                  << (guiResult.advance == rawChinese.advance)
                  << (guiResult.advanceF == rawChinese.advanceF)
                  << (guiResult.size == rawChinese.size) << (guiResult.sizeF == rawChinese.sizeF)
                  << (guiResult.bounds == rawChinese.bounds) << (guiResult.tight == rawChinese.tight)
                  << (guiResult.wrapped == rawChinese.wrapped) << (guiResult.boundsF == rawChinese.boundsF)
                  << (guiResult.tightF == rawChinese.tightF) << (guiResult.wrappedF == rawChinese.wrappedF)
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                  << (guiResult.optionAdvance == rawChinese.optionAdvance)
                  << (guiResult.optionAdvanceF == rawChinese.optionAdvanceF)
                  << (guiResult.optionBounds == rawChinese.optionBounds)
                  << (guiResult.optionTight == rawChinese.optionTight)
                  << (guiResult.optionBoundsF == rawChinese.optionBoundsF)
                  << (guiResult.optionTightF == rawChinese.optionTightF)
#endif
                  << '\n';
    }
    check(!(rawSource == rawChinese) && guiResult == rawChinese,
          "GUI IAT integer/fractional metrics match native Chinese measurements");
    check(integer.horizontalAdvance(source, static_cast<int>(source.size())) == rawChinese.advance &&
          fractional.horizontalAdvance(source, static_cast<int>(source.size())) == rawChinese.advanceF &&
          integer.horizontalAdvance(source, 5) == prefix &&
          fractional.horizontalAdvance(source, 5) == prefixF,
          "IAT full-length metrics measure all Chinese while partial source runs stay native");
    check(translated(unknown).isEmpty() && measureFontMetrics(font, unknown) == rawUnknown,
          "unknown text retains native metrics through the IAT");
    for (Qt::TextElideMode mode : {Qt::ElideLeft, Qt::ElideMiddle, Qt::ElideRight, Qt::ElideNone}) {
        QString expected, expectedF;
        const int limit = qMax(1, rawChinese.advance / 2);
        {
            RawMeasurementScope raw;
            expected = integer.elidedText(chinese, mode, limit);
            expectedF = fractional.elidedText(chinese, mode, limit);
        }
        check(integer.elidedText(source, mode, limit) == expected &&
              fractional.elidedText(source, mode, limit) == expectedF,
              "IAT elision uses native Chinese truncation and alignment");
    }
    g_enabled = false;
    check(measureFontMetrics(font, source) == rawSource &&
          integer.elidedText(source, Qt::ElideRight, 10000) == source,
          "disabled language restores native metrics and elision through the IAT");
    g_enabled = true;
    FontMetricsSnapshot workerResult{};
    QString workerElided;
    std::thread worker([&] {
        workerResult = measureFontMetrics(font, source);
        workerElided = QFontMetrics(font).elidedText(source, Qt::ElideRight, 10000);
    });
    worker.join();
    check(workerResult == rawSource && workerElided == source &&
          measureFontMetrics(font, source) == rawChinese,
          "worker metrics remain native while GUI metrics remain Chinese");

    const QString probePath = QCoreApplication::applicationDirPath() +
        QStringLiteral("/metrics_client.dll");
    const QString outputPath = QCoreApplication::applicationDirPath() +
        QStringLiteral("/metrics_output.dll");
    using ClientWidth = int(*)(const QFont*, const QString*);
    HMODULE output = LoadLibraryW(reinterpret_cast<LPCWSTR>(outputPath.utf16()));
    auto outputWidth = output ? reinterpret_cast<ClientWidth>(
        GetProcAddress(output, "metricsClientWidth")) : nullptr;
    HMODULE client = LoadLibraryW(reinterpret_cast<LPCWSTR>(probePath.utf16()));
    auto width = client ? reinterpret_cast<ClientWidth>(GetProcAddress(client, "metricsClientWidth")) : nullptr;
    check(width && width(&font, &source) == rawSource.advance,
          "late-loaded metrics client begins with a real native Qt import");
    patchLoadedModuleImports();
    check(width && width(&font, &source) == rawChinese.advance,
          "late-loaded metrics client receives the Chinese IAT hook");
    if (client) FreeLibrary(client);
    client = LoadLibraryW(reinterpret_cast<LPCWSTR>(probePath.utf16()));
    width = client ? reinterpret_cast<ClientWidth>(GetProcAddress(client, "metricsClientWidth")) : nullptr;
    check(width && width(&font, &source) == rawSource.advance,
          "reloaded metrics client has a fresh native import table");
    patchLoadedModuleImports(true);
    check(width && width(&font, &source) == rawChinese.advance,
          "forced module refresh hooks the reloaded metrics client");
    check(outputWidth && outputWidth(&font, &source) == rawSource.advance,
          "non-UI module keeps native GUI-thread metrics after all IAT refreshes");
    if (client) FreeLibrary(client);
    if (output) FreeLibrary(output);

    const QString changed = QStringLiteral("更新后的译文");
    g_translations[source.toStdString()] = changed.toUtf8().toStdString();
    g_dictionaryGeneration.fetch_add(1, std::memory_order_release);
    FontMetricsSnapshot rawChanged{};
    {
        RawMeasurementScope raw;
        rawChanged = measureFontMetrics(font, changed);
    }
    check(measureFontMetrics(font, source) == rawChanged &&
          source == QStringLiteral("MetricsIatSource"),
          "dictionary generation refreshes IAT metrics without modifying caller text");
}
