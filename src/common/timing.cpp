#include "common/timing.h"

#include <QCoreApplication>
#include <QQuickWindow>

#include <cstdio>
#include <ctime>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_MACOS)
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>
#else
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#endif

namespace scrapbook::timing {
namespace {

bool enabled()
{
    static const bool on = qEnvironmentVariableIsSet("SCRAPBOOK_TIMING");
    return on;
}

#ifdef Q_OS_WIN
double toMs(const FILETIME &time) // in steps of 100 ns
{
    return double((quint64(time.dwHighDateTime) << 32) | time.dwLowDateTime) / 1e4;
}

double nowMs()
{
    FILETIME now;
    ::GetSystemTimePreciseAsFileTime(&now);
    return toMs(now);
}

double processStartMs()
{
    FILETIME start, end, kernel, user;
    return ::GetProcessTimes(::GetCurrentProcess(), &start, &end, &kernel, &user) ? toMs(start) : nowMs();
}
#elif defined(Q_OS_MACOS)
double nowMs()
{
    timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    return double(ts.tv_sec) * 1000.0 + double(ts.tv_nsec) / 1e6;
}

double processStartMs()
{
    int name[] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, ::getpid()};
    kinfo_proc info{};
    size_t size = sizeof info;
    if (::sysctl(name, 4, &info, &size, nullptr, 0) != 0 || size == 0)
        return nowMs();
    const timeval start = info.kp_proc.p_starttime;
    return double(start.tv_sec) * 1000.0 + double(start.tv_usec) / 1e3;
}
#else
double nowMs()
{
    timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return double(ts.tv_sec) * 1000.0 + double(ts.tv_nsec) / 1e6;
}

double processStartMs()
{
    std::ifstream file("/proc/self/stat");
    std::string stat;
    std::getline(file, stat);
    const auto paren = stat.rfind(')');
    if (paren == std::string::npos)
        return nowMs();
    // Fields after the command name start at field 3; start time is field 22.
    std::istringstream fields(stat.substr(paren + 1));
    std::string skipped;
    for (int i = 3; i < 22; ++i)
        fields >> skipped;
    double ticks = 0;
    fields >> ticks;
    return ticks * 1000.0 / double(sysconf(_SC_CLK_TCK));
}
#endif

}

void mark(const char *label)
{
    if (!enabled())
        return;
    static const double start = processStartMs();
    std::fprintf(stderr, "[timing] %6.0f ms  %s\n", nowMs() - start, label);
}

void watchFirstFrame(QQuickWindow *window)
{
    if (!enabled())
        return;
    QObject::connect(window, &QQuickWindow::frameSwapped, window, [] {
        mark("first frame");
        if (qgetenv("SCRAPBOOK_TIMING") == "exit")
            QCoreApplication::quit();
    }, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
}

}
