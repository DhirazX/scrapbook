#pragma once
#include <QObject>
#include <QString>

namespace scrapbook {

// Held by the one window that is open. The system drops it when the process ends for any
// reason, so it can never go stale.
enum class LockResult { Held, Taken, Failed };

// Of this user alone.
QString instanceFolder();

// `name` is an absolute path without a suffix. When Held, the lock lives as long as `owner`.
// When Failed, `error` says why.
LockResult takeInstanceLock(const QString &name, QObject *owner, QString *error);

// Where the window that holds the lock listens.
QString instanceSocket(const QString &name);

// Lets the window that is open come to the front when this process asks it to.
void allowOthersForward();

}
