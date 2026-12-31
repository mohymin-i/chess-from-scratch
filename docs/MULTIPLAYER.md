# Playing online

Two copies of the app can play each other directly, with any of the three [variants](VARIANTS.md), with or without a clock.
There's no server, account or sign-up in between.

## Playing a friend

1. One player, the **host**, picks the game and a clock in the Play view, then a color and **Invite a friend** under Play online. The app shows an invitation such as `192.168.1.20:29960#K7PXQ2`. Copy it and send it to the other player any
   way you like.
2. The other player pastes it into the field next to **Join** and presses that. The game starts on both sides.

Resigning, offering a draw, asking to take a move back and rematches (with colors swapped) all work between the two apps.
Hints, tutor mode, the evaluation bar and the engine are off until the game is over. That's courtesy, not protection against
cheating.

If the connection drops, both clocks stop, and the guest's app keeps trying to get back in for about five minutes. The game goes
on where it was. The invitation stays good too, as long as the host's app is open. If the host closes the app, the match
is over; the game so far stays on both boards and can be saved.

## What it takes

The guest's computer has to be able to reach the host's:

- **On the same network** (at home, say) it works as is. The host's firewall may ask whether to let the app accept
  connections: allow it.
- **Over the internet** the host needs either a VPN that puts both computers on one network, or a router that forwards TCP
  port 29960 to the host's computer. With a forwarded port, replace the address in the invitation with the
  router's public one. A name or an IPv6 address in square brackets works as well.

The port is `online_port` in `settings.ini`.

**The connection isn't encrypted**, and the code in the invitation only keeps strangers from joining by accident. Whoever can
watch the network between the players can read the moves, the names and the code. Playing this way with someone also shows
each of you the other's network address.

## How it's built

| Part | What it does |
|---|---|
| `src/variant.h` (`AnyGame`) | A game of any variant behind one interface: play a move given as text, take back, resign |
| `src/net_link.h` (`NetLink`) | A TCP connection on its own thread that carries lines of text both ways |
| `src/online.h` (`OnlineSession`) | One side's view of the match: turns lines into events and the player's actions into lines, and checks everything it's sent |
| `gui/app_online.cpp` | Connects the two to the board and draws the interface |

`OnlineSession` doesn't know what carries its lines. A server that pairs players up and passes lines between them would replace
`NetLink` alone: the rules of a match, the checks and the interface stay as they are. That's the next step towards playing
strangers, or friends without setting up a network.

### Messages

Each message is one line of UTF-8: a word, then `key=value` pairs, separated by spaces. In values, spaces, `%`, `=` and control
characters are written as `%20` and so on. This is version 1 of the protocol.

| Message | From | Meaning |
|---|---|---|
| `hello protocol= name= code=` | guest | The first line on a connection |
| `welcome name=` | host | The code was right |
| `refused why=` | host | It wasn't (`code`), the versions differ (`protocol`), or someone is playing already (`busy`) |
| `game id= variant= start= time= host= moves= ended= white-clock= black-clock=` | host | The whole game: sent after `welcome` and for a rematch. `start` is a FEN or a Tamerlane position, `time` a PGN time control or `-`, `host` the host's color, `moves` the moves so far, and the clocks are in milliseconds |
| `move ply= move= think= clock=` | both | A move, as `e2e4`, `e7e8q`, or king to rook for castling in Chess960. `ply` is how many moves came before it; `think` and `clock` are the time it took and the time left, in milliseconds |
| `resign`, `flag` | both | The sender gives up, or its time has run out |
| `draw-offer plies=`, `draw-yes`, `draw-no` | both | `plies` says which position the offer is about |
| `takeback-ask plies=`, `takeback-yes plies=`, `takeback-no` | both | Back to before the asker's last move |
| `rematch` | both | When both have sent it, the host sends a new `game` |
| `ping` | both | Every four seconds when there's nothing else to say. After 15 seconds of silence the connection counts as lost |
| `bye` | both | The sender is leaving for good |
| `error why=` | both | The other side sent something it never should have; the match is over |

Rules that keep the two sides in step:

- **Nothing is taken on trust.** Every move is checked against the rules, and an illegal one, or one out of turn, ends the
  match with `error`.
- **Messages that cross are ignored** rather than treated as errors: a move sent just as the other side resigned, or an offer
  about a position that's gone.
- **Each side keeps its own clock** and says when its time is up. A changed app could cheat with that.
- **After a lost connection the host's version counts**, except for what the guest did last and the host never heard
  about (a move, resigning, running out of time), which the guest sends again.
- **Limits:** lines up to 64 KB, 1 MB waiting to be sent and 4096 lines waiting to be read. Whoever goes over is cut off. One
  guest at a time.
