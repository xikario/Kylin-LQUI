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
    unsigned int mag = static_cast<unsigned int>(value);
    if (value < 0) {
        buf[idx++] = '-';
        mag = 0u - mag;
    }
    char rev[24];
    int r = 0;
    do {
        rev[r++] = char('0' + (mag % 10u));
        mag /= 10u;
    } while (mag > 0u && r < 23);
    while (r > 0) buf[idx++] = rev[--r];
    buf[idx] = '\0';
    writeLiteral(fd, buf);
}

inline void crashSignalHandler(int sig) {
    if (g_logPath[0] != '\0') {
        const int fd = ::open(g_logPath, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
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
    if (!home || !appSubdir || !appSubdir[0]) return;

    char dir0[384] = {0};
    char dir1[416] = {0};
    char dir2[480] = {0};
    int n = std::snprintf(dir0, sizeof(dir0), "%s/.local", home);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(dir0)) return;
    ::mkdir(dir0, 0700);
    n = std::snprintf(dir1, sizeof(dir1), "%s/state", dir0);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(dir1)) return;
    ::mkdir(dir1, 0700);
    n = std::snprintf(dir2, sizeof(dir2), "%s/%s", dir1, appSubdir);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(dir2)) return;
    ::mkdir(dir2, 0700);
    n = std::snprintf(g_logPath, sizeof(g_logPath), "%s/crash.log", dir2);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(g_logPath)) {
        g_logPath[0] = '\0';
        return;
    }

    // Prime libgcc_s.so before a real crash. The first backtrace() can
    // dlopen/malloc; doing that inside the signal handler deadlocks.
    void *warmup[2];
    (void)::backtrace(warmup, 2);

    static char g_altStack[65536];
    stack_t ss {};
    ss.ss_sp = g_altStack;
    ss.ss_size = sizeof(g_altStack);
    ss.ss_flags = 0;
    const bool hasAltStack = (::sigaltstack(&ss, nullptr) == 0);

    struct sigaction sa {};
    sa.sa_handler = crashSignalHandler;
    sigemptyset(&sa.sa_mask);
    sigaddset(&sa.sa_mask, SIGSEGV);
    sigaddset(&sa.sa_mask, SIGABRT);
    sigaddset(&sa.sa_mask, SIGBUS);
    sigaddset(&sa.sa_mask, SIGFPE);
    sa.sa_flags = SA_RESETHAND | (hasAltStack ? SA_ONSTACK : 0);
    ::sigaction(SIGSEGV, &sa, nullptr);
    ::sigaction(SIGABRT, &sa, nullptr);
    ::sigaction(SIGBUS, &sa, nullptr);
    ::sigaction(SIGFPE, &sa, nullptr);
}

} // namespace LquiCrashGuard
