import Compression
import SwiftUI
import UIKit
import UniformTypeIdentifiers

/// Native UIKit document picker opened in copy mode (`asCopy: true`) so iOS always hands the app
/// a readable local copy — even for unrecognized ROM extensions (`.sfc`, `.smc`, `.srm`) or when
/// sideloaded through Flarestore, AltStore, SideStore, Sideloadly, or LiveContainer.
struct DocumentPickerSheet: UIViewControllerRepresentable {
    let contentTypes: [UTType]
    let onPick: (URL) -> Void
    let onCancel: () -> Void

    static var romContentTypes: [UTType] {
        var types: [UTType] = [.item, .data, .content, .zip]
        for id in ["com.shelbyklein.snes-sfc", "com.shelbyklein.snes-smc"] {
            if let t = UTType(id) { types.append(t) }
        }
        for ext in ["sfc", "smc", "zip"] {
            if let t = UTType(filenameExtension: ext) { types.append(t) }
        }
        return types
    }

    static var saveContentTypes: [UTType] {
        var types: [UTType] = [.item, .data, .content]
        if let t = UTType("com.shelbyklein.snes-srm") { types.append(t) }
        if let t = UTType(filenameExtension: "srm") { types.append(t) }
        return types
    }

    func makeCoordinator() -> Coordinator {
        Coordinator(onPick: onPick, onCancel: onCancel)
    }

    func makeUIViewController(context: Context) -> UIDocumentPickerViewController {
        let picker = UIDocumentPickerViewController(forOpeningContentTypes: contentTypes, asCopy: true)
        picker.allowsMultipleSelection = false
        picker.shouldShowFileExtensions = true
        picker.delegate = context.coordinator
        return picker
    }

    func updateUIViewController(_ uiViewController: UIDocumentPickerViewController, context: Context) {}

    final class Coordinator: NSObject, UIDocumentPickerDelegate {
        let onPick: (URL) -> Void
        let onCancel: () -> Void

        init(onPick: @escaping (URL) -> Void, onCancel: @escaping () -> Void) {
            self.onPick = onPick
            self.onCancel = onCancel
        }

        func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) {
            if let url = urls.first {
                onPick(url)
            } else {
                onCancel()
            }
        }

        func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) {
            onCancel()
        }
    }
}

/// Minimal zero-dependency ZIP extractor for `.sfc` / `.smc` ROMs packed inside `.zip` archives.
enum ZipRomExtractor {
    static func isZip(_ data: Data) -> Bool {
        data.count >= 4 && data[0] == 0x50 && data[1] == 0x4B && data[2] == 0x03 && data[3] == 0x04
    }

    static func extractSNESRom(from zipData: Data) -> Data? {
        guard isZip(zipData), zipData.count >= 22 else { return nil }

        func u16(_ offset: Int) -> Int {
            Int(zipData[offset]) | (Int(zipData[offset + 1]) << 8)
        }
        func u32(_ offset: Int) -> Int {
            Int(zipData[offset])
                | (Int(zipData[offset + 1]) << 8)
                | (Int(zipData[offset + 2]) << 16)
                | (Int(zipData[offset + 3]) << 24)
        }

        // Locate End of Central Directory record (0x06054b50)
        let minEocd = max(0, zipData.count - 65_557)
        var eocdOffset = -1
        for i in stride(from: zipData.count - 22, through: minEocd, by: -1) {
            if u32(i) == 0x0605_4b50 {
                eocdOffset = i
                break
            }
        }
        guard eocdOffset >= 0 else { return nil }

        let entryCount = u16(eocdOffset + 10)
        let cdOffset = u32(eocdOffset + 16)
        guard cdOffset >= 0, cdOffset < zipData.count else { return nil }

        var pos = cdOffset
        for _ in 0..<entryCount {
            guard pos + 46 <= zipData.count, u32(pos) == 0x0201_4b50 else { break }
            let method = u16(pos + 10)
            let compSize = u32(pos + 20)
            let uncompSize = u32(pos + 24)
            let nameLen = u16(pos + 28)
            let extraLen = u16(pos + 30)
            let commentLen = u16(pos + 32)
            let localHeaderOff = u32(pos + 42)
            guard pos + 46 + nameLen <= zipData.count else { break }

            let nameData = zipData.subdata(in: (pos + 46)..<(pos + 46 + nameLen))
            let name = String(data: nameData, encoding: .utf8) ?? ""
            let lower = name.lowercased()
            pos += 46 + nameLen + extraLen + commentLen

            let isMacJunk = lower.contains("__macosx/") || (name as NSString).lastPathComponent.hasPrefix("._")
            guard !isMacJunk, (lower.hasSuffix(".sfc") || lower.hasSuffix(".smc")) else { continue }
            guard uncompSize > 0, uncompSize <= 8 * 1024 * 1024 else { continue }
            guard localHeaderOff >= 0, localHeaderOff + 30 <= zipData.count, u32(localHeaderOff) == 0x0403_4b50 else { continue }

            let localNameLen = u16(localHeaderOff + 26)
            let localExtraLen = u16(localHeaderOff + 28)
            let dataStart = localHeaderOff + 30 + localNameLen + localExtraLen
            guard dataStart >= 0, dataStart + compSize <= zipData.count else { continue }

            if method == 0 {
                return zipData.subdata(in: dataStart..<(dataStart + uncompSize))
            } else if method == 8 {
                var out = Data(count: uncompSize)
                let decodedCount = out.withUnsafeMutableBytes { dstRaw -> Int in
                    zipData.withUnsafeBytes { srcRaw -> Int in
                        guard let dst = dstRaw.bindMemory(to: UInt8.self).baseAddress,
                              let src = srcRaw.bindMemory(to: UInt8.self).baseAddress else { return 0 }
                        return compression_decode_buffer(
                            dst,
                            uncompSize,
                            src.advanced(by: dataStart),
                            compSize,
                            nil,
                            COMPRESSION_ZLIB
                        )
                    }
                }
                if decodedCount == uncompSize {
                    return out
                }
            }
        }
        return nil
    }
}
