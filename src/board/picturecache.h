#pragma once
#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QSizeF>
#include <QStringList>
#include <QThreadPool>

#include <optional>

namespace scrapbook {

// Reads the pictures of a PictureStore on other threads, each as large as it is shown and no
// larger, and decides which of them stay in memory. The decoded images are handed on with
// take(), as textures hold them from then on; what counts as in memory includes those.
class PictureCache : public QObject
{
    Q_OBJECT
public:
    static constexpr int MaxSide = 8192; // any graphics card in use can take this
    static constexpr qint64 DefaultBudget = 256 << 20;

    explicit PictureCache(QString folder, qint64 budget = DefaultBudget, QObject *parent = nullptr);
    ~PictureCache() override; // waits for what is being read right now

    struct Want {
        QString name;
        QSizeF size; // in device pixels
    };
    // All that is to be shown now or may be soon, most important first. Reads what is missing
    // or not sharp enough; anything not asked for may be forgotten, and then holds() is false.
    void want(const QList<Want> &wants);

    bool holds(const QString &name) const { return m_pictures.contains(name); }
    // Why it cannot be shown, for the user; empty if it can, or will be.
    QString problem(const QString &name) const { return m_pictures.value(name).problem; }

    struct Ready {
        QString name;
        QImage image; // null if it has a problem
        bool seeThrough = false; // drawn on nothing, so an edge around it would look wrong
    };
    // The next picture that was read; none if there is none, or it is larger than `most` bytes.
    std::optional<Ready> take(qint64 most);
    void forget(); // what was handed on is lost, so read it all again when wanted
    bool hasReady() const { return !m_ready.isEmpty(); }
    qint64 bytes() const { return m_bytes; } // of all pictures held, handed on or not

    // How much of a corner is rounded off, as a part of the shorter side.
    static constexpr double Rounding = 0.012;

    // As it looks on a board, for `size` pixels; null if it cannot be shown. From any thread.
    static QImage readNow(const QString &path, QSizeF size) { return read(path, size, {}).image; }

signals:
    void changed(); // something is ready or turned out to have a problem

private:
    struct Decoded {
        QImage image;
        QSize natural;
        int level = 0;
        bool seeThrough = false;
        QString problem;
    };
    struct Picture {
        QSize natural; // empty until first read
        int level = 0; // halved this often; below zero for drawings shown larger than they are
        qint64 bytes = 0; // 0 until read
        bool loading = false;
        bool seeThrough = false;
        QString problem;
        QImage image; // until taken
        quint64 wanted = 0; // the last want() that asked for it
    };
    struct Job {
        QString name;
        QSizeF size;
        std::optional<int> level; // none if that depends on a size not known yet
    };
    static Decoded read(const QString &path, QSizeF size, std::optional<int> level);
    void start();
    void finished(const QString &name, const Decoded &decoded);

    QString m_folder;
    qint64 m_budget;
    qint64 m_bytes = 0;
    quint64 m_turn = 0;
    int m_running = 0;
    QHash<QString, Picture> m_pictures;
    QList<Job> m_queue;
    QStringList m_ready;
    QThreadPool m_pool;
};

}
