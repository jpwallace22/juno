// swift-tools-version:5.9
import PackageDescription

let package = Package(
    name: "JunoKit",
    platforms: [.iOS(.v17), .macOS(.v14)],
    products: [.library(name: "JunoKit", targets: ["JunoKit"])],
    targets: [
        .target(name: "JunoKit"),
        .testTarget(name: "JunoKitTests", dependencies: ["JunoKit"], resources: [.copy("Fixtures")]),
    ]
)
