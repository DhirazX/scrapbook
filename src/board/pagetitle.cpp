#include "board/pagetitle.h"

#include <QCoreApplication>
#include <QLocale>
#include <QRegularExpression>

namespace scrapbook {
namespace {

QStringList partsOfDay()
{
    return {QCoreApplication::translate("PageTitle", "morning"), QCoreApplication::translate("PageTitle", "afternoon"),
            QCoreApplication::translate("PageTitle", "evening"), QCoreApplication::translate("PageTitle", "night")};
}

}

QString titleOf(const QString &notes)
{
    static const QRegularExpression title(QStringLiteral("\\A#[ \\t]+([^\\n]*)"));
    static const QRegularExpression signs(QStringLiteral("\\*\\*|__|~~|`"));
    if (!notes.startsWith(u'#'))
        return {};
    const auto match = title.matchView(notes);
    return match.hasMatch() ? match.captured(1).remove(signs)
        .remove(QLatin1String("[[")).remove(QLatin1String("]]")).simplified().left(200).trimmed() : QString();
}

QString withTitle(const QString &notes, const QString &name)
{
    const QString line = QStringLiteral("# ") + name.simplified();
    if (titleOf(line).isEmpty())
        return notes; // nothing but signs: it would not be read back as a title
    if (titleOf(notes).isEmpty())
        return line + u'\n' + notes;
    const qsizetype end = notes.indexOf(u'\n');
    return end < 0 ? line : line + notes.sliced(end);
}

Titled titled(const QString &name, const QString &notes)
{
    const QString title = titleOf(notes);
    if (!title.isEmpty() && (title == name || title == titleOf(QStringLiteral("# ") + name) || (isAutomatic(name) && !isAutomatic(title))))
        return {title, notes, 0}; // already so, or the heading says more than a date does
    if (titleOf(QStringLiteral("# ") + name.simplified()).isEmpty())
        return {title.isEmpty() ? name : title, notes, 0};
    // An automatic title gives way to a chosen name. Any other heading stays, below it.
    const QString next = !title.isEmpty() && isAutomatic(title) ? withTitle(notes, name)
                                                               : QStringLiteral("# ") + name.simplified() + u'\n' + notes;
    const QString agreed = titleOf(next);
    return {agreed.isEmpty() ? name : agreed, next, next.size() - notes.size()};
}

QString automaticName(const QDateTime &when)
{
    const int hour = when.time().hour();
    // The small hours still belong to the night before.
    const QDate day = hour < 5 ? when.date().addDays(-1) : when.date();
    const int part = hour < 5 ? 3 : hour < 12 ? 0 : hour < 17 ? 1 : hour < 21 ? 2 : 3;
    return QLocale().dayName(day.dayOfWeek()) + u' ' + partsOfDay()[part];
}

bool isAutomatic(const QString &name)
{
    static const QRegularExpression pattern = [] {
        const QLocale locale;
        QStringList days, months, shortMonths;
        for (int i = 1; i <= 7; ++i)
            days.append(QRegularExpression::escape(locale.dayName(i)));
        for (int i = 1; i <= 12; ++i) {
            months.append(QRegularExpression::escape(locale.monthName(i)));
            shortMonths.append(QRegularExpression::escape(locale.monthName(i, QLocale::ShortFormat)));
        }
        return QRegularExpression(QStringLiteral("\\A(?:(?:%1) (?:%2)(?: \\d+)?|\\d{1,2} (?:%3)(?: \\d+)?|Page (?:%4) \\d{1,2}(?: \\(\\d+\\))?)\\z")
                                      .arg(days.join(u'|'), partsOfDay().join(u'|'), months.join(u'|'), shortMonths.join(u'|')));
    }();
    return pattern.matchView(name).hasMatch();
}

}
