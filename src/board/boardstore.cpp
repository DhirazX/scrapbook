#include "board/boardstore.h"

#include "board/pagelinks.h"
#include "board/pagetitle.h"
#include "journal/linktext.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace scrapbook {
namespace {

// 1 had no notes, 2 no links and 3 no pictures; each is still written for pages without them.
// 4 always has lines for notes and links, even if empty.
constexpr int kVersion = 4;
const QString kSuffix = QStringLiteral(".json");

// Ids become file names, and come from settings and folders, so they must not lead elsewhere.
bool validId(const QString &id)
{
    return !id.isEmpty() && !id.startsWith(u'.') && id.toUtf8().size() <= 200
        && std::ranges::none_of(id, [](QChar c) { return c == u'/' || c == u'\\' || c.unicode() < 0x20; });
}

QString pathOf(const DataFolder &folder, const QString &id)
{
    return folder.entries + u'/' + id + kSuffix;
}

QString problemWith(const DataFolder &folder)
{
    if (!folder.mustExist || QFileInfo(folder.entries).isDir())
        return {};
    return QStringLiteral("The boards folder %1 is missing. If it is on another drive, connect it and try again.")
        .arg(folder.entries);
}

QByteArray quoted(const QString &text)
{
    const QByteArray array = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
    return array.sliced(1, array.size() - 2);
}

// One element per line, so that files compare and merge well. peek() relies on this layout.
const QByteArray kHead = "{\n  \"version\": ";
const QByteArray kName = "  \"name\": ";
const QByteArray kNotes = "  \"notes\": ";
const QByteArray kLinks = "  \"links\": ";
const QByteArray kElements = "  \"elements\": [";
const QByteArray kTail = "]\n}\n";

QByteArray write(const Board &board)
{
    const PageLinks links = usedLinks(board.links, board.notes);
    const bool withPictures = std::ranges::any_of(board.elements, [](const Element &e) { return e.type == Element::Picture; });
    const int version = withPictures ? 4 : !links.isEmpty() ? 3 : !board.notes.isEmpty() ? 2 : 1;
    QByteArray out = kHead + QByteArray::number(version) + ",\n" + kName + quoted(board.name) + ",\n";
    if (version >= 2)
        out += kNotes + quoted(board.notes) + ",\n";
    if (version >= 3) {
        QJsonObject json;
        for (auto it = links.begin(); it != links.end(); ++it)
            json.insert(it.key(), it.value());
        out += kLinks + QJsonDocument(json).toJson(QJsonDocument::Compact) + ",\n";
    }
    out += kElements;
    bool first = true;
    for (const Element &e : board.elements) {
        out += first ? "\n    " : ",\n    ";
        out += QJsonDocument(e.toJson()).toJson(QJsonDocument::Compact);
        first = false;
    }
    if (!first)
        out += "\n  ";
    return out + kTail;
}

// How much is written in the notes of a file laid out as above.
qint64 sizeOfNotes(const QByteArray &data)
{
    const qsizetype start = data.indexOf('\n' + kNotes);
    if (start < 0 || start > data.indexOf('\n' + kElements))
        return 0;
    return data.indexOf('\n', start + 1) - start - kNotes.size() - 4; // without quotes, comma and line break
}

// And how much is drawn; 0 for nothing.
qint64 sizeOfDrawing(const QByteArray &data)
{
    const QByteArray start = '\n' + kElements;
    const qsizetype at = data.indexOf(start); // line breaks in names and notes are written as \n
    return at < 0 ? 0 : std::max<qint64>(0, data.size() - at - start.size() - kTail.size());
}

bool readLinks(const QJsonValue &json, PageLinks *links)
{
    const QJsonObject object = json.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!it->isString())
            return false;
        links->insert(it.key(), it->toString());
    }
    return json.isObject();
}

