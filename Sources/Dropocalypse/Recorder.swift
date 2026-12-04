import AVFoundation
import CoreVideo
import DropocalypseCore
import DropoRemote
import Metal
import QuartzCore

/// Records the visuals (without the toolbar) and the music to an MP4 (H.264 + AAC).
///
/// Video: the renderer draws the finished frame, letterboxed, into a pixel buffer from the
/// writer's pool (a Metal texture backed by the same memory), and appends it when the GPU is done.
/// Audio: the capture callback hands over stereo float samples through a lock-free SPSC ring,
/// which a background queue drains as LPCM and encodes to AAC via AVAssetWriter.
final class Recorder: @unchecked Sendable {
    enum Quality: Int, CaseIterable, Identifiable {
        case p720 = 0, p1080 = 1, p2160 = 2
        var id: Int { rawValue }
        var label: String { ["720p", "1080p", "4K"][rawValue] }
        var size: (width: Int, height: Int) { [(1280, 720), (1920, 1080), (3840, 2160)][rawValue] }
        var fps: Int { self == .p2160 ? 30 : 60 }
        var bitrate: Int { [8_000_000, 16_000_000, 40_000_000][rawValue] }
        var detail: String { "\(label)  (\(size.width) × \(size.height), \(fps) fps)" }
    }

    /// Encapsulates one recording's AVAssetWriter state so late GPU/audio callbacks from an old
    /// session can never touch a finished writer or collide with a newly started recording.
    final class Session: @unchecked Sendable {
        let writer: AVAssetWriter
        let videoInput: AVAssetWriterInput
        let audioInput: AVAssetWriterInput
        let adaptor: AVAssetWriterInputPixelBufferAdaptor
        let textureCache: CVMetalTextureCache?
        let url: URL
        let width: Int
        let height: Int
        let fps: Int
        var finished = false   // mutated only on writeQueue

        init(writer: AVAssetWriter, videoInput: AVAssetWriterInput, audioInput: AVAssetWriterInput,
             adaptor: AVAssetWriterInputPixelBufferAdaptor, textureCache: CVMetalTextureCache?,
             url: URL, width: Int, height: Int, fps: Int) {
            self.writer = writer
            self.videoInput = videoInput
            self.audioInput = audioInput
            self.adaptor = adaptor
            self.textureCache = textureCache
            self.url = url
            self.width = width
            self.height = height
            self.fps = fps
        }
    }

    private let lock = NSLock()
    private let writeQueue = DispatchQueue(label: "Dropocalypse.recorder")
    private var session: Session?
    private var active = false
    private var startTime: CFTimeInterval = 0
    private var nextSlot: Double = 0   // time of the next video frame on a fixed fps grid
    private var inFlightVideo = 0
    private var _width = 1920
    private var _height = 1080
    private var _url: URL?

    // Audio bookkeeping (under `lock`).
    private var audioRate: Double = 0
    private var audioFramesWritten: Int64 = 0
    private var audioFormat: CMAudioFormatDescription?

    var url: URL? { lock.lock(); defer { lock.unlock() }; return _url }
    var width: Int { lock.lock(); defer { lock.unlock() }; return _width }
    var height: Int { lock.lock(); defer { lock.unlock() }; return _height }
    var isRecording: Bool { lock.lock(); defer { lock.unlock() }; return active }
    var elapsed: TimeInterval {
        lock.lock()
        let ok = active, start = startTime
        lock.unlock()
        return ok ? max(0, CACurrentMediaTime() - start) : 0
    }

