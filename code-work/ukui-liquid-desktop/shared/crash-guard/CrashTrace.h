#pragma once
#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <cstring>
#include <execinfo.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace LquiCrashGuard {

inline char g_logPath[512] = {0};

inline void writeLiteral(int fd, const char *text) {
    if (fd >= 0 && text) {
        const ssize_t ignored = ::write(fd, text, std::strlen(text));
        (void)ignored;
    }
}

inline void writeInt(int fd, int value) {
    char buf[32];
    int idx = 0;
    if (value < 0) {
        buf[idx++] = '-';
        value = -value;
    }
    char rev[24];
    int r = 0;
    do {
        rev[r++] = char('0' + (value % 10));
        value /= 10;
    } while (value > 0 && r < 23);
    while (r > 0) buf[idx++] = rev[--r];
    buf[idx] = '\0';
    writeLiteral(fd, buf);
}

inline void crashSignalHandler(int sig) {
    if (g_logPath[0] != '\0') {
        const int fd = ::open(g_logPath, O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (fd >= 0) {
            writeLiteral(fd, "\n=== CRASH SIGNAL ");
            writeInt(fd, sig);
            writeLiteral(fd, " PID=");
            writeInt(fd, int(::getpid()));
            writeLiteral(fd, " ===\n");
            void *frames[64];
            const int count = ::backtrace(frames, 64);
            ::backtrace_symbols_fd(frames, count, fd);
            writeLiteral(fd, "=== END TRACE ===\n");
            ::close(fd);
        }
    }
    std::signal(sig, SIG_DFL);
    ::raise(sig);
}

inline void install(const char *appSubdir) {
    const char *home = ::getenv("HOME");
    if (!home || !appSubdir) return;

    char dir1[384] = {0};
    char dir2[448] = {0};
    std::snprintf(dir1, sizeof(dir1), "%s/.local/state", home);
    ::mkdir(dir1, 0700);
    std::snprintf(dir2, sizeof(dir2), "%s/%s", dir1, appSubdir);
    ::mkdir(dir2, 0700);
    std::snprintf(g_logPath, sizeof(g_logPath), "%s/crash.log", dir2);

    // Prime libgcc_s.so before a real crash. The first backtrace() can
    // dlopen/malloc; doing that inside the signal handler deadlocks.
    void *warmup[2];
    (void)::backtrace(warmup, 2);

    struct sigaction sa {};
    sa.sa_handler = crashSignalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESETHAND;
    ::sigaction(SIGSEGV, &sa, nullptr);
    ::sigaction(SIGABRT, &sa, nullptr);
    ::sigaction(SIGBUS, &sa, nullptr);
    ::sigaction(SIGFPE, &sa, nullptr);
}

} // namespace LquiCrashGuard
