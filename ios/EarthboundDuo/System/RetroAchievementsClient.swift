import Foundation
import UIKit

/// Pumps RetroAchievements HTTP & badge-image requests queued by `EBEngineBridge`.
final class RetroAchievementsClient {
    private let bridge: EBEngineBridge
    private let session: URLSession

    init(bridge: EBEngineBridge) {
        self.bridge = bridge
        let config = URLSessionConfiguration.default
        config.timeoutIntervalForRequest = 15
        config.timeoutIntervalForResource = 30
        self.session = URLSession(configuration: config)
    }

    func pump() {
        for _ in 0..<8 {
            guard let req = bridge.takeHTTPRequest() else { break }
            dispatch(req)
        }
    }

    private func dispatch(_ req: EBHTTPRequest) {
        guard let url = URL(string: req.url) else {
            if req.isImage {
                bridge.completeHTTPImageRequest(req.requestId, width: 0, height: 0, argbPixels: nil)
            } else {
                bridge.completeHTTPRequest(req.requestId, status: -1, body: nil)
            }
            return
        }

        var urlReq = URLRequest(url: url)
        if !req.userAgent.isEmpty {
            urlReq.setValue(req.userAgent, forHTTPHeaderField: "User-Agent")
        }
        if !req.postBody.isEmpty {
            urlReq.httpMethod = "POST"
            urlReq.httpBody = req.postBody.data(using: .utf8)
            let ct = req.contentType.isEmpty ? "application/x-www-form-urlencoded" : req.contentType
            urlReq.setValue(ct, forHTTPHeaderField: "Content-Type")
        }

        let bridgeRef = bridge
        let reqId = req.requestId
        let isImage = req.isImage

        session.dataTask(with: urlReq) { data, response, error in
            guard error == nil, let http = response as? HTTPURLResponse else {
                if isImage {
                    bridgeRef.completeHTTPImageRequest(reqId, width: 0, height: 0, argbPixels: nil)
                } else {
                    bridgeRef.completeHTTPRequest(reqId, status: -1, body: nil)
                }
                return
            }

            if isImage {
                guard http.statusCode < 400, let data, let pixels = Self.decodeBadgeARGB32(data) else {
                    bridgeRef.completeHTTPImageRequest(reqId, width: 0, height: 0, argbPixels: nil)
                    return
                }
                pixels.withUnsafeBufferPointer { buf in
                    bridgeRef.completeHTTPImageRequest(reqId, width: 32, height: 32, argbPixels: buf.baseAddress)
                }
            } else {
                bridgeRef.completeHTTPRequest(reqId, status: http.statusCode, body: data)
            }
        }.resume()
    }

    /// Decodes a fetched badge PNG/JPG into 32x32 little-endian 0xAARRGGBB words matching `Achievements::imageDone`.
    private static func decodeBadgeARGB32(_ data: Data) -> [UInt32]? {
        guard let image = UIImage(data: data), let cgImage = image.cgImage else { return nil }
        let width = 32
        let height = 32
        var pixels = [UInt32](repeating: 0, count: width * height)
        let colorSpace = CGColorSpaceCreateDeviceRGB()
        let bitmapInfo = CGBitmapInfo.byteOrder32Little.rawValue | CGImageAlphaInfo.premultipliedFirst.rawValue

        let ok = pixels.withUnsafeMutableBytes { raw -> Bool in
            guard let ptr = raw.baseAddress,
                  let ctx = CGContext(data: ptr,
                                      width: width,
                                      height: height,
                                      bitsPerComponent: 8,
                                      bytesPerRow: width * 4,
                                      space: colorSpace,
                                      bitmapInfo: bitmapInfo) else {
                return false
            }
            ctx.interpolationQuality = .high
            ctx.draw(cgImage, in: CGRect(x: 0, y: 0, width: width, height: height))
            return true
        }
        return ok ? pixels : nil
    }
}
