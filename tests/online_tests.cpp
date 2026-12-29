#include "online.h"

#include <chrono>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "chess960.h"
#include "net_link.h"
#include "test_framework.h"
#include "variant.h"

using namespace std::string_literals;
using Kind = OnlineEvent::Kind;

namespace {

OnlineGameSetup setupFor(Variant variant, int number = 518) {
    OnlineGameSetup s;
    s.variant = variant;
    s.start = variant == Variant::Tamerlane  ? tamerlane::Position::start().toText()
              : variant == Variant::Chess960 ? chess960Start(number).toFen()
                                             : Board().toFen();
    return s;
}

// A legal move in the game, picked by `n`.
std::string someMove(const AnyGame& game, std::size_t n) {
    if (game.standard()) {
        const MoveList& legal = game.standard()->legalMoves();
        return toUci(legal[static_cast<int>(n % static_cast<std::size_t>(legal.size()))]);
    }
    const tamerlane::MoveList& legal = game.tamerlane()->legalMoves();
    return tamerlane::toText(legal[static_cast<int>(n % static_cast<std::size_t>(legal.size()))]);
}

// Two sessions with lines passed between them by hand, so that the tests decide what crosses with what.
struct Pair {
    OnlineSession host;
    OnlineSession guest;
    explicit Pair(OnlineGameSetup setup, const std::string& guestCode = "abc234")
        : host(OnlineSession::hosting("Ann", "ABC234", std::move(setup), 42)),
          guest(OnlineSession::joining("Bob", guestCode)) {
        connect();
    }
    void connect() {
        host.connected();
        guest.connected();
        deliver();
    }
    void deliver() {
        for (bool any = true; any;) {
            any = false;
            while (auto line = host.nextLine()) guest.receive(*line), any = true;
            while (auto line = guest.nextLine()) host.receive(*line), any = true;
        }
    }
    void drop() {
        while (host.nextLine() || guest.nextLine()) {
        }
        host.disconnected();
        guest.disconnected();
    }
    static bool saw(OnlineSession& s, Kind kind) {
        bool found = false;
        while (auto e = s.nextEvent()) found |= e->kind == kind;
        return found;
    }
    void clearEvents() {
        while (host.nextEvent() || guest.nextEvent()) {
        }
    }
    bool sameGame() const {
        return host.game()->moves() == guest.game()->moves() && host.game()->status() == guest.game()->status();
    }
    OnlineSession& toMove() { return host.myTurn() ? host : guest; }
    void play(int moves) {
        for (int i = 0; i < moves && !host.game()->status().isOver(); ++i) {
            CHECK(toMove().move(someMove(*host.game(), static_cast<std::size_t>(i) * 13 + 5), 100, std::nullopt));
            deliver();
        }
    }
};

} // namespace

TEST(online_messages_round_trip) {
    OnlineMessage m{"game", {}};
    m.with("start", "a b%c=d\te").with("name", "J\xC3\xB6rg \xE5\xAF\xBE").with("empty", "");
    const std::string line = encodeMessage(m);
    CHECK_EQ(line, "game start=a%20b%25c%3Dd%09e name=J\xC3\xB6rg%20\xE5\xAF\xBE empty="s);
    const auto back = decodeMessage(line);
    CHECK(back && back->type == "game" && back->fields == m.fields);
    CHECK_EQ(back->get("missing"), ""s);
    for (const char* bad : {"", " ", "Move", "a b", "a =x", "a b=%", "a b=%4", "a b=%zz", "a b=1  c=2", "a\tb"}) {
        CHECK(!decodeMessage(bad));
    }
    const auto n = decodeMessage("x a=12 b=-1 c=12x d=99999999999");
    CHECK(n->number("a", 0, 100) == 12);
    CHECK(!n->number("a", 0, 11) && !n->number("b", 0, 9) && !n->number("c", 0, 99) && !n->number("d", 0, 99));
}