// Returns "" or what is wrong. Strict: anything not understood would vanish on saving.
QString parse(const QByteArray &data, Board *board)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError)
        return error.errorString();
    if (!document.isObject())
        return QStringLiteral("it is not a board");
    const QJsonObject json = document.object();
    const QJsonValue version = json[QLatin1String("version")];
    if (!version.isDouble() || version.toDouble() < 1)
        return QStringLiteral("it is not a board");
    const double number = version.toDouble();
    if (number != 1 && number != 2 && number != 3 && number != kVersion)
        return QStringLiteral("it was made by a newer version of scrapbook");
    if (!json[QLatin1String("name")].isString() || !json[QLatin1String("elements")].isArray())
        return QStringLiteral("it is not a board");
    const QJsonValue notes = json[QLatin1String("notes")];
    const bool withNotes = number >= 2, withLinks = number >= 3;
    if (withNotes && !notes.isString())
        return QStringLiteral("it is not a board");
    if (withLinks && !readLinks(json[QLatin1String("links")], &board->links))
        return QStringLiteral("it is not a board");
    if (json.size() != (withLinks ? 5 : withNotes ? 4 : 3))
        return QStringLiteral("it holds something this version does not know");
    board->name = json[QLatin1String("name")].toString();
    board->notes = notes.toString();

    const QJsonArray elements = json[QLatin1String("elements")].toArray();
    board->elements.reserve(elements.size());
    QSet<QString> ids;
    for (qsizetype i = 0; i < elements.size(); ++i) {
        const QJsonObject item = elements[i].toObject();
        std::optional<Element> e = Element::fromJson(item);
        bool complete = e.has_value();
        if (complete) {
            const QJsonObject again = e->toJson();
            for (auto it = item.begin(); complete && it != item.end(); ++it)
                complete = again.contains(it.key());
        }
        if (!complete)
            return QStringLiteral("item %1 on it is damaged or unknown to this version").arg(i + 1);
        while (ids.contains(e->id))
            e->id = newElementId();
        ids.insert(e->id);
        board->elements.append(*std::move(e));
    }
    return {};
}

// `line` is `key`, one quoted string and a comma.
bool unquote(const QByteArray &line, const QByteArray &key, QString *text)
{
    if (!line.startsWith(key) || !line.endsWith(",\n"))
        return false;
    const QJsonDocument parsed = QJsonDocument::fromJson('[' + line.sliced(key.size()).chopped(2) + ']');
    if (!parsed.isArray() || parsed.array().size() != 1 || !parsed.array().first().isString())
        return false;
    *text = parsed.array().first().toString();
    return true;
}

// The name, notes and links, without reading the drawing of a file laid out as write() does it.
bool peek(QFile &file, QString *name, QString *notes, PageLinks *links)
{
    if (file.read(kHead.size()) != kHead)
        return false;
    const QByteArray version = file.readLine(8);
    if (version != "1,\n" && version != "2,\n" && version != "3,\n" && version != "4,\n")
        return false;
    if (!unquote(file.readLine(), kName, name))
        return false;
    if (version != "1,\n" && !unquote(file.readLine(), kNotes, notes))
        return false;
    if (version == "3,\n" || version == "4,\n") {
        const QByteArray line = file.readLine();
        if (!line.startsWith(kLinks) || !line.endsWith(",\n"))
            return false;
        const QJsonDocument parsed = QJsonDocument::fromJson(line.sliced(kLinks.size()).chopped(2));
        if (!parsed.isObject() || !readLinks(parsed.object(), links))
            return false;
    }
    if (file.read(kElements.size()) != kElements)
        return false;
    return file.size() >= kTail.size() && file.seek(file.size() - kTail.size()) && file.read(kTail.size()) == kTail;
}

QString beginningOf(const QString &name, QString notes)
{
    if (titleOf(notes) == name && !name.isEmpty()) // shown already
        notes.remove(0, notes.contains(u'\n') ? notes.indexOf(u'\n') : notes.size());
    static const QRegularExpression signs(QStringLiteral("^(\\s|#+\\s|>|[-*+]\\s|\\d+[.)]\\s|\\[[ xX]\\]\\s)+|\\*\\*|__|~~|`"));
    for (const QStringView line : QStringView(notes).split(u'\n')) {
        const QString plain = line.left(400).toString().remove(signs)
                                  .remove(QLatin1String("[[")).remove(QLatin1String("]]")).simplified();
        if (std::ranges::any_of(plain, [](QChar c) { return c.isLetterOrNumber(); }))
            return plain.left(120);
    }
    return {};
}

struct Known {
    QDateTime modified;
    qint64 size = 0;
    QString name;
    bool readable = true;
    QString beginning;
    QList<std::pair<QString, QString>> links;
};
// What list() found out before, by path. Shared by copies of a store, on any thread.
QMutex knownLock;
QHash<QString, Known> knownBoards;

}

BoardStore::BoardStore(DataFolder folder) : m_folder(std::move(folder)) {}

