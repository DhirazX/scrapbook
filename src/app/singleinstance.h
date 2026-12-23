#pragma once
#include <QLocalServer>
#include <QObject>

namespace scrapbook {

// Lets only one window write to a data folder.
class SingleInstance : public QObject
{
    Q_OBJECT
public:
    // `key` separates instances: use the data root, so dev and real can run together.
    explicit SingleInstance(const QString &key, QObject *parent = nullptr);

    // True if this process is the first. Otherwise asks the first one to come forward,
    // passing on XDG_ACTIVATION_TOKEN and `command`, and returns false. Survives a crashed first
    // instance's leftover socket, and two launches at the same moment.
    bool claim(const QByteArray &command = {});

signals:
    void activationRequested(const QByteArray &token, const QByteArray &command);

private:
    QString m_name;
    QLocalServer m_server;
};

}
