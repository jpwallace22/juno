#pragma once
#include <string>

/// One app client on the hub's Bluetooth link (docs/MESSAGES.md, "Over Bluetooth"): decides what each incoming
/// message does. Until a `hello` with the right token, the client gets nothing but a refusal to any
/// `cmd`. Plain C++ with no radio code, so the rules are tested natively; the BLE module does the
/// sending.
namespace hub {

class LinkSession {
public:
    explicit LinkSession(std::string appToken) : token_(std::move(appToken)) {}

    /// Leveling on the phone (leveling_session.h), as an app asks for it.
    struct Leveling {
        enum Ask { none, start, resume, stop } ask = none;
        std::string id;  // empty with stop: whichever is on
    };

    /// What to do after one message.
    struct Reply {
        bool welcome = false;                // send `welcome`, then a first `snap`
        bool runCommand = false;             // run it, then send `ack` with `commandId`
        std::string commandId, heater, fan;  // `heater` or `fan`, as sent; the other is empty
        std::string settings;                // a settings edit to apply (the message as sent), or empty
        std::string immediate;               // a message to send now (e.g. a refused `cmd`'s ack), or empty
        std::string note;                    // for the console: what happened, or empty
        Leveling leveling;                   // answer it at once, whatever it asks
        long told = -1;                      // the phone showed this problem episode itself (Bluetooth backup), or -1
        std::string toldId;                  // the same by its id, or empty from an older app
    };
    Reply onMessage(const std::string& json);

    bool authed() const { return authed_; }
    bool live() const { return authed_ && live_; }          // wants snapshots every 5 s
    bool leveling() const { return authed_ && leveling_; }  // wants each leveling reading
    const std::string& client() const { return client_; }
    /// The phone's install of Juno (its push registration), from `hello`; empty for the watch.
    const std::string& install() const { return install_; }

private:
    std::string token_, client_, install_;
    bool authed_ = false, live_ = false, leveling_ = false;
};

}  // namespace hub
