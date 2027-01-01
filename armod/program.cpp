#include "armod/program.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <system_error>
#include <thread>

#ifdef __linux__
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif

#include "lua.h"
#include "lualib.h"

namespace armod {

double Process::now_ms() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec * 1e-6;
}

Process::~Process() { stop(); }

// The goggles' lines it has not read yet are kept for it up to this (the system gives what it allows of
// it): the lines of more pictures than it may be late by. Past it, it is not listening (send).
static const int kRoom = 512 << 10;

#ifdef __linux__
namespace {

#if defined(__aarch64__)
constexpr uint32_t kArch = AUDIT_ARCH_AARCH64;
#elif defined(__x86_64__)
constexpr uint32_t kArch = AUDIT_ARCH_X86_64;
#else
constexpr uint32_t kArch = 0;   // (no list of calls for this machine: no program is run on it)
#endif

// The system calls a program may make. All it has to make them on is the socket it was given,
// as 0 and 1 (and on a computer, the author's own 2).
const int kCalls[] = {
    SYS_read, SYS_write, SYS_readv, SYS_writev, SYS_close, SYS_exit, SYS_exit_group, SYS_rt_sigreturn, SYS_rt_sigaction, SYS_rt_sigprocmask,
    SYS_sigaltstack, SYS_brk, SYS_mmap, SYS_munmap, SYS_mremap, SYS_mprotect, SYS_madvise, SYS_clock_gettime, SYS_clock_getres, SYS_nanosleep,
    SYS_clock_nanosleep, SYS_getrandom, SYS_futex, SYS_set_tid_address, SYS_set_robust_list, SYS_getpid, SYS_gettid, SYS_ppoll, SYS_sched_yield,
    SYS_tgkill, SYS_restart_syscall, SYS_uname, SYS_lseek, SYS_getuid, SYS_geteuid, SYS_getgid, SYS_getegid,
    SYS_execveat,   // (the start itself; after it there is nothing left to start: no file, and no memfd)
#ifdef SYS_rseq
    SYS_rseq,
#endif
#ifdef SYS_gettimeofday
    SYS_gettimeofday,
#endif
#ifdef SYS_poll
    SYS_poll,
#endif
#ifdef SYS_arch_prctl
    SYS_arch_prctl,
#endif
};
constexpr int kNCalls = sizeof(kCalls) / sizeof(kCalls[0]);

// (made before the fork: nothing is allocated after it)
struct Filter {
    sock_filter f[kNCalls + 8];
    sock_fprog prog;
    Filter() {
        int n = 0;
        f[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
        f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, kArch, 1, 0);
        f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
        f[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr));
        for (int i = 0; i < kNCalls; i++) f[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)kCalls[i], (uint8_t)(kNCalls - i), 0);
        f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (ENOSYS & SECCOMP_RET_DATA));
        f[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
        prog.len = (unsigned short)n;
        prog.filter = f;
    }
};

// In the child, from the fork to the start: system calls only.
[[noreturn]] void fail_child(const char* step) {
    char b[48] = "!";
    size_t n = 1;
    for (; *step && n < sizeof(b) - 2; step++) b[n++] = *step;
    b[n++] = '\n';
    (void)!write(1, b, n);
    _exit(127);
}

enum { kWallNames = 1, kWallNobody = 2, kWallCalls = 4, kWallMemory = 8 };

}  // namespace

bool Process::possible() { return kArch != 0; }

