// swift-tools-version: 6.0

import PackageDescription

let package = Package(
    name: "AhoiMobile",
    defaultLocalization: "en",
    platforms: [
        .iOS("26.0"),
    ],
    products: [
        .library(
            name: "AhoiMobileCore",
            targets: ["AhoiMobileCore"]
        ),
        .executable(
            name: "AhoiMobileApp",
            targets: ["AhoiMobileApp"]
        ),
    ],
    dependencies: [
        .package(path: "../../spikes/cloudkit"),
    ],
    targets: [
        .target(
            name: "AhoiMobileCore",
            dependencies: [
                .product(name: "AhoiCloudKitSpike", package: "cloudkit")
            ],
            // MOB-EXT-01 (ADR 0012 §4) is a DEBUG-only diagnostic. SwiftPM cannot
            // condition resources per configuration, so the Xcode project copies
            // it for debug builds only (scripts/copy-extension-spike.sh) and no
            // release bundle carries it.
            exclude: ["WebExtensionSpike"],
            resources: [.process("Resources")]
        ),
        .executableTarget(
            name: "AhoiMobileApp",
            dependencies: ["AhoiMobileCore"]
        ),
        .testTarget(
            name: "AhoiMobileCoreTests",
            dependencies: ["AhoiMobileCore"]
        ),
    ],
    swiftLanguageModes: [.v6]
)
