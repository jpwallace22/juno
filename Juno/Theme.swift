import SwiftUI
#if canImport(UIKit)
import UIKit
#endif

/// Colours pulled from the van: cream walls, olive/forest cabinets, apricot drawers,
/// teak counter. Night mode = deep forest.
enum Theme {
    static let background = Color(light: 0xF4EEE3, dark: 0x1B2418)
    static let card       = Color(light: 0xFFFBF4, dark: 0x253021)
    static let cardEdge   = Color(light: 0xE3D5BF, dark: 0x34422D)
    static let ink        = Color(light: 0x33261C, dark: 0xF2EBDD)
    static let muted      = Color(light: 0x8C7B68, dark: 0xA3AD97)
    static let track      = Color(light: 0xEADFCD, dark: 0x34422D)

    static let forest  = Color(light: 0x4F6B35, dark: 0x93B26C)   // battery
    static let mustard = Color(light: 0xC98E22, dark: 0xE6B24A)   // solar
    static let apricot = Color(light: 0xE07E45, dark: 0xF19B66)   // heater
    static let glacier = Color(light: 0x3F7186, dark: 0x8DBBCB)   // fridge
    /// The fridge chip, by the hub's state (VanBLE.fridgeState).
    static func fridge(state: String) -> Color { state == "warm" ? rust : (state == "freezing" ? mustard : glacier) }

    static let dusk    = Color(light: 0x6A5D8F, dark: 0xA99BD1)   // Starlink
    static let teak    = Color(light: 0xB37A3C, dark: 0xC99555)
    static let rust    = Color(light: 0xB5442C, dark: 0xE0735A)   // faults / warnings
}

extension Color {
    init(hex: UInt32) {
        self.init(red: Double((hex >> 16) & 0xFF) / 255, green: Double((hex >> 8) & 0xFF) / 255, blue: Double(hex & 0xFF) / 255)
    }

    init(light: UInt32, dark: UInt32) {
        #if os(watchOS)
        self.init(hex: dark)   // the watch is always dark
        #else
        self.init(uiColor: UIColor { traits in
            let h = traits.userInterfaceStyle == .dark ? dark : light
            return UIColor(red: CGFloat((h >> 16) & 0xFF) / 255, green: CGFloat((h >> 8) & 0xFF) / 255,
                           blue: CGFloat(h & 0xFF) / 255, alpha: 1)
        })
        #endif
    }
}
