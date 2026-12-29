#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core_time.h"

/// The roof fan (docs/HUB.md, "Roof fan"): what it's doing, and which button to press next to get it where it was
/// asked. The board on the fan only presses buttons and reports what it measures; everything it means is
/// here. No Bluetooth, no clock of its own: the caller passes the time. Tested against a simulated fan
/// (test/test_fan).
namespace hub::fan {

enum class Mode : uint8_t { off, vent, automatic, manual };

/// The fan's own buttons, as wired to the board. `hold` is Auto held past 3 s (thermostat back to 78°F);
/// `lid` is faster and slower together.
enum class Button : uint8_t { none, power, faster, slower, direction, automatic, hold, lid };

struct Press {
    uint32_t number = 0;  // rising; the board reports the last one it finished
    Button button = Button::none;
};

/// What the board measures, about once a second.
struct Report {
    double volts = 0, amps = 0;
    bool autoLight = false;
    uint32_t boot = 0;           // different after every restart of the board
    uint32_t lastPress = 0;      // number of the last press it finished; 0 since its restart
    bool powerCut = false;       // it started because power came back (the fan lost it too: same wires)
    std::optional<double> peak;  // the highest amps lately; nothing from a board that doesn't say
};

/// Current at each speed, measured once (calibrate()). Draw follows the battery's voltage, so it's scaled.
struct Calibration {
    double volts = 0;               // 0: not calibrated
    std::array<double, 11> amps{};  // [1..10]
    bool done() const { return volts > 0; }
    bool running(double v, double a) const;
    /// The speed, or nothing when two speeds are too close to tell apart (or it isn't calibrated).
    std::optional<int> speed(double v, double a) const;
};

/// What someone asked for. A state, never a button press; any combination.
struct Request {
    std::optional<Mode> mode;
    std::optional<int> speed;     // 1-10; starts Manual from Off or Vent
    std::optional<bool> airOut;   // Auto and Manual, with the lid open
    std::optional<bool> lidOpen;  // Manual
    std::optional<int> setTemp;   // °F; Auto
    std::optional<int> timerMin;  // Manual; 0 cancels it
    bool resync = false;
};

/// Which parts a request names, a bit each, for the list of presses (press_list.h).
inline constexpr uint8_t kAllParts = 0x7F;
uint8_t partsOf(const Request& q);

enum class Answer : uint8_t { accepted, nothing, notResponding };

/// What every screen shows.
struct View {
    bool known = false;      // the board has been heard
    bool reachable = false;  // and still is
    Mode mode = Mode::off;
    bool running = false;  // Auto without it: standby
    int speed = 0;         // 0 stopped
    bool lidOpen = false, airOut = true;
    int setTemp = 78;
    int timerLeftS = 0;
    double watts = 0;
    bool busy = false, resyncing = false, calibrating = false;
    std::string note;  // why the last request didn't happen: "no change", "fan not responding"
};

/// What survives a restart of the hub, a power cut included.
struct Saved {
    bool autoOn = false, running = false;
    bool lidOpen = false, airOut = true;
    int speed = 0;
    int lastSpeed = 5;           // Manual starts at this
    int wantedTemp = 78;         // what Auto should aim for
    std::optional<int> fanTemp;  // what the fan's thermostat is on; unknown until first set
    int timerLeftS = 0;
    uint32_t lastNumber = 0;         // press numbers carry on
    Button inFlight = Button::none;  // sent, not yet reported done
    Button ahead = Button::none;     // sent in advance after it (then lastNumber is this one's)
    uint32_t boot = 0;               // the board's last start seen: a power cut meanwhile shows
    Calibration calibration;
};

inline constexpr int kColdest = 29, kWarmest = 99;       // its thermostat, °F
inline constexpr int kTimerEvery = 5, kTimerMost = 240;  // minutes

/// The next timer step from the time left: the next multiple of `by` minutes up (at most kTimerMost), or
/// down (0: off).
int timerStep(int leftS, bool up, int by = kTimerEvery);

class Controller {
public:
    /// `awayS`: how long the hub was off (the timer kept running).
    explicit Controller(const Saved& s = {}, int awayS = 0);

    void report(const Report& r, Millis now);
    Answer request(const Request& q, Millis now);
    Answer calibrate(Millis now);  // about a minute: runs through all ten speeds
    /// The next button to press, or none. Each is given out once; ask again until it says none.
    Press next(Millis now);
    /// The press never reached the board, or it said no (so it certainly didn't happen). `busy`: it already has one.
    void notSent(uint32_t number, Millis now, bool busy = false);
    /// The board said yes to it. Only then is the next one sent before it's done.
    void taken(uint32_t number);
    /// It's heard, but can't be connected to: the request is dropped, as when it isn't heard.
    void cantConnect(Millis now) { giveUp("fan not responding", now); }

