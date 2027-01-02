import SwiftUI
#if canImport(UIKit)
import UIKit
#endif

/// Colours pulled from the van: cream walls, olive/forest cabinets, apricot drawers,
/// teak counter. Night mode = deep forest. The tokens are shared with the hub screen (docs/DESIGN.md).
enum Theme {
    // BEGIN tokens: generated from design/tokens.json by `task design`. Edit that file, not this block.
    static let background = Color(light: 0xF4EEE3, dark: 0x1B2418)  // the screen
    static let card = Color(light: 0xFFFBF4, dark: 0x253021)  // cards
    static let cardEdge = Color(light: 0xE3D5BF, dark: 0x34422D)  // card edges, button fills
    static let ink = Color(light: 0x33261C, dark: 0xF2EBDD)  // values
    static let muted = Color(light: 0x8C7B68, dark: 0xA3AD97)  // labels, details
    static let track = Color(light: 0xEADFCD, dark: 0x34422D)  // meter tracks
    static let forest = Color(light: 0x4F6B35, dark: 0x93B26C)  // battery; good
    static let mustard = Color(light: 0xC98E22, dark: 0xE6B24A)  // solar; stale, low
    static let apricot = Color(light: 0xE07E45, dark: 0xF19B66)  // heater, inside
    static let glacier = Color(light: 0x3F7186, dark: 0x8DBBCB)  // fridge
    static let dusk = Color(light: 0x6A5D8F, dark: 0xA99BD1)  // Starlink
    static let teal = Color(light: 0x2E8272, dark: 0x62B8A5)  // roof fan
    static let teak = Color(light: 0xB37A3C, dark: 0xC99555)  // propane
    static let peony = Color(light: 0xA8437C, dark: 0xE592BE)  // the van's locks and engine
    static let rust = Color(light: 0xB5442C, dark: 0xE0735A)  // faults, warnings
    static let batteryFill = Color(light: 0xD8DBCA, dark: 0x36442C)  // the battery card, up to its charge
    static let solarFill = Color(light: 0xF1DFBD, dark: 0x4C4A29)  // today's sun, on the solar card
    static let fridgeFill = Color(light: 0xCDD7D7, dark: 0x3E514A)  // the fridge's day, on its card
    static let propaneFill = Color(light: 0xEBD9C4, dark: 0x4C482D)  // the propane card, up to what's left
    static let lowFill = Color(light: 0xF1DFBD, dark: 0x534F2B)  // a card's fill when it's low
    static let criticalFill = Color(light: 0xEFD3C8, dark: 0x433B2A)  // a card's fill when it's critical
    static let horizon = Color(light: 0xEECCB4, dark: 0x644C33)  // top of the inside's day, fading out

    enum Size {
        static let cardRadius: CGFloat = 20  // card corners
        static let accentEdge: CGFloat = 5  // a card's painted edge
        static let cardGap: CGFloat = 10  // between cards
        static let screenMargin: CGFloat = 12  // hub screen edges
        static let cardPadding: CGFloat = 16  // inside a card
        static let meterHeight: CGFloat = 8  // capsule meters
        static let touchTarget: CGFloat = 64  // smallest control
    }

    /// Each icon's SF Symbol (the hub draws the Lucide icon of the same name).
    enum Icon {
        static let battery = "battery.100.bolt"
        static let solar = "sun.max.fill"
        static let heater = "flame.fill"
        static let inside = "thermometer.medium"
        static let fridge = "refrigerator.fill"
        static let propane = "cylinder.fill"
        static let starlink = "antenna.radiowaves.left.and.right"
        static let air = "wind"
        static let fan = "fan.fill"
        static let online = "checkmark.icloud"
        static let offline = "icloud.slash"
        static let forward = "chevron.right"
        static let back = "chevron.left"
        static let power = "power"
        static let lock = "lock.fill"
        static let unlock = "lock.open.fill"
        static let done = "checkmark"
        static let minus = "minus"
        static let plus = "plus"
        static let warning = "exclamationmark.triangle.fill"
        static let notifications = "bell"
        static let endless = "infinity"
    }