    func start(url: URL, quality: Quality, portrait: Bool, device: MTLDevice) throws {
        let pixels = FrameLayout.recordingSize(quality: quality.rawValue, portrait: portrait)
        let w = pixels.width
        let h = pixels.height
        try? FileManager.default.removeItem(at: url)
        let writer = try AVAssetWriter(outputURL: url, fileType: .mp4)

        let video = AVAssetWriterInput(mediaType: .video, outputSettings: [
            AVVideoCodecKey: AVVideoCodecType.h264,
            AVVideoWidthKey: w,
            AVVideoHeightKey: h,
            AVVideoCompressionPropertiesKey: [
                AVVideoAverageBitRateKey: quality.bitrate,
                AVVideoExpectedSourceFrameRateKey: quality.fps,
                AVVideoMaxKeyFrameIntervalKey: quality.fps * 2,
                AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel,
            ],
        ])
        video.expectsMediaDataInRealTime = true
        let adaptor = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: video, sourcePixelBufferAttributes: [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey as String: w,
            kCVPixelBufferHeightKey as String: h,
            kCVPixelBufferMetalCompatibilityKey as String: true,
            kCVPixelBufferIOSurfacePropertiesKey as String: [:],
        ])
        let audio = AVAssetWriterInput(mediaType: .audio, outputSettings: [
            AVFormatIDKey: kAudioFormatMPEG4AAC,
            AVNumberOfChannelsKey: 2,
            AVSampleRateKey: 48_000,
            AVEncoderBitRateKey: 192_000,
        ])
        audio.expectsMediaDataInRealTime = true
        guard writer.canAdd(video), writer.canAdd(audio) else {
            throw NSError(domain: "Dropocalypse", code: 1,
                          userInfo: [NSLocalizedDescriptionKey: "This Mac can't encode video at this size."])
        }
        writer.add(video)
        writer.add(audio)
        guard writer.startWriting() else {
            throw writer.error ?? NSError(domain: "Dropocalypse", code: 2,
                                          userInfo: [NSLocalizedDescriptionKey: "Couldn't create the video file."])
        }
        writer.startSession(atSourceTime: .zero)

        var cache: CVMetalTextureCache?
        CVMetalTextureCacheCreate(nil, nil, device, nil, &cache)
        let newSession = Session(writer: writer, videoInput: video, audioInput: audio, adaptor: adaptor,
                                 textureCache: cache, url: url, width: w, height: h, fps: quality.fps)