TEST(online_addresses_and_invitations) {
    CHECK(parseAddress("192.168.1.20") == (NetAddress{"192.168.1.20", DEFAULT_PORT}));
    CHECK(parseAddress(" chess.example.org:5000\n") == (NetAddress{"chess.example.org", 5000}));
    CHECK(parseAddress("[fe80::1]:5000") == (NetAddress{"fe80::1", 5000}));
    CHECK(parseAddress("::1") == (NetAddress{"::1", DEFAULT_PORT}));
    for (const char* bad : {"", ":5000", "host:", "host:0", "host:70000", "host:12a", "[::1", "[::1]x", "a b", "a/b"}) {
        CHECK(!parseAddress(bad));
    }
    const auto i = parseInvitation(invitationText({"192.168.1.20", 5000}, "K7PXQ2") + " \n");
    CHECK(i && i->address == (NetAddress{"192.168.1.20", 5000}) && i->code == "K7PXQ2");
    CHECK(parseInvitation(invitationText({"::1", 5000}, "ABC"))->address == (NetAddress{"::1", 5000}));
    CHECK(!parseInvitation("192.168.1.20:5000") && !parseInvitation("192.168.1.20#") && !parseInvitation("x#a b"));
    std::mt19937_64 random(1);
    CHECK_EQ(makeJoinCode(random).size(), std::size_t{6});
}

TEST(online_plays_every_variant) {
    for (const Variant v : {Variant::Standard, Variant::Chess960, Variant::Tamerlane}) {
        OnlineGameSetup setup = setupFor(v, 77);
        setup.hostColor = Color::Black;
        Pair p(setup);
        CHECK(Pair::saw(p.host, Kind::GameStarted) && Pair::saw(p.guest, Kind::GameStarted));
        CHECK_EQ(p.guest.peerName(), "Ann"s);
        CHECK_EQ(p.host.peerName(), "Bob"s);
        CHECK(p.guest.game()->variant() == v);
        CHECK(p.guest.myColor() == Color::White && p.host.myColor() == Color::Black);
        CHECK_EQ(p.guest.game()->startText(), p.host.game()->startText());
        p.play(60);
        CHECK(p.sameGame());
    }
}

TEST(online_needs_the_right_code) {
    Pair p(setupFor(Variant::Standard), "WRONG2");
    CHECK(Pair::saw(p.guest, Kind::Refused));
    CHECK(p.host.shouldDrop() && p.guest.shouldDrop());
    CHECK(!p.host.peerPresent() && !p.guest.peerPresent());
    CHECK(!p.host.move("e2e4", 0, std::nullopt));
    // The next one to come with the right one is let in.
    p.drop();
    p.guest = OnlineSession::joining("Bob", "ABC234");
    p.connect();
    CHECK(p.host.peerPresent() && p.guest.peerPresent());
}

