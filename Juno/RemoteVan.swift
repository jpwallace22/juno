import Foundation
import Network
import Observation
#if canImport(JunoKit)
import JunoKit
#endif

/// Juno's connection to the Juno server (docs/MESSAGES.md). Two jobs:
/// - Hub status: asks `/snapshot` once a minute while Juno is open (a few KB), anywhere.
/// - Live view: while HubLink wants it, keeps a WebSocket open so the hub streams snapshots and commands can go
///   through it.
@Observable
final class RemoteVan {
    /// nil until the server has answered once.
    private(set) var hubOnline: Bool?
    private(set) var lastSeen: Date?
    private(set) var health: HubHealth?
    /// The hub's last 24 hours (the cards' sparklines, lows and highs), over Bluetooth or the server.
    private(set) var day: HubDay?
    /// Whether the live WebSocket is open.
    private(set) var live = false {
        didSet { if live != oldValue { onChange?() } }
    }
    /// Whether the hub is on the other end of it (`hubOnline` counts Bluetooth too).
    @ObservationIgnored private var hub = HubSession.Way(.none)
    @ObservationIgnored let route = ServerRoute()
    /// Last time the server answered at all (nil = couldn't reach it).
    private(set) var reachedServer: Date?

    /// The hub's notification catalogue and which are switched off (its settings), for the Hub sheet.
    private(set) var problemKinds: [ProblemKind] = []
    private(set) var notifyOff: Set<String> = []
    @ObservationIgnored private var hubSettings: HubSettings?  // as last sent

    /// Sends a settings edit to the hub, by whichever way is up (set by JunoApp).
    @ObservationIgnored var sendSettings: (([String: Any]) -> Void)?

    @ObservationIgnored var onSnapshot: ((VanSnapshot, Date, _ written: Int64?) -> Void)?
    @ObservationIgnored var onRefused: ((PressRefused) -> Void)?
    /// The live view opened or closed (HubLink picks the way).
    @ObservationIgnored var onChange: (() -> Void)?

    @ObservationIgnored private let demo: Bool
    @ObservationIgnored private var refreshTask: Task<Void, Never>?
    @ObservationIgnored private var socket: URLSessionWebSocketTask?
    @ObservationIgnored private var quiet = QuietCheck()
    /// When the live view was first wanted, for the log: how long opening it took.
    @ObservationIgnored private var wantedSince: Date?
    @ObservationIgnored private var network: NWPathMonitor?
    @ObservationIgnored private var networkName: String?
    @ObservationIgnored private var refreshFailure: String?
    /// The live view failed to open: logged once, until it does (it's tried every couple of seconds).
    @ObservationIgnored private var cantOpen = false
    private static let refreshEvery: Duration = .seconds(60)

    private let session: URLSession = {
        let c = URLSessionConfiguration.default
        c.timeoutIntervalForRequest = 15
        c.waitsForConnectivity = false
        return URLSession(configuration: c)
    }()

    /// Simulator uses demo data unless launched with `-liveHub` (with `-demoEmpty`, that's Juno away
    /// from the van, reading the real hub through the real server).
    static var useDemo: Bool { Van.useDemo }

    init(demo: Bool = RemoteVan.useDemo) {
        self.demo = demo
        if demo { applyDemo() }
    }

    // MARK: Lifecycle

    func start() {
        guard !demo, refreshTask == nil else { return }
        cantOpen = false
        refreshTask = Task { [weak self] in
            while !Task.isCancelled {
                await self?.refresh()
                try? await Task.sleep(for: Self.refreshEvery)
            }
        }
        watchNetwork()
    }

    func stop() {
        refreshTask?.cancel()
        refreshTask = nil
        network?.cancel()
        network = nil
        networkName = nil
        setLive(false)
    }

    /// Opens or closes the live view; called every couple of seconds, which is also how a failed one is tried again.
    /// The hub stops streaming ~30 s after the last Juno leaves.
    func setLive(_ on: Bool) {
        guard !demo else { return }
        if on, socket == nil, refreshTask != nil { connect() }
        if !on {
            wantedSince = nil
            close()
        }
    }

    private func close() {
        guard let s = socket else { return }
        socket = nil
        hub = .init(.none)
        s.cancel(with: .normalClosure, reason: nil)
        live = false  // last: onChange may open a new one
    }

    /// Notices a live view that only looks open, and opens a new one. Called every couple of seconds.
    func check() {
        guard let task = socket else { return }
        switch quiet.check() {
        case .fine: break
        case .ask:
            task.sendPing { [weak self] error in
                DispatchQueue.main.async {
                    if error == nil, let self, self.socket === task { self.quiet.heard() }
                }
            }
        case .dead:
            // One that never opened is what having no internet looks like: not news.
            if live { Log.info("server: live view went quiet, opening it again") } else { cantOpen = true }
            close()  // HubLink's next update opens a new one
        }
    }

