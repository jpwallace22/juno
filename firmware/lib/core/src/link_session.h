#pragma once
#include <optional>
#include <string>

#include <ArduinoJson.h>

#include "core_time.h"
#include "forecast.h"
#include "sign_in.h"

/// One app client on the hub's Bluetooth link (docs/MESSAGES.md, "Over Bluetooth"): decides what each incoming
/// message does. Until it has signed in, the client gets nothing but a refusal to any `cmd`. Plain C++ with no radio code, so the rules are tested natively; the BLE module does the
/// sending.
namespace hub {

class LinkSession {
public:
    /// `key`: what an app proves it has (sign_in.h). `memory`: where messages are taken apart, if not in ordinary memory.
    explicit LinkSession(std::optional<signin::Key> key, ArduinoJson::Allocator* memory = nullptr)
        : key_(key), memory_(memory) {}

    /// The hub's side of a sign-in.
    struct Hub {
        std::string n;  // 32 random hex digits, new for each message
        Millis up = 0;
        std::string boot;
    };

    /// Leveling on the phone (leveling_session.h), as an app asks for it.
    struct Leveling {
        enum Ask { none, start, resume, stop } ask = none;
        std::string id;  // empty with stop: whichever is on
    };

    /// What to do after one message.
    struct Reply {
        bool welcome = false;                // send `welcome`, then a first `snap`
        bool runCommand = false;             // run it, as `commandId`
        std::string commandId, heater, fan;  // `heater` or `fan`, as sent; the other is empty
        std::optional<Millis> made;          // when, by the hub's uptime; nothing from an older app
        bool letGo = false;                  // it doesn't have the key: disconnect
        std::string settings;                // a settings edit to apply (the message as sent), or empty
        std::string immediate;               // a message to send now (`prove`), or empty
        std::string note;                    // for the console: what happened, or empty
        std::shared_ptr<Forecast> weather;   // the coming days' (Insights), or nothing
        bool weatherPast = false;            // it's days gone by instead
        Leveling leveling;                   // answer it at once, whatever it asks
        long told = -1;                      // the phone showed this problem episode itself (Bluetooth backup), or -1
        std::string toldId;                  // the same by its id, or empty from an older app
    };
    /// One message, as it came: sealed or plain.
    Reply onMessage(const std::string& message, const Hub& hub);
    Reply onMessage(const std::string& message) { return onMessage(message, Hub()); }

    bool authed() const { return authed_; }
    bool live() const { return authed_ && live_; }          // wants snapshots every 5 s
    bool leveling() const { return authed_ && leveling_; }  // wants each leveling reading
    const std::string& client() const { return client_; }
    /// The phone's install of Juno (its push registration), from `hello`; empty for the watch.
    const std::string& install() const { return install_; }

private:
    Reply hello(const std::string& message, JsonDocument& d, const Hub& hub);
    Reply proof(JsonDocument& d);
    void signedIn(JsonDocument& hello);

    std::string client_, install_;
    std::optional<signin::Key> key_;
    ArduinoJson::Allocator* memory_ = nullptr;
    /// Between `hello` and the app's proof: nothing in it is trusted yet.
    struct Proving {
        std::string hello;
        juno::Digest transcript;
    };
    std::optional<Proving> proving_;
    std::optional<signin::Opener> seals_;  // signed in: everything it sends is sealed
    bool authed_ = false, live_ = false, leveling_ = false;
};

}  // namespace hub
