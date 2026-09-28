#pragma once

// MSVC x64 member-function bridges retain Qt's actual calling convention,
// including hidden return buffers for QRect/QSize/QString. Never model those
// exports as free functions with a guessed placement of the return buffer.
#if !defined(_MSC_VER) || !defined(_M_X64)
#error Font metric import hooks require the supported MSVC x64 ABI.
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <QtGui/QFontMetrics>
#include <QtGui/QTextOption>
#include <cstring>
#include <unordered_map>
#include <utility>
#ifdef NUKE_LOCALIZER_PROBE_BUILD
#include <type_traits>
#endif

namespace NukeFontMetricsHooks {

using Translate = QString (*)(const QString&);
using Active = bool (*)();
using ReserveSize = QString (*)(const QString&);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
using Observer = void (*)(const QString& source, const char* operation);
#endif

namespace detail {
inline Translate translate = nullptr;
inline Active active = nullptr;
inline ReserveSize reserveSize = nullptr;
inline thread_local unsigned rawDepth = 0;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
inline Observer observer = nullptr;
#endif
}

// Use when comparing the original English geometry with translated geometry,
// or when a display caller deliberately needs the host's original metrics.
class RawMeasurementScope final {
public:
    RawMeasurementScope() noexcept { ++detail::rawDepth; }
    ~RawMeasurementScope() { --detail::rawDepth; }
    RawMeasurementScope(const RawMeasurementScope&) = delete;
    RawMeasurementScope& operator=(const RawMeasurementScope&) = delete;
};

// Configure on the GUI thread before publishing any replacement addresses.
// active() admits only GUI/display callers. translate() owns the language
// switch; reserveSize() can keep cached display geometry large enough for both
// languages even when English is currently selected. Empty means no reserve.
inline void configure(Translate translate, Active active,
                      ReserveSize reserveSize = nullptr) noexcept {
    detail::translate = translate;
    detail::active = active;
    detail::reserveSize = reserveSize;
}

#ifdef NUKE_LOCALIZER_PROBE_BUILD
// Read-only diagnostic callbacks execute inside the raw-measurement guard,
// so measuring text from an observer cannot observe or translate recursively.
inline void setObserver(Observer observer) noexcept {
    detail::observer = observer;
}
#endif

namespace detail {

class MeasurementText final {
public:
    explicit MeasurementText(const QString& source, int length
#ifdef NUKE_LOCALIZER_PROBE_BUILD
                             , const char* operation
#endif
                             )
        : eligible_(rawDepth == 0 && translate && active && active()),
          raw_(), source_(source) {
        // Keep this guard alive through the ORIGINAL metric call too: Qt may
        // call another imported metric overload while measuring the string.
        if (eligible_) {
#ifdef NUKE_LOCALIZER_PROBE_BUILD
            if (observer) observer(source, operation);
#endif
            if (length < 0 || length >= source.size()) display_ = translate(source);
        }
    }
    const QString& text() const noexcept {
        return display_.isEmpty() ? source_ : display_;
    }
    int length(int original) const noexcept {
        // An explicit source length need not equal its translation's length.
        // A partial length is left unchanged to preserve character positions.
        return display_.isEmpty() ? original : -1;
    }
    QString sizeReservation() const {
        return eligible_ && reserveSize ? reserveSize(source_) : QString();
    }
private:
    bool eligible_;
    RawMeasurementScope raw_;
    const QString& source_;
    QString display_;
};

template <typename Member>
inline void* memberAddress(Member member) noexcept {
    static_assert(sizeof(Member) == sizeof(void*),
        "Metric bridges must have the single-inheritance x64 member ABI");
    void* address = nullptr;
    std::memcpy(&address, &member, sizeof(address));
    return address;
}

template <typename Member, typename Object, typename... Args>
inline auto callOriginal(const Object* object, void* address, Args&&... args)
    -> decltype((object->*std::declval<Member>())(std::forward<Args>(args)...)) {
    static_assert(sizeof(Member) == sizeof(address),
        "Qt metric member pointer must contain exactly one code address");
    Member member{};
    std::memcpy(&member, &address, sizeof(member));
    return (object->*member)(std::forward<Args>(args)...);
}

#ifdef NUKE_LOCALIZER_PROBE_BUILD
#define NUKE_METRIC_OPERATION(name) \
    , (std::is_same_v<Metrics, QFontMetricsF> ? name "F" : name)
#else
#define NUKE_METRIC_OPERATION(name)
#endif

template <typename Metrics, typename Number, typename Rectangle, typename Size>
class Bridge final {
public:
    inline static void* advanceOriginal = nullptr;
    inline static void* rectangleOriginal = nullptr;
    inline static void* rectangleInOriginal = nullptr;
    inline static void* rectangleXYOriginal = nullptr;
    inline static void* sizeOriginal = nullptr;
    inline static void* tightOriginal = nullptr;
    inline static void* elidedOriginal = nullptr;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    inline static void* advanceOptionOriginal = nullptr;
    inline static void* rectangleOptionOriginal = nullptr;
    inline static void* tightOptionOriginal = nullptr;
#else
    inline static void* widthOriginal = nullptr;
    inline static void* widthFlagsOriginal = nullptr;
    inline static void* widthFloatOriginal = nullptr;
#endif

