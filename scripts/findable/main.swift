// Can Juno find the hub? Runs the app's search (Juno/HubBLE.swift scan(): scanForPeripherals filtered to the
// Juno service) from this Mac, near the hub. Exit 0 if found within 12 s, 1 if not. Only listens.
//
//	task hub:check-bluetooth        the service ID is read from the app's source (JunoKit HubProtocol.swift)
//
// Seeing the hub by name isn't enough: on 2026-12-21 it was on air without the ID, and only the apps' search
// showed it.
import CoreBluetooth
import Foundation

guard CommandLine.arguments.count == 2, UUID(uuidString: CommandLine.arguments[1]) != nil else {
    print("usage: findable <service ID>"); exit(2)
}
let service = CBUUID(string: CommandLine.arguments[1])

final class Search: NSObject, CBCentralManagerDelegate {
    var began = Date()
    func centralManagerDidUpdateState(_ c: CBCentralManager) {
        guard c.state == .poweredOn else {
            print("Bluetooth isn't available on this Mac (state \(c.state.rawValue))"); exit(2)
        }
        began = .now
        c.scanForPeripherals(withServices: [service])
        DispatchQueue.main.asyncAfter(deadline: .now() + 12) {
            print("NOT FOUND in 12 s: Juno can't find the hub"); exit(1)
        }
    }
    func centralManager(
        _ c: CBCentralManager, didDiscover p: CBPeripheral, advertisementData a: [String: Any], rssi: NSNumber
    ) {
        let name = a[CBAdvertisementDataLocalNameKey] as? String ?? p.name ?? "(no name)"
        print(String(format: "FOUND \(name) in %.1f s, \(rssi) dBm", Date.now.timeIntervalSince(began))); exit(0)
    }
}
let search = Search()
let central = CBCentralManager(delegate: search, queue: .main)
RunLoop.main.run()
