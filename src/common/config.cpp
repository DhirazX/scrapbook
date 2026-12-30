#include "common/config.h"

#include "common/paths.h"

#include <QCoreApplication>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QKeySequence>
#include <QRegularExpression>

#include <algorithm>
#include <optional>
#include <string_view>

#define TOML_EXCEPTIONS 0
#define TOML_ENABLE_FORMATTERS 0
#include <toml.hpp>

namespace scrapbook {
namespace {

QString tr(const char *text) { return QCoreApplication::translate("Config", text); }
QString text(std::string_view view) { return QString::fromUtf8(view.data(), qsizetype(view.size())); }

struct Action {
    QString name;
    QStringList keys;
};

const QList<Action> &actions()
{
    // As written, in Qt's words, where Ctrl is Cmd on a Mac.
    static const QList<Action> usual{
        {QStringLiteral("search"), {QStringLiteral("Ctrl+F"), QStringLiteral("Ctrl+K")}},
        {QStringLiteral("new_page"), {QStringLiteral("Ctrl+N")}},
        {QStringLiteral("open_file"), {QStringLiteral("Ctrl+O")}},
        {QStringLiteral("close_file"), {QStringLiteral("Ctrl+W")}},
        {QStringLiteral("export"), {QStringLiteral("Ctrl+E")}},
        {QStringLiteral("rename"), {QStringLiteral("F2")}},
        {QStringLiteral("sidebar"), {QStringLiteral("Ctrl+B")}},
        {QStringLiteral("find_page"), {QStringLiteral("Ctrl+P")}},
        {QStringLiteral("previous"), {QStringLiteral("Alt+Left")}},
        {QStringLiteral("next"), {QStringLiteral("Alt+Right")}},
        {QStringLiteral("layout"), {QStringLiteral("Ctrl+\\")}},
        {QStringLiteral("pages"), {QStringLiteral("Ctrl+1")}},
        {QStringLiteral("journal"), {QStringLiteral("Ctrl+2")}},
        {QStringLiteral("today"), {QStringLiteral("Ctrl+T")}},
        {QStringLiteral("calendar"), {QStringLiteral("Ctrl+3")}},
        {QStringLiteral("journal_calendar"), {QStringLiteral("Ctrl+D")}},
        {QStringLiteral("settings"), {QStringLiteral("Ctrl+,")}},
        {QStringLiteral("shortcuts"), {QStringLiteral("F1"), QStringLiteral("Ctrl+/")}},
    };
    // There Option with an arrow goes from word to word, and F keys need fn.
    static const QList<Action> mac = [] {
        QList<Action> all = usual;
        for (Action &action : all) {
            if (action.name == u"previous")
                action.keys = {QStringLiteral("Ctrl+["), QStringLiteral("Ctrl+Alt+Left")};
            else if (action.name == u"next")
                action.keys = {QStringLiteral("Ctrl+]"), QStringLiteral("Ctrl+Alt+Right")};
            else if (action.name == u"rename")
                action.keys = {QStringLiteral("Ctrl+R"), QStringLiteral("F2")};
            else if (action.name == u"shortcuts")
                action.keys = {QStringLiteral("Ctrl+/"), QStringLiteral("F1")};
        }
        return all;
    }();
    return likeMac() ? mac : usual;
}

// These belong to the writing and the whiteboard. Two uses of one key would cancel each other.
bool isTaken(const QString &key)
{
    static const QStringList taken{
        QStringLiteral("Ctrl+C"), QStringLiteral("Ctrl+V"), QStringLiteral("Ctrl+X"), QStringLiteral("Ctrl+A"),
        QStringLiteral("Ctrl+Z"), QStringLiteral("Ctrl+Y"), QStringLiteral("Ctrl+Shift+Z"), QStringLiteral("Ctrl+S"),
        QStringLiteral("Ctrl++"), QStringLiteral("Ctrl+="), QStringLiteral("Ctrl+Shift+="), QStringLiteral("Ctrl+-"),
        QStringLiteral("Ctrl+_"), QStringLiteral("Ctrl+0"), QStringLiteral("Ctrl+Space"), QStringLiteral("Ctrl+Return"),
        QStringLiteral("Ctrl+Enter")};
    // Ticking a task, moving the caret, and what macOS itself uses.
    static const QStringList mac{
        QStringLiteral("Ctrl+L"), QStringLiteral("Meta+Space"), QStringLiteral("Alt+Left"), QStringLiteral("Alt+Right"),
        QStringLiteral("Ctrl+Left"), QStringLiteral("Ctrl+Right"), QStringLiteral("Ctrl+Up"), QStringLiteral("Ctrl+Down"),
        QStringLiteral("Ctrl+Q"), QStringLiteral("Ctrl+H"), QStringLiteral("Ctrl+M"), QStringLiteral("Ctrl+`"),
        QStringLiteral("Ctrl+Tab")};
    return taken.contains(key) || (likeMac() && mac.contains(key));
}

class Reader
{
public:
    explicit Reader(Config &config) : m_config(config) {}