    View view(Millis now) const;
    Saved saved(Millis now) const;

private:
    struct Target {
        Mode mode = Mode::off;
        int speed = 5;
        bool airOut = true, lidOpen = false;
    };
    // What the fan is doing, as far as anyone can know: measured, or followed press by press.
    bool auto_ = false, running_ = false, lidOpen_ = false, airOut_ = true;
    int speed_ = 0;
    std::optional<int> fanTemp_;

    Target target_;
    bool busy_ = false;
    int wantedTemp_ = 78, lastSpeed_ = 5;
    std::string note_;
    int tries_ = 0, corrections_ = 0;
    bool speedPressed_ = false;  // since the speed was last checked against the power

    int resync_ = 0;  // steps to go: hold Auto, then off
    struct Calibrating {
        bool on = false;
        int slower = 0, speed = 0;  // presses to go to get to 1; then the speed being measured; 11: all done
        Millis from = 0;
        double volts = 0, amps = 0;
        int n = 0;
        Calibration c;
    } cal_;
    Calibration calibration_;

    // The press under way: sent, then reported done, then (if it can be measured) seen to have worked.
    Press sent_;
    // Faster and slower: one more, sent while that one is under way (a board that can; docs/DEVICES.md, "MaxxFan and its board").
    Press ahead_;
    bool taken_ = false, aheadTaken_ = false;  // the board said yes
    bool takesAhead_ = true;                   // until it says it's busy; asked again after it restarts
    Millis sentAt_ = 0;
    Button check_ = Button::none;
    bool checkStart_ = false;  // the power press was to start it
    Millis checkBy_ = 0;
    Millis readyAt_ = 0, lidBusy_ = 0;
    Millis settleAt_ = 0;                      // its power says nothing about its speed until then
    bool lidSeen_ = false, lidBlind_ = false;  // since the lid was pressed: its motor seen; reports missed
    /// The fan was stopped with its lid wanted open, and the next press opens it (turnsRound).
    struct Stop {
        bool unproven = false;  // nothing has shown yet that it did stop
        bool wasOpen = false;   // so it began to close
        Millis at = 0;          // when its press was sent; 0: none
        bool closing = false;   // it went on closing
    } stop_;
    enum class Seen { notYet, yes, no };
    uint32_t number_ = 0;

    Report last_;
    Millis lastAt_ = 0;
    double ampsBefore_ = 0;  // the report before
    // A draw from standing still, since when: the lid's motor, or the fan started by hand.
    Millis drawSince_ = 0, strongSince_ = 0;
    bool drawSeen_ = false, drawPeaked_ = false;  // its beginning; the lid reaching its end
    uint32_t boot_ = 0;
    // Changes nobody asked for (the keypad) count once they've lasted.
    int odd_ = 0;
    Millis oddSince_ = 0;
    int oddSpeed_ = 0;
    Millis oddSpeedSince_ = 0, stillSince_ = 0;

    bool timerOn_ = false, timerSet_ = false, timerOff_ = false;  // timerOff_: it ran out, turning off
    Millis timerEnd_ = 0, retryAt_ = 0;
    int timerLeft_ = 0;  // until the first call gives the time

    Mode mode() const { return auto_ ? Mode::automatic : running_ ? Mode::manual : lidOpen_ ? Mode::vent : Mode::off; }
    Mode shown() const { return busy_ ? target_.mode : mode(); }
    bool reachable(Millis now) const;
    bool turning() const { return calibration_.running(last_.volts, last_.amps); }
    std::optional<int> measuredSpeed() const;
    bool settled(Millis now) const;
    bool fanStarted(Millis now) const;
    void drew(const Report& r, Millis now);
    void aim();
    void enter(Mode m);
    void clock(Millis now);
    void stopTimer() { timerOn_ = timerOff_ = false; }
    void finished(Button b, Millis now);
    void worked(Button b, Millis now);
    void powerLost();
    void watch(Millis now);
    bool checked(Millis now);
    bool turnsRound(Millis now);
    Seen lidAfterStop();
    void giveUp(const char* why, Millis now);
    Press nextAhead(Millis now);
    Button plan(Millis now);
    Button planCalibration(Millis now);
};

}  // namespace hub::fan
