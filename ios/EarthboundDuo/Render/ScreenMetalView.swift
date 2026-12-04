import MetalKit
import SwiftUI
import UIKit

enum ScreenKind {
    case top
    case bottom
}

/// Native Metal view for either EarthboundDS screen (crisp pixel art or live CRT shaders on top,
/// sub-pixel scrolling on top, exact coordinate touch forwarding on bottom).
struct ScreenMetalView: UIViewRepresentable {
    let bridge: EBEngineBridge
    let kind: ScreenKind
    var crtFilter: CRTFilter = .off
    var crtFlags: Int32 = 0
    let onTouchActivity: () -> Void

    func makeCoordinator() -> Coordinator {
        Coordinator(
            bridge: bridge,
            kind: kind,
            crtMode: kind == .top ? crtFilter.shaderMode : 0,
            crtFlags: kind == .top ? crtFlags : 0,
            onTouchActivity: onTouchActivity
        )
    }

    func makeUIView(context: Context) -> TouchMTKView {
        let view = TouchMTKView(frame: .zero, device: MTLCreateSystemDefaultDevice())
        view.backgroundColor = .black
        view.clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)
        view.colorPixelFormat = .bgra8Unorm
        view.framebufferOnly = true
        view.isPaused = false
        view.enableSetNeedsDisplay = false
        view.preferredFramesPerSecond = 60
        view.delegate = context.coordinator
        context.coordinator.configure(device: view.device)