    Number advance(const QString& source, int length) const {
        MeasurementText text(source, length NUKE_METRIC_OPERATION("advance"));
        using Member = Number (Metrics::*)(const QString&, int) const;
        return callOriginal<Member>(metrics(), advanceOriginal, text.text(), text.length(length));
    }
    Rectangle rectangle(const QString& source) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("rectangle"));
        using Member = Rectangle (Metrics::*)(const QString&) const;
        return callOriginal<Member>(metrics(), rectangleOriginal, text.text());
    }
    Rectangle rectangleIn(const Rectangle& rect, int flags, const QString& source,
                          int tabstops, int* tabarray) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("rectangleIn"));
        using Member = Rectangle (Metrics::*)(const Rectangle&, int, const QString&,
                                             int, int*) const;
        return callOriginal<Member>(metrics(), rectangleInOriginal,
                                    rect, flags, text.text(), tabstops, tabarray);
    }
    Rectangle rectangleXY(int x, int y, int width, int height, int flags,
                          const QString& source, int tabstops, int* tabarray) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("rectangleXY"));
        using Member = Rectangle (Metrics::*)(int, int, int, int, int,
                                             const QString&, int, int*) const;
        return callOriginal<Member>(metrics(), rectangleXYOriginal,
            x, y, width, height, flags, text.text(), tabstops, tabarray);
    }
    Size size(int flags, const QString& source, int tabstops, int* tabarray) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("size"));
        using Member = Size (Metrics::*)(int, const QString&, int, int*) const;
        const QString reserved = text.sizeReservation();
        if (!reserved.isEmpty()) {
            // Some host annotations cache their rectangle for the node's
            // entire lifetime. Reserve both language sizes only when the
            // caller explicitly identifies such reviewed display content.
            // All originals run under MeasurementText's recursion bypass.
            const Size original = callOriginal<Member>(metrics(), sizeOriginal,
                flags, source, tabstops, tabarray);
            const Size translated = callOriginal<Member>(metrics(), sizeOriginal,
                flags, reserved, tabstops, tabarray);
            return original.expandedTo(translated);
        }
        return callOriginal<Member>(metrics(), sizeOriginal, flags, text.text(), tabstops, tabarray);
    }
    Rectangle tight(const QString& source) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("tight"));
        using Member = Rectangle (Metrics::*)(const QString&) const;
        return callOriginal<Member>(metrics(), tightOriginal, text.text());
    }
    QString elided(const QString& source, Qt::TextElideMode mode,
                   Number width, int flags) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("elided"));
        using Member = QString (Metrics::*)(const QString&, Qt::TextElideMode,
                                           Number, int) const;
        return callOriginal<Member>(metrics(), elidedOriginal, text.text(), mode, width, flags);
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    Number advanceOption(const QString& source, const QTextOption& option) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("advanceOption"));
        using Member = Number (Metrics::*)(const QString&, const QTextOption&) const;
        return callOriginal<Member>(metrics(), advanceOptionOriginal, text.text(), option);
    }
    Rectangle rectangleOption(const QString& source, const QTextOption& option) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("rectangleOption"));
        using Member = Rectangle (Metrics::*)(const QString&, const QTextOption&) const;
        return callOriginal<Member>(metrics(), rectangleOptionOriginal, text.text(), option);
    }
    Rectangle tightOption(const QString& source, const QTextOption& option) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("tightOption"));
        using Member = Rectangle (Metrics::*)(const QString&, const QTextOption&) const;
        return callOriginal<Member>(metrics(), tightOptionOriginal, text.text(), option);
    }