        lock.lock()
        self.session = newSession
        self._width = w
        self._height = h
        self._url = url
        self.inFlightVideo = 0
        self.audioRate = 0
        self.audioFramesWritten = 0
        self.audioFormat = nil
        self.nextSlot = 0
        self.startTime = CACurrentMediaTime()
        self.active = true
        lock.unlock()
    }

    /// Stops and finishes the file; `completion` runs on the main queue.
    func stop(completion: @escaping (URL?, Error?) -> Void) {
        lock.lock()
        guard active, let currentSession = session else { lock.unlock(); return }
        active = false
        session = nil
        lock.unlock()
        writeQueue.async {
            guard !currentSession.finished else { return }
            currentSession.finished = true
            currentSession.videoInput.markAsFinished()
            currentSession.audioInput.markAsFinished()
            if let cache = currentSession.textureCache {
                CVMetalTextureCacheFlush(cache, 0)
            }
            currentSession.writer.finishWriting {
                let ok = currentSession.writer.status == .completed
                let url = ok ? currentSession.url : nil
                let error = ok ? nil : currentSession.writer.error
                DispatchQueue.main.async { completion(url, error) }
            }
        }
    }

    // MARK: Video (render thread)

    struct FrameTarget {
        let session: Session
        let pixelBuffer: CVPixelBuffer
        let texture: MTLTexture
        let cvTexture: CVMetalTexture
        let time: CFTimeInterval
        let width: Int
        let height: Int
    }

    /// A pixel buffer to draw this frame into, or nil if no frame is due or the encoder is busy.
    func nextFrameTarget(now: CFTimeInterval) -> FrameTarget? {
        lock.lock()
        defer { lock.unlock() }
        guard active, let s = session, inFlightVideo < 3, s.videoInput.isReadyForMoreMediaData,
              let pool = s.adaptor.pixelBufferPool, let cache = s.textureCache else { return nil }
        // Constant frame rate: frames sit exactly on a 1/fps grid whatever the screen's refresh.
        let t = now - startTime
        let step = 1.0 / Double(s.fps)
        if t < nextSlot - step * 0.5 { return nil }
        if t - nextSlot > step * 2 { nextSlot = (t / step).rounded(.down) * step }   // fell behind: catch up
        let slot = nextSlot
        var pb: CVPixelBuffer?
        guard CVPixelBufferPoolCreatePixelBuffer(nil, pool, &pb) == kCVReturnSuccess, let pixelBuffer = pb else { return nil }
        var cvTex: CVMetalTexture?
        CVMetalTextureCacheCreateTextureFromImage(nil, cache, pixelBuffer, nil, .bgra8Unorm, s.width, s.height, 0, &cvTex)
        guard let cvTexture = cvTex, let texture = CVMetalTextureGetTexture(cvTexture) else { return nil }
        nextSlot = slot + step
        inFlightVideo += 1
        return FrameTarget(session: s, pixelBuffer: pixelBuffer, texture: texture, cvTexture: cvTexture,
                           time: slot, width: s.width, height: s.height)
    }

    /// Call when the GPU has finished drawing into the frame target.
    func appendFrame(_ frame: FrameTarget) {
        writeQueue.async { [weak self] in
            if let self {
                self.lock.lock()
                self.inFlightVideo = max(0, self.inFlightVideo - 1)
                self.lock.unlock()
            }
            let s = frame.session
            guard !s.finished, s.videoInput.isReadyForMoreMediaData else { return }
            s.adaptor.append(frame.pixelBuffer, withPresentationTime: CMTime(seconds: frame.time, preferredTimescale: 600))
            _ = frame.cvTexture // keep the Metal view of the buffer alive until appended
            if let cache = s.textureCache {
                CVMetalTextureCacheFlush(cache, 0)
            }
        }
    }

    // MARK: Audio (drainQueue)

    /// Interleaved stereo float samples at `sampleRate`.
    func appendAudio(_ samples: UnsafePointer<Float>, frames: Int, sampleRate: Double) {
        guard frames > 0, sampleRate > 0 else { return }
        lock.lock()
        guard active, let s = session else { lock.unlock(); return }
        let wallFrames = max(Int64(0), Int64((CACurrentMediaTime() - startTime) * sampleRate))
        if audioRate != sampleRate || audioFormat == nil {
            let oldRate = audioRate
            audioRate = sampleRate
            var asbd = AudioStreamBasicDescription(
                mSampleRate: sampleRate, mFormatID: kAudioFormatLinearPCM,
                mFormatFlags: kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked,
                mBytesPerPacket: 8, mFramesPerPacket: 1, mBytesPerFrame: 8, mChannelsPerFrame: 2,
                mBitsPerChannel: 32, mReserved: 0)
            var fmt: CMAudioFormatDescription?
            CMAudioFormatDescriptionCreate(allocator: nil, asbd: &asbd, layoutSize: 0, layout: nil,
                                           magicCookieSize: 0, magicCookie: nil, extensions: nil,
                                           formatDescriptionOut: &fmt)
            audioFormat = fmt
            // Start or continue this rate's timeline monotonically at the wall clock.
            let prevScaled = oldRate > 0 ? Int64(Double(audioFramesWritten) * (sampleRate / oldRate)) : 0
            audioFramesWritten = max(prevScaled, wallFrames)
        }
        // Keep audio continuous: if the source went quiet (no callbacks), jump forward to the wall clock.
        if wallFrames - audioFramesWritten > Int64(sampleRate * 0.25) {
            audioFramesWritten = max(audioFramesWritten, wallFrames - Int64(frames))
        }
        let pts = CMTime(value: audioFramesWritten, timescale: CMTimeScale(sampleRate))
        audioFramesWritten += Int64(frames)
        let format = audioFormat
        lock.unlock()
        guard let format else { return }

        let bytes = frames * 8
        var block: CMBlockBuffer?
        guard CMBlockBufferCreateWithMemoryBlock(allocator: nil, memoryBlock: nil, blockLength: bytes,
                                                 blockAllocator: nil, customBlockSource: nil, offsetToData: 0,
                                                 dataLength: bytes, flags: 0, blockBufferOut: &block) == noErr,
              let block,
              CMBlockBufferReplaceDataBytes(with: samples, blockBuffer: block, offsetIntoDestination: 0,
                                            dataLength: bytes) == noErr else { return }
        var sample: CMSampleBuffer?
        guard CMAudioSampleBufferCreateReadyWithPacketDescriptions(
            allocator: nil, dataBuffer: block, formatDescription: format, sampleCount: frames,
            presentationTimeStamp: pts, packetDescriptions: nil, sampleBufferOut: &sample) == noErr,
              let sample else { return }
        writeQueue.async {
            guard !s.finished, s.audioInput.isReadyForMoreMediaData else { return }
            s.audioInput.append(sample)
        }
    }
}

