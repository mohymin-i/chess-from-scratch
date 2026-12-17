// Motion shared by the whole interface: durations and easing curves defined once, so every animation feels like part
// of the same app, plus the timing logic of the widgets that move. Kept free of graphics code so the unit tests cover
// it on every platform.
//
// Motion only decorates a change: what the player chose takes effect at once, and nothing waits for an animation.
// So turning it off (the "Reduce motion" setting) is always safe: every animation can jump straight to its end.
#ifndef CHESS_FROM_SCRATCH_MOTION_H
#define CHESS_FROM_SCRATCH_MOTION_H

namespace motion {

// Durations in seconds.
constexpr float FAST = 0.14f;   // small changes: a piece sliding, a fill emptying
constexpr float NORMAL = 0.22f;
constexpr float SLOW = 0.38f;   // things that travel and settle: a highlight gliding to a new choice
constexpr float SHIMMER = 1.2f; // one sweep of the sheen across a loading placeholder, over and over
constexpr float STAGGER = 0.025f; // between one item of a list and the next as they appear one after another

// Easings map progress from 0 to 1 onto how far along the motion looks.
// Quick start, gentle stop: for things appearing, fading or sliding.
float easeOut(float t);
// Overshoots by about a tenth, then settles: for things that snap into place.
float spring(float t);

// Something that appeared `age` seconds ago, such as a notification or a dialog: it fades in over FAST, and with
// motion on it also moves the last few pixels into place over NORMAL. `offset` is how much of that distance is left,
// from 1 down to 0; the caller picks the distance and the direction.
struct Entrance {
    float alpha = 1;
    float offset = 0;
    bool done() const { return alpha >= 1 && offset <= 0; }
};
Entrance entrance(double age, bool animate = true);

// Something that pops up to announce itself, such as the card at the end of a game: it fades in over FAST and, with
// motion on, grows from a little smaller than full size, springing just past it before it settles (SLOW).
struct Pop {
    float alpha = 1;
    float scale = 1;
    bool done() const { return alpha >= 1 && scale == 1; }
};
Pop pop(double age, bool animate = true);

// How far across the loading sheen is at `now`, from 0 to 1, starting again every SHIMMER seconds.
float shimmer(double now);

} // namespace motion

struct GlideRect {
    float x = 0;
    float y = 0;
    float w = 0;
    float h = 0;
    bool operator==(const GlideRect&) const = default;
};

// A highlight that glides to the chosen option, as in a segmented control: give it the chosen option's rectangle each
// frame. The first time, it appears in place. When the choice changes, it moves over from wherever it was drawn
// (even part-way through an earlier glide). When the same option only moves, say because the side bar was resized, it
// follows straight away.
class Glide {
public:
    // Spring (SLOW) for short hops between neighbours, such as chips and tabs. Ease-out (NORMAL), where the highlight
    // can travel far, such as down a list: a spring overshoots by a tenth of the distance.
    enum class Curve { Spring, EaseOut };
    explicit Glide(Curve curve = Curve::Spring) : curve_(curve) {}

    // Where to draw the highlight at time `now` (seconds) for `option`, whose own rectangle is `target`. With
    // `animate` false it jumps there.
    GlideRect update(int option, GlideRect target, double now, bool animate = true);
    // Still on its way: keep drawing frames.
    bool moving(double now) const;
    // Forget where it was, so it appears in place next time: for while nothing is chosen, or it isn't shown.
    void reset() { placed_ = false; }

private:
    float seconds() const { return curve_ == Curve::Spring ? motion::SLOW : motion::NORMAL; }
    float progress(double now) const;
    GlideRect at(double now) const;

    Curve curve_;
    bool placed_ = false;
    int option_ = -1;
    GlideRect from_;
    GlideRect to_;
    double start_ = 0;
};

// Hold to confirm, for actions that can't be undone: the action happens only once the button has been held for
// HOLD_SECONDS, which a timer decides, not the fill animation. Letting go (or sliding off the button) before then
// does nothing except empty the fill and show a hint saying the button must be held.
class HoldToConfirm {
public:
    static constexpr double HOLD_SECONDS = 0.8;
    static constexpr double HINT_SECONDS = 2.0;

    // Call once a frame with whether the button is pressed right now. True on the one frame the hold completes;
    // holding on afterwards doesn't act again.
    bool update(bool held, double now);
    // How full the button is, from 0 to 1: rising steadily while held, emptying quickly after an early release.
    float fill(double now) const;
    bool hintVisible(double now) const { return now < hintUntil_; }
    // The fill is still moving: keep drawing frames.
    bool animating(double now) const;

private:
    bool pressed_ = false;
    bool confirmed_ = false;   // this press already acted
    double pressStart_ = 0;
    double heldUntil_ = 0;     // the last frame it was held
    double lastUpdate_ = -1e9;
    float releasedFill_ = 0;   // how full it was when let go early
    double releasedAt_ = -1e9;
    double hintUntil_ = -1e9;
};

// A point on a spring that follows a target, for something that leans towards the mouse: it trails a little behind
// and settles with a slight wobble. Step it every frame with the frame's time; a long frame (say after the app slept)
// is cut short, so it never jumps.
class Follow {
public:
    void update(float targetX, float targetY, float dt);
    float x() const { return x_; }
    float y() const { return y_; }
    // At rest on its target: no need for more frames.
    bool settled() const;

private:
    float x_ = 0;
    float y_ = 0;
    float vx_ = 0;
    float vy_ = 0;
    float tx_ = 0;
    float ty_ = 0;
};

// A checkbox's tick and fill: ticking makes the box turn to the accent color and the tick spring in; unticking
// shrinks it away, quicker. Feed it the value every frame, so a change made elsewhere (say restoring the default
// settings) animates too. The first value it sees is drawn as it is.
class CheckMark {
public:
    void update(bool checked, double now, bool animate = true);
    // How big the tick is: 0 for none, 1 for full size, a little more while springing past it.
    float scale(double now) const;
    // How far the box has turned from its unchecked color to its checked one, 0 to 1.
    float fill(double now) const;
    bool animating(double now) const { return now - changedAt_ < motion::NORMAL; }

private:
    bool seen_ = false;
    bool checked_ = false;
    double changedAt_ = -1e9;
};

#endif // CHESS_FROM_SCRATCH_MOTION_H