TEST(online_moves_carry_the_clock) {
    OnlineGameSetup setup = setupFor(Variant::Standard);
    setup.timeControl = TimeControl{300'000, 3'000};
    Pair p(setup);
    p.clearEvents();
    CHECK(p.guest.timeControl() == setup.timeControl);
    CHECK(p.host.move("e2e4", 4200, 298'800));
    p.deliver();
    const auto e = p.guest.nextEvent();
    CHECK(e && e->kind == Kind::PeerMoved && e->text == "e2e4" && e->thinkMs == 4200 && e->clockMs == 298'800);
    CHECK(p.guest.clock(Color::White) == 298'800);
    CHECK(p.guest.clock(Color::Black) == 300'000);
    CHECK(p.guest.flag());
    p.deliver();
    CHECK(p.host.game()->status() == (GameStatus{GameResult::WhiteWins, GameEndReason::Timeout}));
    CHECK(p.sameGame());
}

TEST(online_draws_resigning_and_rematch) {
    Pair p(setupFor(Variant::Standard));
    p.play(2);
    CHECK(p.host.offerDraw() && !p.host.offerDraw());
    p.deliver();
    CHECK(p.guest.drawOffered(false) && p.guest.answerDraw(false));
    p.deliver();
    CHECK(!p.host.drawOffered(true));
    CHECK(p.host.offerDraw());
    p.play(1); // the offer comes with the host's move, and is still there after it
    CHECK(p.guest.drawOffered(false));
    CHECK(p.guest.answerDraw(true));
    p.deliver();
    CHECK(p.host.game()->status() == (GameStatus{GameResult::Draw, GameEndReason::DrawAgreed}) && p.sameGame());

    p.clearEvents();
    CHECK(p.guest.askRematch() && !p.guest.askRematch());
    p.deliver();
    CHECK(Pair::saw(p.host, Kind::RematchAsked) && p.host.askRematch());
    CHECK(Pair::saw(p.host, Kind::RematchAgreed));
    OnlineGameSetup next = setupFor(Variant::Chess960, 3);
    next.hostColor = Color::Black;
    CHECK(p.host.startGame(next, 43) && !p.guest.startGame(next, 43));
    p.deliver();
    CHECK(Pair::saw(p.guest, Kind::GameStarted) && p.guest.myColor() == Color::White);
    CHECK(p.guest.resign() && !p.guest.resign());
    p.deliver();
    CHECK(p.host.game()->status() == (GameStatus{GameResult::BlackWins, GameEndReason::Resignation}) && p.sameGame());
}

TEST(online_takebacks) {
    Pair p(setupFor(Variant::Standard));
    CHECK(!p.host.askTakeback()); // nothing to take back
    p.play(1);
    CHECK(p.host.askTakeback()); // before the answer: one move
    p.deliver();
    CHECK(p.guest.answerTakeback(true));
    p.deliver();
    CHECK(p.sameGame() && p.host.game()->plies() == 0);
    p.play(4);
    CHECK(p.host.askTakeback()); // after it: both
    CHECK(!p.host.move(someMove(*p.host.game(), 0), 0, std::nullopt)); // not while waiting for the answer
    p.deliver();
    CHECK(p.guest.answerTakeback(true));
    p.deliver();
    CHECK(p.sameGame() && p.host.game()->plies() == 2 && p.host.myTurn());
    CHECK(p.host.askTakeback());
    p.deliver();
    CHECK(p.guest.answerTakeback(false));
    p.deliver();
    CHECK(p.sameGame() && p.host.game()->plies() == 2);
    CHECK(p.host.move(someMove(*p.host.game(), 0), 0, std::nullopt));
}

TEST(online_messages_that_cross_never_split_the_game) {
    // Both players act at random without waiting for each other, and lines arrive late and in bursts. Whatever happens,
    // once everything has arrived both have the same game.
    for (int seed = 0; seed < 300; ++seed) {
        std::mt19937_64 random(static_cast<std::uint64_t>(seed));
        Pair p(setupFor(static_cast<Variant>(seed % NUM_VARIANTS), seed));
        for (int step = 0; step < 150; ++step) {
            OnlineSession& s = random() % 2 ? p.host : p.guest;
            switch (random() % 12) {
                case 0: s.offerDraw(); break;
                case 1: s.answerDraw(random() % 6 == 0); break;
                case 2: s.askTakeback(); break;
                case 3: s.answerTakeback(random() % 2 == 0); break;
                case 4:
                    if (random() % 60 == 0) s.resign();
                    break;
                default:
                    if (s.myTurn()) s.move(someMove(*s.game(), random()), 0, std::nullopt);
            }
            for (int n = static_cast<int>(random() % 3); n > 0; --n) {
                if (auto line = p.host.nextLine()) p.guest.receive(*line);
            }
            for (int n = static_cast<int>(random() % 3); n > 0; --n) {
                if (auto line = p.guest.nextLine()) p.host.receive(*line);
            }
            CHECK(!p.host.shouldDrop() && !p.guest.shouldDrop());
            if (random() % 50 == 0) { // and the connection comes and goes, losing what was on its way
                p.drop();
                p.connect();
                CHECK(p.sameGame());
            }
        }
        p.deliver();
        CHECK(p.host.game()->status().result == p.guest.game()->status().result);
        if (!p.host.game()->status().isOver()) CHECK(p.sameGame());
    }
}

TEST(online_picks_up_after_a_lost_connection) {
    OnlineGameSetup setup = setupFor(Variant::Tamerlane);
    setup.timeControl = TimeControl{600'000, 0};
    Pair p(setup);
    p.play(5);
    // The guest's move is lost on the way, then the host's.
    for (int i = 0; i < 2; ++i) {
        p.clearEvents();
        CHECK(p.toMove().move(someMove(*p.host.game(), 3), 0, 500'000 - i));
        p.drop();
        CHECK(Pair::saw(p.host, Kind::PeerLeft) && Pair::saw(p.guest, Kind::PeerLeft));
        CHECK(!p.host.move(someMove(*p.host.game(), 1), 0, std::nullopt)); // nobody plays on alone
        p.connect();
        CHECK(p.sameGame());
        CHECK_EQ(p.host.game()->plies(), 6 + i);
        CHECK(p.host.clock(Color::White) == p.guest.clock(Color::White));
        CHECK(p.host.clock(Color::Black) == p.guest.clock(Color::Black));
    }
    // The guest's app was closed: a new session gets the whole game.
    p.drop();
    p.guest = OnlineSession::joining("Bob", "ABC234");
    p.connect();
    CHECK(p.sameGame() && Pair::saw(p.guest, Kind::GameStarted));
    // Resigning just as the connection goes still counts.
    CHECK(p.guest.resign());
    p.drop();
    p.connect();
    CHECK(p.host.game()->status().reason == GameEndReason::Resignation && p.sameGame());
}

TEST(online_checks_what_the_other_app_sends) {
    const auto afterLine = [](const std::string& line) {
        Pair p(setupFor(Variant::Standard));
        p.clearEvents();
        p.host.receive(line);
        const bool dropped = p.host.shouldDrop();
        CHECK_EQ(dropped, Pair::saw(p.host, Kind::Broken));
        CHECK_EQ(p.host.game()->plies(), 0);
        return dropped;
    };
    CHECK(afterLine("move ply=0 move=e2e4")); // White, the host, is to move
    CHECK(afterLine("move move=e7e5"));
    CHECK(afterLine("???"));
    CHECK(!afterLine("move ply=1 move=e7e5"));  // not about this position
    CHECK(!afterLine("draw-yes"));              // to no offer
    CHECK(!afterLine("takeback-yes plies=0"));
    CHECK(!afterLine("something-new a=b"));     // from a later version
    Pair p(setupFor(Variant::Standard));
    CHECK(p.host.move("e2e4", 0, std::nullopt));
    p.deliver();
    p.host.receive("move ply=1 move=e7e4");
    CHECK(p.host.shouldDrop() && p.host.game()->plies() == 1);
    // A guest checks the game it's given.
    for (const char* bad : {"game id=1 variant=atomic start=x time=- host=white", "game id=1 variant=standard start=x time=- host=white",
                            "game id=1 variant=tamerlane start=x time=- host=white", "game id=1", "move ply=0 move=e2e4"}) {
        OnlineSession guest = OnlineSession::joining("Bob", "ABC234");
        guest.connected();
        guest.receive("welcome name=Ann");
        guest.receive(bad);
        CHECK(guest.shouldDrop());
    }
    // Garbage of every kind: no crash, no move.
    std::mt19937_64 random(5);
    const std::string words[] = {"move", "game", "hello", "ply=0", "move=e2e4", "draw-yes", "%", "=", " ", "start=", "resign", "\xFF", "id=1"};
    for (int i = 0; i < 3000; ++i) {
        std::string line;
        for (int n = static_cast<int>(random() % 7); n >= 0; --n) line += words[random() % std::size(words)] + (random() % 3 ? " " : "");
        OnlineSession s = i % 2 ? OnlineSession::joining("x", "y") : OnlineSession::hosting("x", "y", setupFor(Variant::Standard), 1);
        s.connected();
        s.receive(line);
        s.receive("welcome name=" + line.substr(0, 3));
    }
}

TEST(online_names_are_safe_to_show) {
    OnlineSession host = OnlineSession::hosting("Ann", "ABC234", setupFor(Variant::Standard), 1);
    host.connected();
    std::string longName;
    for (int i = 0; i < 30; ++i) longName += "\xE5\xAF\xBE";
    host.receive(encodeMessage(OnlineMessage{"hello", {{"protocol", "1"}, {"code", "ABC234"}, {"name", "\n" + longName}}}));
    CHECK(host.peerName().size() <= 40 && host.peerName().size() % 3 == 0);
    OnlineSession blank = OnlineSession::hosting("Ann", "ABC234", setupFor(Variant::Standard), 1);
    blank.connected();
    blank.receive("hello protocol=1 code=ABC234 name=%20%0A");
    CHECK_EQ(blank.peerName(), "Opponent"s);
}

TEST(online_notices_a_dead_connection) {
    Pair p(setupFor(Variant::Standard));
    CHECK(p.host.tick(1000) && p.guest.tick(1000));
    p.deliver();
    for (std::int64_t t = 2000; t < 60'000; t += 1000) { // pings keep a quiet one alive
        CHECK(p.host.tick(t) && p.guest.tick(t));
        p.deliver();
    }
    CHECK(p.host.tick(70'000));
    CHECK(!p.host.tick(80'000));
}

TEST(online_a_connection_is_not_dead_from_the_start) {
    // It can come up before the first tick, and the clock can start anywhere.
    Pair p(setupFor(Variant::Standard));
    CHECK(p.host.tick(5'000'000) && p.guest.tick(5'000'000));
    CHECK(p.host.tick(5'010'000));
    CHECK(!p.host.tick(5'020'000));
}

TEST(online_leaving) {
    Pair p(setupFor(Variant::Standard));
    p.play(3);
    p.clearEvents();
    p.guest.leave(); // resigns first
    p.deliver();
    CHECK(p.host.game()->status() == (GameStatus{GameResult::WhiteWins, GameEndReason::Resignation}));
    CHECK(Pair::saw(p.host, Kind::PeerLeft) && !p.host.peerPresent());
    // A host that closes its app just says goodbye.
    Pair q(setupFor(Variant::Standard));
    q.host.leave(false);
    q.deliver();
    CHECK(!q.guest.game()->status().isOver() && !q.guest.peerPresent());
}

TEST(online_coming_back_before_the_host_has_noticed) {
    // The guest's network went away, so the host still holds the old connection and turns the new one down.
    Pair p(setupFor(Variant::Standard));
    p.play(3);
    p.guest.disconnected();
    p.clearEvents();
    p.guest.connected();
    while (p.guest.nextLine()) {
    }
    p.guest.receive("refused why=busy");
    CHECK(!p.guest.nextEvent() && !p.guest.shouldDrop()); // not the end: the app tries again
    p.guest.disconnected();
    p.host.disconnected(); // now it has
    p.clearEvents();
    p.host.connected();
    p.guest.connected();
    p.deliver();
    CHECK(p.guest.peerPresent() && p.host.peerPresent());
    CHECK(p.guest.game()->moves() == p.host.game()->moves());
    // Someone who was never in the game takes busy for an answer.
    OnlineSession other = OnlineSession::joining("Cat", "ABC234");
    other.connected();
    other.receive("refused why=busy");
    CHECK(Pair::saw(other, Kind::Refused));
}

TEST(online_a_host_ignores_strangers) {
    // Port scanners and web browsers knock on open ports too.
    OnlineSession host = OnlineSession::hosting("Ann", "ABC234", setupFor(Variant::Standard), 1);
    for (const char* line : {"GET / HTTP/1.1", "move ply=0 move=e2e4", "error why=x", "\x16\x03\x01"}) {
        host.connected();
        host.receive(line);
        CHECK(host.shouldDrop());
        CHECK(!host.nextEvent());
        host.disconnected();
        CHECK(!host.nextEvent());
    }
    OnlineSession guest = OnlineSession::joining("Bob", "ABC234");
    host.connected();
    guest.connected();
    host.receive(*guest.nextLine());
    CHECK(host.peerPresent());
}

// ---------- Over real connections, on this computer ----------

namespace {
// One player's app without its window: a link and a session, pumped the way the app does it every frame.
struct Player {
    NetLink link;
    std::optional<OnlineSession> session;
    std::optional<std::string> failed;
    int port = 0;
    void pump() {
        while (auto e = link.poll()) {
            switch (e->kind) {
                case NetLink::Event::Kind::Listening: port = std::stoi(e->text); break;
                case NetLink::Event::Kind::Connected: session->connected(); break;
                case NetLink::Event::Kind::Line: session->receive(e->text); break;
                case NetLink::Event::Kind::Disconnected: session->disconnected(); break;
                case NetLink::Event::Kind::Failed: failed = e->text; break;
            }
        }
        while (auto line = session->nextLine()) link.send(*line);
        if (session->isHost() && session->shouldDrop()) link.dropPeer();
    }
};
bool waitFor(const std::function<bool()>& done, const std::vector<Player*>& players) {
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < giveUp) {
        for (Player* p : players) p->pump();
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
} // namespace

TEST(online_two_apps_play_over_the_network) {
    Player host;
    host.session = OnlineSession::hosting("Ann", "ABC234", setupFor(Variant::Tamerlane), 1);
    host.link.host(0, true);
    CHECK(waitFor([&] { return host.port != 0; }, {&host}));
    const NetAddress address{"127.0.0.1", static_cast<std::uint16_t>(host.port)};

    // Someone with the wrong code is sent away, and the host goes on waiting.
    Player stranger;
    stranger.session = OnlineSession::joining("Eve", "GUESS2");
    stranger.link.join(address);
    CHECK(waitFor([&] { return Pair::saw(*stranger.session, Kind::Refused); }, {&host, &stranger}));

    Player guest;
    guest.session = OnlineSession::joining("Bob", "ABC234");
    const auto join = [&] {
        guest.link.join(address);
        return waitFor([&] { return host.session->peerPresent() && guest.session->peerPresent() && guest.session->game(); }, {&host, &guest});
    };
    CHECK(join());

    // A third one is told they're busy.
    Player third;
    third.session = OnlineSession::joining("Cat", "ABC234");
    third.link.join(address);
    CHECK(waitFor([&] { return Pair::saw(*third.session, Kind::Refused); }, {&host, &guest, &third}));

    for (int i = 0; i < 40; ++i) {
        Player& mover = host.session->myTurn() ? host : guest;
        const int plies = mover.session->game()->plies();
        CHECK(mover.session->move(someMove(*mover.session->game(), static_cast<std::size_t>(i) * 7), 0, std::nullopt));
        CHECK(waitFor([&] { return host.session->game()->plies() == plies + 1 && guest.session->game()->plies() == plies + 1; },
                      {&host, &guest}));
        if (i == 20) { // the connection breaks, and the guest comes back
            guest.link.close();
            guest.session->disconnected();
            CHECK(waitFor([&] { return !host.session->peerPresent(); }, {&host}));
            CHECK(join());
        }
    }
    CHECK(host.session->game()->moves() == guest.session->game()->moves());
}

TEST(online_says_why_it_cannot_connect) {
    // A port that was just free, with nobody on it any more.
    int port = 0;
    {
        Player gone;
        gone.session = OnlineSession::hosting("x", "y", setupFor(Variant::Standard), 1);
        gone.link.host(0, true);
        CHECK(waitFor([&] { return gone.port != 0; }, {&gone}));
        port = gone.port;
    }
    Player guest;
    guest.session = OnlineSession::joining("Bob", "ABC234");
    guest.link.join({"127.0.0.1", static_cast<std::uint16_t>(port)});
    CHECK(waitFor([&] { return guest.failed.has_value(); }, {&guest}));
    CHECK(!guest.failed->empty());
}

TEST(online_hanging_up_never_waits_for_a_name) {
    // Looking up a name can take many seconds, and the window would stand still for as long.
    NetLink link;
    link.join({"no-such-computer.invalid", 29960});
    const auto before = std::chrono::steady_clock::now();
    link.close();
    CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(1));
    CHECK(!link.active() && !link.poll());
}
