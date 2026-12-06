# LiteCam for Windows — proposed design

Status: approved by the user on 2026-12-06 with "ok build it now". Implementation in progress.

## Purpose

Replace the user's OBS virtual-camera workflow with a small Windows application serving Discord and other Windows camera consumers, as well as a separate OSC facial-tracking output for VRChat. The user explicitly requests a toggle between these outputs. The user supplies a video file, VDO.Ninja receiver link, or phone video source for camera mode, and phone expression data for OSC mode. Remember each mode's last source and settings. Keep PC resource use low.

The user also wants iPhone 3D facial tracking. Preserve expression data through a separate tracking connection; a virtual camera transports video frames, not ARKit blend shapes.

## Known environment and requirements

- Windows 11 Pro, build 26300; NVIDIA RTX 3080 and AMD graphics are present.
- Visual Studio 2022 C++ Build Tools and .NET 8/10 SDKs are installed.
- Available Apple devices: iPhone XS, iPhone 11, and an unspecified iPad Pro. The iPad's TrueDepth capability and installed app/OS compatibility must be checked before using it.
- User plays VRChat on PC and may use both monitor and headset modes.
- No exact webcam-based tracking app/module has been identified. Do not claim compatibility with an unnamed tracker.
- Phone connection preference was not specified. Propose local Wi-Fi first; USB networking is optional and device/network dependent.

## Approaches

1. Recommended: Windows camera/OSC app plus a supported existing iPhone tracking app. Native media processing handles local files; a browser component is loaded only for VDO.Ninja. The Windows app owns the phone expression receiver and direct VRChat OSC sender so the mode toggle actually controls output. This limits PC tracking work and avoids building and signing an iOS companion. VRCFaceTracking remains an optional separate legacy-avatar workflow, not a required hidden process.
2. Custom Windows and iOS companion apps. A single iOS app could explicitly coordinate camera video and ARKit expressions, but this adds Apple development/signing, installation, and maintenance requirements. It is not part of the proposed first release.

Windows camera output starts with Media Foundation's Windows 11 virtual-camera API. DirectShow is a compatibility contingency only if an actual target application fails the first compatibility test. This is a technical decision left to implementation, not another user preference question.

## User behavior

- Main output toggle: Virtual camera / VRChat OSC. Start and Stop apply to the selected output. Exactly one pipeline is active; simultaneous outputs are outside this first release.
- Switching while running first stops the old pipeline, clears its last frame/tracking state as appropriate, releases its resources, then starts the selected pipeline using that mode's saved settings. Switching while stopped only changes selection. Failed startup leaves the app stopped with a visible error; it never silently restores the previous output. Serialize mode changes so rapid toggling cannot leave both running.
- Virtual camera mode exposes LiteCam as a Windows camera for Discord and other compatible applications. OSC mode sends expressions to VRChat and shuts down camera decoding/browser capture. A still-open camera consumer receives a neutral/black frame or a clean stream end, never continued source video; test this behavior explicitly.
- Select Video file, VDO.Ninja, or Phone video; enter the source manually or browse for a file.
- Phone video initially uses a VDO.Ninja publishing session on the phone and its receiver link on the PC. An already installed phone webcam driver can be supported through ordinary camera capture if required later; no proprietary phone-driver integration is promised.
- Start/Stop camera, output resolution/FPS, file looping, optional preview, fit-to-frame, and mute source audio.
- Fit preserves aspect ratio with letterboxing. Rotation and mirror controls are provided for phone orientation; do not silently mirror the outgoing image.
- Save the selected output mode plus separate camera and OSC profiles atomically under the current user's LocalAppData directory. Camera settings include source type, path/link, output profile, loop, rotation, and mirror. OSC settings include phone sender address/protocol, local receiver port, destination host/port, and calibration. Recover from corrupt settings with safe defaults and a visible message.
- Restore settings at launch but require Start before transmitting. An explicitly enabled auto-start option may be added later.
- Start/Stop and errors are visible. Missing files, invalid links, camera installation failures, disconnected publishers, and unsupported codecs must produce actionable messages.
- Closing the window stops output and exits by default. A deliberate Minimize to tray action keeps the camera running; Exit from the tray stops it.
- Register an independently named camera. Installation must not overwrite OBS's device. Provide installation and removal actions, requesting Windows elevation only where needed.
- The app supplies camera video, not a virtual microphone. File/network audio stays muted to prevent feedback.

