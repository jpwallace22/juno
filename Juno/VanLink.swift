import Foundation

#if canImport(JunoKit)
import JunoKit
#endif

/// The way to the van's locks and engine: the server's `/van`, over HTTPS only, whatever way the hub is reached. The
/// one place that names the van's token (`task lint:rules`): the app token goes over Bluetooth, and this one mustn't.
///
/// So far a trial: does the server's first line arrive at once, or does something on the way hold it back until the
/// last? `try` works nothing, and the server takes nothing else.
enum VanLink {
    private static let session: URLSession = {
        let c = URLSessionConfiguration.default
        c.timeoutIntervalForRequest = 100  // since the last thing heard
        c.waitsForConnectivity = false
        return URLSession(configuration: c)
    }()

    static func trial() async {
        guard !Van.useDemo else { return }
        let id = UUID().uuidString
        var r = URLRequest(url: URL(string: Secrets.serverURL + "/van")!)
        r.httpMethod = "POST"
        r.setValue("Bearer \(Secrets.serverVanToken)", forHTTPHeaderField: "Authorization")
        r.httpBody = try? JSONEncoder().encode(["id": id, "do": "try"])
        let start = ContinuousClock.now
        Log.info(CommandLog.line(id, "van trial sent to the server"))
        do {
            let (bytes, response) = try await session.bytes(for: r)
            let status = (response as? HTTPURLResponse)?.statusCode ?? 0
            guard status == 200 else {
                return Log.warn(CommandLog.line(id, "van trial failed: status \(status)"))
            }
            var n = 0
            for try await _ in bytes.lines {
                n += 1
                let after = (ContinuousClock.now - start) / .seconds(1)
                Log.info(CommandLog.line(id, "van trial: line \(n) after \(String(format: "%.1f", after)) s"))
            }
        } catch {
            Log.warn(CommandLog.line(id, "van trial failed: \(error.localizedDescription)"))
        }
    }
}
