import AppKit
import WebKit
import Carbon
import IOKit.hidsystem
import JavaRuntimeSupport
import ServiceManagement

let title = "摸鱼弹琴猫"
let testing = CommandLine.arguments.contains("--self-test")
let seedTest = testing && CommandLine.arguments.contains("--seed-test")
let restoreTest = testing && CommandLine.arguments.contains("--restore-test")

final class PetPanel: NSPanel {
    override var canBecomeKey: Bool { false }
    override var canBecomeMain: Bool { false }
}

final class PointerView: NSView {
    var send: ((Int, NSPoint) -> Void)?
    var context: ((NSPoint) -> Void)?
    private var controlClick = false
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }
    override func rightMouseDown(with event: NSEvent) { context?(event.locationInWindow) }
    override func mouseDown(with event: NSEvent) {
        controlClick = event.modifierFlags.contains(.control)
        if controlClick { context?(event.locationInWindow) }
        else { send?(1, event.locationInWindow) }
    }
    override func mouseDragged(with event: NSEvent) {
        if !controlClick { send?(0, event.locationInWindow) }
    }
    override func mouseUp(with event: NSEvent) {
        if !controlClick { send?(2, event.locationInWindow) }
        controlClick = false
    }
}

// A non-key panel cannot rely on cursor rectangles. The pointer itself is the
// artwork, so no global cursor hiding or separate WebKit overlay is needed.
final class PetCursor {
    private var images: [NSImage] = []
    private var cursors: [NSCursor] = []
    private var scale: CGFloat = 0
    private var current: NSCursor?

