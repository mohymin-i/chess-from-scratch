#include "online.h"

#include <algorithm>
#include <charconv>

namespace {

constexpr std::int64_t PING_EVERY_MS = 4000;
constexpr std::int64_t SILENCE_MS = 15000;
constexpr std::size_t MAX_NAME = 40;
constexpr int MAX_CLOCK_MS = 24 * 3600 * 1000;

bool isTypeChar(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// A name from the other app, made safe to show: one line, not too long, not cut inside a character.
std::string cleanName(std::string name) {
    for (char& c : name)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) c = ' ';
    if (name.size() > MAX_NAME) {
        std::size_t end = MAX_NAME;
        while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;
        name.resize(end);
    }
    while (!name.empty() && name.back() == ' ') name.pop_back();
    while (!name.empty() && name.front() == ' ') name.erase(0, 1);
    return name.empty() ? "Opponent" : name;
}

std::string upperCase(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

std::vector<std::string> splitWords(const std::string& text) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t end = std::min(text.find(' ', i), text.size());
        if (end > i) out.push_back(text.substr(i, end - i));
        i = end + 1;
    }
    return out;
}

const char* colorName(Color c) { return c == Color::White ? "white" : "black"; }

// Ends `game` the way `how` says ("resign-white", "flag-black", "draw"); false if it's none of those.
bool applyEnd(AnyGame& game, const std::string& how) {
    if (how == "draw") {
        game.agreeDraw();
        return true;
    }
    for (const Color c : {Color::White, Color::Black}) {
        if (how == std::string("resign-") + colorName(c)) {
            game.resign(c);
            return true;
        }
        if (how == std::string("flag-") + colorName(c)) {
            game.timeout(c);
            return true;
        }
    }
    return false;
}

} // namespace

// ---------- Messages ----------

std::string OnlineMessage::get(std::string_view key) const {
    for (const auto& [k, v] : fields)
        if (k == key) return v;
    return {};
}

std::optional<int> OnlineMessage::number(std::string_view key, int low, int high) const {
    const std::string text = get(key);
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc() || end != text.data() + text.size() || value < low || value > high) {
        return std::nullopt;
    }
    return value;
}

std::string encodeMessage(const OnlineMessage& message) {
    constexpr char HEX[] = "0123456789ABCDEF";
    std::string out = message.type;
    for (const auto& [key, value] : message.fields) {
        out += ' ' + key + '=';
        for (const char c : value) {
            const auto u = static_cast<unsigned char>(c);
            if (u <= 0x20 || u == 0x7F || c == '%' || c == '=') {
                out += '%';
                out += HEX[u >> 4];
                out += HEX[u & 15];
            } else {
                out += c;
            }
        }
    }
    return out;
}

std::optional<OnlineMessage> decodeMessage(std::string_view line) {
    OnlineMessage m;
    std::size_t i = 0;
    while (i < line.size() && line[i] != ' ') {
        if (!isTypeChar(line[i]) || i >= 32) return std::nullopt;
        m.type += line[i++];
    }
    if (m.type.empty()) return std::nullopt;
    while (i < line.size()) {
        ++i; // the space
        if (m.fields.size() >= 32) return std::nullopt;
        std::string key;
        while (i < line.size() && line[i] != '=') {
            if (!isTypeChar(line[i]) || key.size() >= 32) return std::nullopt;
            key += line[i++];
        }
        if (key.empty() || i >= line.size()) return std::nullopt;
        ++i; // the =
        std::string value;
        while (i < line.size() && line[i] != ' ') {
            const char c = line[i++];
            if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
            if (c != '%') {
                value += c;
                continue;
            }
            if (i + 1 >= line.size()) return std::nullopt;
            const int high = hexValue(line[i]);
            const int low = hexValue(line[i + 1]);
            if (high < 0 || low < 0) return std::nullopt;
            value += static_cast<char>(high * 16 + low);
            i += 2;
        }
        m.fields.emplace_back(std::move(key), std::move(value));
    }
    return m;
}

std::string invitationText(const NetAddress& address, const std::string& code) {
    const bool bare6 = address.host.find(':') != std::string::npos;
    return (bare6 ? '[' + address.host + ']' : address.host) + ':' + std::to_string(address.port) + '#' + code;
}