    void read(const toml::table &root)
    {
        for (const auto &[key, node] : root) {
            const QString name = text(key.str());
            if (name != u"look" && name != u"writing" && name != u"colors" && name != u"keys")
                unknown(key);
            else if (!node.is_table())
                complain(node, tr("\"%1\" should be a section, written as [%1]").arg(name));
        }
        if (const auto *look = root["look"].as_table())
            readLook(*look);
        if (const auto *writing = root["writing"].as_table())
            readWriting(*writing);
        if (const auto *colors = root["colors"].as_table())
            readColors(*colors);
        const auto *keys = root["keys"].as_table();
        readKeys(keys ? *keys : toml::table{});
    }

private:
    void complain(const toml::source_region &where, const QString &what)
    {
        m_config.problems.append(tr("line %1: %2").arg(where.begin.line).arg(what));
    }
    void complain(const toml::node &node, const QString &what) { complain(node.source(), what); }
    void unknown(const toml::key &key) { complain(key.source(), tr("there is no setting called \"%1\" here").arg(text(key.str()))); }

    static std::optional<QString> string(const toml::node &node)
    {
        const auto *value = node.as_string();
        return value ? std::optional(text(value->get())) : std::nullopt;
    }

    // One of the words the settings page offers, in the order of the enum.
    void word(const toml::key &key, const toml::node &node, const QString &setting, const QStringList &words)
    {
        const qsizetype at = words.indexOf(string(node).value_or(QString()));
        if (at >= 0)
            m_config.choices.insert(setting, int(at));
        else
            complain(node, tr("%1 can be %2").arg(text(key.str()), u'"' + words.join(QStringLiteral("\", \"")) + u'"'));
    }
    void number(const toml::key &key, const toml::node &node, int least, int most, int &to)
    {
        const std::optional<double> value = node.is_number() ? node.value<double>() : std::nullopt;
        if (value && *value >= least && *value <= most) // false for what is not a number, too
            to = qRound(*value);
        else
            complain(node, tr("%1 can be a number from %2 to %3").arg(text(key.str())).arg(least).arg(most));
    }

    void readLook(const toml::table &table)
    {
        for (const auto &[key, node] : table) {
            const QString name = text(key.str());
            if (name == u"mode")
                word(key, node, QStringLiteral("colorMode"), {QStringLiteral("light"), QStringLiteral("dark"), QStringLiteral("system")});
            else if (name == u"paper")
                word(key, node, QStringLiteral("paperStyle"), {QStringLiteral("ruled"), QStringLiteral("dotted"), QStringLiteral("grid"), QStringLiteral("plain")});
            else if (name == u"accent")
                word(key, node, QStringLiteral("accent"), {QStringLiteral("rust"), QStringLiteral("moss"), QStringLiteral("ocean"), QStringLiteral("plum")});
            else if (name == u"opens_on")
                word(key, node, QStringLiteral("startOn"), {QStringLiteral("last page"), QStringLiteral("journal"), QStringLiteral("new page")});
            else
                unknown(key);
        }
    }