    func load(_ urls: [String]) -> Bool {
        guard NSCursor.responds(to:#selector(NSCursor.javaSetAllowsCursorSet(inBackground:))) else { return false }
        images = urls.compactMap { url in
            guard let payload = url.split(separator: ",").last,
                  let data = Data(base64Encoded: String(payload)) else { return nil }
            return NSImage(data: data)
        }
        return images.count == 2
    }

    func cursor(_ kind: Int, at size: CGFloat) -> NSCursor? {
        guard (1...2).contains(kind), size > 0 else { return nil }
        if scale != size {
            scale = size
            let f = size / 1.886
            let tips = [NSPoint(x:120,y:40), NSPoint(x:28,y:32)]
            cursors = zip(images,tips).map { image,tip in
                let bounds = NSSize(width:image.size.width*f, height:image.size.height*f)
                let scaled = NSImage(size:bounds, flipped:false) { rect in
                    image.draw(in:rect)
                    return true
                }
                return NSCursor(image:scaled, hotSpot:NSPoint(x:tip.x*f,y:tip.y*f))
            }
        }
        return cursors[kind-1]
    }

    func show(_ cursor: NSCursor) {
        if current == nil { NSCursor.javaSetAllowsCursorSet(inBackground:true) }
        current = cursor
        cursor.set()
    }
    func restore() {
        guard let current else { return }
        // Do not replace a cursor already chosen by the next window.
        if let system = NSCursor.currentSystem {
            if abs(system.image.size.width-current.image.size.width)<0.1 &&
                hypot(system.hotSpot.x-current.hotSpot.x,system.hotSpot.y-current.hotSpot.y)<0.1 {
                NSCursor.arrow.set()
            }
        } else if NSCursor.current === current { NSCursor.arrow.set() }
        NSCursor.javaSetAllowsCursorSet(inBackground:false)
        self.current = nil
    }
}

// A fixed keycap and an existing piano position, never text from the event.
struct PianoKey {
    let anchor: String
    let cap: String
}
private let keyLayout: [Int:PianoKey] = {
    var keys = [Int:PianoKey]()
    func add(_ anchor: String, _ group: [Int:String]) {
        for (code,cap) in group {
            precondition(keys[code] == nil)
            keys[code] = PianoKey(anchor: anchor, cap: cap)
        }
    }
    let letters = [0,11,8,2,14,3,5,4,34,38,40,37,46,45,31,35,12,15,1,17,32,9,13,7,16,6]
    for (code,letter) in zip(letters,"ABCDEFGHIJKLMNOPQRSTUVWXYZ") {
        add(String(letter),[code:String(letter)])
    }
    add("Q",[kVK_ANSI_Grave:"`", kVK_ANSI_1:"1", kVK_Escape:"⎋", kVK_Tab:"⇥",
             kVK_CapsLock:"⇪", kVK_Shift:"⇧", kVK_Function:"fn", kVK_ISO_Section:"§"])
    add("W",[kVK_ANSI_2:"2", kVK_Control:"⌃"])
    add("E",[kVK_ANSI_3:"3", kVK_Option:"⌥"])
    add("R",[kVK_ANSI_4:"4", kVK_Command:"⌘", kVK_JIS_Eisu:"英"])
    add("T",[kVK_ANSI_5:"5"])
    add("Y",[kVK_ANSI_6:"6", kVK_Space:"␣", kVK_JIS_Kana:"あ"])
    add("U",[kVK_ANSI_7:"7", kVK_RightCommand:"⌘"])
    add("I",[kVK_ANSI_8:"8", kVK_ANSI_Comma:",", kVK_RightOption:"⌥", kVK_LeftArrow:"←",
             kVK_Help:"?", kVK_ForwardDelete:"⌦", kVK_ANSI_KeypadClear:"⌧", kVK_ANSI_Keypad0:"0",
             kVK_ANSI_Keypad1:"1", kVK_ANSI_Keypad4:"4", kVK_ANSI_Keypad7:"7"])
    add("O",[kVK_ANSI_9:"9", kVK_ANSI_Period:".", kVK_ANSI_Semicolon:";", kVK_RightControl:"⌃",
             kVK_Home:"↖", kVK_End:"↘", kVK_UpArrow:"↑", kVK_DownArrow:"↓", kVK_ANSI_KeypadEquals:"=",
             kVK_ANSI_Keypad2:"2", kVK_ANSI_Keypad5:"5", kVK_ANSI_Keypad8:"8"])
    add("P",[kVK_ANSI_0:"0", kVK_ANSI_Minus:"-", kVK_ANSI_Equal:"=", kVK_Delete:"⌫",
             kVK_ANSI_LeftBracket:"[", kVK_ANSI_RightBracket:"]", kVK_ANSI_Backslash:"\\",
             kVK_ANSI_Quote:"'", kVK_ANSI_Slash:"/", kVK_Return:"↩", kVK_RightShift:"⇧",
             kVK_RightArrow:"→", kVK_PageUp:"⇞", kVK_PageDown:"⇟", kVK_ContextualMenu:"☰",
             kVK_ANSI_Keypad3:"3", kVK_ANSI_Keypad6:"6", kVK_ANSI_Keypad9:"9",
             kVK_ANSI_KeypadDecimal:".", kVK_ANSI_KeypadMultiply:"×", kVK_ANSI_KeypadPlus:"+",
             kVK_ANSI_KeypadDivide:"÷", kVK_ANSI_KeypadMinus:"−", kVK_ANSI_KeypadEnter:"⌤",
             kVK_JIS_Yen:"¥", kVK_JIS_Underscore:"_", kVK_JIS_KeypadComma:","])
    let functions = [kVK_F1,kVK_F2,kVK_F3,kVK_F4,kVK_F5,kVK_F6,kVK_F7,kVK_F8,kVK_F9,kVK_F10,
                     kVK_F11,kVK_F12,kVK_F13,kVK_F14,kVK_F15,kVK_F16,kVK_F17,kVK_F18,kVK_F19,kVK_F20]
    let anchors = Array("QWERTT" + "YUIOPP" + "IOPIOPIO")
    for (i,code) in functions.enumerated() {
        add(String(anchors[i]),[code:"F\(i+1)"])
    }
    return keys
}()

// Generic Shift/Command flags stay set when the opposite key is still down.
private let sideMasks: [Int:Int32] = [
    kVK_Shift:NX_DEVICELSHIFTKEYMASK, kVK_RightShift:NX_DEVICERSHIFTKEYMASK,
    kVK_Control:NX_DEVICELCTLKEYMASK, kVK_RightControl:NX_DEVICERCTLKEYMASK,
    kVK_Option:NX_DEVICELALTKEYMASK, kVK_RightOption:NX_DEVICERALTKEYMASK,
    kVK_Command:NX_DEVICELCMDKEYMASK, kVK_RightCommand:NX_DEVICERCMDKEYMASK
]
private func pianoKey(_ code: Int, type: CGEventType, flags: CGEventFlags, repeating: Bool) -> PianoKey? {
    guard !repeating else { return nil }
    if type == .flagsChanged {
        if let mask = sideMasks[code] {
            guard flags.rawValue & UInt64(mask) != 0 else { return nil }
        } else if code == kVK_Function {
            guard flags.contains(.maskSecondaryFn) else { return nil }
        } else if code != kVK_CapsLock {
            return nil
        }
    } else {
        guard type == .keyDown, sideMasks[code] == nil, code != kVK_Function, code != kVK_CapsLock,
              flags.intersection([.maskCommand,.maskControl,.maskAlternate]).isEmpty else { return nil }
    }
    return keyLayout[code]
}
private let pianoCallback: CGEventTapCallBack = { _, type, event, context in
    let unchanged = Unmanaged.passUnretained(event)
    guard let context else { return unchanged }
    let app = Unmanaged<PetApp>.fromOpaque(context).takeUnretainedValue()
    if type == .tapDisabledByTimeout || type == .tapDisabledByUserInput {
        DispatchQueue.main.async { app.inputInterrupted() }
        return unchanged
    }
    guard !IsSecureEventInputEnabled(),
          let key = pianoKey(Int(event.getIntegerValueField(.keyboardEventKeycode)), type: type,
                             flags: event.flags, repeating: event.getIntegerValueField(.keyboardEventAutorepeat) != 0)
    else { return unchanged }
    app.note(key)
    return unchanged
}

struct PetSettings: Codable {
    let skin, species: Int
    let volume, x, y: Double
    let muted, playing: Bool
    static func decode(_ text: String) -> PetSettings? {
        guard let p = try? JSONDecoder().decode(Self.self, from: Data(text.utf8)),
              (0...8).contains(p.skin), (0...8).contains(p.species),
              p.volume > 0, p.volume <= 1, (0...1).contains(p.x), (0...1).contains(p.y) else { return nil }
        return p
    }
}

extension NSScreen {
    var petID: String? {
        guard let id = deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber,
              let uuid = CGDisplayCreateUUIDFromDisplayID(id.uint32Value)?.takeRetainedValue() else { return nil }
        return CFUUIDCreateString(nil, uuid) as String
    }
}

final class PetApp: NSObject, NSApplicationDelegate, WKNavigationDelegate, NSMenuDelegate, WKScriptMessageHandler {
    let panel = PetPanel(contentRect: .zero, styleMask: [.borderless, .nonactivatingPanel],
                         backing: .buffered, defer: false)
    let toggle = NSMenuItem(title: "开启跨应用打字响应…", action: #selector(changeInput), keyEquivalent: "")
    var bar: NSStatusItem!
    let menu = NSMenu(title: title)
    let sizeMenu = NSMenu(title: "桌宠大小")
    let sizeOptions = [(80,"小　80%（默认）"),(100,"中　100%"),(125,"大　125%")]
    let login = NSMenuItem(title: "开机自动启动", action: #selector(changeLogin), keyEquivalent: "")
    let permissionStatus = NSMenuItem(title: "输入监控", action: nil, keyEquivalent: "")
    var testLogin: SMAppService.Status = .notRegistered
    var loginStatus: SMAppService.Status { testing ? testLogin : SMAppService.mainApp.status }
    var hasAccess: Bool { testing ? false : CGPreflightListenEventAccess() }
    let testSuite = "local.moyu.size-test." + (UUID(uuidString: ProcessInfo.processInfo.environment["MOYU_TEST_ID"] ?? "") ?? UUID()).uuidString
    lazy var preferences = testing ? UserDefaults(suiteName: testSuite)! : UserDefaults.standard
    var displayID: String?
    func savedScreen() -> NSScreen? {
        if let id = preferences.string(forKey: "petDisplay"),
           let match = NSScreen.screens.first(where: { $0.petID == id }) { return match }
        return NSScreen.main ?? NSScreen.screens.first
    }
    func userContentController(_ controller: WKUserContentController, didReceive message: WKScriptMessage) {
        guard message.frameInfo.isMainFrame, message.webView === web, message.name == "savePet",
              let text = message.body as? String, let settings = PetSettings.decode(text),
              let data = try? JSONEncoder().encode(settings) else { NSLog("桌宠偏好格式无效，未保存");return }
        preferences.set(String(decoding: data, as: UTF8.self), forKey: "petSettings")
        preferences.set(displayID, forKey: "petDisplay")
    }
    var savedSize: Int {
        let value = preferences.integer(forKey: "petSizePercent")
        return sizeOptions.contains { $0.0 == value } ? value : 80
    }
    let pointerView = PointerView()
    let petCursor = PetCursor()
    var hoverCursor: NSCursor?
    var menuTracking = false
    var lastCursorCheck: TimeInterval = 0
    var showingContext = false
    var testMenuOpened = false
    var web: WKWebView!
    var tap: CFMachPort?
    var source: CFRunLoopSource?
    var requestedAccess = false
    var timer: Timer?
    var down = false
    var lastPoint: NSPoint?
    var sequence = 0
    var ready = false

    func applicationDidFinishLaunching(_ notification: Notification) {
        guard let screen = savedScreen(),
              let file = Bundle.main.url(forResource: "Desktop", withExtension: "html")
        else { fail("无法读取屏幕或本地插画。"); return }
        panel.title = title
        displayID = screen.petID
        panel.setFrame(screen.visibleFrame, display: false)
        panel.isOpaque = false
        panel.backgroundColor = .clear
        panel.hasShadow = false
        panel.hidesOnDeactivate = false
        panel.isFloatingPanel = true
        panel.level = .floating
        panel.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .ignoresCycle]
        panel.ignoresMouseEvents = true
        panel.isReleasedWhenClosed = false
        let config = WKWebViewConfiguration()
        var initial = "window.initialPetSize=\(savedSize);"
        if let text = preferences.string(forKey: "petSettings") {
            if let settings = PetSettings.decode(text), let data = try? JSONEncoder().encode(settings) {
                initial += "window.initialPet=\(String(decoding: data, as: UTF8.self));"
            } else { NSLog("无法读取桌宠偏好，使用默认外观") }
        }
        config.userContentController.add(self, name: "savePet")
        config.userContentController.addUserScript(WKUserScript(
            source: initial, injectionTime: .atDocumentStart, forMainFrameOnly: true))
        config.websiteDataStore = .nonPersistent()
        config.mediaTypesRequiringUserActionForPlayback = []
        config.preferences.javaScriptCanOpenWindowsAutomatically = false
        let content = panel.contentView!
        web = WKWebView(frame: content.bounds, configuration: config)
        web.autoresizingMask = [.width, .height]
        web.navigationDelegate = self
        web.underPageBackgroundColor = .clear
        web.setValue(false, forKey: "drawsBackground")
        content.addSubview(web)
        pointerView.frame = content.bounds
        pointerView.autoresizingMask = [.width, .height]
        pointerView.send = { [weak self] kind, point in self?.pointer(kind, point) }
        pointerView.context = { [weak self] point in self?.openContext(at: point) }
        content.addSubview(pointerView)
        panel.disableCursorRects()
        makeMenu()
        web.loadFileURL(file, allowingReadAccessTo: file)
        panel.orderFrontRegardless()
        DispatchQueue.main.asyncAfter(deadline: .now()+15) { [weak self] in
            if let self, !self.ready { self.fail("桌宠加载超时。") }
        }
    }

    func makeMenu() {
        menu.delegate = self
        menu.addItem(withTitle: title, action: nil, keyEquivalent: "")
        menu.addItem(.separator())
        menu.addItem(withTitle: "试听一个音", action: #selector(sample), keyEquivalent: "")
        let sizes = menu.addItem(withTitle: sizeMenu.title, action: nil, keyEquivalent: "")
        sizes.submenu = sizeMenu
        sizeMenu.autoenablesItems = false
        for (percent,label) in sizeOptions {
            let item = sizeMenu.addItem(withTitle: label, action: #selector(changeSize(_:)), keyEquivalent: "")
            item.tag = percent
            item.target = self
            item.isEnabled = false
        }
        checkSize()
        menu.addItem(login)
        menu.addItem(.separator())
        menu.addItem(permissionStatus)
        menu.addItem(toggle)
        menu.addItem(withTitle: "在访达中显示当前应用", action: #selector(revealApp), keyEquivalent: "")
        menu.addItem(withTitle: "打开输入监控设置", action: #selector(openSettings), keyEquivalent: "")
        menu.addItem(withTitle: "移到当前屏幕", action: #selector(home), keyEquivalent: "")
        menu.addItem(.separator())
        menu.addItem(withTitle: "退出" + title, action: #selector(quit), keyEquivalent: "q")
        for item in menu.items where item.action != nil { item.target = self }
        guard !testing else { return }
        bar = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        bar.button?.image = NSImage(systemSymbolName: "pawprint.fill", accessibilityDescription: title)
        bar.button?.toolTip = title
        bar.menu = menu
    }

    func refreshLogin() {
        let status = loginStatus
        login.state = status == .enabled ? .on : .off
        login.title = status == .requiresApproval ? "开机自动启动（待系统批准）…" : "开机自动启动"
    }
    func loginNotice(_ message: String, allowCancel: Bool = false) {
        guard !testing else { return }
        let alert = NSAlert()
        alert.messageText = message
        alert.informativeText = "请将当前应用放在固定的「应用程序」目录，检查「系统设置 → 通用 → 登录项」。登录时只打开桌宠，不开启打字响应。"
        alert.addButton(withTitle: "知道了")
        alert.addButton(withTitle: "打开登录项设置")
        if allowCancel { alert.addButton(withTitle: "取消自动启动申请") }
        switch alert.runModal() {
        case .alertSecondButtonReturn: SMAppService.openSystemSettingsLoginItems()
        case .alertThirdButtonReturn: setLogin(false)
        default: break
        }
    }
    @objc func changeLogin() {
        switch loginStatus {
        case .requiresApproval: loginNotice("需要在系统设置中允许自动启动", allowCancel: true)
        case .enabled: setLogin(false)
        case .notRegistered: setLogin(true)
        default: loginNotice("系统未找到当前应用，无法设置自动启动")
        }
    }
    func setLogin(_ enabled: Bool) {
        defer { refreshLogin() }
        do {
            if testing { testLogin = enabled ? .enabled : .notRegistered }
            else if enabled { try SMAppService.mainApp.register() }
            else { try SMAppService.mainApp.unregister() }
            if enabled && loginStatus == .requiresApproval {
                loginNotice("需要在系统设置中允许自动启动", allowCancel: true)
            } else if loginStatus != (enabled ? .enabled : .notRegistered) {
                loginNotice("系统尚未确认登录项更改")
            }
        } catch { loginNotice("登录项更改失败：\(error.localizedDescription)") }
    }
    func checkSize() {
        for item in sizeMenu.items { item.state = item.tag == savedSize ? .on : .off }
    }
    @objc func changeSize(_ sender: NSMenuItem) {
        guard ready, sender.menu === sizeMenu else { return }
        let percent = sender.tag
        web.evaluateJavaScript("desktopSize(\(percent))") { [weak self] value, error in
            guard let self else { return }
            guard value as? Int == percent else {
                self.fail(error?.localizedDescription ?? "无法调整桌宠大小。")
                return
            }
            self.preferences.set(percent, forKey: "petSizePercent")
            self.checkSize()
            self.lastPoint = nil
        }
    }
    func openContext(at point: NSPoint) {
        guard ready, !down, !showingContext else { return }
        showingContext = true
        sequence += 1
        hoverCursor = nil
        petCursor.restore()
        web.evaluateJavaScript("desktopContext(\(point.x),\(panel.frame.height-point.y))") { [weak self] result,error in
            guard let self else { return }
            defer { self.showingContext = false; self.lastPoint = nil }
            if let error { self.fail(error.localizedDescription);return }
            guard result as? Bool == true else { return }
            self.menu.popUp(positioning: nil, at: point, in: self.pointerView)
            if testing {
                guard self.testMenuOpened, self.tap == nil else { self.fail("context menu");return }
                self.checkTransparency()
            }
        }
    }

    func menuWillOpen(_ menu: NSMenu) {
        menuTracking = true
        sequence += 1
        hoverCursor = nil
        petCursor.restore()
        refreshLogin()
        let authorized = hasAccess
        if let tap, !authorized || !CGEvent.tapIsEnabled(tap: tap) {
            stopInput()
            indicateInterruption()
        }
        refreshPermission(authorized, active: tap != nil)
        guard testing else { return }
        testMenuOpened = menu.items.contains(toggle) && toggle.target === self && toggle.state == .off
        RunLoop.main.perform(inModes: [.eventTracking, .default]) { menu.cancelTrackingWithoutAnimation() }
    }
    func menuDidClose(_ menu: NSMenu) {
        menuTracking = false
        lastPoint = nil
    }

    @objc func quit() { NSApp.terminate(nil) }
    @objc func sample() { note(PianoKey(anchor: "A", cap: "A")) }
    func note(_ key: PianoKey) {
        guard ready else { return }
        web.callAsyncJavaScript("desktopNote(anchor,cap)", arguments: ["anchor":key.anchor,"cap":key.cap],
                                in: nil, in: .page, completionHandler: nil)
    }
    @objc func home() {
        guard let screen = NSScreen.screens.first(where: { $0.frame.contains(NSEvent.mouseLocation) }) ?? NSScreen.main else { return }
        sequence += 1
        hoverCursor = nil
        petCursor.restore()
        displayID = screen.petID
        panel.setFrame(screen.visibleFrame, display: true)
        web.evaluateJavaScript("desktopHome()", completionHandler: nil)
        lastPoint = nil
    }
    func applicationDidChangeScreenParameters(_ notification: Notification) {
        guard ready, let screen = savedScreen() else { return }
        displayID = screen.petID
        sequence += 1
        hoverCursor = nil
        petCursor.restore()
        lastPoint = nil
        down = false
        panel.setFrame(screen.visibleFrame, display: true)
        web.evaluateJavaScript("canvas.onpointercancel();resize()", completionHandler: nil)
    }

    func pointer(_ kind: Int, _ point: NSPoint) {
        guard ready else { return }
        if kind == 1 { down = true }
        if kind == 2 { down = false }
        lastPoint = point
        sequence += 1
        let id = sequence
        let x = point.x, y = panel.frame.height-point.y
        web.evaluateJavaScript("[desktopPointer(\(kind),\(x),\(y)),s]") { [weak self] value,error in
            guard let self, id == self.sequence else { return }
            guard let result = value as? [Double], result.count == 2 else {
                self.fail(error?.localizedDescription ?? "无法获取指针位置。");return
            }
            self.hoverCursor = self.petCursor.cursor(Int(result[0]),at:result[1])
            let passThrough = testing || (self.hoverCursor == nil && !self.down)
            if self.panel.ignoresMouseEvents != passThrough {
                self.panel.ignoresMouseEvents = passThrough
                // WindowServer can report the underlying window until the next frame.
                if !passThrough {
                    DispatchQueue.main.asyncAfter(deadline:.now()+1.0/60) { [weak self] in
                        guard let self, self.sequence == id else { return }
                        self.refreshCursor()
                    }
                }
            }
            self.refreshCursor()
        }
    }
    func refreshCursor() {
        lastCursorCheck = ProcessInfo.processInfo.systemUptime
        guard let hoverCursor, !showingContext, !menuTracking, !panel.ignoresMouseEvents,
              panel.isVisible, panel.isOnActiveSpace, NSApp.modalWindow == nil,
              panel.frame.contains(NSEvent.mouseLocation),
              NSWindow.windowNumber(at:NSEvent.mouseLocation,belowWindowWithWindowNumber:0) == panel.windowNumber
        else { petCursor.restore();return }
        petCursor.show(hoverCursor)
    }
    func monitorPointer() {
        guard ready, !showingContext, !menuTracking else { return }
        if let tap, !CGEvent.tapIsEnabled(tap: tap) { inputInterrupted() }
        let p = panel.convertPoint(fromScreen: NSEvent.mouseLocation)
        guard !down, p != lastPoint else {
            if hoverCursor != nil && ProcessInfo.processInfo.systemUptime-lastCursorCheck > 0.1 { refreshCursor() }
            return
        }
        if !panel.frame.contains(NSEvent.mouseLocation) {
            panel.ignoresMouseEvents = true
            hoverCursor = nil
            petCursor.restore()
        } else if let old = lastPoint, hypot(old.x-p.x,old.y-p.y)>32 {
            panel.ignoresMouseEvents = true
        }
        pointer(0, p)
    }

    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) { awaitArt() }
    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) { fail("绘图进程意外退出，请重新打开。") }
    func awaitArt() {
        web.evaluateJavaScript("desktopError ? -1 : desktopReady && W>0 && lastPose.length>0 ? [art.finger,art.hand] : 0") { [weak self] result,error in
            guard let self else { return }
            if error != nil || result as? Int == -1 { self.fail("本地插画加载失败。");return }
            guard let images = result as? [String] else {
                DispatchQueue.main.asyncAfter(deadline: .now()+0.1) { self.awaitArt() }
                return
            }
            guard self.petCursor.load(images) else { self.fail("手绘指针加载失败。");return }
            self.ready = true
            for item in self.sizeMenu.items { item.isEnabled = true }
            if testing { self.selfTest();return }
            self.timer = Timer.scheduledTimer(withTimeInterval: 1/60, repeats: true) { [weak self] _ in
                self?.monitorPointer()
            }
        }
    }

    func refreshPermission(_ authorized: Bool, active: Bool) {
        permissionStatus.title = !authorized ? "输入监控：未授权或已失效" :
            (active ? "输入监控：已授权，响应中" : "输入监控：已授权，未开启响应")
        if !active && !toggle.title.contains("中断") {
            toggle.title = authorized ? "开启跨应用打字响应" : "开启跨应用打字响应…"
        }
    }
    @objc func changeInput() {
        guard !testing else { return }
        if tap != nil { stopInput();return }
        if !hasAccess {
            let alert = NSAlert()
            alert.messageText = "开启跨应用打字响应？"
            alert.informativeText = "需要「系统设置 → 隐私与安全性 → 输入监控」权限。开启后，字母、数字、符号和功能键等会让猫弹琴，键帽会短暂显示在桌面上。仅在本机即时处理物理键位，不读取输入文本、不保存或上传。系统安全输入期间暂停。共享屏幕或输入敏感信息前请右键猫咪关闭。"
            alert.addButton(withTitle: "取消")
            alert.addButton(withTitle: "继续")
            guard alert.runModal() == .alertSecondButtonReturn else { return }
            if !requestedAccess {
                requestedAccess = true
                _ = CGRequestListenEventAccess()
            }
            guard hasAccess else {
                showIssue(.permission);return
            }
        }
        guard let port = CGEvent.tapCreate(tap: .cgSessionEventTap, place: .tailAppendEventTap,
            options: .listenOnly, eventsOfInterest: (1 << CGEventType.keyDown.rawValue) | (1 << CGEventType.flagsChanged.rawValue),
            callback: pianoCallback, userInfo: Unmanaged.passUnretained(self).toOpaque())
        else { showIssue(hasAccess ? .start : .permission);return }
        guard let runLoopSource = CFMachPortCreateRunLoopSource(nil, port, 0) else {
            CFMachPortInvalidate(port)
            showIssue(.source);return
        }
        tap = port;source = runLoopSource
        CFRunLoopAddSource(CFRunLoopGetMain(), runLoopSource, .commonModes)
        CGEvent.tapEnable(tap: port, enable: true)
        guard CGEvent.tapIsEnabled(tap: port) else { stopInput();showIssue(.enable);return }
        displayInput(true)
    }
    func displayInput(_ active: Bool) {
        toggle.title = active ? "关闭跨应用打字响应" : "开启跨应用打字响应…"
        toggle.state = active ? .on : .off
        bar?.button?.title = active ? " ♪" : ""
        web.evaluateJavaScript("desktopInput(\(active))", completionHandler: nil)
    }
    @objc func revealApp() {
        NSWorkspace.shared.activateFileViewerSelecting([Bundle.main.bundleURL])
    }
    enum InputIssue: String, CaseIterable {
        case permission = "输入监控权限尚未对当前应用生效"
        case start = "无法创建打字响应服务"
        case source = "无法连接打字响应服务"
        case enable = "打字响应服务启动失败"
    }
    func issueAlert(_ issue: InputIssue) -> NSAlert {
        let a = NSAlert()
        a.messageText = issue.rawValue
        let reason = issue == .permission
            ? "请在「系统设置 → 隐私与安全性 → 输入监控」核对当前应用。开关已打开时先退出并重开这份应用。若升级后仍未生效，请用访达确认路径，仅移除旧版条目，再添加当前副本。"
            : "系统权限检查已通过，但应用未能启动响应。无需重复授权，请退出并重新打开这份应用。"
        a.informativeText = reason + "\n重开后请右键猫咪 → 开启跨应用打字响应。\n\n当前应用：" + Bundle.main.bundlePath
        a.addButton(withTitle: "知道了")
        a.addButton(withTitle: "在访达中显示当前应用")
        if issue == .permission { a.addButton(withTitle: "打开输入监控设置") }
        return a
    }
    func showIssue(_ issue: InputIssue) {
        switch issueAlert(issue).runModal() {
        case .alertSecondButtonReturn: revealApp()
        case .alertThirdButtonReturn: openSettings()
        default: break
        }
    }
    @objc func openSettings() {
        guard let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_ListenEvent"),
              NSWorkspace.shared.open(url) else {
            let info = NSAlert()
            info.messageText = "请手动打开「系统设置 → 隐私与安全性 → 输入监控」"
            info.runModal()
            return
        }
    }
    func inputInterrupted() {
        guard let tap, !CGEvent.tapIsEnabled(tap: tap) else { return }
        stopInput()
        indicateInterruption()
    }
    func indicateInterruption() {
        toggle.title = "打字响应已中断，点此重新开启…"
        web.evaluateJavaScript("desktopInput(false,true)", completionHandler: nil)
    }
    func stopInput() {
        if let tap { CGEvent.tapEnable(tap: tap, enable: false);CFMachPortInvalidate(tap) }
        if let source { CFRunLoopRemoveSource(CFRunLoopGetMain(), source, .commonModes) }
        tap = nil;source = nil
        displayInput(false)
        web?.evaluateJavaScript("resetNotes()", completionHandler: nil)
    }
    func applicationWillTerminate(_ notification: Notification) {
        petCursor.restore()
        if testing && !seedTest { preferences.removePersistentDomain(forName: testSuite) }
        timer?.invalidate()
        if tap != nil { stopInput() }
    }
    func fail(_ message: String) {
        petCursor.restore()
        panel.ignoresMouseEvents = true
        if testing { print("FAIL",message);exit(1) }
        let a = NSAlert();a.messageText = title;a.informativeText = message;a.runModal()
        NSApp.terminate(nil)
    }
    func selfTest() {
        if restoreTest {
            guard savedSize == 100, tap == nil, displayID == NSScreen.main?.petID,
                  preferences.string(forKey: "petDisplay") == "missing-test-screen" else {
                fail("screen fallback or defaults");return
            }
            web.evaluateJavaScript("""
            skin===2&&species===6&&muted&&Math.abs(previous-.32)<1e-6&&!playing&&
            !document.body.classList.contains('play')&&!inputActive&&sizePercent===100&&
            Math.abs(pet.x/W-.42)<.001&&Math.abs(pet.y/H-.47)<.001&&
            lastPose.startsWith('--2')&&audio===undefined
            """) { value,error in
                guard value as? Bool == true else { self.fail(error?.localizedDescription ?? "restored state");return }
                print("PASS: persisted settings, missing screen fallback, no automatic monitoring")
                NSApp.terminate(nil)
            }
            return
        }
        refreshLogin()
        guard menu.items.contains(login), login.target === self, login.state == .off else { fail("login default");return }
        changeLogin()
        guard login.state == .on else { fail("login on");return }
        changeLogin()
        guard login.state == .off else { fail("login off");return }
        testLogin = .requiresApproval
        refreshLogin()
        changeLogin()
        guard login.title.contains("批准"), login.state == .off, testLogin == .requiresApproval else { fail("approval");return }
        testLogin = .notFound
        changeLogin()
        guard testLogin == .notFound else { fail("missing service");return }
        testLogin = .notRegistered
        refreshPermission(true, active: false)
        guard permissionStatus.title.contains("未开启"), toggle.state == .off else { fail("preflight");return }
        refreshPermission(false, active: false)
        guard permissionStatus.title.contains("失效"), tap == nil else { fail("permission");return }
        guard savedSize == 80, sizeMenu.items.filter({ $0.state == .on }).map(\.tag) == [80],
              preferences.object(forKey: "petSizePercent") == nil,
              menu.items.contains(where: { $0.submenu === sizeMenu }) else {
            fail("size menu");return
        }
        for (code,mask) in sideMasks {
            let flags = CGEventFlags(rawValue: UInt64(mask))
            guard pianoKey(code,type:.flagsChanged,flags:flags,repeating:false) != nil,
                  pianoKey(code,type:.flagsChanged,flags:.maskShift,repeating:false) == nil else {
                fail("modifier press or release");return
            }
        }
        for flags: CGEventFlags in [.maskCommand,.maskControl,.maskAlternate] {
            guard pianoKey(kVK_Return,type:.keyDown,flags:flags,repeating:false) == nil else {
                fail("shortcut");return
            }
        }
        guard pianoKey(kVK_Space,type:.keyUp,flags:[],repeating:false) == nil,
              pianoKey(kVK_Space,type:.keyDown,flags:[],repeating:true) == nil,
              pianoKey(kVK_VolumeUp,type:.keyDown,flags:[],repeating:false) == nil,
              pianoKey(kVK_CapsLock,type:.flagsChanged,flags:[],repeating:false) != nil else {
            fail("key filter");return
        }
        web.evaluateJavaScript("sizePercent") { value,_ in
            guard value as? Int == 80 else { self.fail("initial size");return }
            self.testPartners()
        }
    }
    func testPartners() {
        let test = """
        const delay=ms=>new Promise(resolve=>setTimeout(resolve,ms));
        const click=([x,y])=>{for(const k of [0,1,2])desktopPointer(k,pet.x+s*x,pet.y+s*y)};
        const peak=()=>{const a=new Float32Array(probe.fftSize);probe.getFloatTimeDomainData(a);return Math.max(...a)};
        const origin=[pet.x,pet.y],levels=[];
        window.addEventListener('error',e=>window.fxError=e.message);
        if(!desktopContext(pet.x,pet.y))return 'context';
        click([0,-130]);
        if(reaction||audio)return 'blank';
        for(const i of [8,0,1,2,3,4,5,6,7]){
          if(i!==8){
            click(btn(2));
            for(let j=0;j<2&&pages[2]!==Math.floor(i/3)*3;j++)click(slot(halfArc));
            click(slot(itemAngle(i%3)));click(btn(2));
          }
          fish.x=0;fish.y=0;
          click([0,0]);
          if(!reaction||!effect||species!==i)return 'hit '+i;
          if(i===8){window.probe=audio.createAnalyser();probe.fftSize=16384;master.connect(probe)}
          const current=effect;
          click([0,0]);
          if(effect!==current||pet.x!==origin[0]||pet.y!==origin[1])return 'repeat';
          await delay(315);
          const v=peak();
          if(audio.state!=='running'||v<.001||!reaction||window.fxError||!reaction.start||
             last<=reaction.start||fish.y===0)return 'audio or motion '+i+' '+v+' '+window.fxError;
          levels.push(v.toFixed(3));
          if(i===8){
            await delay(870);
            if(reaction)return 'return';
          }else if(i===3){
            click(btn(0));click(slot(muteAngle));
            if(effect||!muted)return 'mute';
            await delay(500);
            if(peak()>.0001)return 'tail';
            click(slot(muteAngle));click(btn(0));
          }else{
            click(btn(2));click(slot(itemAngle(i%3)));click(btn(2));
            if(reaction||effect)return 'cancel';
          }
          await delay(400);
        }
        fish.x=fish.y=0;
        desktopPointer(1,pet.x,pet.y);
        desktopPointer(0,W*.5,H*.5);
        desktopPointer(2,W*.5,H*.5);
        if(effect||reaction||pet.x!==W*.5)return 'drag';
        species=8;desktopHome();
        return 'ok '+levels.join(',');
        """
        web.callAsyncJavaScript(test, arguments: [:], in: nil, in: .page) { result in
            guard case .success(let value) = result, let message = value as? String, message.hasPrefix("ok ") else {
                self.fail("partner test: \(result)");return
            }
            print("WKWebView partner peaks:",message)
            self.testSize([125,80,100])
        }
    }
    func testSize(_ sizes: [Int]) {
        guard let next = sizes.first else { testInteractions();return }
        let index = sizeMenu.indexOfItem(withTag: next)
        guard index >= 0 else { fail("missing size");return }
        sizeMenu.performActionForItem(at: index)
        web.evaluateJavaScript("sizePercent") { value,error in
            guard error == nil, value as? Int == next,
                  self.sizeMenu.items.filter({ $0.state == .on }).map(\.tag) == [next],
                  UserDefaults(suiteName: self.testSuite)?.integer(forKey: "petSizePercent") == next else {
                self.fail("stored size or checkmark");return
            }
            self.testSize(Array(sizes.dropFirst()))
        }
    }
    func testInteractions() {
        guard !panel.isKeyWindow, !panel.canBecomeKey, panel.ignoresMouseEvents,
              !panel.isOpaque, panel.isVisible, tap == nil else { fail("panel");return }
        for issue in InputIssue.allCases {
            let alert = issueAlert(issue)
            guard alert.informativeText.contains(Bundle.main.bundlePath),
                  alert.buttons.count == (issue == .permission ? 3 : 2),
                  alert.buttons[1].title.contains("访达") else { fail("input guidance");return }
        }
        displayInput(true)
        guard toggle.state == .on && tap == nil else { fail("indicator");return }
        displayInput(false)
        indicateInterruption()
        guard toggle.title.contains("中断"),toggle.state == .off,tap == nil else { fail("interruption");return }
        let caps = keyLayout.map { [$0.value.anchor,$0.value.cap] }
        guard let encoded = try? JSONEncoder().encode(caps) else { fail("key layout");return }
        let test = """
        (()=>{if(!guide.textContent.includes('中断'))return 'interruption';
        desktopInput(false);
        if(!playing||names[1].length!==9||names[2].length!==9)return 'assets';
        if(Math.abs(s-Math.max(.01,Math.min(.67,W/940,H/580))*2/3)>1e-6)return 'scale';
        if(desktopPointer(0,1,1))return 'pass-through';
        if(desktopPointer(0,pet.x,pet.y)!==1||document.querySelector('#hand'))return 'finger';
        function click([a,b]){for(const k of [0,1,2])desktopPointer(k,pet.x+s*a,pet.y+s*b)}
        if(desktopContext(1,1)||inputActive)return 'background';
        for(const percent of [80,125,100])for(const x of [W-2,2])for(const y of [H-2,2]){
          desktopSize(percent);
          desktopPointer(0,pet.x,pet.y);
          desktopPointer(1,pet.x,pet.y);
          if(desktopPointer(0,x,y)!==1)return 'drag cursor';
          desktopPointer(2,x,y);
          if(side!==(x===2?1:-1))return 'drag';
          desktopPointer(0,pet.x,pet.y);
          for(let i=0;i<3;i++){
            const [a,b]=btn(i);if(desktopPointer(0,pet.x+s*a,pet.y+s*b)!==2)return 'hand';
          }
          click(btn(0));updateGuide();
          const [mx,my]=slot(muteAngle);
          if(desktopPointer(0,pet.x+s*mx,pet.y+s*my)!==2)return 'panel cursor';
          const r=guide.getBoundingClientRect();
          if(guide.hidden||r.left<0||r.top<0||r.right>W||r.bottom>H)return 'guide bounds';
          if(r.bottom>pet.y-173*s&&r.top<pet.y+242*s)return 'guide overlaps cat';
          for(let t=-34;t<=34;t++){
            const [u,v]=slot(t),px=pet.x+u*s,py=pet.y+v*s;
            if(Math.hypot(px-clamp(px,r.left,r.right),py-clamp(py,r.top,r.bottom))<cap*s)return 'guide overlaps menu';
          }
          if(desktopPointer(0,r.left+r.width/2,r.top+r.height/2))return 'guide blocked click';
          desktopInput(true);if(!guide.hidden)return 'guide enabled';
          desktopInput(false);if(guide.hidden)return 'guide disabled';
          click(slot(muteAngle));if(!muted)return 'mute';
          click(slot(muteAngle));if(muted)return 'unmute';
          if(!desktopContext(pet.x,pet.y)||!guide.hidden)return 'context';
        }
        desktopHome();
        desktopPointer(0,pet.x,pet.y);click(btn(2));
        if(species!==8||names[2][species]!=='小丑鱼'||pages[2]!==6||item(2)!==selectedItem())return 'default partner';
        click(slot(34));click(slot(-17));
        if(species!==0||names[2][species]!=='小橘鱼')return 'orange fish';
        click(btn(2));click(btn(2));
        if(pages[2]!==0||item(0)!==selectedItem())return 'reopen partner';
        click(slot(34));click(slot(0));
        if(species!==4)return 'partner';
        click(btn(0));click(slot(34));if(playing)return 'switch';
        click(slot(34));if(!playing)return 'switch back';
        muted=true;updateVolume();
        const previousVoices=voices.size;
        for(const mode of [false,true]){
          playing=mode;
          for(const [anchor,cap] of \(String(decoding:encoded,as:UTF8.self))){
            desktopNote(anchor,cap);
            const n=notes.at(-1),left='QWERTASDFGZXCVB'.includes(anchor);
            if(n.hand!==(left?0:1)||(keyX[n.column]<0)!==left||n.letter!==cap||
               !Number.isFinite(n.pitch)||(!mode&&n.pitch!==typingPitch[anchor]))return 'key layout';
          }
          if(voices.size!==previousVoices)return 'muted key created a voice';
          resetNotes();
        }
        muted=false;updateVolume();
        return 'ok'})()
        """
        web.evaluateJavaScript(test) { value,error in
            guard value as? String == "ok" else { self.fail(error?.localizedDescription ?? "\(String(describing:value))");return }
            guard let space = pianoKey(kVK_Space,type:.keyDown,flags:[],repeating:false) else {
                self.fail("space");return
            }
            self.note(space)
            self.web.evaluateJavaScript("window.meter=audio.createAnalyser();master.connect(meter);notes.length===1&&notes[0].hand===1&&notes[0].letter==='␣'") { value,error in
                guard value as? Bool == true else { self.fail(error?.localizedDescription ?? "space bridge");return }
                self.testAudio()
            }
        }
    }
    func testAudio() {
        DispatchQueue.main.asyncAfter(deadline:.now()+0.12) {
            self.web.evaluateJavaScript("(()=>{let buf=new Float32Array(meter.fftSize);meter.getFloatTimeDomainData(buf);return [audio.state,Math.max(...buf),W,H]})()") { value,error in
                print("WKWebView:",value ?? "nil")
                guard let data=value as? [Any], data[0] as? String=="running",(data[1] as? Double ?? 0)>0.0001 else {self.fail("audio");return}
                self.testRightClick()
            }
        }
    }
    func testRightClick() {
        let point = NSPoint(x: panel.frame.width*0.77, y: panel.frame.height*0.31)
        guard let view = panel.contentView?.hitTest(point) as? PointerView,
              let event = NSEvent.mouseEvent(with: .rightMouseDown, location: point, modifierFlags: [],
                                             timestamp: ProcessInfo.processInfo.systemUptime,
                                             windowNumber: panel.windowNumber, context: nil,
                                             eventNumber: 0, clickCount: 1, pressure: 1)
        else { fail("pointer view hit test");return }
        view.rightMouseDown(with: event)
    }
    func checkTransparency() {
        web.evaluateJavaScript("mouse.inside=false; hide(); resetNotes(); fish.x=0; fish.y=90; [pet.x,pet.y,s]") { value, error in
            guard let pose = value as? [Double], pose.count == 3 else {
                self.fail(error?.localizedDescription ?? "Missing WebKit pose"); return
            }
            DispatchQueue.main.asyncAfter(deadline: .now()+0.15) {
                self.checkSnapshot(pose)
            }
        }
    }
    func checkSnapshot(_ pose: [Double]) {
        web.takeSnapshot(with: nil) { image, error in
            guard let data = image?.tiffRepresentation, let bitmap = NSBitmapImageRep(data: data),
                  bitmap.hasAlpha, let corner = bitmap.colorAt(x: bitmap.pixelsWide-4, y: 4),
                  corner.alphaComponent < 0.01 else {
                self.fail(error?.localizedDescription ?? "Expected transparent WebKit background")
                return
            }
            let scale = CGFloat(bitmap.pixelsWide) / self.web.bounds.width
            for (x,y,expected) in [(0.0,-150.0,0.55),(-145,0,0.70),(0,35,1.0)] {
                let px = Int((pose[0]+x*pose[2])*scale)
                let py = Int((pose[1]+y*pose[2])*scale)
                guard let alpha = bitmap.colorAt(x: px, y: py)?.alphaComponent,
                      abs(alpha-expected) < 0.02 else {
                    self.fail("Unexpected alpha at \(px),\(py): \(String(describing: bitmap.colorAt(x: px,y: py)?.alphaComponent))"); return
                }
                print("WebKit alpha", x, y, alpha)
            }
            print("PASS: transparent web surface, nonactivating panel, pointer routing, drag, partner, modes and Web Audio; input monitoring off")
            if seedTest { self.seedPreferences();return }
            NSApp.terminate(nil)
        }
    }
    func seedPreferences() {
        web.evaluateJavaScript("""
        (()=>{
          const click=([x,y])=>{for(const k of [0,1,2])desktopPointer(k,pet.x+s*x,pet.y+s*y)};
          desktopPointer(1,pet.x,pet.y);desktopPointer(0,W*.42,H*.47);desktopPointer(2,W*.42,H*.47);
          desktopPointer(0,pet.x,pet.y);
          click(btn(1));click(slot(itemAngle(2)));
          click(btn(2));click(slot(halfArc));click(slot(itemAngle(0)));
          click(btn(0));click(slot(railBottom-.32*(railBottom-railTop)));
          click(slot(muteAngle));click(slot(halfArc));
          return skin===2&&species===6&&muted&&!playing;
        })()
        """) { value,error in
            guard value as? Bool == true, let text = self.preferences.string(forKey: "petSettings"),
                  let saved = PetSettings.decode(text), saved.muted, !saved.playing,
                  self.preferences.string(forKey: "petDisplay") == self.displayID else {
                self.fail(error?.localizedDescription ?? "saving preferences");return
            }
            self.preferences.set("missing-test-screen", forKey: "petDisplay")
            self.preferences.synchronize()
            NSApp.terminate(nil)
        }
    }
}
let app = NSApplication.shared
let delegate = PetApp()
app.setActivationPolicy(.accessory)
app.delegate = delegate
app.run()
