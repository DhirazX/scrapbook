#include "board/boardstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QRandomGenerator>
#include <QSet>

#include <algorithm>

namespace scrapbook {
namespace {

constexpr int kVersion = 1;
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

// One element per line, so that files compare and merge well. list() relies on this start.
const QByteArray kHead = "{\n  \"version\": 1,\n  \"name\": ";
const QByteArray kAfterName = ",\n  \"elements\": [";
const QByteArray kTail = "]\n}\n";

QByteArray write(const Board &board)
{
    QByteArray out = kHead + quoted(board.name) + kAfterName;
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
    if (version.toDouble() != kVersion)
        return QStringLiteral("it was made by a newer version of scrapbook");
    if (!json[QLatin1String("name")].isString() || !json[QLatin1String("elements")].isArray())
        return QStringLiteral("it is not a board");
    if (json.size() != 3)
        return QStringLiteral("it holds something this version does not know");
    board->name = json[QLatin1String("name")].toString();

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

// The name, from just the start and end of a file laid out as write() does it.
bool peek(QFile &file, QString *name)
{
    const QByteArray start = file.read(8192);
    if (!start.startsWith(kHead))
        return false;
    // A quoted name holds no raw line break, so the first one ends it.
    const qsizetype end = start.indexOf(kAfterName, kHead.size());
    if (end < 0 || start.indexOf('\n', kHead.size()) != end + 1)
        return false;
    const QJsonDocument parsed = QJsonDocument::fromJson('[' + start.sliced(kHead.size(), end - kHead.size()) + ']');
    if (!parsed.isArray() || parsed.array().size() != 1 || !parsed.array().first().isString())
        return false;
    if (file.size() < kTail.size() || !file.seek(file.size() - kTail.size()) || file.read(kTail.size()) != kTail)
        return false;
    *name = parsed.array().first().toString();
    return true;
}

struct Known {
    QDateTime modified;
    qint64 size = 0;
    QString name;
    bool readable = true;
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
    Board board{id, {}, {}};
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
    if (board.elements.isEmpty() && readFile(path).status == ReadResult::Missing)
        return {WriteResult::Unchanged, {}, {}};
    return writeFile(path, write(board), expected, m_folder.backups, onConflict);
}

QString BoardStore::keepCopy(const Board &board) const
{
    if (!validId(board.id))
        return QStringLiteral("Not a valid board");
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return problem;
    if (board.elements.isEmpty())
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
        Known known{file.lastModified(), file.size(), {}, true};
        {
            const QMutexLocker lock(&knownLock);
            const auto it = knownBoards.constFind(path);
            if (it != knownBoards.cend() && it->modified == known.modified && it->size == known.size) {
                found.append({id, it->name, it->modified, it->readable});
                continue;
            }
        }
        QFile handle(path);
        if (!handle.open(QIODevice::ReadOnly) || !peek(handle, &known.name)) {
            const Loaded loaded = load(id);
            known.readable = loaded.status == ReadResult::Ok;
            known.name = loaded.board.name; // the id when unreadable
        }
        found.append({id, known.name, known.modified, known.readable});
        const QMutexLocker lock(&knownLock);
        knownBoards.insert(path, known);
    }
    std::ranges::sort(found, [](const Info &a, const Info &b) {
        return a.modified != b.modified ? a.modified > b.modified : a.id > b.id;
    });
    return found;
}

QString BoardStore::trash(const QString &id)
{
    if (!validId(id))
        return QStringLiteral("Not a valid board");
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return problem;
    QFile file(pathOf(m_folder, id));
    if (!QFileInfo(file.fileName()).isSymLink() && !file.exists())
        return {}; // already gone
    if (!file.moveToTrash())
        return QStringLiteral("The board could not be moved to the trash: %1").arg(file.errorString());
    return {};
}

QString BoardStore::newId()
{
    const quint32 random = QRandomGenerator::global()->bounded(36u * 36 * 36 * 36);
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-"))
        + QString::number(random, 36).rightJustified(4, u'0');
}

}
