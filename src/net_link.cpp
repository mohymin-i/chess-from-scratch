#include "net_link.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#endif

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstring>
#include <memory>
#include <utility>

namespace {

using Clock = std::chrono::steady_clock;
constexpr int TICK_MS = 20; // how often the thread looks for something new to send, or to stop

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket NO_SOCKET = INVALID_SOCKET;
constexpr int SEND_FLAGS = 0;
void closeSocket(Socket s) { closesocket(s); }
int lastError() { return WSAGetLastError(); }
bool wouldBlock(int error) { return error == WSAEWOULDBLOCK; }
bool connecting(int error) { return error == WSAEWOULDBLOCK; }
bool setNonBlocking(Socket s) {
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0;
}
int pollSockets(pollfd* fds, int count, int timeoutMs) { return WSAPoll(fds, static_cast<ULONG>(count), timeoutMs); }
// Windows needs its network library started before anything else. Once is enough for the whole program.
bool startNetwork() {
    static const bool ok = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    return ok;
}
#else
using Socket = int;
constexpr Socket NO_SOCKET = -1;
#ifdef MSG_NOSIGNAL
constexpr int SEND_FLAGS = MSG_NOSIGNAL; // a closed connection is an error to handle, not a signal that ends the app
#else
constexpr int SEND_FLAGS = 0;
#endif
void closeSocket(Socket s) { ::close(s); }
int lastError() { return errno; }
bool wouldBlock(int error) { return error == EAGAIN || error == EWOULDBLOCK || error == EINTR; }
bool connecting(int error) { return error == EINPROGRESS; }
bool setNonBlocking(Socket s) {
    const int flags = fcntl(s, F_GETFL, 0);
    return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
int pollSockets(pollfd* fds, int count, int timeoutMs) { return ::poll(fds, static_cast<nfds_t>(count), timeoutMs); }
bool startNetwork() { return true; }
#endif

// Plain words for the errors a player can do something about.
std::string describe(int error) {
#ifdef _WIN32
    switch (error) {
        case WSAECONNREFUSED: return "nobody is waiting for a game there";
        case WSAETIMEDOUT: return "no answer";
        case WSAEHOSTUNREACH:
        case WSAENETUNREACH: return "that computer can't be reached";
        case WSAECONNRESET:
        case WSAECONNABORTED: return "the connection was lost";
        case WSAEADDRINUSE: return "the port is already in use";
        case WSAEACCES: return "the system doesn't allow it";
        default: return "network error " + std::to_string(error);
    }
#else
    switch (error) {
        case ECONNREFUSED: return "nobody is waiting for a game there";
        case ETIMEDOUT: return "no answer";
        case EHOSTUNREACH:
        case ENETUNREACH: return "that computer can't be reached";
        case ECONNRESET:
        case EPIPE: return "the connection was lost";
        case EADDRINUSE: return "the port is already in use";
        case EACCES:
        case EPERM: return "the system doesn't allow it";
        default: return std::strerror(error);
    }
#endif
}

void setOption(Socket s, int level, int name, int value) {
    setsockopt(s, level, name, reinterpret_cast<const char*>(&value), sizeof value);
}

// Settings for a connection to the other app: moves go out at once, and it never raises a signal.
bool prepare(Socket s) {
    setOption(s, IPPROTO_TCP, TCP_NODELAY, 1);
#ifdef SO_NOSIGPIPE
    setOption(s, SOL_SOCKET, SO_NOSIGPIPE, 1);
#endif
    return setNonBlocking(s);
}

Socket openListener(std::uint16_t port, bool localOnly, int& error) {
    // One socket for both IPv6 and IPv4 where the system has IPv6, otherwise IPv4 alone.
    for (const int family : {AF_INET6, AF_INET}) {
        const Socket s = ::socket(family, SOCK_STREAM, 0);
        if (s == NO_SOCKET) {
            error = lastError();
            continue;
        }
#ifdef _WIN32
        // Without this, another program could take over the port.
        setOption(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
        setOption(s, SOL_SOCKET, SO_REUSEADDR, 1); // so the port is free again right after a game
#endif
        int bound = -1;
        if (family == AF_INET6 && !localOnly) {
            setOption(s, IPPROTO_IPV6, IPV6_V6ONLY, 0);
            sockaddr_in6 a{};
            a.sin6_family = AF_INET6;
            a.sin6_port = htons(port);
            a.sin6_addr = in6addr_any;
            bound = ::bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a);
        } else if (family == AF_INET) {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons(port);
            a.sin_addr.s_addr = htonl(localOnly ? INADDR_LOOPBACK : INADDR_ANY);
            bound = ::bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a);
        }
        if (bound == 0 && ::listen(s, 4) == 0 && setNonBlocking(s)) return s;
        error = lastError();
        closeSocket(s);
    }
    return NO_SOCKET;
}

// Closes the connection so that the last line sent still arrives: closing with something unread throws it away. Waits
// for the other side to close too, but not for long.
void closePolitely(Socket s) {
#ifdef _WIN32
    ::shutdown(s, SD_SEND);
#else
    ::shutdown(s, SHUT_WR);
#endif
    const auto giveUp = Clock::now() + std::chrono::milliseconds(300);
    while (Clock::now() < giveUp) {
        pollfd waiting{};
        waiting.fd = s;
        waiting.events = POLLIN;
        if (pollSockets(&waiting, 1, TICK_MS) <= 0) continue;
        char chunk[1024];
        if (::recv(s, chunk, sizeof chunk, 0) <= 0) break;
    }
    closeSocket(s);
}

// Looking up a name can take many seconds and can't be interrupted, so it's done on a thread that may outlive the link.
struct Lookup {
    addrinfo* found = nullptr; // set before `done`
    std::atomic<bool> done{false};