BoardStore::Loaded BoardStore::load(const QString &id) const
{
    Loaded result;
    result.board.id = id;
    result.board.name = id;
    if (!validId(id)) {
        result.error = QStringLiteral("Not a valid board");
        return result;
    }
    if (result.error = problemWith(m_folder); !result.error.isEmpty())
        return result;
    const QString path = pathOf(m_folder, id);
    const ReadResult file = readFile(path);
    if (file.status != ReadResult::Ok) {
        result.status = file.status;
        result.error = file.error;
        return result;
    }
    Board board{id, {}, {}, {}, {}};
    if (const QString problem = parse(file.data, &board); !problem.isEmpty()) {
        result.error = QStringLiteral("%1 cannot be opened: %2. The file is left as it is.").arg(path, problem);
        return result;
    }
    result.status = ReadResult::Ok;
    result.board = std::move(board);
    result.fingerprint = file.fingerprint;
    return result;
}

WriteResult BoardStore::save(const Board &board, const QByteArray &expected, OnConflict onConflict)
{
    if (!validId(board.id))
        return {WriteResult::Error, {}, QStringLiteral("Not a valid board")};
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return {WriteResult::Error, {}, problem};
    const QString path = pathOf(m_folder, board.id);
    if (board.isBlank() && readFile(path).status == ReadResult::Missing)
        return {WriteResult::Unchanged, {}, {}};
    return writeFile(path, write(board), expected, m_folder.backups, onConflict, {sizeOfNotes, sizeOfDrawing});
}

QString BoardStore::keepCopy(const Board &board) const
{
    if (!validId(board.id))
        return QStringLiteral("Not a valid board");
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return problem;
    if (board.isBlank())
        return {};
    return scrapbook::keepCopy(pathOf(m_folder, board.id), write(board), m_folder.backups);
}

QList<BoardStore::Info> BoardStore::list() const
{
    QList<Info> found;
    const QFileInfoList files = QDir(m_folder.entries).entryInfoList({u'*' + kSuffix}, QDir::Files);
    for (const QFileInfo &file : files) {
        const QString id = file.fileName().chopped(kSuffix.size());
        if (!validId(id) || !file.fileName().endsWith(kSuffix))
            continue;
        const QString path = file.filePath();
        Known known{file.lastModified(), file.size(), {}, true, {}, {}};
        {
            const QMutexLocker lock(&knownLock);
            const auto it = knownBoards.constFind(path);
            if (it != knownBoards.cend() && it->modified == known.modified && it->size == known.size) {
                found.append({id, it->name, it->modified, it->readable, it->beginning, it->links});
                continue;
            }
        }
        QFile handle(path);
        QString notes;
        PageLinks links;
        if (!handle.open(QIODevice::ReadOnly) || !peek(handle, &known.name, &notes, &links)) {
            const Loaded loaded = load(id);
            known.readable = loaded.status == ReadResult::Ok;
            known.name = loaded.board.name; // the id when unreadable
            notes = loaded.board.notes;
            links = loaded.board.links;
        }
        known.beginning = beginningOf(known.name, notes);
        for (const LinkSpan &link : linksIn(notes)) {
            if (const std::pair entry(link.text, links.value(link.text)); !known.links.contains(entry))
                known.links.append(entry);
        }
        found.append({id, known.name, known.modified, known.readable, known.beginning, known.links});
        const QMutexLocker lock(&knownLock);
        knownBoards.insert(path, known);
    }
    std::ranges::sort(found, [](const Info &a, const Info &b) {
        return a.modified != b.modified ? a.modified > b.modified : a.id > b.id;
    });
    return found;
}

QString BoardStore::Info::made() const
{
    static const QRegularExpression ours(QStringLiteral("\\A\\d{8}-\\d{6}-"));
    if (ours.matchView(id).hasMatch())
        return id;
    return modified.toString(QStringLiteral("yyyyMMdd-HHmmss-")) + id;
}

QString BoardStore::trash(const QString &id)
{
    if (!validId(id))
        return QStringLiteral("Not a valid board");
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return problem;
    const QString path = pathOf(m_folder, id);
    QFile file(path);
    if (!QFileInfo(file.fileName()).isSymLink() && !file.exists())
        return {}; // already gone
    if (!file.moveToTrash())
        return QStringLiteral("The board could not be moved to the trash: %1").arg(file.errorString());
    // Qt copies when it cannot move, and calls it done even if the original then stays.
    if (QFileInfo::exists(path) || QFileInfo(path).isSymLink())
        return QStringLiteral("The board could not be moved to the trash: its folder cannot be written to.");
    return {};
}

QString BoardStore::newId()
{
    const quint32 random = QRandomGenerator::global()->bounded(36u * 36 * 36 * 36);
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-"))
        + QString::number(random, 36).rightJustified(4, u'0');
}

}