/// The audio callbacks feed the recorder through this lock-free SPSC ring, so AudioCapture
/// never locks, allocates, or calls into CoreMedia on Core Audio's real-time thread.
final class RecordingAudioTap: @unchecked Sendable {
    static let shared = RecordingAudioTap()

    private static let capacity = 1 << 18          // 262,144 floats (1 MB): ~1.36 s stereo at 96 kHz
    private let ring: OpaquePointer
    private let drained: UnsafeMutablePointer<Float>
    private let drainQueue = DispatchQueue(label: "dropocalypse.recording-audio", qos: .userInitiated)
    private var recorder: Recorder?                // drainQueue only
    private var timer: DispatchSourceTimer?        // drainQueue only

    private init() {
        ring = rt_ring_create(RecordingAudioTap.capacity)!
        drained = .allocate(capacity: RecordingAudioTap.capacity)
    }

    deinit {
        drained.deallocate()
        rt_ring_destroy(ring)
    }

    /// Call once off the real-time audio thread (e.g., at app startup) so the singleton is ready
    /// before the first Core Audio callback runs.
    static func warmUp() { _ = shared }

    func attach(_ recorder: Recorder?) {
        if recorder == nil {
            rt_ring_set_active(ring, 0)
            drainQueue.sync {
                drain()   // the last few milliseconds go into the file too
                timer?.cancel()
                timer = nil
                self.recorder = nil
                rt_ring_clear(ring)
            }
            return
        }
        drainQueue.sync {
            timer?.cancel()
            timer = nil
            rt_ring_clear(ring)
            self.recorder = recorder
            let t = DispatchSource.makeTimerSource(queue: drainQueue)
            t.schedule(deadline: .now() + .milliseconds(20), repeating: .milliseconds(20), leeway: .milliseconds(5))
            t.setEventHandler { [weak self] in self?.drain() }
            t.resume()
            timer = t
        }
        rt_ring_set_active(ring, 1)
    }

    /// Real-time audio thread: wait-free copy into the lock-free SPSC ring. No locks, no allocation.
    func feed(_ list: UnsafeMutableAudioBufferListPointer, frameCount: Int, sampleRate: Double) {
        guard frameCount > 0, rt_ring_is_active(ring) != 0 else { return }
        // Find the left and right channels in deinterleaved or interleaved buffers.
        var left: (UnsafePointer<Float>, Int)?
        var right: (UnsafePointer<Float>, Int)?
        for buffer in list {
            guard let raw = buffer.mData else { continue }
            let n = max(1, Int(buffer.mNumberChannels))
            guard Int(buffer.mDataByteSize) >= frameCount * n * MemoryLayout<Float>.size else { continue }
            let data = raw.assumingMemoryBound(to: Float.self)
            for c in 0..<n {
                let ptr = UnsafePointer(data.advanced(by: c))
                if left == nil { left = (ptr, n) } else if right == nil { right = (ptr, n) }
            }
            if right != nil { break }
        }
        guard let l = left else { return }
        let r = right ?? l
        _ = rt_ring_write_strided(ring, l.0, l.1, r.0, r.1, frameCount, sampleRate)
    }

    /// drainQueue: hands what the ring holds to the recorder.
    private func drain() {
        var rate: Double = 0
        let count = rt_ring_drain(ring, drained, Self.capacity, &rate)
        guard let recorder, count >= 2, rate > 0 else { return }
        recorder.appendAudio(drained, frames: count / 2, sampleRate: rate)
    }
}
