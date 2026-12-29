#include "files/textfile.h"

#include <QFileInfo>
#include <QStringDecoder>

namespace scrapbook {
namespace {

const QByteArray kMark = QByteArrayLiteral("\xEF\xBB\xBF");

}

TextFile readTextFile(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    const auto refuse = [](const QString &why) { return TextFile{ReadResult::Error, {}, {}, {}, why}; };
    if (QFileInfo(path).size() > kLargestTextFile)
        return refuse(QStringLiteral("%1 is too long to open here.").arg(name));
    const ReadResult file = readFile(path);
    if (file.status != ReadResult::Ok)
        return {file.status, {}, {}, {}, file.error};

    TextFile result{ReadResult::Ok, {}, {}, file.fingerprint, {}};
    QByteArrayView data(file.data);
    if (data.startsWith(kMark)) {
        result.shape.mark = true;
        data = data.sliced(kMark.size());
    }
    // Stateless, so a character cut off at the end counts as an error.
    QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    result.text = decode(data);
    if (decode.hasError() || result.text.contains(QChar(u'\0')))
        return refuse(QStringLiteral("%1 can't be opened here, because it isn't plain text (UTF-8).").arg(name));
    // A file with both kinds gets the one it has more of, once it is changed.
    const qsizetype windows = result.text.count(QLatin1String("\r\n"));
    result.shape.crlf = windows > result.text.count(u'\n') - windows;
    result.text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    return result;
}

QByteArray encodeText(const QString &text, const TextShape &shape)
{
    QString lines = text;
    if (shape.crlf)
        lines.replace(u'\n', QLatin1String("\r\n"));
    return (shape.mark ? kMark : QByteArray()) + lines.toUtf8();
}

bool isMarkdownFile(const QString &path)
{
    const QString ending = QFileInfo(path).suffix().toLower();
    return ending == u"md" || ending == u"markdown" || ending == u"mdown" || ending == u"mkd";
}

}