    void readWriting(const toml::table &table)
    {
        for (const auto &[key, node] : table) {
            const QString name = text(key.str());
            if (name == u"font")
                readFont(node);
            else if (name == u"size" && node.is_string())
                word(key, node, QStringLiteral("textSize"), {QStringLiteral("small"), QStringLiteral("medium"), QStringLiteral("large")});
            else if (name == u"size")
                number(key, node, 10, 60, m_config.size);
            else if (name == u"line_height")
                number(key, node, 14, 160, m_config.lineHeight);
            else if (name == u"width" && node.is_string())
                word(key, node, QStringLiteral("writingWidth"), {QStringLiteral("normal"), QStringLiteral("wide"), QStringLiteral("full")});
            else if (name == u"width")
                number(key, node, 300, 4000, m_config.width);
            else
                unknown(key);
        }
    }

    void readFont(const toml::node &node)
    {
        const QString family = string(node).value_or(QString()).trimmed();
        const qsizetype own = QStringList{QStringLiteral("handwriting"), QStringLiteral("serif"), QStringLiteral("nerd")}.indexOf(family);
        if (own >= 0)
            m_config.choices.insert(QStringLiteral("writingFont"), int(own));
        else if (family.isEmpty())
            complain(node, tr("font should be a name in quotes"));
        else if (qobject_cast<QGuiApplication *>(QCoreApplication::instance()) && !QFontDatabase::hasFamily(family))
            complain(node, tr("no font called \"%1\" is installed").arg(family));
        else
            m_config.font = family;
    }

    void readColors(const toml::table &table)
    {
        for (const auto &[key, node] : table) {
            const QString name = text(key.str());
            if (name != u"light" && name != u"dark")
                unknown(key);
            else if (const auto *colors = node.as_table())
                readPalette(*colors, name == u"light" ? m_config.light : m_config.dark);
            else
                complain(node, tr("\"%1\" should be a section, written as [colors.%1]").arg(name));
        }
    }

    void readPalette(const toml::table &table, QVariantMap &to)
    {
        static const QStringList names{
            QStringLiteral("paper"), QStringLiteral("sidebar"), QStringLiteral("card"), QStringLiteral("rule"),
            QStringLiteral("ink"), QStringLiteral("faint"), QStringLiteral("marker"), QStringLiteral("accent"),
            QStringLiteral("red"), QStringLiteral("orange"), QStringLiteral("green"), QStringLiteral("blue"),
            QStringLiteral("purple")};
        static const QRegularExpression hex(QStringLiteral("\\A#[0-9a-fA-F]{6}\\z"));
        for (const auto &[key, node] : table) {
            const QString name = text(key.str());
            const QString color = string(node).value_or(QString());
            if (!names.contains(name))
                unknown(key);
            else if (hex.match(color).hasMatch())
                to.insert(name, color.toLower());
            else
                complain(node, tr("%1 should be a colour like \"#c4623f\"").arg(name));
        }
    }