std::optional<Invitation> parseInvitation(std::string_view text) {
    while (!text.empty() && static_cast<unsigned char>(text.back()) <= ' ') text.remove_suffix(1);
    const std::size_t hash = text.rfind('#');
    if (hash == std::string_view::npos) return std::nullopt;
    const std::optional<NetAddress> address = parseAddress(text.substr(0, hash));
    const std::string code = upperCase(std::string(text.substr(hash + 1)));
    if (!address || code.empty() || code.size() > 16) return std::nullopt;
    for (const char c : code)
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return std::nullopt;
    return Invitation{*address, code};
}

std::string makeJoinCode(std::mt19937_64& random) {
    constexpr std::string_view LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // no I, O, 0 or 1, which look alike
    std::string code;
    for (int i = 0; i < 6; ++i) code += LETTERS[random() % LETTERS.size()];
    return code;
}

// ---------- The match ----------

OnlineSession OnlineSession::hosting(std::string name, std::string code, OnlineGameSetup setup, std::uint64_t gameId) {
    OnlineSession s;
    s.host_ = true;
    s.name_ = cleanName(std::move(name));
    s.code_ = upperCase(std::move(code));
    s.startGame(std::move(setup), gameId);
    s.events_.clear(); // the game starts when someone comes to play it
    return s;
}

OnlineSession OnlineSession::joining(std::string name, std::string code) {
    OnlineSession s;
    s.name_ = cleanName(std::move(name));
    s.code_ = upperCase(std::move(code));
    return s;
}

void OnlineSession::clearOffers() {
    draw_ = Asked::No;
    takeback_ = Asked::No;
}

bool OnlineSession::startGame(OnlineGameSetup setup, std::uint64_t gameId) {
    if (!host_) return false;
    std::optional<AnyGame> game = AnyGame::create(setup.variant, setup.start);
    if (!game) return false;
    setup_ = std::move(setup);
    game_ = std::move(game);
    gameId_ = std::to_string(gameId);
    ended_.clear();
    clocks_ = {};
    if (setup_.timeControl) clocks_ = {setup_.timeControl->baseMs, setup_.timeControl->baseMs};
    clearOffers();
    rematchByMe_ = rematchByPeer_ = false;
    if (present_) sendGame();
    emit(OnlineEvent::Kind::GameStarted);
    return true;
}

void OnlineSession::connected() {
    lines_.clear();
    drop_ = false;
    present_ = false;
    connected_ = true;
    justConnected_ = true;
    if (!host_) {
        send(OnlineMessage{"hello", {}}
                 .with("protocol", std::to_string(ONLINE_PROTOCOL))
                 .with("name", name_)
                 .with("code", code_));
    }
}

void OnlineSession::disconnected() {
    connected_ = false;
    lines_.clear();
    clearOffers();
    rematchByMe_ = rematchByPeer_ = false;
    if (!present_) return;
    present_ = false;
    emit(OnlineEvent::Kind::PeerLeft);
}

bool OnlineSession::tick(std::int64_t nowMs) {
    now_ = nowMs;
    if (!connected_ || justConnected_) {
        justConnected_ = false;
        lastSent_ = lastHeard_ = now_;
        return true;
    }
    if (now_ - lastSent_ >= PING_EVERY_MS && present_) send({"ping", {}});
    return now_ - lastHeard_ < SILENCE_MS;
}

std::optional<std::string> OnlineSession::nextLine() {
    if (lines_.empty()) return std::nullopt;
    std::string line = std::move(lines_.front());
    lines_.pop_front();
    lastSent_ = now_;
    return line;
}

std::optional<OnlineEvent> OnlineSession::nextEvent() {
    if (events_.empty()) return std::nullopt;
    OnlineEvent e = std::move(events_.front());
    events_.pop_front();
    return e;
}

void OnlineSession::refuse(const std::string& why) {
    send(OnlineMessage{"refused", {}}.with("why", why));
    drop_ = true;
}

void OnlineSession::broken(const std::string& what) {
    send(OnlineMessage{"error", {}}.with("why", what));
    drop_ = true;
    // Not everything that connects to a host is this app: anything on the network can knock on an open port. It's sent
    // away, and the host goes on waiting.
    if (!host_ || present_) emit(OnlineEvent::Kind::Broken, what);
}

