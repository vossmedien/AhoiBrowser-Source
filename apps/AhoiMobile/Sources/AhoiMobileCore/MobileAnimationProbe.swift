#if DEBUG
import ObjectiveC
import OSLog
import QuartzCore
import UIKit

/// DEBUG-only diagnostic for the UI suite's idle waits (#51).
///
/// Before each action XCUITest waits until the app reports that no UIKit
/// animation is in progress. XCTest counts that itself: it wraps
/// `UIViewAnimationState`'s `animationDidStart:` and
/// `animationDidStop:finished:` (XCTAutomationSupport,
/// `XCTAnimationsIdleNotifier`). A UIKit animation that starts and never
/// stops keeps the count above zero, and every later action of the journey
/// waits 60 s. With `-AhoiDebugAnimationProbe` the app keeps the same count
/// and logs each animation still open after `persistence` seconds, with its
/// key path and, when its layer is still in a window, the owning views.
/// Collect with `log show --predicate 'category == "AnimationProbe"'`.
public final class MobileAnimationProbe: @unchecked Sendable {
    public static let launchArgument = "-AhoiDebugAnimationProbe"
    static let logger = Logger(
        subsystem: "example.ahoibrowser.AhoiBrowser",
        category: "AnimationProbe"
    )
    private static let shared = MobileAnimationProbe()
    private static let persistence: TimeInterval = 6

    private struct Open {
        var count: Int
        let since: Date
        var animations: [String]
        var reported = false
    }

    /// Return addresses at the first `addAnimation:forKey:` per animation-state
    /// delegate: the add runs synchronously in the code that creates the
    /// animation. Symbolized only when an animation is reported.
    private var origins: [ObjectIdentifier: [NSNumber]] = [:]
    /// The layers each animation state animates, held weakly, to say where an
    /// animation runs once its layers have left every window.
    private var layers: [ObjectIdentifier: NSHashTable<CALayer>] = [:]
    /// Where each state's animations were added, described at the time.
    private var places: [ObjectIdentifier: [String]] = [:]
    private static let stateClass: AnyClass? = NSClassFromString("UIViewAnimationState")

    private let lock = NSLock()
    private var open: [ObjectIdentifier: Open] = [:]
    private var states: [ObjectIdentifier: AnyObject] = [:]
    private var timer: Timer?

    @MainActor
    public static func startIfRequested(
        arguments: [String] = ProcessInfo.processInfo.arguments
    ) {
        guard shared.timer == nil, arguments.contains(launchArgument) else { return }
        guard installHooks() else {
            logger.error("animation probe: UIViewAnimationState hooks unavailable")
            return
        }
        shared.timer = Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { _ in
            MainActor.assumeIsolated { shared.sample() }
        }
        logger.log("animation probe started")
    }

    private static func installHooks() -> Bool {
        guard let stateClass = NSClassFromString("UIViewAnimationState") else { return false }
        let startSelector = NSSelectorFromString("animationDidStart:")
        let stopSelector = NSSelectorFromString("animationDidStop:finished:")
        guard let start = class_getInstanceMethod(stateClass, startSelector),
              let stop = class_getInstanceMethod(stateClass, stopSelector) else { return false }
        typealias StartIMP = @convention(c) (AnyObject, Selector, CAAnimation?) -> Void
        typealias StopIMP = @convention(c) (AnyObject, Selector, CAAnimation?, Bool) -> Void
        let originalStart = unsafeBitCast(method_getImplementation(start), to: StartIMP.self)
        let originalStop = unsafeBitCast(method_getImplementation(stop), to: StopIMP.self)
        let startBlock: @convention(block) (AnyObject, CAAnimation?) -> Void = { state, animation in
            shared.didStart(state, animation)
            originalStart(state, startSelector, animation)
        }
        let stopBlock: @convention(block) (AnyObject, CAAnimation?, Bool) -> Void = { state, animation, finished in
            shared.didStop(state)
            originalStop(state, stopSelector, animation, finished)
        }
        method_setImplementation(start, imp_implementationWithBlock(startBlock))
        method_setImplementation(stop, imp_implementationWithBlock(stopBlock))
        hookAddAnimation()
        return true
    }