    Lookup() = default;
    Lookup(const Lookup&) = delete;
    Lookup& operator=(const Lookup&) = delete;
    ~Lookup() {
        if (found) freeaddrinfo(found);
    }
};
std::shared_ptr<const Lookup> lookUp(const NetAddress& address, const std::atomic<bool>& stop) {
    const auto lookup = std::make_shared<Lookup>();
    std::thread([lookup, address] {
        addrinfo hints{};
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* found = nullptr;
        if (getaddrinfo(address.host.c_str(), std::to_string(address.port).c_str(), &hints, &found) == 0) lookup->found = found;
        lookup->done = true;
    }).detach();
    // An address in numbers is there at once.
    for (int waited = 0; !lookup->done && !stop; ++waited) {
        std::this_thread::sleep_for(std::chrono::milliseconds(waited < 20 ? 1 : TICK_MS));
    }
    return lookup->done ? lookup : nullptr;
}

std::uint16_t portOf(Socket s) {
    sockaddr_storage a{};
    socklen_t size = sizeof a;
    if (getsockname(s, reinterpret_cast<sockaddr*>(&a), &size) != 0) return 0;
    if (a.ss_family == AF_INET6) return ntohs(reinterpret_cast<const sockaddr_in6*>(&a)->sin6_port);
    return ntohs(reinterpret_cast<const sockaddr_in*>(&a)->sin_port);
}

} // namespace

std::optional<NetAddress> parseAddress(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    NetAddress a;
    std::string_view port;
    if (!text.empty() && text.front() == '[') {
        const std::size_t end = text.find(']');
        if (end == std::string_view::npos) return std::nullopt;
        a.host = text.substr(1, end - 1);
        std::string_view rest = text.substr(end + 1);
        if (!rest.empty()) {
            if (rest.front() != ':' || rest.size() < 2) return std::nullopt;
            port = rest.substr(1);
        }
    } else if (std::count(text.begin(), text.end(), ':') == 1) {
        const std::size_t colon = text.find(':');
        a.host = text.substr(0, colon);
        port = text.substr(colon + 1);
        if (port.empty()) return std::nullopt;
    } else {
        a.host = text; // a name, an IPv4 address or a bare IPv6 one
    }
    if (a.host.empty() || a.host.size() > 253) return std::nullopt;
    for (const char c : a.host) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                        c == '-' || c == '_' || c == ':' || c == '%';
        if (!ok) return std::nullopt;
    }
    if (!port.empty()) {
        int value = 0;
        const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), value);
        if (error != std::errc() || end != port.data() + port.size() || value < 1 || value > 65535) return std::nullopt;
        a.port = static_cast<std::uint16_t>(value);
    }
    return a;
}