void OnlineSession::sendGame() {
    std::string moves;
    for (const std::string& m : game_->moves()) moves += (moves.empty() ? "" : " ") + m;
    OnlineMessage m{"game", {}};
    m.with("id", gameId_)
        .with("variant", std::string(variantKey(setup_.variant)))
        .with("start", setup_.start)
        .with("time", setup_.timeControl ? setup_.timeControl->toPgnTag() : "-")
        .with("host", colorName(setup_.hostColor))
        .with("moves", moves)
        .with("ended", ended_);
    for (const Color c : {Color::White, Color::Black}) {
        if (const std::optional<int> ms = clock(c)) m.with(std::string(colorName(c)) + "-clock", std::to_string(*ms));
    }
    send(m);
}

void OnlineSession::receive(std::string_view line) {
    if (drop_) return; // already said goodbye
    lastHeard_ = now_;
    const std::optional<OnlineMessage> m = decodeMessage(line);
    if (!m) return broken("it sent something that isn't part of the game");
    using Kind = OnlineEvent::Kind;

    if (m->type == "ping") return;
    if (m->type == "error") {
        drop_ = true;
        if (!host_ || present_) emit(Kind::Broken, "it couldn't go on: " + cleanName(m->get("why")));
        return;
    }
    if (m->type == "bye") {
        // They left on purpose. The host's door stays open; a guest has nobody left to play.
        if (!present_) return;
        present_ = false;
        clearOffers();
        rematchByMe_ = rematchByPeer_ = false;
        drop_ = true;
        emit(Kind::PeerLeft, "left");
        return;
    }
    if (!present_) {
        // Nothing but the greetings counts until they're done.
        if (host_ && m->type == "hello") return onHello(*m);
        if (!host_ && m->type == "welcome") {
            peerName_ = cleanName(m->get("name"));
            present_ = true;
            if (game_) emit(Kind::PeerBack);
            return;
        }
        if (!host_ && m->type == "refused") {
            const std::string why = m->get("why");
            // Coming back after a lost connection, before the host has noticed that the old one is gone. It will: try again.
            if (why == "busy" && game_) return;
            drop_ = true;
            emit(Kind::Refused, why == "code"       ? "the invitation isn't for this game, or has changed"
                                : why == "busy"     ? "they're already playing someone"
                                : why == "protocol" ? "one of you has a newer version of the app; both need the same"
                                                    : "the other app said no");
            return;
        }
        return broken("it didn't introduce itself");
    }
    if (!host_ && m->type == "game") return onGame(*m);
    if (!game_) return broken("it sent a move before the game");

    const bool playing = !game_->status().isOver();
    const Color peer = opposite(myColor());
    if (m->type == "move") return onMove(*m);
    // Anything below may cross with something this side has just sent. Then it's simply out of date, and is ignored.
    if (m->type == "resign") {
        if (playing) end(std::string("resign-") + colorName(peer), false);
    } else if (m->type == "flag") {
        if (playing) {
            clocks_[static_cast<std::size_t>(peer)] = 0;
            end(std::string("flag-") + colorName(peer), false);
        }
    } else if (m->type == "draw-offer") {
        // About an earlier position: this side has moved since, which the other will take as a no.
        if (!playing || m->number("plies", 0, 100000) != game_->plies()) return;
        if (draw_ == Asked::ByMe) return end("draw", true); // both offered at once
        draw_ = Asked::ByPeer;
        emit(Kind::DrawOffered);
    } else if (m->type == "draw-yes") {
        // Only an answer to an offer that still stands ends the game.
        if (playing && draw_ == Asked::ByMe) end("draw", false);
    } else if (m->type == "draw-no") {
        if (draw_ != Asked::ByMe) return;
        draw_ = Asked::No;
        emit(Kind::DrawDeclined);
    } else if (m->type == "takeback-ask") {
        // The number of moves says which position it's about.
        if (!playing || m->number("plies", 0, 100000) != game_->plies() || takebackTarget(peer) < 0) return;
        if (takeback_ == Asked::ByMe && host_) return; // both asked at once: the host's counts
        takeback_ = Asked::ByPeer;
        emit(Kind::TakebackAsked);
    } else if (m->type == "takeback-yes") {
        if (!playing || takeback_ != Asked::ByMe || m->number("plies", 0, 100000) != game_->plies()) return;
        takeBackTo(takebackTarget(myColor()));
    } else if (m->type == "takeback-no") {
        if (takeback_ != Asked::ByMe) return;
        takeback_ = Asked::No;
        emit(Kind::TakebackDeclined);
    } else if (m->type == "rematch") {
        if (playing || rematchByPeer_) return;
        rematchByPeer_ = true;
        if (!rematchByMe_) emit(Kind::RematchAsked);
        else if (host_) emit(Kind::RematchAgreed);
    }
    // Anything else comes from a newer version that thinks we can do without it.
}

