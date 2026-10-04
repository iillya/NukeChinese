#pragma once

#include <QtCore/QHash>
#include <QtCore/QRegularExpression>
#include <QtCore/QString>
#include <QtCore/QVector>

// Anchored, reviewed sentence templates, not substring replacement. Index by
// literal prefix and refuse ambiguous matches. Names captured from the host
// remain unchanged; this catalog is built once, outside paint callbacks.
namespace NukeTemplates {
class Catalog {
    struct Segment {
        QString literal;
        int capture;
    };
    struct Entry {
        QRegularExpression pattern;
        QVector<Segment> segments;
        QString tail;
    };
    QHash<QString, QVector<Entry>> buckets_;
    QVector<int> prefixLengths_;
public:
    void clear() { buckets_.clear(); prefixLengths_.clear(); }
    void addNumbered(const QString& source, const QString& target) {
        const QString slot = QStringLiteral("%1");
        const int position = source.indexOf(slot);
        const int targetPosition = target.indexOf(slot);
        if (position < 3 || source.size() > 1024 ||
            source.contains(QLatin1Char('\n')) ||
            source.indexOf(slot, position + slot.size()) >= 0 ||
            targetPosition < 0 || target.indexOf(slot, targetPosition + slot.size()) >= 0)
            return;
        const QString prefix = source.left(position);
        Entry entry;
        entry.pattern = QRegularExpression(
            QStringLiteral("\\A") + QRegularExpression::escape(prefix) +
            QStringLiteral("([0-9]{1,6})") +
            QRegularExpression::escape(source.mid(position + slot.size())) +
            QStringLiteral("\\z"));
        if (!entry.pattern.isValid()) return;
        entry.segments.append({target.left(targetPosition), 1});
        entry.tail = target.mid(targetPosition + slot.size());
        buckets_[prefix].append(entry);
        if (!prefixLengths_.contains(prefix.size())) prefixLengths_.append(prefix.size());
    }
    void add(const QString& source, const QString& target) {
        const bool numberedLabel = source == QStringLiteral("Channel Count: %1") ||
            source == QStringLiteral("Playhead %1") ||
            source == QStringLiteral("Set Secondary Input to %1");
        const bool studioProjectLabel = source == QStringLiteral("Save Project (%1)") ||
            source == QStringLiteral("Save Project As (%1)...");
        const bool knobChangeLabel = (source == QStringLiteral("Undo change %1") &&
            target == QStringLiteral("撤销更改 %1")) ||
            (source == QStringLiteral("Redo change %1") &&
             target == QStringLiteral("重做更改 %1"));
        const bool undoRedoLabel = (source == QStringLiteral("Undo %1") &&
            target == QStringLiteral("撤销 %1")) ||
            (source == QStringLiteral("Redo %1") &&
             target == QStringLiteral("重做 %1"));
        const bool reviewedRich = source == QStringLiteral("<b>The autosave file for %1 is newer.</b><br/><i>Restore autosave file?</i>") &&
            target == QStringLiteral("<b>%1 的自动保存文件较新。</b><br/><i>是否恢复自动保存文件？</i>");
        const bool numericStats = source == QStringLiteral("Memory: %1 GB (%2%) CPU: %3% Disk: %4 MB/s Network: %5 MB/s") &&
            target == QStringLiteral("内存：%1 GB（%2%） CPU：%3% 磁盘：%4 MB/s 网络：%5 MB/s");
        static const QRegularExpression slot(QStringLiteral("%[1-9][0-9]?(?![0-9])"));
        static const QRegularExpression allowed(QStringLiteral(
            "^(?:When |Show |Select |Would you like |Are you sure |Unable to |"
            "Could not |Cannot |A |An |At least |The |This |Load |Save |"
            "Loading |Saving |Create |Creates |Delete |Remove |Please |"
            "Error |File |File: |Script |Participate |Locate |Choose |"
            "Not enough |Filter Weights |Restore |Undock |Open in )"));
        if (source.size() > 1024 || source.contains(QLatin1Char('\n')) ||
            (!reviewedRich && (source.contains(QLatin1Char('<')) ||
             source.contains(QLatin1Char('>')) ||
             (!numberedLabel && !numericStats && !knobChangeLabel && !undoRedoLabel &&
              !allowed.match(source).hasMatch())))) return;
        auto matches = slot.globalMatch(source);
        if (!matches.hasNext()) return;
        const auto first = matches.peekNext();
        if (first.capturedStart() < 8 && !undoRedoLabel) return;
        Entry entry;
        QHash<QString, int> captures;
        QHash<QString, int> sourceCounts;
        QString pattern = QStringLiteral("(*LIMIT_MATCH=10000)(*LIMIT_DEPTH=100)\\A");
        int offset = 0;
        int literalCount = 0;
        int groups = 0;
        while (matches.hasNext()) {
            const auto match = matches.next();
            const QString literal = source.mid(offset, match.capturedStart() - offset);
            // Adjacent variable fields cannot be separated reliably.
            if (offset && literal.isEmpty()) return;
            literalCount += literal.size();
            pattern += QRegularExpression::escape(literal);
            const QString token = match.captured();
            ++sourceCounts[token];
            if (!captures.contains(token)) {
                if (++groups > (numericStats ? 5 : 4)) return;
                captures.insert(token, groups);
                pattern += knobChangeLabel ?
                    QStringLiteral("([A-Za-z_][A-Za-z_0-9]*(?:\\.[A-Za-z_][A-Za-z_0-9]*){1,4})") :
                    undoRedoLabel ?
                    QStringLiteral("([A-Za-z_][A-Za-z_0-9]*(?: [A-Za-z_][A-Za-z_0-9]*){0,5})") :
                    numericStats ? QStringLiteral("([0-9]{1,6}(?:\\.[0-9]{1,3})?)") :
                    numberedLabel ? QStringLiteral("([0-9]{1,6})") :
                    QStringLiteral("([^\\r\\n<>]{1,256}?)");
            } else {
                pattern += QStringLiteral("\\g{%1}").arg(captures.value(token));
            }
            offset = match.capturedEnd();
        }
        const QString tail = source.mid(offset);
        literalCount += tail.size();
        if (literalCount < 18 && !numberedLabel && !studioProjectLabel &&
            !knobChangeLabel && !undoRedoLabel) return;
        pattern += QRegularExpression::escape(tail) + QStringLiteral("\\z");
        QHash<QString, int> targetCounts;
        offset = 0;
        auto targetSlots = slot.globalMatch(target);
        while (targetSlots.hasNext()) {
            const auto token = targetSlots.next();
            ++targetCounts[token.captured()];
            if (!captures.contains(token.captured())) return;
            entry.segments.append({target.mid(offset, token.capturedStart() - offset),
                                   captures.value(token.captured())});
            offset = token.capturedEnd();
        }
        // A malformed override must not silently drop or duplicate host names.
        if (sourceCounts != targetCounts) return;
        entry.tail = target.mid(offset);
        entry.pattern = QRegularExpression(pattern);
        if (!entry.pattern.isValid()) return;
        const QString prefix = source.left(first.capturedStart());
        buckets_[prefix].append(entry);
        if (!prefixLengths_.contains(prefix.size())) prefixLengths_.append(prefix.size());
    }
    QString translate(const QString& text) const {
        if (text.size() > 2048) return {};
        QString result;
        int candidates = 0;
        // Index the complete literal prefix. Many unrelated "Would you..."
        // entries no longer disable each other. Regex work remains bounded;
        // prefix lengths themselves are bounded by the 1024-character limit.
        for (int length : prefixLengths_) {
            if (length > text.size()) continue;
            const auto bucket = buckets_.constFind(text.left(length));
            if (bucket == buckets_.cend()) continue;
            candidates += static_cast<int>(bucket->size());
            if (candidates > 32) return {};
            for (const Entry& entry : *bucket) {
                const auto match = entry.pattern.match(text);
                if (!match.hasMatch()) continue;
                QString candidate;
                for (const auto& segment : entry.segments) {
                    candidate += segment.literal;
                    candidate += match.captured(segment.capture);
                }
                candidate += entry.tail;
                if (!result.isEmpty() && candidate != result) return {};
                result = candidate;
            }
        }
        return result;
    }
};
}
