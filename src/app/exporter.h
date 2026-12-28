#pragma once
#include "board/boarddocument.h"
#include "export/exportfile.h"

#include <QFutureWatcher>
#include <QObject>
#include <QQmlEngine>

namespace scrapbook {

// Makes copies of a page, or a day of the journal, for other programs; in the background.
class Exporter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString result READ result NOTIFY busyChanged)   // what was made
    Q_PROPERTY(QString problem READ problem NOTIFY busyChanged) // or why nothing was
    // Always the light colours: what is exported is for white paper and other people's screens.
    Q_PROPERTY(QList<QColor> palette MEMBER m_palette NOTIFY lookChanged)
    Q_PROPERTY(QColor paper MEMBER m_paper NOTIFY lookChanged)
    Q_PROPERTY(QColor rule MEMBER m_rule NOTIFY lookChanged)
    Q_PROPERTY(QColor faint MEMBER m_faint NOTIFY lookChanged)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY lookChanged)
    Q_PROPERTY(QString drawingFamily MEMBER m_drawingFamily NOTIFY lookChanged)
    Q_PROPERTY(int textSize MEMBER m_textSize NOTIFY lookChanged)
    Q_PROPERTY(QString family MEMBER m_family NOTIFY lookChanged)

public:
    enum What { Writing, Both, Drawing }; // as ExportWhat
    Q_ENUM(What)
    enum Format { Pdf, Picture, Markdown, PlainText, Svg }; // as ExportFormat
    Q_ENUM(Format)

    explicit Exporter(QObject *parent = nullptr);
    ~Exporter() override; // waits, so that no half of anything is left

    bool busy() const { return m_watcher.isRunning(); }
    QString result() const { return m_exported.path; }
    QString problem() const { return m_exported.error; }

    Q_INVOKABLE void forget(); // the last result
    Q_INVOKABLE QString ending(What what, Format format) const { return exportEnding(ExportWhat(what), ExportFormat(format)); }
    Q_INVOKABLE QString fileName(const QString &name) const { return fileNameFor(name); }
    // Goes to the folder in the settings. `drawing` and `pictureFolder` may be left out.
    Q_INVOKABLE void start(What what, Format format, bool onPaper, const QString &name, const QString &notes,
                           scrapbook::BoardDocument *drawing, const QString &pictureFolder);

signals:
    void busyChanged();
    void lookChanged();

private:
    QFutureWatcher<Exported> m_watcher;
    Exported m_exported;
    QList<QColor> m_palette;
    QColor m_paper, m_rule, m_faint, m_accent;
    QString m_drawingFamily, m_family;
    int m_textSize = 22;
};

}