bool Process::start(const std::string& elf, Box box, const BoxLimits& lim, std::string* why, const std::string& file) {
    (void)file;
    stop();
    lim_ = lim;
    why_.clear();
    walls_.clear();
    in_.clear();
    head_ = 0;
    hello_ = false;
    auto no = [&](const std::string& w) { if (why) *why = w; why_ = w; return false; };
    if (!kArch) return no("programs are not run on this kind of machine");
    if (elf.size() < 64 || std::memcmp(elf.data(), "\177ELF", 4)) return no("its program is not one for these goggles (not an ELF file)");

    // The program, in memory and nowhere else.
    int mem = (int)syscall(SYS_memfd_create, "mod", 1u /* MFD_CLOEXEC */);
    if (mem < 0) return no(std::string("no memory file for its program: ") + std::strerror(errno));
    for (size_t at = 0; at < elf.size();) {
        const ssize_t k = write(mem, elf.data() + at, elf.size() - at);
        if (k <= 0) { close(mem); return no("no memory for its program"); }
        at += (size_t)k;
    }
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) < 0) { close(mem); return no("no socket for it"); }
    const bool root = geteuid() == 0;
    int null = box == kAll ? open("/dev/null", O_WRONLY | O_CLOEXEC) : -1;
    // (clear of 0..3, which the child gives new meanings one by one)
    int kid = fcntl(sv[1], F_DUPFD_CLOEXEC, 10), prog = fcntl(mem, F_DUPFD_CLOEXEC, 10), err = null >= 0 ? fcntl(null, F_DUPFD_CLOEXEC, 10) : -1;
    close(sv[1]);
    close(mem);
    if (null >= 0) close(null);
    if (kid < 0 || prog < 0 || (box == kAll && err < 0)) {
        for (int fd : { sv[0], kid, prog, err })
            if (fd >= 0) close(fd);
        return no("no room for its files");
    }
    int files = share_.files >= 0 ? fcntl(share_.files, F_DUPFD_CLOEXEC, 10) : -1, common = share_.memory >= 0 ? fcntl(share_.memory, F_DUPFD_CLOEXEC, 10) : -1;
    int zip = share_.zip >= 0 ? fcntl(share_.zip, F_DUPFD_CLOEXEC, 10) : -1;
    const bool shares = files >= 0 && common >= 0;
    static const Filter filter;
    char* const argv[] = { (char*)"mod", nullptr };
    char* const envp[] = { nullptr };
    const rlimit as = { lim.memory, lim.memory }, none = { 0, 0 }, open_files = { (rlim_t)(shares ? 7 : 4), (rlim_t)(shares ? 7 : 4) };
    const sched_param plain = {};
    // Not on the processor of the thread that starts it, where that one has a processor of its own: the HUD's is
    // busy with the HUD, which waits for this one's answers, while the others have time.
    // The folder its empty disk is put over, in names of its own: nothing of the goggles' changes. (Android has no /tmp.)
    const char* disk = "/tmp";
    for (const char* d : { "/tmp", "/mnt", "/data/local/tmp" })
        if (access(d, X_OK) == 0) { disk = d; break; }
#ifdef __linux__
    cpu_set_t cpus;
    bool elsewhere = sched_getaffinity(0, sizeof cpus, &cpus) == 0 && CPU_COUNT(&cpus) == 1;
    if (elsewhere) {
        const long n = std::min<long>(sysconf(_SC_NPROCESSORS_CONF), CPU_SETSIZE);
        cpu_set_t own = cpus;
        CPU_ZERO(&cpus);
        for (long i = 0; i < n; i++) if (!CPU_ISSET((size_t)i, &own)) CPU_SET((size_t)i, &cpus);
        elsewhere = CPU_COUNT(&cpus) > 0;
    }
