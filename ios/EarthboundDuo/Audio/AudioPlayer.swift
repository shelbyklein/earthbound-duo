import AVFoundation
import Foundation

/// Low-latency 48 kHz stereo audio player pulling directly from EBEngineBridge's lock-free ring buffer.
final class AudioPlayer {
    private let bridge: EBEngineBridge
    private let engine = AVAudioEngine()
    private var sourceNode: AVAudioSourceNode?
    private var isStarted = false
    private var observers: [NSObjectProtocol] = []

    init(bridge: EBEngineBridge) {
        self.bridge = bridge
        observeAudioNotifications()
    }

    deinit {
        stop()
        for token in observers {
            NotificationCenter.default.removeObserver(token)
        }
    }

    func start() {
        guard !isStarted else { return }
        configureAudioSession()

        guard let format = AVAudioFormat(standardFormatWithSampleRate: 48_000, channels: 2) else { return }

        let bridgeRef = bridge
        let node = AVAudioSourceNode(format: format) { _, _, frameCount, audioBufferList -> OSStatus in
            let abl = UnsafeMutableAudioBufferListPointer(audioBufferList)
            guard abl.count >= 2,
                  let left = abl[0].mData?.assumingMemoryBound(to: Float.self),
                  let right = abl[1].mData?.assumingMemoryBound(to: Float.self) else {
                return noErr
            }
            bridgeRef.pullAudioFrames(Int(frameCount), intoLeft: left, right: right)
            return noErr
        }

        sourceNode = node
        engine.attach(node)
        engine.connect(node, to: engine.mainMixerNode, format: format)
        engine.prepare()

        do {
            try engine.start()
            isStarted = true
        } catch {
            // Audio will retry on next route change or resume.
        }
    }

    func pause() {
        guard isStarted else { return }
        engine.pause()
    }

    func resume() {
        guard isStarted else {
            start()
            return
        }
        configureAudioSession()
        if !engine.isRunning {
            try? engine.start()
        }
    }

    func stop() {
        if engine.isRunning {
            engine.stop()
        }
        if let node = sourceNode {
            engine.detach(node)
            sourceNode = nil
        }
        isStarted = false
    }

    private func configureAudioSession() {
        let session = AVAudioSession.sharedInstance()
        try? session.setCategory(.playback, mode: .default, options: [.mixWithOthers])
        try? session.setPreferredSampleRate(48_000)
        try? session.setPreferredIOBufferDuration(0.01)
        try? session.setActive(true)
    }

    private func observeAudioNotifications() {
        let nc = NotificationCenter.default
        observers.append(
            nc.addObserver(forName: AVAudioSession.interruptionNotification, object: nil, queue: .main) { [weak self] note in
                guard let self,
                      let raw = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
                      let type = AVAudioSession.InterruptionType(rawValue: raw) else { return }
                if type == .began {
                    self.pause()
                } else if type == .ended {
                    self.resume()
                }
            }
        )
        observers.append(
            nc.addObserver(forName: AVAudioSession.routeChangeNotification, object: nil, queue: .main) { [weak self] _ in
                guard let self, self.isStarted else { return }
                self.resume()
            }
        )
    }
}
