// swift-tools-version:5.9
// For the tests alone, which run on Linux and on a Mac: see tests/run.sh. The app is built by ../ios/build.sh.
import PackageDescription

let package = Package(
    name: "BitChordWatch",
    targets: [
        .target(name: "WatchModel", path: "model"),
        .testTarget(name: "WatchModelTests", dependencies: ["WatchModel"], path: "tests", exclude: ["run.sh", "samples.m"], resources: [.copy("samples")]),
    ],
    swiftLanguageVersions: [.v5]
)