#endif

    int walls = 0;
    long pid = -1;
    // A process with names of its own (no network, no other process, no disk of ours), where this user may make one.
    for (int names = 1; names >= 0 && pid < 0; names--) {
        const unsigned long flags = SIGCHLD | (names ? CLONE_NEWNS | CLONE_NEWNET | CLONE_NEWIPC | CLONE_NEWUTS | CLONE_NEWPID : 0);
        if (!names && box == kAll) break;
        pid = syscall(SYS_clone, flags, 0, 0, 0, 0);
        if (pid == 0) {
            if (dup2(kid, 0) < 0 || dup2(kid, 1) < 0) fail_child("ends");
            if (err >= 0 && dup2(err, 2) < 0) fail_child("ends");
            if (dup2(prog, 3) < 0 || fcntl(3, F_SETFD, FD_CLOEXEC) < 0) fail_child("program");
            if (shares && (dup2(files, 4) < 0 || dup2(common, 5) < 0)) fail_child("ends");
            if (shares && zip >= 0 && dup2(zip, 6) < 0) fail_child("ends");
            const unsigned past = shares ? zip >= 0 ? 7 : 6 : 4;
#ifdef SYS_close_range
            if (syscall(SYS_close_range, past, ~0u, 0u) < 0)
#endif
                for (int fd = (int)past; fd < 1024; fd++) close(fd);
            // (it is not one of the goggles' own threads: no real-time turn at the processor. It is started from
            // the HUD's thread, which has one: a program that would keep it is not run.)
            if (syscall(SYS_sched_setscheduler, 0, SCHED_OTHER, &plain) < 0) fail_child("turn");
#ifdef __linux__
            if (elsewhere) syscall(SYS_sched_setaffinity, 0, sizeof cpus, &cpus);   // (none of them there: it stays where it is)
#endif
            // (and after them: one that never rests has only what the video and the HUD leave)
            syscall(SYS_setpriority, 0 /* PRIO_PROCESS */, 0, 10);
            if (setrlimit(RLIMIT_AS, &as) < 0) fail_child("memory");
            setrlimit(RLIMIT_CORE, &none);
            setrlimit(RLIMIT_FSIZE, &none);
            if (names) {
                // An empty folder for a disk.
                if (mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) < 0) fail_child("disk");
                if (mount("none", disk, "tmpfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=4k,nr_inodes=2,mode=555") < 0) fail_child("disk");
                if (chroot(disk) < 0 || chdir("/") < 0) fail_child("disk");
            }
            if (root) {
                // Nobody. (The calls themselves, not the C library's: this is one thread of a copy of many.)
                if (syscall(SYS_setgroups, 0, nullptr) < 0) fail_child("nobody");
                if (syscall(SYS_setresgid, 65534, 65534, 65534) < 0 || syscall(SYS_setresuid, 65534, 65534, 65534) < 0) fail_child("nobody");
            }
            setrlimit(RLIMIT_NOFILE, &open_files);
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) < 0) fail_child("gain");
            if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter.prog) < 0) fail_child("calls");
            syscall(SYS_execveat, 3, "", argv, envp, 0x1000 /* AT_EMPTY_PATH */);
            fail_child("start");
        }
        if (pid > 0 && names) walls |= kWallNames;
    }
    const int e = errno;
    close(kid);
    close(prog);
    if (err >= 0) close(err);
    if (files >= 0) close(files);
    if (common >= 0) close(common);
    if (zip >= 0) close(zip);
    if (pid < 0) {
        close(sv[0]);
        return no(box == kAll ? std::string("these goggles could not make its box: ") + std::strerror(e) : std::string("it could not be started: ") + std::strerror(e));
    }
    walls |= kWallCalls | kWallMemory | (root ? kWallNobody : 0);
    pid_ = (int)pid;
    fd_ = sv[0];
    fcntl(fd_, F_SETFL, fcntl(fd_, F_GETFL) | O_NONBLOCK);
    setsockopt(fd_, SOL_SOCKET, SO_SNDBUF, &kRoom, sizeof(kRoom));
    for (const auto& w : { std::pair<int, const char*>{ kWallMemory, "memory" }, { kWallCalls, "calls" }, { kWallNames, "names" }, { kWallNobody, "nobody" } })
        if (walls & w.first) walls_ += std::string(walls_.empty() ? "" : " ") + w.second;
    if (box == kAll && walls != (kWallNames | kWallNobody | kWallCalls | kWallMemory)) {
        stop("these goggles could not make its box");
        return no(why_);
    }
    return true;
}

int Process::memory(size_t n, const std::string* what, bool fixed) {
    const int fd = (int)syscall(SYS_memfd_create, "mod", 1u | 2u /* MFD_CLOEXEC | MFD_ALLOW_SEALING */);
    if (fd < 0) return -1;
    bool ok = ftruncate(fd, (off_t)n) == 0;
    for (size_t at = 0; ok && what && at < what->size();) {
        const ssize_t k = pwrite(fd, what->data() + at, what->size() - at, (off_t)at);
        ok = k > 0;
        if (ok) at += (size_t)k;
    }
    // (F_ADD_SEALS: F_SEAL_SEAL, SHRINK, GROW, and WRITE. Without them the mod could cut it short, and the goggles
    // would fall over the place where it was.)
    ok = ok && fcntl(fd, 1033, 1 | 2 | 4 | (fixed ? 8 : 0)) == 0;
    if (!ok) { close(fd); return -1; }
    return fd;
}

#else   // not Linux: the kit's checker on the author's own computer, with the author's own program. No box.

bool Process::possible() { return true; }