#else
    Number width(const QString& source, int length) const {
        MeasurementText text(source, length NUKE_METRIC_OPERATION("width"));
        using Member = Number (Metrics::*)(const QString&, int) const;
        return callOriginal<Member>(metrics(), widthOriginal, text.text(), text.length(length));
    }
    Number widthFlags(const QString& source, int length, int flags) const {
        MeasurementText text(source, length NUKE_METRIC_OPERATION("widthFlags"));
        using Member = Number (Metrics::*)(const QString&, int, int) const;
        return callOriginal<Member>(metrics(), widthFlagsOriginal,
                                    text.text(), text.length(length), flags);
    }
    Number widthFloat(const QString& source) const {
        MeasurementText text(source, -1 NUKE_METRIC_OPERATION("width"));
        using Member = Number (Metrics::*)(const QString&) const;
        return callOriginal<Member>(metrics(), widthFloatOriginal, text.text());
    }
#endif
private:
    const Metrics* metrics() const noexcept {
        // An import call supplies the real QFontMetrics[/F] as its `this`.
        // The bridge has no state and never accesses a Bridge object member.
        return reinterpret_cast<const Metrics*>(this);
    }
};

#undef NUKE_METRIC_OPERATION

using IntegerBridge = Bridge<QFontMetrics, int, QRect, QSize>;
using FloatingBridge = Bridge<QFontMetricsF, qreal, QRectF, QSizeF>;

template <typename Member>
inline bool append(HMODULE gui, const char* symbol, void*& original, Member replacement,
                   std::unordered_map<void*, void*>& replacements) {
    const auto exported = GetProcAddress(gui, symbol);
    if (!exported) return false;
    void* address = reinterpret_cast<void*>(exported);
    // Import discovery repeats when plug-ins load. Initialize once, before a
    // replacement can run; do not rewrite originals while other threads may
    // be executing a previously patched import. A different QtGui instance
    // cannot safely replace the family whose imports are already published.
    if (original && original != address) return false;
    if (!original) original = address;
    replacements.emplace(original, memberAddress(replacement));
    return true;
}

} // namespace detail