void OnlineSession::onHello(const OnlineMessage& m) {
    if (m.number("protocol", 0, 1'000'000) != ONLINE_PROTOCOL) return refuse("protocol");
    if (upperCase(m.get("code")) != code_) return refuse("code");
    const bool back = !peerName_.empty();
    peerName_ = cleanName(m.get("name"));
    present_ = true;
    send(OnlineMessage{"welcome", {}}.with("name", name_));
    sendGame();
    emit(back ? OnlineEvent::Kind::PeerBack : OnlineEvent::Kind::GameStarted);
}

void OnlineSession::onGame(const OnlineMessage& m) {
    const std::optional<Variant> variant = variantFromKey(m.get("variant"));
    if (!variant) return broken("it wants to play a game this version doesn't have");
    std::optional<AnyGame> game = AnyGame::create(*variant, m.get("start"));
    const std::string hostColor = m.get("host");
    const std::string time = m.get("time");
    const std::optional<TimeControl> timeControl = TimeControl::fromPgnTag(time);
    if (!game || (hostColor != "white" && hostColor != "black") || (time != "-" && !timeControl)) {
        return broken("it sent a game that makes no sense");
    }
    const std::vector<std::string> moves = splitWords(m.get("moves"));
    for (const std::string& move : moves)
        if (!game->play(move)) return broken("it sent a game with an illegal move");
    const std::string ended = m.get("ended");
    if (!ended.empty() && (game->status().isOver() || !applyEnd(*game, ended))) {
        return broken("it sent a game that makes no sense");
    }

    const bool same = game_ && m.get("id") == gameId_;
    const std::vector<std::string> mine = game_ ? game_->moves() : std::vector<std::string>();
    if (same && mine.size() == moves.size() + 1 && std::equal(moves.begin(), moves.end(), mine.begin()) &&
        opposite(game_->sideToMove()) == myColor() && ended.empty()) {
        // Everything arrived but this side's last move: send it again.
        OnlineMessage again{"move", {}};
        again.with("ply", std::to_string(moves.size())).with("move", mine.back());
        if (const std::optional<int> ms = clock(myColor())) again.with("clock", std::to_string(*ms));
        send(again);
        return;
    }
    if (same && mine == moves && ended == ended_) return; // nothing was missed
    if (same && mine == moves && ended.empty()) {
        // This side ended the game and the message was lost. A draw takes both, so without word of it there isn't one.
        if (ended_ == std::string("resign-") + colorName(myColor())) return send({"resign", {}});
        if (ended_ == std::string("flag-") + colorName(myColor())) return send({"flag", {}});
    }

    setup_ = {*variant, m.get("start"), timeControl, hostColor == "white" ? Color::White : Color::Black};
    game_ = std::move(game);
    gameId_ = m.get("id");
    ended_ = ended;
    clocks_ = {};
    if (timeControl) {
        clocks_ = {m.number("white-clock", 0, MAX_CLOCK_MS).value_or(timeControl->baseMs),
                   m.number("black-clock", 0, MAX_CLOCK_MS).value_or(timeControl->baseMs)};
    }
    clearOffers();
    rematchByMe_ = rematchByPeer_ = false;
    emit(OnlineEvent::Kind::GameStarted);
}

void OnlineSession::onMove(const OnlineMessage& m) {
    const std::optional<int> ply = m.number("ply", 0, 100000);
    if (!ply) return broken("it sent a move without its number");
    // A move made just as this side ended the game or took a move back.
    if (game_->status().isOver() || *ply != game_->plies()) return;
    const std::string move = m.get("move");
    if (game_->sideToMove() == myColor()) return broken("it moved out of turn");
    const std::optional<int> think = m.number("think", 0, MAX_CLOCK_MS);
    if (!game_->play(move, think)) return broken("it sent an illegal move");
    // Moving says no to what this side had asked. The other player's own draw offer still stands: it came with the move.
    if (draw_ == Asked::ByMe) draw_ = Asked::No;
    takeback_ = Asked::No;
    OnlineEvent e{OnlineEvent::Kind::PeerMoved, move, think, std::nullopt};
    if (setup_.timeControl) {
        e.clockMs = m.number("clock", 0, MAX_CLOCK_MS);
        if (e.clockMs) clocks_[static_cast<std::size_t>(opposite(myColor()))] = e.clockMs;
    }
    events_.push_back(std::move(e));
}