    /// From Wi-Fi to mobile data or back, the old connection may be dead: ask it at once.
    private func watchNetwork() {
        let monitor = NWPathMonitor()
        network = monitor
        monitor.pathUpdateHandler = { [weak self] path in
            let name = path.status == .satisfied ? path.availableInterfaces.first?.name : nil
            DispatchQueue.main.async {
                guard let self, self.network === monitor, let name else { return }
                defer { self.networkName = name }
                guard let before = self.networkName, before != name else { return }
                self.quiet.networkChanged()
                self.check()
            }
        }
        monitor.start(queue: .global(qos: .utility))
    }

    /// Edits the hub's settings through the server (merged into the hub's copy, then sent to the hub).
    func putSettings(_ fields: [String: Any]) {
        guard !demo, let body = try? JSONSerialization.data(withJSONObject: fields) else { return }
        var r = request("/settings")
        r.httpMethod = "PUT"
        r.httpBody = body
        carryOut(r)
    }

    /// A JSON POST to the server, fire and forget (push registration, "seen").
    func post(_ path: String, _ body: [String: Any]) {
        guard !demo, let data = try? JSONSerialization.data(withJSONObject: body) else { return }
        var r = request(path)
        r.httpMethod = "POST"
        r.setValue("application/json", forHTTPHeaderField: "Content-Type")
        r.httpBody = data
        carryOut(r)
    }

    /// Nobody waits for these; one that fails is logged.
    private func carryOut(_ r: URLRequest) {
        session.dataTask(with: r) { _, response, error in
            let what = "server: \(r.httpMethod ?? "GET") \(r.url?.path() ?? "?")"
            if let error {
                let text = "\(what) didn't get there: \(error.localizedDescription)"
                // No internet is normal, but a setting that wasn't saved is news.
                return r.httpMethod == "PUT" ? Log.warn(text) : Log.note(text)
            }
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            if !(200..<300).contains(status) { Log.warn("\(what) failed: status \(status)") }
        }.resume()
    }

    /// The way to the hub through the server.
    var way: HubSession.Way { live ? hub : .init(cantOpen || refreshTask == nil ? .none : .opening) }

    /// Sends a command on the live view; false if that isn't open, or the server's clock isn't known yet.
    func send(_ command: any HubCommand, id: String, made: Int64) -> Bool {
        guard live, let socket, let made = route.clock.theirs(made),
            let message = try? command.message(id: id, made: made), let text = String(data: message, encoding: .utf8)
        else { return false }
        socket.send(.string(text)) { error in
            guard let error else { return }
            Log.warn(CommandLog.line(id, "didn't get to the server: \(error.localizedDescription)"))
        }
        return true
    }

    /// A command with no live view to send it on, refused by the reply if it can't be passed on.
    func press(_ command: any HubCommand, id: String, made: Int64) {
        Task { @MainActor in if let r = await route.press(command, id: id, made: made) { onRefused?(r) } }
    }

    // MARK: Server

    private func request(_ path: String) -> URLRequest { ServerRoute.request(path) }

    /// The server's copy. `watching`: and the hub is to go on speaking, which the live view asks for by itself.
    @MainActor
    @discardableResult
    func refresh(watching: Bool = false) async -> ServerSnapshot? {
        guard !demo else { return nil }
        do {
            let s = try await route.snapshot(watching: watching)
            reachedServer = .now
            refreshFailure = nil
            Log.flush()
            if !live { hubOnline = s.hubOnline }
            lastSeen = s.lastSeen.map { Date(timeIntervalSince1970: $0) } ?? lastSeen
            if let h = s.health { health = h }
            if let snap = s.snapshot, let at = s.at {
                onSnapshot?(snap, Date(timeIntervalSince1970: at), route.written(snap.presses))
            }
            if problemKinds.isEmpty { await fetchProblemKinds() }
            return s
        } catch let error as ServerRoute.Failure {
            refreshFailed(error.localizedDescription)
        } catch let error as DecodingError {
            refreshFailed("can't read its answer: \(error)")
        } catch {
            // No internet: keep what we had; the hub card shows how old it is.
            Log.note("server: not reached (\(error.localizedDescription))")
        }
        return nil
    }