        if kind == .bottom {
            view.isUserInteractionEnabled = true
            view.isMultipleTouchEnabled = false
            view.onTouch = { [weak coordinator = context.coordinator] point, bounds, action in
                coordinator?.handleTouch(point: point, in: bounds, action: action)
            }
            view.onResize = { [weak coordinator = context.coordinator] size in
                coordinator?.handleBottomResize(size)
            }
        } else {
            view.isUserInteractionEnabled = false
        }
        return view
    }

    func updateUIView(_ uiView: TouchMTKView, context: Context) {
        context.coordinator.onTouchActivity = onTouchActivity
        if kind == .top {
            context.coordinator.crtMode = crtFilter.shaderMode
            context.coordinator.crtFlags = crtFlags
        } else {
            context.coordinator.crtMode = 0
            context.coordinator.crtFlags = 0
            context.coordinator.handleBottomResize(uiView.bounds.size)
        }
    }

    final class TouchMTKView: MTKView {
        var onTouch: ((CGPoint, CGSize, EBTouchAction) -> Void)?
        var onResize: ((CGSize) -> Void)?

        override func layoutSubviews() {
            super.layoutSubviews()
            onResize?(bounds.size)
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = touches.first else { return }
            onTouch?(t.location(in: self), bounds.size, .down)
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = touches.first else { return }
            onTouch?(t.location(in: self), bounds.size, .move)
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = touches.first else { return }
            onTouch?(t.location(in: self), bounds.size, .up)
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = touches.first else { return }
            onTouch?(t.location(in: self), bounds.size, .up)
        }
    }

    struct ScreenUniforms {
        var srcSize: SIMD2<Int32>
        var shift: SIMD2<Int32>
        var origin: SIMD2<Int32>
        var scale: Int32
        var useMask: Int32
        var dimmed: Int32
        var crtMode: Int32
        var crtFlags: Int32
        var pad: Int32 = 0
    }

    final class Coordinator: NSObject, MTKViewDelegate {
        private let bridge: EBEngineBridge
        private let kind: ScreenKind
        var crtMode: Int32
        var crtFlags: Int32
        var onTouchActivity: () -> Void

        private var device: MTLDevice?
        private var queue: MTLCommandQueue?
        private var pipeline: MTLRenderPipelineState?
        private var colorTexture: MTLTexture?
        private var maskTexture: MTLTexture?
        private var dummyMaskTexture: MTLTexture?

        private var texWidth = 0
        private var texHeight = 0
        private var requestedBottomW = 0
        private var requestedBottomH = 0
        private var lastBottomSize: CGSize = .zero
        private var lastKeyboardMode = false
        private var lastUploadedGen: UInt64 = 0

        private var currentShift = SIMD2<Int32>(0, 0)
        private var currentOrigin = SIMD2<Int32>(0, 0)
        private var currentUseMask: Int32 = 0
        private var currentDimmed: Int32 = 0

        init(bridge: EBEngineBridge, kind: ScreenKind, crtMode: Int32, crtFlags: Int32, onTouchActivity: @escaping () -> Void) {
            self.bridge = bridge
            self.kind = kind
            self.crtMode = crtMode
            self.crtFlags = crtFlags
            self.onTouchActivity = onTouchActivity
        }

        private static let shaderSource = """
        #include <metal_stdlib>
        using namespace metal;

        struct VertexOut {
            float4 position [[position]];
            float2 uv;
        };

        struct ScreenUniforms {
            int2 srcSize;
            int2 shift;
            int2 origin;
            int scale;
            int useMask;
            int dimmed;
            int crtMode;
            int crtFlags;
            int _pad;
        };

        vertex VertexOut screenVertex(uint vid [[vertex_id]]) {
            float2 pos[3] = {
                float2(-1.0, -1.0),
                float2( 3.0, -1.0),
                float2(-1.0,  3.0)
            };
            float2 uv[3] = {
                float2(0.0, 1.0),
                float2(2.0, 1.0),
                float2(0.0, -1.0)
            };
            VertexOut out;
            out.position = float4(pos[vid], 0.0, 1.0);
            out.uv = uv[vid];
            return out;
        }

        static inline float3 fetchLinear(texture2d<half> img, int2 coord, int2 srcSize) {
            int2 cl = clamp(coord, int2(0), srcSize - 1);
            float3 srgb = float3(img.read(uint2(cl)).rgb);
            return pow(max(srgb, float3(0.0)), float3(2.2));
        }

        static inline float3 sampleHoriz(texture2d<half> img, float sx, int row, int2 srcSize, float sharp) {
            int x0 = int(floor(sx));
            float fx = sx - float(x0);
            float wL = exp(sharp * (fx + 1.0) * (fx + 1.0));
            float wC = exp(sharp * fx * fx);
            float wR = exp(sharp * (1.0 - fx) * (1.0 - fx));
            float3 cL = fetchLinear(img, int2(x0 - 1, row), srcSize);
            float3 cC = fetchLinear(img, int2(x0,     row), srcSize);
            float3 cR = fetchLinear(img, int2(x0 + 1, row), srcSize);
            return (cL * wL + cC * wC + cR * wR) / max(wL + wC + wR, 0.0001);
        }

        static inline float scanWeight(float3 c, float dist, float minBeam, float maxBeam) {
            float luma = dot(c, float3(0.299, 0.587, 0.114));
            float beam = mix(minBeam, maxBeam, sqrt(clamp(luma, 0.0, 1.0)));
            return exp(beam * dist * dist);
        }

        fragment half4 screenFragment(VertexOut in [[stage_in]],
                                      texture2d<half> img [[texture(0)]],
                                      texture2d<uint> mask [[texture(1)]],
                                      constant ScreenUniforms &u [[buffer(0)]]) {
            // Mode 0 or all feature toggles off: crisp nearest-neighbor pixel art (original path).
            if (u.crtMode == 0 || u.crtFlags == 0) {
                int2 scaledSize = u.srcSize * u.scale;
                int2 op = int2(floor(in.uv * float2(scaledSize))) - u.origin;
                if (op.x < 0 || op.y < 0 || op.x >= scaledSize.x || op.y >= scaledSize.y) {
                    return half4(0.0h, 0.0h, 0.0h, 1.0h);
                }

                int2 f = clamp(op / u.scale, int2(0), u.srcSize - 1);
                half3 c = img.read(uint2(f)).rgb;

                if (u.useMask != 0) {
                    int2 s = clamp((op + u.shift + u.scale * 64) / u.scale - 64, int2(0), u.srcSize - 1);
                    uint mf = mask.read(uint2(f)).r;
                    uint ms = mask.read(uint2(s)).r;
                    if (mf == 0u && ms == 0u) {
                        c = img.read(uint2(s)).rgb;
                    }
                }

                if (u.dimmed != 0) {
                    c *= 0.25h;
                }

                return half4(c, 1.0h);
            }

            // CRT modes: 1 = PVM Clean, 2 = Trinitron Aperture Grille, 3 = Curved 90s TV.
            // Feature flags: 1 = scanlines, 2 = phosphor mask, 4 = glow/bloom, 8 = curvature.
            const bool useScanlines = (u.crtFlags & 1) != 0;
            const bool useMask      = (u.crtFlags & 2) != 0;
            const bool useGlow      = (u.crtFlags & 4) != 0;
            const bool useCurvature = (u.crtFlags & 8) != 0;

            float2 uv = in.uv;
            float cornerMask = 1.0;

            if (useCurvature) {
                float2 cc = uv * 2.0 - 1.0;
                float warp = (u.crtMode == 3) ? 0.036 : (u.crtMode == 2 ? 0.016 : 0.022);
                float2 off = cc.yx * cc.yx * warp;
                cc = cc + cc * off;
                uv = cc * 0.5 + 0.5;

                if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
                    return half4(0.0h, 0.0h, 0.0h, 1.0h);
                }

                if (u.crtMode == 3) {
                    // Smooth rounded tube bezel corners.
                    float2 d = abs(cc) - float2(0.955, 0.945);
                    float cornerDist = length(max(d, float2(0.0)));
                    cornerMask = 1.0 - smoothstep(0.042, 0.058, cornerDist);
                    if (cornerMask <= 0.001) {
                        return half4(0.0h, 0.0h, 0.0h, 1.0h);
                    }
                }
            }

            // Apply OLED orbit offset in normalized source space.
            float2 srcF = float2(u.srcSize);
            float2 pos = uv * srcF - float2(u.origin) / float(max(1, u.scale));
            if (pos.x < 0.0 || pos.y < 0.0 || pos.x >= srcF.x || pos.y >= srcF.y) {
                return half4(0.0h, 0.0h, 0.0h, 1.0h);
            }

            // Preserve EarthBound's quarter-pixel smooth walking scroll on non-HUD world pixels.
            float2 samplePos = pos;
            if (u.useMask != 0) {
                int2 baseCell = clamp(int2(floor(pos)), int2(0), u.srcSize - 1);
                float2 shiftedPos = pos + float2(u.shift) / float(max(1, u.scale));
                int2 shiftCell = clamp(int2(floor(shiftedPos)), int2(0), u.srcSize - 1);
                if (mask.read(uint2(baseCell)).r == 0u && mask.read(uint2(shiftCell)).r == 0u) {
                    samplePos = shiftedPos;
                }
            }

            float sx = samplePos.x - 0.5;
            float sy = samplePos.y - 0.5;
            int y0 = int(floor(sy));
            float fy = sy - float(y0);

            // Tuned per-preset beam sharpness, scanline depth, phosphor mask & bloom.
            float hSharp   = (u.crtMode == 1) ? -11.5 : (u.crtMode == 2 ? -7.5 : -5.6);
            float minBeam  = (u.crtMode == 1) ? -5.0  : (u.crtMode == 2 ? -7.8 : -8.6);
            float maxBeam  = (u.crtMode == 1) ? -2.9  : (u.crtMode == 2 ? -3.6 : -3.8);
            float bloomAmt = (u.crtMode == 1) ? 0.07  : (u.crtMode == 2 ? 0.10 : 0.13);
            float maskStr  = (u.crtMode == 1) ? 0.14  : (u.crtMode == 2 ? 0.24 : 0.28);

            float3 row0 = sampleHoriz(img, sx, y0,     u.srcSize, hSharp);
            float3 row1 = sampleHoriz(img, sx, y0 + 1, u.srcSize, hSharp);

            float3 col;
            float boost = 1.0;
            if (useScanlines) {
                float w0 = scanWeight(row0, fy,       minBeam, maxBeam);
                float w1 = scanWeight(row1, 1.0 - fy, minBeam, maxBeam);
                col = row0 * w0 + row1 * w1;
                boost += (u.crtMode == 1) ? 0.18 : (u.crtMode == 2 ? 0.28 : 0.34);
            } else {
                // Crisp sharp vertical blend when scanlines are toggled off.
                float vf = smoothstep(0.25, 0.75, fy);
                col = mix(row0, row1, vf);
            }

            // Subtle phosphor halation glow from wide horizontal + vertical average.
            if (useGlow) {
                float3 wide0 = sampleHoriz(img, sx, y0,     u.srcSize, -1.8);
                float3 wide1 = sampleHoriz(img, sx, y0 + 1, u.srcSize, -1.8);
                float3 halo = mix(wide0, wide1, fy);
                col += halo * bloomAmt;
            }

            // Physical-pixel-aligned phosphor mask (zero moire on 3x Retina OLED).
            if (useMask) {
                int px = int(floor(in.position.x));
                int py = int(floor(in.position.y));
                float3 triad;
                int m3 = px % 3;
                if (m3 == 0)      triad = float3(1.14, 0.86, 0.86);
                else if (m3 == 1) triad = float3(0.86, 1.14, 0.86);
                else              triad = float3(0.86, 0.86, 1.14);

                if (u.crtMode == 3) {
                    // Staggered slot-mask horizontal phosphor bridges.
                    int stagger = (px / 3) & 1;
                    int slotY = (py + stagger * 2) & 3;
                    if (slotY == 0) triad *= 0.84;
                    boost += 0.06;
                }
                col *= mix(float3(1.0), triad, maskStr);
            }

            // Gentle CRT edge vignette when curvature is active.
            if (useCurvature) {
                float2 vig = uv * (1.0 - uv) * 4.0;
                float vPow = (u.crtMode == 3) ? 0.16 : 0.09;
                col *= pow(clamp(vig.x * vig.y, 0.0, 1.0), vPow);
            }

            col *= boost * cornerMask;
            if (u.dimmed != 0) {
                col *= 0.25;
            }

            float3 outRgb = pow(clamp(col, float3(0.0), float3(1.0)), float3(1.0 / 2.2));
            return half4(half3(outRgb), 1.0h);
        }
        """

        func configure(device: MTLDevice?) {
            guard let device else { return }
            self.device = device
            self.queue = device.makeCommandQueue()

            guard let lib = try? device.makeLibrary(source: Self.shaderSource, options: nil),
                  let vert = lib.makeFunction(name: "screenVertex"),
                  let frag = lib.makeFunction(name: "screenFragment") else {
                return
            }

            let desc = MTLRenderPipelineDescriptor()
            desc.vertexFunction = vert
            desc.fragmentFunction = frag
            desc.colorAttachments[0].pixelFormat = .bgra8Unorm
            pipeline = try? device.makeRenderPipelineState(descriptor: desc)

            let dummyDesc = MTLTextureDescriptor.texture2DDescriptor(
                pixelFormat: .r8Uint, width: 1, height: 1, mipmapped: false)
            dummyDesc.usage = .shaderRead
            dummyMaskTexture = device.makeTexture(descriptor: dummyDesc)
            var zero: UInt8 = 0
            dummyMaskTexture?.replace(region: MTLRegionMake2D(0, 0, 1, 1),
                                      mipmapLevel: 0,
                                      withBytes: &zero,
                                      bytesPerRow: 1)
        }

        private func ensureTextures(width: Int, height: Int, needsMask: Bool) {
            guard let device, width > 0, height > 0 else { return }
            if texWidth != width || texHeight != height || colorTexture == nil {
                let cDesc = MTLTextureDescriptor.texture2DDescriptor(
                    pixelFormat: .bgra8Unorm, width: width, height: height, mipmapped: false)
                cDesc.usage = .shaderRead
                colorTexture = device.makeTexture(descriptor: cDesc)
                texWidth = width
                texHeight = height
                maskTexture = nil
            }
            if needsMask && maskTexture == nil {
                let mDesc = MTLTextureDescriptor.texture2DDescriptor(
                    pixelFormat: .r8Uint, width: width, height: height, mipmapped: false)
                mDesc.usage = .shaderRead
                maskTexture = device.makeTexture(descriptor: mDesc)
            }
        }

        /// Resizes the bottom companion Canvas to match the exact aspect ratio of its view container
        /// at a chunky native pixel scale (zero black pillars, zero stretching).
        func handleBottomResize(_ size: CGSize) {
            guard kind == .bottom, size.width >= 80, size.height >= 80 else { return }
            lastBottomSize = size
            let isKeyboard = (bridge.currentBottomScreen == .keyboard)
            lastKeyboardMode = isKeyboard
            let aspect = size.width / size.height
            let baseW: CGFloat = isKeyboard ? 412.0 : 356.0
            let baseH: CGFloat = isKeyboard ? 356.0 : 272.0
            let baseAspect: CGFloat = baseW / baseH
            let rawW: Int
            let rawH: Int
            if aspect >= baseAspect {
                rawH = Int(baseH)
                rawW = Int((baseH * aspect).rounded())
            } else {
                rawW = Int(baseW)
                rawH = Int((baseW / aspect).rounded())
            }
            // Round to even pixel dimensions and clamp within safe engine bounds.
            let targetW = max(340, min(860, (rawW / 2) * 2))
            let targetH = max(268, min(600, (rawH / 2) * 2))
            if targetW != requestedBottomW || targetH != requestedBottomH {
                requestedBottomW = targetW
                requestedBottomH = targetH
                bridge.setBottomSizeWidth(targetW, height: targetH)
            }
        }

        func handleTouch(point: CGPoint, in bounds: CGSize, action: EBTouchAction) {
            guard bounds.width > 1, bounds.height > 1 else { return }
            onTouchActivity()
            let srcW = CGFloat(bridge.bottomWidth)
            let srcH = CGFloat(bridge.bottomHeight)
            let x = Int((point.x / bounds.width) * srcW)
            let y = Int((point.y / bounds.height) * srcH)
            let clampedX = max(0, min(Int(srcW) - 1, x))
            let clampedY = max(0, min(Int(srcH) - 1, y))
            bridge.sendTouchX(clampedX, y: clampedY, action: action)
        }

        func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}

        func draw(in view: MTKView) {
            guard let queue, let pipeline else { return }

            switch kind {
            case .top:
                let gen = bridge.topGeneration
                if gen != lastUploadedGen {
                    bridge.withTopFrame { [weak self] px, mask, w, h, sx, sy, ox, oy, frameGen in
                        guard let self else { return }
                        let useMask = (mask != nil && (sx != 0 || sy != 0))
                        self.ensureTextures(width: w, height: h, needsMask: useMask)
                        self.colorTexture?.replace(region: MTLRegionMake2D(0, 0, w, h),
                                                   mipmapLevel: 0,
                                                   withBytes: px,
                                                   bytesPerRow: w * 4)
                        if useMask, let mask {
                            self.maskTexture?.replace(region: MTLRegionMake2D(0, 0, w, h),
                                                      mipmapLevel: 0,
                                                      withBytes: mask,
                                                      bytesPerRow: w)
                        }
                        self.currentShift = SIMD2<Int32>(Int32(sx), Int32(sy))
                        self.currentOrigin = SIMD2<Int32>(Int32(ox), Int32(oy))
                        self.currentUseMask = useMask ? 1 : 0
                        self.currentDimmed = 0
                        self.lastUploadedGen = frameGen
                    }
                }
            case .bottom:
                if lastBottomSize.width >= 80, (bridge.currentBottomScreen == .keyboard) != lastKeyboardMode {
                    handleBottomResize(lastBottomSize)
                }
                let gen = bridge.bottomGeneration
                if gen != lastUploadedGen {
                    bridge.withBottomFrame { [weak self] px, w, h, ox, oy, dimmed, frameGen in
                        guard let self else { return }
                        self.ensureTextures(width: w, height: h, needsMask: false)
                        self.colorTexture?.replace(region: MTLRegionMake2D(0, 0, w, h),
                                                   mipmapLevel: 0,
                                                   withBytes: px,
                                                   bytesPerRow: w * 4)
                        self.currentShift = .zero
                        self.currentOrigin = SIMD2<Int32>(Int32(ox), Int32(oy))
                        self.currentUseMask = 0
                        self.currentDimmed = dimmed ? 1 : 0
                        self.lastUploadedGen = frameGen
                    }
                }
            }

            guard let colorTexture,
                  let drawable = view.currentDrawable,
                  let passDesc = view.currentRenderPassDescriptor,
                  let cmd = queue.makeCommandBuffer(),
                  let enc = cmd.makeRenderCommandEncoder(descriptor: passDesc) else {
                return
            }

            var uniforms = ScreenUniforms(
                srcSize: SIMD2<Int32>(Int32(texWidth), Int32(texHeight)),
                shift: currentShift,
                origin: currentOrigin,
                scale: kind == .top ? 4 : 3,
                useMask: currentUseMask,
                dimmed: currentDimmed,
                crtMode: crtMode,
                crtFlags: crtFlags
            )

            enc.setRenderPipelineState(pipeline)
            enc.setFragmentTexture(colorTexture, index: 0)
            enc.setFragmentTexture((currentUseMask != 0 ? maskTexture : dummyMaskTexture) ?? dummyMaskTexture, index: 1)
            enc.setFragmentBytes(&uniforms, length: MemoryLayout<ScreenUniforms>.stride, index: 0)
            enc.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
            enc.endEncoding()

            cmd.present(drawable)
            cmd.commit()
        }
    }
}