bool OnlineSession::move(std::string_view move, std::optional<int> thinkMs, std::optional<int> clockMs) {
    // Not while a takeback is being asked for: the answer would be about a position that's gone.
    if (!present_ || !myTurn() || takeback_ == Asked::ByMe) return false;
    const int ply = game_->plies();
    if (!game_->play(move, thinkMs)) return false;
    if (draw_ == Asked::ByPeer) draw_ = Asked::No;
    takeback_ = Asked::No;
    if (setup_.timeControl && clockMs) clocks_[static_cast<std::size_t>(myColor())] = clockMs;
    OnlineMessage m{"move", {}};
    m.with("ply", std::to_string(ply)).with("move", std::string(move));
    if (thinkMs) m.with("think", std::to_string(*thinkMs));
    if (clockMs && setup_.timeControl) m.with("clock", std::to_string(*clockMs));
    send(m);
    return true;
}

void OnlineSession::end(const std::string& how, bool tellPeer) {
    applyEnd(*game_, how);
    ended_ = how;
    clearOffers();
    if (tellPeer) send({how == "draw" ? "draw-yes" : how.substr(0, how.find('-')), {}});
    emit(OnlineEvent::Kind::GameEnded);
}

bool OnlineSession::resign() {
    if (!present_ || !game_ || game_->status().isOver()) return false;
    end(std::string("resign-") + colorName(myColor()), true);
    return true;
}

bool OnlineSession::flag() {
    if (!game_ || game_->status().isOver() || !setup_.timeControl) return false;
    clocks_[static_cast<std::size_t>(myColor())] = 0;
    end(std::string("flag-") + colorName(myColor()), true);
    return true;
}

bool OnlineSession::offerDraw() {
    if (!present_ || !game_ || game_->status().isOver() || draw_ == Asked::ByMe) return false;
    if (draw_ == Asked::ByPeer) return answerDraw(true);
    draw_ = Asked::ByMe;
    send(OnlineMessage{"draw-offer", {}}.with("plies", std::to_string(game_->plies())));
    return true;
}

bool OnlineSession::answerDraw(bool agree) {
    if (!present_ || draw_ != Asked::ByPeer) return false;
    draw_ = Asked::No;
    if (agree) end("draw", true);
    else send({"draw-no", {}});
    return true;
}

int OnlineSession::takebackTarget(Color asker) const {
    // Back to before the asker's last move: one move if the other hasn't answered it, otherwise two.
    const int back = game_->sideToMove() == asker ? 2 : 1;
    return game_->plies() - back;
}

void OnlineSession::takeBackTo(int plies) {
    while (game_->plies() > plies && game_->undo()) {
    }
    takeback_ = Asked::No;
    emit(OnlineEvent::Kind::TakenBack);
}

bool OnlineSession::askTakeback() {
    if (!present_ || !game_ || game_->status().isOver() || takeback_ != Asked::No || takebackTarget(myColor()) < 0) {
        return false;
    }
    takeback_ = Asked::ByMe;
    send(OnlineMessage{"takeback-ask", {}}.with("plies", std::to_string(game_->plies())));
    return true;
}

bool OnlineSession::answerTakeback(bool agree) {
    if (!present_ || takeback_ != Asked::ByPeer) return false;
    takeback_ = Asked::No;
    if (!agree) {
        send({"takeback-no", {}});
        return true;
    }
    send(OnlineMessage{"takeback-yes", {}}.with("plies", std::to_string(game_->plies())));
    takeBackTo(takebackTarget(opposite(myColor())));
    return true;
}

void OnlineSession::leave(bool resigning) {
    if (!present_) return;
    if (resigning) resign(); // if the game is still on
    send({"bye", {}});
    present_ = false;
    drop_ = true;
}

bool OnlineSession::askRematch() {
    if (!present_ || !game_ || !game_->status().isOver() || rematchByMe_) return false;
    rematchByMe_ = true;
    send({"rematch", {}});
    if (rematchByPeer_ && host_) emit(OnlineEvent::Kind::RematchAgreed);
    return true;
}