    /// The hub's word from now on, through the server: its copy can be 15 min old, but the hub speaks up when someone is watching.
    /// What there is if it's offline, or slower than this.
    @MainActor
    func freshen(within most: Duration = .seconds(6)) async {
        let deadline = ContinuousClock.now + most
        var asked: Double?
        while let s = await refresh(watching: true), s.hubOnline, ContinuousClock.now < deadline {
            guard let now = s.now.map({ Double($0) / 1000 }) else { return }
            asked = asked ?? now
            if let at = s.at, at >= asked! - 2 { return }
            try? await Task.sleep(for: .seconds(1))
        }
    }

    /// Today's lows and highs, from the server's copy: they come by themselves only over Bluetooth and the live view.
    @MainActor
    func fetchDay() async {
        guard !demo else { return }
        do { day = try await route.get("/day") } catch {
            Log.info("server: /day failed: \(error.localizedDescription)")
        }
    }

    /// The server answered, but not with a snapshot: logged once, not every minute.
    private func refreshFailed(_ why: String) {
        if why != refreshFailure { Log.warn("server: /snapshot failed: \(why)") }
        refreshFailure = why
    }

    /// The catalogue from the server's copy, when neither the hub nor the live view has sent it yet.
    @MainActor
    private func fetchProblemKinds() async {
        struct Problems: Decodable { var kinds: [ProblemKind] }
        guard let (data, response) = try? await session.data(for: request("/problems")),
            (response as? HTTPURLResponse)?.statusCode == 200,
            let p = try? JSONDecoder().decode(Problems.self, from: data), !p.kinds.isEmpty
        else { return }
        problemKinds = p.kinds
    }

    /// A notification switched on or off: shown at once, saved in the hub's settings, and confirmed when they come back.
    func setNotify(_ key: String, on: Bool) {
        if on { notifyOff.remove(key) } else { notifyOff.insert(key) }
        sendSettings?(HubSettings.switching(key, on: on, off: notifyOff, last: hubSettings))
    }

    /// Sends a test notification to every phone (the server's).
    func sendTestNotification() { post("/notify/test", [:]) }

    private func connect() {
        var r = request("/app")
        r.url = URL(string: Secrets.serverURL.replacingOccurrences(of: "https://", with: "wss://") + "/app")
        let task = session.webSocketTask(with: r)
        socket = task
        quiet = QuietCheck()
        wantedSince = wantedSince ?? .now
        task.resume()
        receive(on: task)
    }

    private func receive(on task: URLSessionWebSocketTask) {
        task.receive { [weak self] result in
            DispatchQueue.main.async {
                guard let self, self.socket === task else { return }
                switch result {
                case .success(let message):
                    self.quiet.heard()
                    self.reachedServer = .now
                    self.cantOpen = false
                    if !self.live, let since = self.wantedSince {
                        Log.info(
                            String(format: "server: live view open after %.1f s", Date.now.timeIntervalSince(since)))
                        self.wantedSince = nil
                    }
                    switch message {
                    case .string(let text): self.receivedLive(ServerMessage.decode(Data(text.utf8)))
                    case .data(let data): self.receivedLive(ServerMessage.decode(data))
                    @unknown default: break
                    }
                    guard self.socket === task else { return }
                    self.live = true  // after its first message, which says whether the hub is there
                    self.receive(on: task)
                case .failure(let error):
                    if self.live {
                        Log.info("server: live view closed (\(error.localizedDescription))")
                    } else if !self.cantOpen {
                        self.cantOpen = true
                        Log.info("server: live view didn't open (\(error.localizedDescription))")
                    }
                    self.close()
                }
            }
        }
    }

    /// A message on the live view, which also tells whether the hub is on the other end.
    private func receivedLive(_ m: ServerMessage) {
        switch m {
        case .state(_, _, _, let online, _, let heard): hub = heard.way(online: online)
        case .hub(let online, _): hub = online ? .init(.up, asked: .now) : .init(.none)
        case .snap: hub = .init(.up, heard: .now, asked: hub.asked ?? .now)
        case .refused(let r) where r.why == "van-offline": hub = .init(.none)
        default: break
        }
        receive(m)
    }

