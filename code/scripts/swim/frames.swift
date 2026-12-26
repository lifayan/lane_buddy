// frames <video> <start_s> <end_s> <step_s> <outdir> [maxdim]
// Writes JPEG frames named <outdir>/f_<t ms>.jpg, plus prints the asset's creation date, duration and fps.
import AVFoundation
import AppKit

let a = CommandLine.arguments
let url = URL(fileURLWithPath: a[1])
let start = Double(a[2])!, end = Double(a[3])!, step = Double(a[4])!
let out = a[5]
let maxdim = a.count > 6 ? Double(a[6])! : 480
let asset = AVURLAsset(url: url)
let sem = DispatchSemaphore(value: 0)
Task {
    let dur = try await asset.load(.duration).seconds
    let created = try await asset.load(.creationDate)
    var createdText = "?"
    if let c = created { createdText = (try? await c.load(.stringValue)) ?? "?" }
    let track = try await asset.loadTracks(withMediaType: .video).first!
    let fps = try await track.load(.nominalFrameRate)
    print("duration \(dur) fps \(fps) created \(createdText)")
    let gen = AVAssetImageGenerator(asset: asset)
    gen.appliesPreferredTrackTransform = true
    gen.requestedTimeToleranceBefore = .zero
    gen.requestedTimeToleranceAfter = .zero
    gen.maximumSize = CGSize(width: maxdim, height: maxdim)
    try FileManager.default.createDirectory(atPath: out, withIntermediateDirectories: true)
    var t = start
    while t <= min(end, dur) {
        let (img, actual) = try await gen.image(at: CMTime(seconds: t, preferredTimescale: 600))
        let rep = NSBitmapImageRep(cgImage: img)
        let data = rep.representation(using: .jpeg, properties: [.compressionFactor: 0.7])!
        try data.write(to: URL(fileURLWithPath: String(format: "%@/f_%07d.jpg", out, Int((actual.seconds * 1000).rounded()))))
        t += step
    }
    sem.signal()
}
sem.wait()
