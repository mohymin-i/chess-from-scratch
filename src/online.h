// Playing against another copy of the app. OnlineSession is one side's view of the match: it takes the lines the other
// app sends, checks them against the rules, and hands the app events; and it turns the player's actions into lines to
// send. It knows nothing of sockets (net_link.h) or windows, so a server or another kind of connection can be put in
// between later without touching it. docs/MULTIPLAYER.md describes the messages.
//
// One side is the host, who chooses the game and whose version counts if a lost connection leaves the two apart.
#ifndef CHESS_FROM_SCRATCH_ONLINE_H
#define CHESS_FROM_SCRATCH_ONLINE_H

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net_link.h"
#include "pgn.h"
#include "variant.h"

inline constexpr int ONLINE_PROTOCOL = 1;

// One line: a word, then key=value pairs, all separated by spaces. In values, spaces, "%", "=" and control characters
// are written as %20 and so on.
struct OnlineMessage {
    std::string type;
    std::vector<std::pair<std::string, std::string>> fields;
    OnlineMessage& with(std::string key, std::string value) {
        fields.emplace_back(std::move(key), std::move(value));
        return *this;
    }
    // The value of `key`, or "" if there's none.
    std::string get(std::string_view key) const;
    // The same as a whole number from `low` to `high`; nullopt if it's missing or anything else.
    std::optional<int> number(std::string_view key, int low, int high) const;
};
std::string encodeMessage(const OnlineMessage& message);
std::optional<OnlineMessage> decodeMessage(std::string_view line);

// What the host gives the other player: where to connect and the code that lets them in, "192.168.1.20:29960#K7PXQ2".
struct Invitation {
    NetAddress address;
    std::string code;
};
std::string invitationText(const NetAddress& address, const std::string& code);
std::optional<Invitation> parseInvitation(std::string_view text);
std::string makeJoinCode(std::mt19937_64& random);

struct OnlineGameSetup {
    Variant variant = Variant::Standard;
    std::string start; // a FEN, or a Tamerlane position
    std::optional<TimeControl> timeControl;
    Color hostColor = Color::White;
};

struct OnlineEvent {
    enum class Kind {
        GameStarted,       // game() is a new one, or was replaced by the host's version: show it from scratch
        PeerMoved,         // `move` has been played in game(); thinkMs and clockMs as the other app measured them
        GameEnded,         // by resigning, agreeing or the clock; game().status() says how
        DrawOffered,       // by the other player: answerDraw()
        DrawDeclined,
        TakebackAsked,     // by the other player: answerTakeback()
        TakebackDeclined,
        TakenBack,         // game() has gone back to game().plies() moves
        RematchAsked,      // by the other player: askRematch() agrees
        RematchAgreed,     // host: call startGame()
        PeerLeft,          // the connection is gone; it may come back, unless text is "left": then they meant it
        PeerBack,
        Refused,           // guest: the host didn't let us in; text says why
        Broken,            // the other app sent something it never should have; text says what
    };
    Kind kind;
    std::string text; // or the move
    std::optional<int> thinkMs;
    std::optional<int> clockMs;
};

class OnlineSession {
public:
    static OnlineSession hosting(std::string name, std::string code, OnlineGameSetup setup, std::uint64_t gameId);
    static OnlineSession joining(std::string name, std::string code);

    // ---- The connection ----
    void connected();
    void disconnected();
    void receive(std::string_view line);
    std::optional<std::string> nextLine();
    // The connection should be ended, once every nextLine() has been sent: the other app was refused or broke the rules.
    bool shouldDrop() const { return drop_; }
    // Call every so often with a clock that only goes forward. Keeps a quiet connection alive, and returns false once
    // the other app has been silent for so long that it must be gone.
    bool tick(std::int64_t nowMs);

    std::optional<OnlineEvent> nextEvent();

    // ---- Playing. Each returns false, doing nothing, if it isn't allowed now. ----
    bool move(std::string_view move, std::optional<int> thinkMs, std::optional<int> clockMs);
    bool resign();
    bool flag(); // this player's clock has run out
    bool offerDraw();
    bool answerDraw(bool agree);
    bool askTakeback();
    bool answerTakeback(bool agree);
    bool askRematch(); // or agrees to the other player's
    // Ends the match and tells the other player. A game that's still on is resigned, unless `resigning` is false.
    void leave(bool resigning = true);
    // Host: a new game, in this match.
    bool startGame(OnlineGameSetup setup, std::uint64_t gameId);

    // ---- State ----
    bool isHost() const { return host_; }
    // The other player is there and the game can go on.
    bool peerPresent() const { return present_; }
    const std::string& peerName() const { return peerName_; }
    const std::optional<AnyGame>& game() const { return game_; }
    const std::optional<TimeControl>& timeControl() const { return setup_.timeControl; }
    Color myColor() const { return host_ ? setup_.hostColor : opposite(setup_.hostColor); }
    bool myTurn() const { return game_ && !game_->status().isOver() && game_->sideToMove() == myColor(); }
    // The clock of each side after its last move, if there are clocks.
    std::optional<int> clock(Color c) const { return clocks_[static_cast<std::size_t>(c)]; }
    bool drawOffered(bool byMe) const { return draw_ == (byMe ? Asked::ByMe : Asked::ByPeer); }
    bool takebackAsked(bool byMe) const { return takeback_ == (byMe ? Asked::ByMe : Asked::ByPeer); }
    bool rematchAsked(bool byMe) const { return byMe ? rematchByMe_ : rematchByPeer_; }

private:
    enum class Asked : std::uint8_t { No, ByMe, ByPeer };

    void send(const OnlineMessage& message) { lines_.push_back(encodeMessage(message)); }
    void emit(OnlineEvent::Kind kind, std::string text = {}) { events_.push_back({kind, std::move(text), {}, {}}); }
    void refuse(const std::string& why);
    void broken(const std::string& what);
    void sendGame();
    void clearOffers();
    void end(const std::string& how, bool tellPeer); // "resign-white", "flag-black" or "draw"
    int takebackTarget(Color asker) const;
    void takeBackTo(int plies);

    void onHello(const OnlineMessage& m);
    void onGame(const OnlineMessage& m);
    void onMove(const OnlineMessage& m);

    bool host_ = false;
    std::string name_;
    std::string code_;
    std::string peerName_;
    OnlineGameSetup setup_;
    std::string gameId_;
    std::optional<AnyGame> game_;
    std::string ended_; // how, if by the players rather than the rules
    std::array<std::optional<int>, 2> clocks_;
    bool present_ = false; // after the greetings
    bool drop_ = false;
    Asked draw_ = Asked::No;
    Asked takeback_ = Asked::No;
    bool rematchByMe_ = false;
    bool rematchByPeer_ = false;
    std::deque<std::string> lines_;
    std::deque<OnlineEvent> events_;
    std::int64_t now_ = 0;
    std::int64_t lastSent_ = 0;
    std::int64_t lastHeard_ = 0;
    bool connected_ = false;
    bool justConnected_ = false; // since the last tick(), so the silence is counted from the next one
};

#endif // CHESS_FROM_SCRATCH_ONLINE_H