    /// A message from the hub: through the server's live view, or straight from the hub over
    /// Bluetooth (`over`), which speaks the same messages.
    func receive(_ m: ServerMessage, over: HubBLE? = nil) {
        switch m {
        case let .state(snapshot, at, lastSeen, hubOnline, health, _):
            self.hubOnline = hubOnline
            if let lastSeen { self.lastSeen = lastSeen }
            if let health { self.health = health }
            if let snapshot, let at { onSnapshot?(snapshot, at, route.written(snapshot.presses)) }
        case let .snap(at, snapshot, health):
            hubOnline = true
            lastSeen = at
            if let health { self.health = health }
            onSnapshot?(snapshot, at, over.map { $0.written(snapshot.presses) } ?? route.written(snapshot.presses))
        case let .hub(online, lastSeen):
            hubOnline = online
            if let lastSeen { self.lastSeen = lastSeen }
        case .refused(let r):
            if let s = r.lastSeen { lastSeen = s }
            if r.why == "van-offline" { hubOnline = false }
            onRefused?(r)
        case .settings(let s):
            hubSettings = s
            notifyOff = Set((s.notify ?? [:]).filter { !$0.value }.keys)
        case .problemKinds(let k):
            problemKinds = k
        case let .problems(boot, changes):  // from the hub over Bluetooth, Starlink off
            Task { @MainActor in for c in changes { Notifications.shared.showLocally(boot: boot, c) } }
        case .day(let d):
            day = d
        case .other:
            break
        }
    }

    // MARK: Demo (simulator screenshots)

    private func applyDemo() {
        // The hub's catalogue, as it sends it (firmware problem_catalog.cpp), one switched off.
        let k = { (key: String, group: String, groupTitle: String, name: String) in
            ProblemKind(
                key: key, title: groupTitle, level: "normal", tap: group, group: group, groupTitle: groupTitle,
                name: name)
        }
        problemKinds = [
            k("battery-critical", "battery", "Battery", "Critical"), k("battery-low", "battery", "Battery", "Low"),
            k("battery-not-full", "battery", "Battery", "Not full in 3 days"),
            k("silent-battery", "battery", "Battery", "Not heard"),
            k("heater-co", "heater", "Heater", "CO fault"), k("heater-fault", "heater", "Heater", "Fault"),
            k("silent-heater", "heater", "Heater", "Not heard"), k("fridge-warm", "fridge", "Fridge", "Warm"),
            k("silent-fridge", "fridge", "Fridge", "Sensor not heard"), k("propane-low", "propane", "Propane", "Low"),
            k("silent-propane", "propane", "Propane", "Sensor not heard"),
            k("silent-solar", "solar", "Solar", "Not heard"),
            k("air-bad", "air", "Air", "Bad"), k("van-cold", "air", "Air", "Cold"),
            k("silent-fan", "fan", "Fan", "Not heard"),
            k("starlink-on-long", "starlink", "Space Beam", "On for 24 h"),
            k("starlink-sign-in", "starlink", "Space Beam", "Sign-in expired"), k("hub-crash", "hub", "Hub", "Crashed"),
        ]
        notifyOff = ["silent-propane"]
        hubOnline = Van.demoScenario == .live
        lastSeen = Van.demoScenario == .live ? .now - 4 : Van.demoScenario == .stale ? .now - 7200 : nil
        reachedServer = .now
        live = true
        guard Van.demoScenario != .empty else { return }
        // A day like a sunny one in the van: charged by mid-morning, warm in the afternoon.
        func wave(_ f: (Double) -> Double) -> [Double?] { (0..<48).map { $0 < 6 ? nil : f(Double($0) / 47) } }
        var fanSpeeds = [Double?](repeating: 0, count: 48)
        for (part, speed) in [(13...16, 4.0), (24...26, 5), (27...33, 8), (34...37, 5), (43...47, 3)] {
            for i in part { fanSpeeds[i] = speed }
        }
        day = HubDay(
            battery: .init(p: wave { 70 + 29 * min(1, max(0, ($0 - 0.35) * 3)) }, lo: 70, hi: 99),
            inside: .init(p: wave { 60 + 14 * sin(.pi * $0) }, lo: 60, hi: 74),
            solar: .init(p: wave { max(0, 200 * sin(.pi * ($0 - 0.25) * 2)) }, lo: 0, hi: 200),
            fridge: .init(p: wave { 37 + 1.5 * sin(9 * $0) }, lo: 35, hi: 39),
            air: .init(p: wave { $0 < 0.4 ? 700 + 1600 * $0 : max(650, 1340 - 2200 * ($0 - 0.4)) }, lo: 650, hi: 1340),
            fan: .init(p: fanSpeeds, lo: 0, hi: 8), usage: SpaceBeam.demoDays)
        var h = HubHealth()
        h.fw = "0.5.0"; h.up = 3 * 3600 + 12 * 60; h.reset = "power on"; h.confirmed = true
        h.heapKB = 103; h.heapLowKB = 72; h.psramKB = 7661; h.chipC = 52
        h.history = 192; h.wifi = -62
        h.rssi = ["battery": -70, "solar": -59, "heater": -68, "propane": -67, "fridge": -63]
        health = h
    }
}