    // The key as Qt writes it, or nothing if it cannot be used.
    std::optional<QString> readKey(const toml::node &node)
    {
        QString written = string(node).value_or(QString()).trimmed();
        // Names from a Mac count everywhere, so that one file can serve several computers.
        static const QRegularExpression cmd(QStringLiteral("\\b(cmd|command)\\+"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression option(QStringLiteral("\\b(option|opt)\\+"), QRegularExpression::CaseInsensitiveOption);
        written.replace(cmd, QStringLiteral("Ctrl+")).replace(option, QStringLiteral("Alt+"));
        written.replace(QStringLiteral("Super+"), QStringLiteral("Meta+"), Qt::CaseInsensitive);
        const QKeySequence sequence = QKeySequence::fromString(written, QKeySequence::PortableText);
        if (sequence.count() != 1 || sequence[0].key() == Qt::Key_unknown || sequence[0].key() == Qt::Key(0)) {
            complain(node, tr("a key should look like \"%1\"").arg(shownKeys(QStringLiteral("Ctrl+K"))));
            return {};
        }
        const Qt::Key key = sequence[0].key();
        if (!(sequence[0].keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
            && (key < Qt::Key_F1 || key > Qt::Key_F35)) {
            complain(node, (likeMac() ? tr("\"%1\" needs Cmd, Option or Super with it, or you could not type any more")
                                      : tr("\"%1\" needs Ctrl, Alt or Super with it, or you could not type any more")).arg(written));
            return {};
        }
        // Option writes other characters there: with L it is @ on a German keyboard.
        if (likeMac() && key < Qt::Key_Escape && !(sequence[0].keyboardModifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
            complain(node, tr("%1 types a character on a Mac; add Cmd to it").arg(shownKeys(sequence.toString(QKeySequence::PortableText))));
            return {};
        }
        const QString name = sequence.toString(QKeySequence::PortableText);
        if (isTaken(name)) {
            complain(node, tr("%1 is already used for writing and drawing").arg(shownKeys(name)));
            return {};
        }
        return name;
    }

    void readKeys(const toml::table &table)
    {
        QStringList claimed;
        for (const auto &[key, node] : table) {
            const QString name = text(key.str());
            if (std::ranges::none_of(actions(), [&](const Action &action) { return action.name == name; })) {
                unknown(key);
                continue;
            }
            QStringList keys;
            bool fine = true;
            const auto add = [&](const toml::node &one) {
                const std::optional<QString> read = readKey(one);
                if (read && claimed.contains(*read)) {
                    complain(one, tr("%1 is used twice").arg(shownKeys(*read)));
                    fine = false;
                } else if (read) {
                    keys.append(*read);
                    claimed.append(*read);
                } else {
                    fine = false;
                }
            };
            if (const auto *list = node.as_array()) {
                for (const toml::node &one : *list)
                    add(one);
            } else if (string(node) != QString()) { // "" means no key at all
                add(node);
            }
            if (fine || !keys.isEmpty())
                m_config.keys.insert(name, keys);
        }
        // The rest keep their usual keys, except for those that now do something else.
        for (const Action &action : actions()) {
            if (m_config.keys.contains(action.name))
                continue;
            QStringList keys = action.keys;
            keys.removeIf([&](const QString &key) { return claimed.contains(key); });
            m_config.keys.insert(action.name, keys);
        }
    }

    Config &m_config;
};

}

bool likeMac()
{
    if (isDevBuild() && qEnvironmentVariableIsSet("SCRAPBOOK_AS"))
        return qEnvironmentVariable("SCRAPBOOK_AS") == u"mac";
#ifdef Q_OS_MACOS
    return true;
#else
    return false;
#endif
}

QString shownKeys(const QString &keys)
{
    if (!likeMac())
        return keys;
    // In words: the app's fonts have none of the Mac's signs.
    QString shown = keys;
    shown.replace(QStringLiteral("Ctrl"), QStringLiteral("Cmd")).replace(QStringLiteral("Meta"), QStringLiteral("Ctrl"));
    return shown.replace(QStringLiteral("Alt"), QStringLiteral("Option")).replace(QStringLiteral("Enter"), QStringLiteral("Return"));
}

Config readConfig(const QByteArray &source)
{
    Config config;
    const toml::parse_result result = toml::parse(std::string_view(source.constData(), size_t(source.size())));
    if (result) {
        Reader(config).read(result.table());
        return config;
    }
    Reader(config).read({}); // for the usual keys
    config.broken = true;
    config.problems = {tr("line %1: %2").arg(result.error().source().begin.line).arg(text(result.error().description()))};
    return config;
}

QByteArray configTemplate()
{
    QFile file(QStringLiteral(":/assets/config/config.toml"));
    QByteArray text = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    if (likeMac()) {
        text.replace("previous = \"Alt+Left\"         #", "previous = [\"Cmd+[\", \"Cmd+Option+Left\"]   #");
        text.replace("next = \"Alt+Right\"", "next = [\"Cmd+]\", \"Cmd+Option+Right\"]");
        text.replace("rename = \"F2\"", "rename = [\"Cmd+R\", \"F2\"]");
        text.replace("shortcuts = [\"F1\", \"Ctrl+/\"]", "shortcuts = [\"Cmd+/\", \"F1\"]");
        text.replace("needs Ctrl, Alt or Super (F1", "needs Cmd, Option or Super, which is the Ctrl key here (F1");
        text.replace("Ctrl+", "Cmd+");
    }
    return text;
}

}
