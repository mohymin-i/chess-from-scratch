// A connection between two copies of the app: one waits for the other (host), the other connects to it (join), and then
// lines of text go both ways. This only moves the lines; online.h gives them a meaning. The work is done on a thread of
// its own, so a slow network never holds up the window.
//
// The connection is plain TCP, without encryption: fit for a home network, a VPN, or a game with a friend, and nothing
// secret should go through it.
#ifndef CHESS_FROM_SCRATCH_NET_LINK_H
#define CHESS_FROM_SCRATCH_NET_LINK_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

inline constexpr std::uint16_t DEFAULT_PORT = 29960;

struct NetAddress {
    std::string host;
    std::uint16_t port = DEFAULT_PORT;
    bool operator==(const NetAddress&) const = default;
};
// "192.168.1.20", "chess.example.org:5000", "[fe80::1]:5000", "::1". nullopt if it can't be an address.
std::optional<NetAddress> parseAddress(std::string_view text);

// This computer's address on its own network, for telling a friend. Empty if it has none.
std::string localAddress();

class NetLink {
public:
    struct Event {
        enum class Kind {
            Listening,    // host: ready for the other app; text is the port
            Connected,    // the other app is there
            Line,         // it sent `text`
            Disconnected, // it's gone. A host goes back to waiting; text says why, if known
            Failed,       // couldn't listen or connect; text says why. Nothing more will happen
        };
        Kind kind;
        std::string text;
    };
    // The longest line that's accepted, and how much may wait to be sent. A peer that goes over is cut off.
    static constexpr std::size_t MAX_LINE = 64 * 1024;
    static constexpr std::size_t MAX_UNSENT = 1024 * 1024;
    static constexpr std::size_t MAX_EVENTS = 4096;

    // `wake` is called from the link's thread whenever there's a new event.
    explicit NetLink(std::function<void()> wake = {}) : wake_(std::move(wake)) {}
    ~NetLink() { close(); }
    NetLink(const NetLink&) = delete;
    NetLink& operator=(const NetLink&) = delete;

    // Starts waiting for one other app. Port 0 takes any free one. `localOnly` listens to this computer alone.
    void host(std::uint16_t port, bool localOnly = false);
    void join(const NetAddress& address);
    // Ends the connection after what's waiting to be sent has gone out, or half a second at most.
    void close();
    // Host: ends the connection with this peer, once it has been sent everything, and waits for another.
    void dropPeer();

    void send(std::string_view line); // must not contain line breaks
    std::optional<Event> poll();
    bool active() const { return thread_.joinable(); }

private:
    void runHost(std::uint16_t port, bool localOnly);
    void runJoin(NetAddress address);
    void talk(std::intptr_t socket, std::intptr_t listener);
    void report(Event::Kind kind, std::string text = {});
    void clearQueues();

    std::function<void()> wake_;
    std::thread thread_;
    std::atomic<bool> closing_{false};
    std::atomic<bool> dropping_{false};
    std::mutex mutex_;
    std::deque<Event> events_;
    std::string unsent_;
};

#endif // CHESS_FROM_SCRATCH_NET_LINK_H
