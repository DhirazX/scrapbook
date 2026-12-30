#include "app/singleinstance.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <csignal>
#include <cstdio>
#include <memory>
#include <vector>

using namespace scrapbook;

namespace {

// This program doubles as "another launch": it reports what claim() said, then,
// if it was first, stays alive and prints the tokens it receives.
int runChild(QCoreApplication &app, const QString &key, const QByteArray &command)
{
    SingleInstance instance(key);
    QObject::connect(&instance, &SingleInstance::activationRequested, &app, [](const QByteArray &t) {
        std::printf("token:%s\n", t.constData());
        std::fflush(stdout);
    });
    const bool first = instance.claim(command);
    std::puts(first ? "first" : "second");
    std::fflush(stdout);
    return first ? app.exec() : 0;
}

struct Child {
    explicit Child(const QString &key, const QString &token = {}, const QString &command = {})
    {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.remove("XDG_ACTIVATION_TOKEN");
        if (!token.isEmpty())
            env.insert("XDG_ACTIVATION_TOKEN", token);
        process.setProcessEnvironment(env);
        process.start(QCoreApplication::applicationFilePath(), {"--child", key, command});
    }
    ~Child()
    {
        process.kill();
        process.waitForFinished();
    }
    QByteArray line()
    {
        while (!process.canReadLine()) {
            if (!process.waitForReadyRead(10000))
                return "(nothing)";
        }
        return process.readLine().trimmed();
    }
#ifndef Q_OS_WIN
    void signal(int number) { ::kill(pid_t(process.processId()), number); }
#endif
    QProcess process;
};

}

class TestSingleInstance : public QObject
{
    Q_OBJECT
private slots:
    void commandReachesTheFirst()
    {
        SingleInstance first("command");
        QVERIFY(first.claim());
        QSignalSpy spy(&first, &SingleInstance::activationRequested);
        Child second("command", {}, "board");
        QTRY_COMPARE_WITH_TIMEOUT(spy.size(), 1, 10000);
        QCOMPARE(second.line(), QByteArray("second"));
        QCOMPARE(spy[0][1].toByteArray(), QByteArray("board"));
    }
    void secondIsRefusedAndDeliversToken()
    {
        SingleInstance first("a");
        QVERIFY(first.claim());
        QVERIFY(first.claim());
        QSignalSpy spy(&first, &SingleInstance::activationRequested);
        Child second("a", "token-123");
        QTRY_COMPARE_WITH_TIMEOUT(spy.size(), 1, 10000);
        QCOMPARE(spy[0][0].toByteArray(), QByteArray("token-123"));
        QCOMPARE(second.line(), QByteArray("second"));

        Child third("a");
        QTRY_COMPARE_WITH_TIMEOUT(spy.size(), 2, 10000);
        QCOMPARE(spy[1][0].toByteArray(), QByteArray());
    }

    void differentKeysRunTogether()
    {
        SingleInstance one("one"), two("two");
        QVERIFY(one.claim());
        QVERIFY(two.claim());
    }

    void releasedOnNormalExit()
    {
        {
            SingleInstance first("b");
            QVERIFY(first.claim());
        }
        SingleInstance next("b");
        QVERIFY(next.claim());
    }

    void socketIsPrivate()
    {
#ifdef Q_OS_WIN
        QSKIP("Pipes are not files there");
#endif
        SingleInstance first("private");
        QVERIFY(first.claim());
        const QDir dir(qEnvironmentVariable("XDG_RUNTIME_DIR"));
        const auto files = dir.entryInfoList({"scrapbook-*"}, QDir::Files | QDir::System);
        QVERIFY(!files.isEmpty());
        for (const QFileInfo &file : files) {
            QVERIFY(!(file.permissions() & (QFile::ReadGroup | QFile::WriteGroup
                                            | QFile::ReadOther | QFile::WriteOther)));
        }
    }

    void recoversFromCrash()
    {
        Child crashed("crash");
        QCOMPARE(crashed.line(), QByteArray("first"));
        crashed.process.kill();
        QVERIFY(crashed.process.waitForFinished());

        Child next("crash");
        QCOMPARE(next.line(), QByteArray("first"));
        Child other("crash", "after-crash");
        QCOMPARE(other.line(), QByteArray("second"));
        QCOMPARE(next.line(), QByteArray("token:after-crash"));
    }

    void doesNotHangOnFrozenFirst()
    {
#ifdef Q_OS_WIN
        QSKIP("Has no signal that freezes a process");
#else
        Child frozen("frozen");
        QCOMPARE(frozen.line(), QByteArray("first"));
        frozen.signal(SIGSTOP);
        QElapsedTimer timer;
        timer.start();
        SingleInstance second("frozen");
        const bool claimed = second.claim();
        const qint64 took = timer.elapsed();
        frozen.signal(SIGCONT);
        QVERIFY(!claimed);
        QVERIFY2(took < 3000, qPrintable(QString::number(took)));
        QCOMPARE(frozen.line(), QByteArray("token:"));
#endif
    }

    void onlyOneOfManyWins()
    {
        for (int round = 0; round < 8; ++round) {
            // Every round after the first starts from the previous winner's crash.
            std::vector<std::unique_ptr<Child>> children;
            for (int i = 0; i < 6; ++i)
                children.push_back(std::make_unique<Child>("race"));
            int winners = 0;
            for (const auto &child : children) {
                const QByteArray answer = child->line();
                QVERIFY(answer == "first" || answer == "second");
                winners += answer == "first";
            }
            QCOMPARE(winners, 1);
        }
    }
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() == 4 && args[1] == "--child")
        return runChild(app, args[2], args[3].toUtf8());

#ifdef Q_OS_MACOS
    QTemporaryDir runtime(QStringLiteral("/tmp/scrapbook-XXXXXX")); // the usual place is too long for a socket
#else
    QTemporaryDir runtime;
#endif
    qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
    qunsetenv("XDG_ACTIVATION_TOKEN");
    TestSingleInstance test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_singleinstance.moc"