    /// Symbol names for recorded return addresses (dladdr, no allocation-heavy
    /// symbolication on the hot path).
    private static func symbolize(_ addresses: [NSNumber]) -> String {
        addresses.prefix(45).map { number -> String in
            var info = Dl_info()
            guard let pointer = UnsafeRawPointer(bitPattern: number.uintValue),
                  dladdr(pointer, &info) != 0, let name = info.dli_sname else { return "?" }
            return String(cString: name)
        }.joined(separator: " <- ")
    }

    private static func hookAddAnimation() {
        let selector = #selector(CALayer.add(_:forKey:))
        guard let method = class_getInstanceMethod(CALayer.self, selector) else { return }
        typealias AddIMP = @convention(c) (AnyObject, Selector, CAAnimation, NSString?) -> Void
        let original = unsafeBitCast(method_getImplementation(method), to: AddIMP.self)
        let block: @convention(block) (AnyObject, CAAnimation, NSString?) -> Void = { layer, animation, key in
            if let delegate = animation.delegate, let stateClass,
               (delegate as AnyObject).isKind(of: stateClass) {
                let id = ObjectIdentifier(delegate as AnyObject)
                shared.lock.lock()
                if shared.origins[id] == nil {
                    shared.origins[id] = Array(Thread.callStackReturnAddresses.dropFirst(1))
                }
                if shared.origins.count > 400 { shared.origins.removeAll() }
                let table = shared.layers[id] ?? NSHashTable<CALayer>.weakObjects()
                if let layer = layer as? CALayer { table.add(layer) }
                shared.layers[id] = table
                if shared.layers.count > 400 { shared.layers.removeAll() }
                if let layer = layer as? CALayer, (shared.places[id]?.count ?? 0) < 4, Thread.isMainThread {
                    nonisolated(unsafe) let added = layer
                    let place = MainActor.assumeIsolated { describe(detached: added) }
                    shared.places[id, default: []].append("\(key ?? "-" as NSString) \(place)")
                    if place.contains("DropShadow") {
                        let line = "shadow animation added \(id) \(key ?? "-" as NSString) \(place)"
                        logger.log("\(line, privacy: .public)")
                    }
                }
                if shared.places.count > 400 { shared.places.removeAll() }
                shared.lock.unlock()
            }
            original(layer, selector, animation, key)
        }
        method_setImplementation(method, imp_implementationWithBlock(block))
    }

    private func didStart(_ state: AnyObject, _ animation: CAAnimation?) {
        let id = ObjectIdentifier(state)
        lock.lock(); defer { lock.unlock() }
        var entry = open[id] ?? Open(count: 0, since: Date(), animations: [])
        entry.count += 1
        if entry.animations.count < 6 { entry.animations.append(Self.describe(animation)) }
        open[id] = entry
        states[id] = state
    }

    private func didStop(_ state: AnyObject) {
        let id = ObjectIdentifier(state)
        lock.lock(); defer { lock.unlock() }
        guard var entry = open[id] else { return }
        entry.count -= 1
        if entry.count <= 0 {
            if entry.reported {
                Self.logger.log(
                    "open UIKit animation \(String(describing: id), privacy: .public) stopped after \(Int(Date().timeIntervalSince(entry.since)), privacy: .public)s"
                )
            }
            open[id] = nil
            states[id] = nil
            origins[id] = nil
            layers[id] = nil
            places[id] = nil
        } else {
            open[id] = entry
        }
    }