bool Process::start(const std::string& elf, Box box, const BoxLimits& lim, std::string* why, const std::string& file) {
    stop();
    lim_ = lim;
    why_.clear();
    walls_.clear();
    in_.clear();
    head_ = 0;
    hello_ = false;
    (void)elf;
    auto no = [&](const std::string& w) { if (why) *why = w; why_ = w; return false; };
    if (box == kAll) return no("no box on this kind of machine");
    if (file.empty() || access(file.c_str(), X_OK) != 0) return no("on this kind of computer a program is started from its own file: give the checker --program <file>");
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) return no("it could not be started");
    const pid_t pid = fork();
    if (pid == 0) {
        const bool shares = share_.files >= 0 && share_.memory >= 0;
        const int a = shares ? fcntl(share_.files, F_DUPFD, 10) : -1, b = shares ? fcntl(share_.memory, F_DUPFD, 10) : -1, z = shares && share_.zip >= 0 ? fcntl(share_.zip, F_DUPFD, 10) : -1;
        dup2(sv[1], 0);
        dup2(sv[1], 1);
        if (shares) { dup2(a, 4); dup2(b, 5); if (z >= 0) dup2(z, 6); }
        for (int fd = 3; fd < 256; fd++) if (!shares || (fd != 4 && fd != 5 && (fd != 6 || z < 0))) close(fd);
        char* const argv[] = { (char*)"mod", (char*)(shares ? kModHostWord : nullptr), nullptr };
        char* const envp[] = { nullptr };
        execve(file.c_str(), argv, envp);
        (void)!write(1, "!start\n", 7);
        _exit(127);
    }
    close(sv[1]);
    if (pid < 0) { close(sv[0]); return no("it could not be started"); }
    pid_ = (int)pid;
    fd_ = sv[0];
    fcntl(fd_, F_SETFL, fcntl(fd_, F_GETFL) | O_NONBLOCK);
    setsockopt(fd_, SOL_SOCKET, SO_SNDBUF, &kRoom, sizeof(kRoom));
    return true;
}

int Process::memory(size_t n, const std::string* what, bool) {
    FILE* f = std::tmpfile();
    if (!f) return -1;
    const int fd = fcntl(fileno(f), F_DUPFD, 10);
    std::fclose(f);
    bool ok = fd >= 0 && ftruncate(fd, (off_t)n) == 0;
    if (ok && what && !what->empty()) ok = pwrite(fd, what->data(), what->size(), 0) == (ssize_t)what->size();
    if (!ok && fd >= 0) close(fd);
    return ok ? fd : -1;
}

#endif


void Process::let_go(int pid) {
    const auto wait = [pid](int how) { pid_t k; while ((k = waitpid(pid, nullptr, how)) < 0 && errno == EINTR) {} return k; };
    if (wait(WNOHANG)) return;
    try { std::thread([wait] { wait(0); }).detach(); } catch (const std::system_error&) {}   // (no thread to be had: its number is not free again until the goggles' program ends)
}

void Process::gone(const std::string& why) {
    if (pid_ <= 0) return;
    std::string how;
    int st = 0;
    // (how it ended, if it has: said with why it is gone)
    bool ended = false;
    for (int i = 0; i < 20 && !ended; i++) {
        ended = waitpid(pid_, &st, WNOHANG) == pid_;
        if (!ended) usleep(500);
    }
    if (!ended) {
        kill(pid_, SIGKILL);
        let_go(pid_);
    } else if (WIFSIGNALED(st)) how = " (it crashed: signal " + std::to_string(WTERMSIG(st)) + ")";
    else if (WIFEXITED(st)) how = " (it ended by itself, with " + std::to_string(WEXITSTATUS(st)) + ")";
    pid_ = -1;
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    if (why_.empty()) why_ = why + how;
}

void Process::stop(const std::string& why) {
    if (pid_ <= 0) return;
    kill(pid_, SIGKILL);
    let_go(pid_);
    pid_ = -1;
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    if (why_.empty()) why_ = why;
}

bool Process::send(const std::string& line) {
    if (pid_ <= 0) return false;
    if (line.compare(0, 2, "H ") == 0) hello_ = true;
    std::string out = line;
    out += '\n';
    size_t at = 0;
    while (at < out.size()) {
#ifdef MSG_NOSIGNAL
        const ssize_t k = ::send(fd_, out.data() + at, out.size() - at, MSG_NOSIGNAL);
#else
        const ssize_t k = write(fd_, out.data() + at, out.size() - at);
#endif
        if (k > 0) { at += (size_t)k; continue; }
        if (k < 0 && errno == EINTR) continue;
        // No room for the line: it has left unread all that it may be behind by (kRoom). It is never waited
        // for to read - a wait here was a wait of the HUD's, at each line, for as long as the program liked -
        // and one that does not listen is ended as one that does not answer is.
        if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) { stop("its program does not listen"); return false; }
        gone("its program ended");
        return false;
    }
    return true;
}