## iPhone facial tracking

Desktop: iPhone TrueDepth/ARKit app -> LiteCam expression receiver -> VRChat native OSC facial tracking -> an avatar configured for that input. Initially support iFacialMocap's documented network format, verified against its implementation/protocol and physical-device traffic before claiming compatibility. Do not buy, install, or configure a phone app silently. Extra phone protocols are later extensions.

The current VRChat direct input is /tracking/face/v1, carrying a 102-byte OSC blob in the documented Unified Expressions order. Map incoming ARKit expressions explicitly; clamp valid values, reject invalid/non-finite packets, and zero unsupported keys. Verify mapping and binary encoding with independent fixtures. Enable OSC and use an avatar with Face Tracking and Use All Tracking Keys configured. Legacy avatar-parameter mappings are not automatically compatible; explain this and offer the existing VRCFT workflow as an external alternative rather than claiming universal avatar support.

Provide a short setup guide in the Windows app: install the phone app, connect to the same reachable local network, enter the PC receiver address/port, allow local-network access, calibrate, enable VRChat OSC, and verify a compatible avatar. Default the OSC destination to local VRChat with an editable endpoint. Bind the phone receiver only when OSC mode runs, validate the configured sender, and explain port conflicts rather than terminating other software. Never change an existing VRCFT installation or its settings automatically.

OSC mode does not start the video pipeline. The phone performs expression estimation; LiteCam parses, maps, and transmits at a capped rate without an inference model. Drop stale samples. On Stop, a mode change, or source timeout, send neutral state before stopping output when the destination is reachable. The exact timeout and calibration/smoothing implementation are builder decisions, with latency visible in testing. No background OSC sends are allowed after Camera mode becomes active.

Files and VDO.Ninja video are camera-mode inputs only in this first release. They cannot become facial-expression OSC without adding an inference model. The output toggle restores the appropriate source profile rather than pretending both output types consume identical data.

Headset: keep the virtual camera available for video, but clearly explain that the iPhone ARKit route does not provide reliable facial tracking when a headset hides the upper face. Headset-compatible eye/lower-face hardware or another tracker would be a separate integration once the headset is known.

Do not promise that Safari/VDO.Ninja camera publishing and a separate ARKit app can capture simultaneously on one Apple device. The Windows toggle controls the PC pipelines; the user may also need to switch the foreground phone app between VDO.Ninja video and ARKit tracking. Show the needed phone action while waiting for the selected source. A combined iOS capture app and concurrent output mode are outside this proposal.

## Implementation boundaries

- Small Windows desktop control application; C++ for the native camera/media components. UI toolkit is left to implementation, prioritizing simple packaging and low idle resource use.
- Media Foundation virtual camera and custom media source use Windows-supported allocators and lifecycle rules. No custom kernel driver.
- Decode local video through native hardware-capable APIs where supported. Document supported codecs/containers and surface failures; do not claim every video format works.
- VDO.Ninja requires a WebRTC/browser receiver. Prefer WebView2 loaded on demand, with an explicit bounded frame-transfer adapter into the camera source. Browser-to-camera transfer, minimized operation, and source disconnect/reconnect require early measured validation.
- Prefer GPU surfaces and conversion where viable. Do not use PNG/JPEG screenshots, base64 frame messages, or an unbounded CPU frame queue as the steady-state capture architecture.
- Use a bounded latest-frame buffer and pacing; discard stale frames rather than accumulating delay. Output black after a short documented source-loss timeout instead of freezing a private image indefinitely. Retry live sources with backoff; Stop cancels retry and releases resources.
- Camera consumers must receive correctly negotiated size, format, timestamps, and cadence. Multiple consumer sessions must not multiply source decoders.
- Validate external URLs and expose no privileged native commands to remote browser content. Remembered URLs may include access tokens; omit full URLs from logs.