std::string localAddress() {
    if (!startNetwork()) return {};
    // Ask which address this computer would use to reach another network. Connecting a UDP socket sends nothing; the
    // address is one reserved for documentation, which belongs to nobody.
    const Socket s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s == NO_SOCKET) return {};
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(9);
    to.sin_addr.s_addr = htonl(0xC0000201); // 192.0.2.1
    std::string out;
    sockaddr_in from{};
    socklen_t size = sizeof from;
    char text[INET_ADDRSTRLEN] = {};
    if (::connect(s, reinterpret_cast<const sockaddr*>(&to), sizeof to) == 0 &&
        getsockname(s, reinterpret_cast<sockaddr*>(&from), &size) == 0 && from.sin_addr.s_addr != 0 &&
        inet_ntop(AF_INET, &from.sin_addr, text, sizeof text)) {
        out = text;
    }
    closeSocket(s);
    return out;
}

void NetLink::report(Event::Kind kind, std::string text) {
    {
        std::lock_guard lock(mutex_);
        events_.push_back({kind, std::move(text)});
    }
    if (wake_) wake_();
}

std::optional<NetLink::Event> NetLink::poll() {
    std::lock_guard lock(mutex_);
    if (events_.empty()) return std::nullopt;
    Event e = std::move(events_.front());
    events_.pop_front();
    return e;
}

void NetLink::send(std::string_view line) {
    std::lock_guard lock(mutex_);
    unsent_ += line;
    unsent_ += '\n';
}

void NetLink::clearQueues() {
    std::lock_guard lock(mutex_);
    events_.clear();
    unsent_.clear();
}

void NetLink::host(std::uint16_t port, bool localOnly) {
    close();
    thread_ = std::thread([this, port, localOnly] { runHost(port, localOnly); });
}

void NetLink::join(const NetAddress& address) {
    close();
    thread_ = std::thread([this, address] { runJoin(address); });
}

void NetLink::close() {
    closing_ = true;
    if (thread_.joinable()) thread_.join();
    closing_ = false;
    dropping_ = false;
    clearQueues();
}

void NetLink::dropPeer() { dropping_ = true; }

void NetLink::runHost(std::uint16_t port, bool localOnly) {
    int error = 0;
    const Socket listener = startNetwork() ? openListener(port, localOnly, error) : NO_SOCKET;
    if (listener == NO_SOCKET) {
        report(Event::Kind::Failed, describe(error));
        return;
    }
    report(Event::Kind::Listening, std::to_string(portOf(listener)));
    while (!closing_) {
        pollfd waiting{};
        waiting.fd = listener;
        waiting.events = POLLIN;
        if (pollSockets(&waiting, 1, TICK_MS) <= 0) continue;
        const Socket peer = ::accept(listener, nullptr, nullptr);
        if (peer == NO_SOCKET) continue;
        if (!prepare(peer)) {
            closeSocket(peer);
            continue;
        }
        {
            std::lock_guard lock(mutex_);
            unsent_.clear(); // whatever was meant for the last one
        }
        dropping_ = false;
        report(Event::Kind::Connected);
        talk(static_cast<std::intptr_t>(peer), static_cast<std::intptr_t>(listener));
        closePolitely(peer);
    }
    closeSocket(listener);
}