Process::Got Process::line(std::string* out, double wait_ms) {
    const double until = now_ms() + wait_ms;
    for (;;) {
        // (its hello is made into the functions the goggles call it by: a long one is not read to its end)
        const size_t most = hello_ && lim_.most_hello < lim_.most_line ? lim_.most_hello : lim_.most_line;
        const size_t nl = in_.find('\n', head_);
        if (nl != std::string::npos && !(hello_ && nl - head_ > most)) {
            out->assign(in_, head_, nl - head_);
            head_ = nl + 1;
            if (head_ == in_.size()) { in_.clear(); head_ = 0; }
            hello_ = false;
            // Its words go on into why it was stopped, the log and the screen: bytes that are no letters (an
            // escape, a return, a 0) go no further than here. (Inside a text one is written \x1b.)
            for (char& c : *out) {
                const unsigned char u = (unsigned char)c;
                if (u == '\t') c = ' ';
                else if (u < 32 || u == 127) c = '?';
            }
            return kLine;
        }
        if (nl != std::string::npos || in_.size() - head_ > most) {
            stop(hello_ ? "its program's hello is too long" : "its program sent a line that is too long");
            return kGone;
        }
        if (pid_ <= 0) return kGone;
        // (what was read goes, also when the start of the next line came with it: a program may always be a line ahead)
        if (head_) { in_.erase(0, head_); head_ = 0; }
        char b[16384];
        const ssize_t k = read(fd_, b, sizeof(b));
        if (k > 0) { in_.append(b, (size_t)k); continue; }
        if (k == 0) { gone("its program ended"); return kGone; }
        if (errno == EINTR) continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK) { gone("its program ended"); return kGone; }
        const double left = until - now_ms();
        if (left <= 0) return kLate;
        pollfd p = { fd_, POLLIN, 0 };
        timespec ts = { (time_t)(left / 1e3), (long)(std::fmod(left, 1e3) * 1e6) };
#ifdef __linux__
        ppoll(&p, 1, &ts, nullptr);
#else
        (void)ts;
        poll(&p, 1, (int)std::ceil(left));
#endif
    }
}

// ---- the values

namespace {

struct Reader {
    lua_State* L;
    const char* p;
    const char* end;
    Wire::Things* things;
    std::string* why;
    int count = 0;
    static constexpr int kDeep = 8, kMost = 40000;

    bool bad(const char* w) { if (why && why->empty()) *why = w; return false; }
    void space() { while (p < end && (*p == ' ' || *p == '\t')) p++; }
    static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
    static bool word(char c) { return letter(c) || (c >= '0' && c <= '9'); }

    bool number(double* v) {
        char* e = nullptr;
        *v = std::strtod(p, &e);   // (the line ends in a 0: it cannot run past it)
        if (e == p || e > end) return bad("a number was expected");
        p = e;
        return true;
    }
    bool text() {
        std::string s;
        for (p++; p < end && *p != '"'; p++) {
            if (*p != '\\') { s += *p; continue; }
            if (++p >= end) return bad("a text is not closed");
            if (*p == 'n') s += '\n';
            else if (*p == 'x' && p + 2 < end) {
                char h[3] = { p[1], p[2], 0 };
                s += (char)std::strtol(h, nullptr, 16);
                p += 2;
            } else s += *p;
        }
        if (p >= end) return bad("a text is not closed");
        p++;
        lua_pushlstring(L, s.data(), s.size());
        return true;
    }
    bool value(int deep) {
        if (++count > kMost) return bad("too many values in one line");
        space();
        if (p >= end) return bad("a value was expected");
        if (*p == '"') return text();
        if (*p == '<') {
            double v[3];
            for (int i = 0; i < 3; i++) {
                p++;
                space();
                if (!number(&v[i])) return false;
                space();
                if (p >= end || *p != (i < 2 ? ',' : '>')) return bad("a place is written <x,y,z>");
            }
            p++;
            lua_pushvector(L, (float)v[0], (float)v[1], (float)v[2]);
            return true;
        }
        if (*p == '@') {
            p++;
            double h;
            if (!number(&h)) return false;
            // (a number no int can hold - 1e300, nan - is the number of no thing: 0)
            if (things) things->push(L, h > -2147483648.0 && h < 2147483648.0 ? (int)h : 0); else lua_pushnil(L);
            return true;
        }
        if (*p == '{') {
            if (deep >= kDeep) return bad("tables are too deep");
            p++;
            lua_newtable(L);
            int n = 0;
            for (;;) {
                space();
                if (p >= end) return bad("a { is not closed");
                if (*p == '}') { p++; return true; }
                const char* q = p;
                while (q < end && word(*q)) q++;
                const char* r = q;
                while (r < end && (*r == ' ' || *r == '\t')) r++;
                if (q > p && letter(*p) && r < end && *r == '=') {
                    const std::string key(p, q);
                    p = r + 1;
                    if (!value(deep + 1)) return false;
                    lua_setfield(L, -2, key.c_str());
                } else {
                    if (!value(deep + 1)) return false;
                    lua_rawseti(L, -2, ++n);
                }
                space();
                if (p < end && *p == ',') p++;
                else if (p >= end || *p != '}') return bad("a , or a } was expected");
            }
        }
        if (letter(*p)) {
            const char* q = p;
            while (q < end && word(*q)) q++;
            const std::string w(p, q);
            p = q;
            if (w == "true") lua_pushboolean(L, true);
            else if (w == "false") lua_pushboolean(L, false);
            else if (w == "nil") lua_pushnil(L);
            else return bad("a word that is not true, false or nil (a text goes in \"quotes\")");
            return true;
        }
        double v;
        if (!number(&v)) return false;
        lua_pushnumber(L, v);
        return true;
    }
};

}  // namespace