    /// The iPhone app's own.
    enum Phone {
        static let onHeater = Color(light: 0x33261C, dark: 0x1B2418)  // text on a solid heater tile
        static let onFan = Color(light: 0xFFFBF4, dark: 0x1B2418)  // text on a solid fan tile
        static let onSpaceBeam = Color(light: 0xFFFBF4, dark: 0x1B2418)  // text on a solid Space Beam card
        static let onVan = Color(light: 0xFFFBF4, dark: 0x1B2418)  // text on the solid engine button
        static let chosen = Color(light: 0xD5C4A8, dark: 0x4A5A42)  // the widget's button while it's on
        static let rubber = Color(light: 0x2B2C2F, dark: 0x2B2C2F)  // a tire with no blocks (leveling)
        static let outline = Color(light: 0x111214, dark: 0x111214)  // the van's outlines (leveling)
        static let tireEdge = Color(light: 0xA3AD97, dark: 0x5A6852)  // a tire's edge on the card (leveling)
        static let margin: CGFloat = 16  // home screen edges
        static let sheetMargin: CGFloat = 20  // sheet edges
        static let sectionRadius: CGFloat = 16  // a sheet's sections
        static let tileHeight: CGFloat = 148  // heater and fan tiles
        static let stateBoxHeight: CGFloat = 112  // the state at the top of a sheet
        static let barWidth: CGFloat = 12  // the speed or level bar
        static let dot: CGFloat = 8  // the age dot
    }

    /// Text sizes on the iPhone (SF Rounded), at the standard text setting.
    enum PhoneText: CGFloat {
        case display = 124  // inside temperature
        case sheetValue = 64  // a sheet's number
        case control = 52  // the number a control changes
        case sheetInside = 44  // inside, in the state box
        case value = 40  // a card's number
        case sheetState = 36  // the state, in the state box
        case extreme = 34  // a low or high
        case state = 30  // the state, on a tile
        case sheetUnit = 26  // a sheet's unit
        case smallValue = 25  // a small card's number
        case brand = 24  // Juno
        case stateLine = 21  // a tile's larger line
        case sheetTitle = 20  // sheet titles, units, big buttons
        case lead = 17  // Inside; beside a sheet's number
        case line = 16  // a detail line
        case title = 15  // card titles (sentence case), stats
        case detail = 14  // a card's details
        case age = 13  // ages, notes
        case label = 12  // labels
    }

    /// The watch's own colours: it's always dark.
    enum Watch {
        static let chosen = Color(hex: 0x4A5A42)  // the chosen mode, the power button's edge
        static let solarFill = Color(hex: 0x57522C)  // today's sun
        static let fridgeFill = Color(hex: 0x445A54)  // the fridge's day
        static let propaneFill = Color(hex: 0x595032)  // the propane left
        static let lowFill = Color(hex: 0x695E2F)  // the propane left, when it's low
    }

    /// The watch's own text sizes; the rest are the system's text styles.
    enum WatchText: CGFloat {
        case big = 40  // a page's number or word
        case control = 30  // the heater's number, between − and +
        case state = 18  // the heater's or fan's state, on the home page
        case reading = 16  // a small reading, on the home page
        case tileValue = 14  // a fan tile's value
        case detail = 12  // names, details and ages on the home page
        case tileLabel = 11  // a fan tile's label
    }
    // END tokens

    /// A device's colour by its id (the hub's notification groups, tap targets): the cards' tints.
    static func device(_ id: String) -> Color {
        switch id {
        case "battery", "hub": forest
        case "solar": mustard
        case "heater": apricot
        case "fridge": glacier
        case "propane": teak
        case "starlink": dusk
        case "fan": teal
        default: muted  // air
        }
    }

    /// The fridge chip, by the hub's state (Van.fridgeState).
    static func fridge(state: String) -> Color { state == "warm" ? rust : (state == "freezing" ? mustard : glacier) }
}

/// The hub's judgement of a reading (firmware readings.h): what a colour says is never worked out here.
enum HubLevel: String { case good, low, critical }

extension Theme {
    /// Green, amber or red by the hub's level; `good` is the card's own colour, for none too (an older hub).
    static func level(_ l: HubLevel?, good: Color) -> Color {
        switch l {
        case .low: mustard
        case .critical: rust
        default: good
        }
    }
    /// The same for a card's backdrop.
    static func levelFill(_ l: HubLevel?, good: Color, low: Color = lowFill) -> Color {
        switch l {
        case .low: low
        case .critical: criticalFill
        default: good
        }
    }
}

extension Color {
    init(hex: UInt32) {
        self.init(
            red: Double((hex >> 16) & 0xFF) / 255, green: Double((hex >> 8) & 0xFF) / 255,
            blue: Double(hex & 0xFF) / 255)
    }

    init(light: UInt32, dark: UInt32) {
        #if os(watchOS)
        self.init(hex: dark)  // the watch is always dark
        #else
        self.init(
            uiColor: UIColor { traits in
                let h = traits.userInterfaceStyle == .dark ? dark : light
                return UIColor(
                    red: CGFloat((h >> 16) & 0xFF) / 255, green: CGFloat((h >> 8) & 0xFF) / 255,
                    blue: CGFloat(h & 0xFF) / 255, alpha: 1)
            })
        #endif
    }
}