void NetLink::runJoin(NetAddress address) {
    if (!startNetwork()) {
        report(Event::Kind::Failed, "no network");
        return;
    }
    const std::shared_ptr<const Lookup> lookup = lookUp(address, closing_);
    if (!lookup) return; // closing
    if (!lookup->found) {
        report(Event::Kind::Failed, "there's no computer called " + address.host);
        return;
    }
    // Try each address in turn (a name can have an IPv6 and an IPv4 one), a few seconds each.
    std::string why = "no answer";
    Socket connected = NO_SOCKET;
    for (const addrinfo* a = lookup->found; a && connected == NO_SOCKET && !closing_; a = a->ai_next) {
        const Socket s = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == NO_SOCKET) continue;
        bool ok = prepare(s);
        if (ok && ::connect(s, a->ai_addr, static_cast<socklen_t>(a->ai_addrlen)) != 0) {
            const int error = lastError();
            ok = connecting(error);
            if (!ok) why = describe(error);
        }
        const auto giveUp = Clock::now() + std::chrono::seconds(8);
        while (ok && !closing_) {
            pollfd waiting{};
            waiting.fd = s;
            waiting.events = POLLOUT;
            const int ready = pollSockets(&waiting, 1, TICK_MS);
            if (ready > 0) {
                int error = 0;
                socklen_t size = sizeof error;
                getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &size);
                if (error == 0 && !(waiting.revents & (POLLERR | POLLHUP))) connected = s;
                else why = describe(error);
                break;
            }
            if (Clock::now() > giveUp) {
                why = "no answer";
                break;
            }
        }
        if (connected == NO_SOCKET) closeSocket(s);
    }
    if (connected == NO_SOCKET) {
        if (!closing_) report(Event::Kind::Failed, why);
        return;
    }
    report(Event::Kind::Connected);
    talk(static_cast<std::intptr_t>(connected), static_cast<std::intptr_t>(NO_SOCKET));
    closePolitely(connected);
}

void NetLink::talk(std::intptr_t socketValue, std::intptr_t listenerValue) {
    const auto s = static_cast<Socket>(socketValue);
    const auto listener = static_cast<Socket>(listenerValue);
    std::string received;
    std::string sending;
    std::optional<Clock::time_point> leaving; // set once this side has decided to end the connection
    while (true) {
        const bool stopping = closing_ || dropping_;
        if (stopping && !leaving) leaving = Clock::now();
        {
            std::lock_guard lock(mutex_);
            sending += unsent_;
            unsent_.clear();
        }
        if (sending.size() > MAX_UNSENT) {
            report(Event::Kind::Disconnected, "the other app stopped reading");
            return;
        }
        if (leaving && (sending.empty() || Clock::now() - *leaving > std::chrono::milliseconds(500))) {
            if (dropping_) report(Event::Kind::Disconnected);
            return;
        }

        pollfd waiting[2] = {};
        waiting[0].fd = s;
        waiting[0].events = static_cast<short>(POLLIN | (sending.empty() ? 0 : POLLOUT));
        waiting[1].fd = listener;
        waiting[1].events = POLLIN;
        if (pollSockets(waiting, listener == NO_SOCKET ? 1 : 2, TICK_MS) <= 0) continue;

        if (listener != NO_SOCKET && (waiting[1].revents & POLLIN)) {
            // Someone else, while a game is on. The app's own answer, so that they know (see online.h).
            const Socket other = ::accept(listener, nullptr, nullptr);
            if (other != NO_SOCKET) {
                constexpr std::string_view BUSY = "refused why=busy\n";
                (void)::send(other, BUSY.data(), static_cast<int>(BUSY.size()), SEND_FLAGS);
                closePolitely(other);
            }
        }
        if ((waiting[0].revents & POLLOUT) && !sending.empty()) {
            const auto n = ::send(s, sending.data(), static_cast<int>(std::min<std::size_t>(sending.size(), 1 << 16)), SEND_FLAGS);
            if (n > 0) {
                sending.erase(0, static_cast<std::size_t>(n));
            } else if (n < 0 && !wouldBlock(lastError())) {
                report(Event::Kind::Disconnected, describe(lastError()));
                return;
            }
        }
        if (waiting[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            char chunk[4096];
            const auto n = ::recv(s, chunk, sizeof chunk, 0);
            if (n == 0) {
                report(Event::Kind::Disconnected);
                return;
            }
            if (n < 0) {
                if (wouldBlock(lastError())) continue;
                report(Event::Kind::Disconnected, describe(lastError()));
                return;
            }
            received.append(chunk, static_cast<std::size_t>(n));
            for (std::size_t end = received.find('\n'); end != std::string::npos; end = received.find('\n')) {
                std::string line = received.substr(0, end);
                received.erase(0, end + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                report(Event::Kind::Line, std::move(line));
            }
            bool flooded = false;
            {
                std::lock_guard lock(mutex_);
                flooded = events_.size() > MAX_EVENTS;
            }
            if (received.size() > MAX_LINE || flooded) {
                report(Event::Kind::Disconnected, "the other app sent too much");
                return;
            }
        }
    }
}