int Wire::read(lua_State* L, const char* p, const char* end, Things* things, std::string* why) {
    Reader r{ L, p, end, things, why };
    const int top = lua_gettop(L);
    int n = 0;
    r.space();
    while (r.p < r.end) {
        if (n >= 12) { r.bad("more than 12 values"); break; }
        luaL_checkstack(L, 8, "values");
        if (!r.value(0)) break;
        n++;
        r.space();
        if (r.p < r.end && *r.p == ',') { r.p++; r.space(); if (r.p >= r.end) r.bad("a value was expected after the ,"); }
        else if (r.p < r.end) { r.bad("a , was expected between two values"); break; }
    }
    if (why && !why->empty()) { lua_settop(L, top); return -1; }
    return n;
}

void Wire::quote(const char* s, size_t n, std::string* out) {
    *out += '"';
    for (size_t i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') { *out += '\\'; *out += (char)c; }
        else if (c == '\n') *out += "\\n";
        else if (c < 32) { char b[8]; std::snprintf(b, sizeof(b), "\\x%02x", c); *out += b; }
        else *out += (char)c;
    }
    *out += '"';
}

bool Wire::write(lua_State* L, int idx, Things* things, std::string* out, int deep) {
    if (idx < 0) idx = lua_gettop(L) + 1 + idx;
    char b[96];
    switch (lua_type(L, idx)) {
    case LUA_TNIL: *out += "nil"; return true;
    case LUA_TBOOLEAN: *out += lua_toboolean(L, idx) ? "true" : "false"; return true;
    case LUA_TNUMBER: {
        const double v = lua_tonumber(L, idx);
        if (std::isfinite(v)) std::snprintf(b, sizeof(b), "%.10g", v); else std::snprintf(b, sizeof(b), "0");
        *out += b;
        return true;
    }
    case LUA_TVECTOR: {
        const float* v = lua_tovector(L, idx);
        std::snprintf(b, sizeof(b), "<%.7g,%.7g,%.7g>", v[0], v[1], v[2]);
        *out += b;
        return true;
    }
    case LUA_TSTRING: {
        size_t n = 0;
        const char* s = lua_tolstring(L, idx, &n);
        quote(s, n, out);
        return true;
    }
    case LUA_TUSERDATA: {
        std::snprintf(b, sizeof(b), "@%d", things ? things->handle_of(L, idx) : 0);
        *out += b;
        return true;
    }
    case LUA_TTABLE: {
        if (deep >= 4) { *out += "nil"; return true; }
        *out += '{';
        bool first = true;
        const int n = lua_objlen(L, idx);
        luaL_checkstack(L, 4, "values");
        for (int i = 1; i <= n && i <= 256; i++) {
            lua_rawgeti(L, idx, i);
            if (!first) *out += ',';
            first = false;
            if (!write(L, -1, things, out, deep + 1)) *out += "nil";
            lua_pop(L, 1);
        }
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) != LUA_TFUNCTION) {
                const char* k = lua_tostring(L, -2);
                bool plain = Reader::letter(k[0]);
                for (const char* c = k; *c && plain; c++) plain = Reader::word(*c);
                if (plain) {
                    if (!first) *out += ',';
                    first = false;
                    *out += k;
                    *out += '=';
                    if (!write(L, -1, things, out, deep + 1)) *out += "nil";
                }
            }
            lua_pop(L, 1);
        }
        *out += '}';
        return true;
    }
    default: return false;
    }
}

}  // namespace armod