    @MainActor
    private func sample() {
        let now = Date()
        var due: [(ObjectIdentifier, Open, AnyObject, String, [CALayer], [String])] = []
        lock.lock()
        for (id, entry) in open where !entry.reported
            && now.timeIntervalSince(entry.since) >= Self.persistence {
            open[id]?.reported = true
            if let state = states[id] {
                let animated = layers[id]?.allObjects ?? []
                due.append((id, entry, state, origins[id].map(Self.symbolize) ?? "unknown", animated, places[id] ?? []))
            }
        }
        let total = open.values.reduce(0) { $0 + $1.count }
        lock.unlock()
        for (id, entry, state, origin, animated, added) in due {
            Self.logger.log(
                "open UIKit animation \(String(describing: id), privacy: .public) for \(Int(now.timeIntervalSince(entry.since)), privacy: .public)s, open total \(total, privacy: .public): \(entry.animations.joined(separator: " | "), privacy: .public) on \(Self.owner(of: state), privacy: .public)"
            )
            for place in added {
                Self.logger.log("added \(String(describing: id), privacy: .public): \(place, privacy: .public)")
            }
            for layer in animated.prefix(4) {
                Self.logger.log(
                    "layer \(String(describing: id), privacy: .public): \(Self.describe(detached: layer), privacy: .public)"
                )
            }
            // os_log truncates long arguments; the stack goes out in parts.
            let frames = origin.components(separatedBy: " <- ")
            for start in stride(from: 0, to: frames.count, by: 6) {
                let part = frames[start..<min(frames.count, start + 6)].joined(separator: " <- ")
                Self.logger.log(
                    "origin \(String(describing: id), privacy: .public) #\(start / 6, privacy: .public): \(part, privacy: .public)"
                )
            }
        }
    }

    private static func describe(_ animation: CAAnimation?) -> String {
        guard let animation else { return "nil" }
        var parts = [String(describing: type(of: animation))]
        if let property = animation as? CAPropertyAnimation {
            parts.append("keyPath=\(property.keyPath ?? "-")")
        }
        parts.append("duration=\(animation.duration)")
        parts.append("repeat=\(animation.repeatCount)")
        return parts.joined(separator: " ")
    }

    /// The views of layers that still carry an animation of this state.
    @MainActor
    private static func owner(of state: AnyObject) -> String {
        var found: [String] = []
        let windows = UIApplication.shared.connectedScenes
            .compactMap { $0 as? UIWindowScene }
            .flatMap(\.windows)
        for window in windows {
            visit(window.layer, state: state, window: window, found: &found)
        }
        return found.isEmpty ? "no layer in a window" : found.prefix(3).joined(separator: " ; ")
    }

    @MainActor
    private static func visit(_ layer: CALayer, state: AnyObject, window: UIWindow, found: inout [String]) {
        for key in layer.animationKeys() ?? [] {
            if let delegate = layer.animation(forKey: key)?.delegate, delegate === state {
                found.append("key=\(key) \(describe(layer: layer, window: window))")
                break
            }
        }
        for sublayer in layer.sublayers ?? [] {
            visit(sublayer, state: state, window: window, found: &found)
        }
    }

    /// A layer of an open animation, wherever it is now.
    @MainActor
    private static func describe(detached layer: CALayer) -> String {
        var views: [String] = []
        var owner: CALayer? = layer
        while let current = owner, !(current.delegate is UIView) { owner = current.superlayer }
        var view = owner?.delegate as? UIView
        while let current = view, views.count < 10 {
            views.append("\(type(of: current))@\(UInt(bitPattern: ObjectIdentifier(current)))")
            view = current.superview
        }
        return "layer=\(type(of: layer)) keys=\(layer.animationKeys()?.count ?? 0) "
            + "inWindow=\((owner?.delegate as? UIView)?.window != nil) views=\(views.joined(separator: "<"))"
    }

    @MainActor
    private static func describe(layer: CALayer, window: UIWindow) -> String {
        var owner: CALayer? = layer
        while let current = owner, !(current.delegate is UIView) {
            owner = current.superlayer
        }
        var chain: [String] = []
        var view = owner?.delegate as? UIView
        var identifier: String?
        while let current = view, chain.count < 14 {
            chain.append(String(describing: type(of: current)))
            if identifier == nil, let value = current.accessibilityIdentifier, !value.isEmpty {
                identifier = value
            }
            view = current.superview
        }
        let frame = layer.convert(layer.bounds, to: window.layer)
        return "layer=\(type(of: layer)) frame=\(frame.integral) window=\(type(of: window)) "
            + "id=\(identifier ?? "-") views=\(chain.joined(separator: "<"))"
    }
}
#endif