// Resolve the exact exports verified in Qt 5.15.2 and Qt 6.5.3. Register this
// map only in callers known to measure UI: a metrics API has no QWidget or
// paint device argument from which it could infer whether output is rendered.
// Elision returns a different STRING, so it is a separately opted-in UI hook.
inline size_t appendReplacements(HMODULE gui,
        std::unordered_map<void*, void*>& replacements, bool includeElision = false) {
    if (!gui) return 0;
    using I = detail::IntegerBridge;
    using F = detail::FloatingBridge;
    size_t resolved = 0;
#define NUKE_APPEND_METRIC(type, field, method, symbol) \
    resolved += detail::append(gui, symbol, type::field, &type::method, replacements) ? 1u : 0u
    NUKE_APPEND_METRIC(I, advanceOriginal, advance,
        "?horizontalAdvance@QFontMetrics@@QEBAHAEBVQString@@H@Z");
    NUKE_APPEND_METRIC(F, advanceOriginal, advance,
        "?horizontalAdvance@QFontMetricsF@@QEBANAEBVQString@@H@Z");
    NUKE_APPEND_METRIC(I, rectangleOriginal, rectangle,
        "?boundingRect@QFontMetrics@@QEBA?AVQRect@@AEBVQString@@@Z");
    NUKE_APPEND_METRIC(F, rectangleOriginal, rectangle,
        "?boundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBVQString@@@Z");
    NUKE_APPEND_METRIC(I, rectangleInOriginal, rectangleIn,
        "?boundingRect@QFontMetrics@@QEBA?AVQRect@@AEBV2@HAEBVQString@@HPEAH@Z");
    NUKE_APPEND_METRIC(F, rectangleInOriginal, rectangleIn,
        "?boundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBV2@HAEBVQString@@HPEAH@Z");
    NUKE_APPEND_METRIC(I, rectangleXYOriginal, rectangleXY,
        "?boundingRect@QFontMetrics@@QEBA?AVQRect@@HHHHHAEBVQString@@HPEAH@Z");
    NUKE_APPEND_METRIC(I, sizeOriginal, size,
        "?size@QFontMetrics@@QEBA?AVQSize@@HAEBVQString@@HPEAH@Z");
    NUKE_APPEND_METRIC(F, sizeOriginal, size,
        "?size@QFontMetricsF@@QEBA?AVQSizeF@@HAEBVQString@@HPEAH@Z");
    NUKE_APPEND_METRIC(I, tightOriginal, tight,
        "?tightBoundingRect@QFontMetrics@@QEBA?AVQRect@@AEBVQString@@@Z");
    NUKE_APPEND_METRIC(F, tightOriginal, tight,
        "?tightBoundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBVQString@@@Z");
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    NUKE_APPEND_METRIC(I, advanceOptionOriginal, advanceOption,
        "?horizontalAdvance@QFontMetrics@@QEBAHAEBVQString@@AEBVQTextOption@@@Z");
    NUKE_APPEND_METRIC(F, advanceOptionOriginal, advanceOption,
        "?horizontalAdvance@QFontMetricsF@@QEBANAEBVQString@@AEBVQTextOption@@@Z");
    NUKE_APPEND_METRIC(I, rectangleOptionOriginal, rectangleOption,
        "?boundingRect@QFontMetrics@@QEBA?AVQRect@@AEBVQString@@AEBVQTextOption@@@Z");
    NUKE_APPEND_METRIC(F, rectangleOptionOriginal, rectangleOption,
        "?boundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBVQString@@AEBVQTextOption@@@Z");
    NUKE_APPEND_METRIC(I, tightOptionOriginal, tightOption,
        "?tightBoundingRect@QFontMetrics@@QEBA?AVQRect@@AEBVQString@@AEBVQTextOption@@@Z");
    NUKE_APPEND_METRIC(F, tightOptionOriginal, tightOption,
        "?tightBoundingRect@QFontMetricsF@@QEBA?AVQRectF@@AEBVQString@@AEBVQTextOption@@@Z");
#else
    NUKE_APPEND_METRIC(I, widthOriginal, width,
        "?width@QFontMetrics@@QEBAHAEBVQString@@H@Z");
    NUKE_APPEND_METRIC(I, widthFlagsOriginal, widthFlags,
        "?width@QFontMetrics@@QEBAHAEBVQString@@HH@Z");
    NUKE_APPEND_METRIC(F, widthFloatOriginal, widthFloat,
        "?width@QFontMetricsF@@QEBANAEBVQString@@@Z");
#endif
    if (includeElision) {
        NUKE_APPEND_METRIC(I, elidedOriginal, elided,
            "?elidedText@QFontMetrics@@QEBA?AVQString@@AEBV2@W4TextElideMode@Qt@@HH@Z");
        NUKE_APPEND_METRIC(F, elidedOriginal, elided,
            "?elidedText@QFontMetricsF@@QEBA?AVQString@@AEBV2@W4TextElideMode@Qt@@NH@Z");
    }
#undef NUKE_APPEND_METRIC
    return resolved;
}

inline constexpr size_t expectedExportCount(bool includeElision = false) noexcept {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return includeElision ? 19u : 17u;
#else
    return includeElision ? 16u : 14u;
#endif
}

} // namespace NukeFontMetricsHooks