## Performance and acceptance

Default profile: 640x480 at 30 FPS. Offer 1280x720 at 30 FPS; higher profiles only after profiling. Preview is off by default and must not run a second decoder when enabled.

Provisional engineering budgets, not measured promises: stopped idle below 1% total CPU; native file mode at 480p30 below 3% total CPU; VDO mode below 5% total CPU on the user's PC. Aim below 150 MB private working set for native mode and 400 MB including browser children in VDO mode. Record GPU utilization, private memory, received/output/dropped FPS, and latency separately. If budgets cannot be met, document measured results and improve the bottleneck before claiming optimization.

Tests must cover:

1. Release build and install/remove camera without affecting other cameras.
2. Independent Windows camera consumer enumerates and receives frames; then actual Discord camera selection and call preview plus at least one other independent consumer (for example browser getUserMedia). Test multiple open consumers if supported. Report unavailable interactive verification honestly; do not claim every Windows app works.
3. Any user-selected webcam tracking consumer tested separately. Direct OSC expression transmission is not a webcam compatibility test.
4. File start, loop, stop, missing/corrupt file, source switching, portrait letterboxing, rotation, and settings restore including non-ASCII paths.
5. VDO.Ninja with a real publisher, disconnect/reconnect, Stop during reconnect, tray/minimized operation, and privacy-safe source-loss behavior.
6. Five-minute performance measurements per active mode, preview off/on, followed by a 30-minute stability run for resource growth. Include browser processes and any camera-host resource cost attributable to LiteCam.
7. Phone tracking with physical device and native-OSC-compatible avatar when available. Verify expression mapping, neutral-state handling, rate cap, invalid packets, source timeout, and UDP destination with independent decoder/packet tests before game testing.
8. Repeated Camera -> OSC -> Camera transitions, rapid toggling, failure during switching, saved profiles, process/resource cleanup, and absence of old output. Specifically verify OSC stops in camera mode and browser/decoder resources are released in OSC mode.

## Delivery and limits

Deliver source, reproducible build instructions, release binaries/package, camera install/uninstall instructions, phone setup instructions, and an honest test/performance report. App signing and public distribution are not requested. No OBS runtime dependency, recording, scene composition, cloud relay service, custom iOS app, or built-in face-estimation model in this scope.

Unresolved implementation details are delegated to the builder: UI toolkit, IPC mechanism, safe adapter/format negotiation, codec support list, exact source-loss timeout, packaging, and any justified DirectShow fallback. These choices must preserve the behavior and performance constraints above.

## Primary references

- Microsoft virtual-camera API: https://learn.microsoft.com/en-us/windows/win32/api/mfvirtualcamera/nf-mfvirtualcamera-mfcreatevirtualcamera
- Microsoft camera samples: https://github.com/microsoft/Windows-Camera/tree/master/Samples/VirtualCamera
- Frame Server media-source constraints: https://learn.microsoft.com/en-us/windows-hardware/drivers/stream/frame-server-custom-media-source
- VDO.Ninja embedding: https://docs.vdo.ninja/guides/how-to-use-vdo.ninja-on-a-website
- VRCFT iPhone limitations and networking: https://docs.vrcft.io/docs/hardware/desktop/iphone
- VRCFT iFacialMocap setup: https://docs.vrcft.io/docs/hardware/desktop/iphone/ifacialmocap-iphone
- VRCFT Live Link Face setup: https://docs.vrcft.io/docs/hardware/desktop/iphone/livelink
- VRChat native OSC face input: https://creators.vrchat.com/avatars/face-tracking/osc/
- Apple ARKit face tracking: https://developer.apple.com/documentation/arkit/arfacetrackingconfiguration
