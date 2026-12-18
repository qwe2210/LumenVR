import Foundation
import AppKit
import ApplicationServices
import CoreGraphics
import ScreenCaptureKit
import VideoToolbox
import CoreMedia
import AudioToolbox

// Only Mac-side choices can name a capture source. Revalidate window owner
// and ID at open and again before input. Window streams are always silent.
struct DeskSource:Identifiable,Equatable {
    let display:CGDirectDisplayID
    let window:CGWindowID
    let pid:pid_t
    let title:String
    var id:String{"\(display).\(window).\(pid)"}
    static var primary:Self{Self(display:CGMainDisplayID(),window:0,pid:0,title:"Main")}
    static func choices(_ content:SCShareableContent)->[Self]{
        let displays=content.displays.map{Self(display:$0.displayID,window:0,pid:0,title:"Display \($0.displayID) · \($0.width) × \($0.height)")}
        let windows=content.windows.compactMap{ w->Self? in
            guard w.windowLayer==0,w.isOnScreen,w.frame.width>120,w.frame.height>80,
                let owner=w.owningApplication,owner.processID != getpid() else{return nil}
            return Self(display:0,window:w.windowID,pid:owner.processID,title:owner.applicationName+" · "+String((w.title ?? "").prefix(48)))
        }
        return displays+windows.sorted{$0.title<$1.title}
    }
}
enum DesktopAccess:Int { case off, view, control }
// App windows require Accessibility for focus checks as well as permission
// to post events. Only request either after an explicit local user action.
enum DesktopPermission {
    static func canControl(_ sources:[DeskSource])->Bool {
        CGPreflightPostEventAccess() && (sources.allSatisfy{$0.window==0} || AXIsProcessTrusted())
    }
    static func requestControl() {
        if !AXIsProcessTrusted(){
            let prompt=kAXTrustedCheckOptionPrompt.takeUnretainedValue() as String
            _=AXIsProcessTrustedWithOptions([prompt:true] as CFDictionary)
        }else if !CGPreflightPostEventAccess(){
            _=CGRequestPostEventAccess()
        }
    }
}
enum DesktopQuality:Int, CaseIterable {
    case automatic, hd, qhd, uhd, native
    func size(_ w:Int,_ h:Int,mbps:Int)->(Int,Int) {
        let edge=[mbps>=48 ? 1440:1080,1080,1440,2160,max(w,h)][rawValue]
        let factor=min(1,Double(edge)/Double(min(w,h)))
        func scaled(_ v:Int)->Int { max(2,Int((Double(v)*factor/2).rounded())*2) }
        return (scaled(w),scaled(h))
    }
}
// Window capture can show a covered window. Never route a click through
// its rectangle to whichever other application happens to cover it.
struct WindowGate {
    struct Entry {
        let number:CGWindowID, pid:pid_t, rect:CGRect
        var layer:Int=0
        static func visible()->[Entry]{
            let info=CGWindowListCopyWindowInfo([.optionOnScreenOnly,.excludeDesktopElements],kCGNullWindowID) as? [[String:Any]] ?? []
            return info.compactMap{row in
                guard let pid=row[kCGWindowOwnerPID as String] as? Int32,
                      let number=row[kCGWindowNumber as String] as? UInt32,
                      let bounds=row[kCGWindowBounds as String] as? [String:Any],
                      let rect=CGRect(dictionaryRepresentation:bounds as CFDictionary),
                      rect.width>1,rect.height>1,(row[kCGWindowAlpha as String] as? Double ?? 1)>0 else{return nil}
                return Entry(number:number,pid:pid,rect:rect,layer:row[kCGWindowLayer as String] as? Int ?? 0)
            }
        }
        func matches(_ s:DeskSource)->Bool{number==s.window && pid==s.pid && s.window != 0}
    }
    static func target(_ s:DeskSource,_ list:[Entry],_ message:Message,verifiedOverlay:Bool=false)->CGRect?{
        guard let entry=list.first(where:{$0.matches(s)}) else{return nil}
        if let key=message["key"] as? String {
            // Accessibility reports the focused window by geometry. Reject
            // ambiguous twins, even when both belong to the same process.
            guard key != "CmdTab",!list.contains(where:{
                $0.pid==entry.pid && $0.number != entry.number &&
                abs($0.rect.minX-entry.rect.minX)<1.5 && abs($0.rect.minY-entry.rect.minY)<1.5 &&
                abs($0.rect.width-entry.rect.width)<1.5 && abs($0.rect.height-entry.rect.height)<1.5
            }) else{return nil}
            return entry.rect
        }
        guard let x=message["x"] as? Double,let y=message["y"] as? Double,
              let p=DesktopPointer.position(x,y,entry.rect),
              list.first(where:{(!verifiedOverlay || $0.layer==0) && $0.rect.contains(p)})?.matches(s)==true else{return nil}
        return entry.rect
    }
    static func attribute(_ element:AXUIElement,_ name:String)->CFTypeRef?{
        var v:CFTypeRef?
        guard AXUIElementCopyAttributeValue(element,name as CFString,&v) == .success else{return nil}
        return v
    }
    static func matches(_ w:AXUIElement,_ rect:CGRect)->Bool{
        guard let p=attribute(w,kAXPositionAttribute),let s=attribute(w,kAXSizeAttribute),
              CFGetTypeID(p)==AXValueGetTypeID(),CFGetTypeID(s)==AXValueGetTypeID() else{return false}
        var origin=CGPoint.zero,size=CGSize.zero
        guard AXValueGetValue(p as! AXValue,.cgPoint,&origin),AXValueGetValue(s as! AXValue,.cgSize,&size) else{return false}
        return abs(rect.minX-origin.x)<1.5 && abs(rect.minY-origin.y)<1.5 &&
               abs(rect.width-size.width)<1.5 && abs(rect.height-size.height)<1.5
    }
    enum Status {case unavailable, focus, covered, ambiguous, sent}
    // Non-interactive system overlays may cover the whole display in
    // CGWindowList. Only look through one when AX hit testing independently
    // identifies the window at that point. Normal windows always block it.
    static func hitWindow(_ s:DeskSource,_ rect:CGRect,_ p:CGPoint)->Bool{
        var item:AXUIElement?
        let system=AXUIElementCreateSystemWide()
        AXUIElementSetMessagingTimeout(system,0.06)
        guard AXUIElementCopyElementAtPosition(system,Float(p.x),Float(p.y),&item) == .success,
              let item else{return false}
        var pid:pid_t=0
        guard AXUIElementGetPid(item,&pid) == .success,pid==s.pid else{return false}
        if let w=attribute(item,kAXWindowAttribute),CFGetTypeID(w)==AXUIElementGetTypeID(){
            return matches(w as! AXUIElement,rect)
        }
        return matches(item,rect)
    }
    static func check(_ s:DeskSource,_ message:Message,begin:Bool,status:inout Status)->CGRect?{
        status = .unavailable
        guard s.pid>0,let app=NSRunningApplication(processIdentifier:s.pid),!app.isTerminated else{return nil}
        let list=Entry.visible()
        guard let rect=list.first(where:{$0.matches(s)})?.rect else{return nil}
        let ax=AXUIElementCreateApplication(s.pid)
        AXUIElementSetMessagingTimeout(ax,0.08)
        func front()->Bool{
            (attribute(ax,kAXFrontmostAttribute) as? Bool) ?? app.isActive
        }
        func focused()->Bool{
            guard front(),let w=attribute(ax,kAXFocusedWindowAttribute),CFGetTypeID(w)==AXUIElementGetTypeID() else{return false}
            return Self.matches(w as! AXUIElement,rect)
        }
        status = .focus
        if message["key"] != nil {
            guard focused() else{return nil}
            status = .ambiguous
            return target(s,Entry.visible(),message)==rect ? rect:nil
        }
        guard let x=message["x"] as? Double,let y=message["y"] as? Double,
              let p=DesktopPointer.position(x,y,rect) else{return nil}
        func verified(_ entries:[Entry])->Bool{
            if target(s,entries,message)==rect{return true}
            return target(s,entries,message,verifiedOverlay:true)==rect && hitWindow(s,rect,p)
        }
        if !begin {
            guard front() else{return nil}
            status = .covered
            return verified(list) ? rect:nil
        }
        // Validate after activation, which is asynchronous. A window
        // moving, closing or being covered during activation cancels input.
        if focused(),verified(Entry.visible()){return rect}
        guard let wins=attribute(ax,kAXWindowsAttribute) as? [AXUIElement] else{return nil}
        let candidates=wins.filter{Self.matches($0,rect)}
        status = .ambiguous
        guard candidates.count==1 else{return nil}
        _=app.activate(options:[])
        AXUIElementSetAttributeValue(ax,kAXFrontmostAttribute as CFString,kCFBooleanTrue)
        AXUIElementPerformAction(candidates[0],kAXRaiseAction as CFString)
        for _ in 0..<18 {
            status = .focus
            if focused(){
                status = .covered
                if verified(Entry.visible()){return rect}
            }
            Thread.sleep(forTimeInterval:0.01)
        }
        return nil
    }
}

struct DesktopPointer {
    var window:DeskSource?
    func send(_ event:CGEvent?){
        guard let event else{return}
        if let w=window,event.type == .keyDown || event.type == .keyUp {
            event.postToPid(w.pid)
        }else{
            // A PID-directed mouse event skips the WindowServer hit test.
            // Use the display path after WindowGate validates the destination.
            event.post(tap:.cghidEventTap)
        }
    }
    static func position(_ x:Double,_ y:Double,_ bounds:CGRect)->CGPoint? {
        guard (0...1).contains(x),(0...1).contains(y),bounds.width>1,bounds.height>1 else{return nil}
        return CGPoint(x:bounds.minX+x*(bounds.width-1),y:bounds.minY+y*(bounds.height-1))
    }
    var held=0, last=CGPoint.zero
    var clickTime=0.0,clickPoint=CGPoint.zero,clickCount=1
    mutating func release(){
        if held != 0 {mouse(held==1 ? .leftMouseUp:.rightMouseUp,held,last);held=0}
    }
    func mouse(_ type:CGEventType,_ button:Int,_ point:CGPoint){
        let e=CGEvent(mouseEventSource:nil,mouseType:type,mouseCursorPosition:point,mouseButton:button==2 ? .right:.left)
        if type != .mouseMoved {e?.setIntegerValueField(.mouseEventClickState,value:Int64(clickCount))}
        send(e)
    }
    mutating func handle(_ m:Message,_ bounds:CGRect) {
        if let key=m["key"] as? String {
            let special:[String:CGKeyCode]=["Return":36,"Delete":51,"Tab":48,"Esc":53,"Left":123,"Right":124,"Up":126,"Down":125]
            if let code=["CmdC":8,"CmdV":9,"CmdX":7,"CmdA":0,"CmdZ":6,"CmdS":1,"CmdTab":48,"CmdF":3][key] {
                for down in [true,false]{
                    let e=CGEvent(keyboardEventSource:nil,virtualKey:CGKeyCode(code),keyDown:down)
                    e?.flags = .maskCommand;send(e)
                }
                return
            }
            let latin:[Character:Int]=Dictionary(uniqueKeysWithValues:zip("abcdefghijklmnopqrstuvwxyz1234567890",[0,11,8,2,14,3,5,4,34,38,40,37,46,45,31,35,12,15,1,17,32,9,13,7,16,6,18,19,20,21,23,22,26,28,25,29]))
            let physical:CGKeyCode?=key.hasPrefix("IME:") && key.count==5 ? latin[key.last!].map{CGKeyCode($0)}:nil
            let code=physical ?? (key=="IME: " ? 49:special[key])
            guard code != nil || (key.count==1 && key.utf8.count<=4 && !key.unicodeScalars.contains{CharacterSet.controlCharacters.contains($0)}) else{return}
            for down in [true,false] {
                let event=CGEvent(keyboardEventSource:nil,virtualKey:code ?? 0,keyDown:down)
                event?.flags=[]
                if code==nil {let chars=Array(key.utf16);event?.keyboardSetUnicodeString(stringLength:chars.count,unicodeString:chars)}
                send(event)
            }
            return
        }
        guard let x=m["x"] as? Double,let y=m["y"] as? Double,
              let p=Self.position(x,y,bounds),let button=m["button"] as? Int,(0...2).contains(button) else{return}
        if held != button {last=p;release()}
        last=p
        if button != 0 && held==0 {
            let now=ProcessInfo.processInfo.systemUptime
            clickCount=(now-clickTime<0.44 && hypot(clickPoint.x-p.x,clickPoint.y-p.y)<8) ? min(3,clickCount+1):1
            clickTime=now;clickPoint=p;held=button
            if window != nil {mouse(.mouseMoved,0,p)}
            mouse(button==1 ? .leftMouseDown:.rightMouseDown,button,p)
        }else{mouse(held==0 ? .mouseMoved:held==1 ? .leftMouseDragged:.rightMouseDragged,held,p)}
        if let delta=m["scroll"] as? Int,delta != 0 {
            let scroll=CGEvent(scrollWheelEvent2Source:nil,units:.pixel,wheelCount:1,wheel1:Int32(clamping:max(-180,min(delta,180))),wheel2:0,wheel3:0)
            scroll?.location=p;send(scroll)
        }
    }
}

// One short-lived capture per request. A new connection always starts with access off.
// Neither a remote message nor reconnect can set or increase this grant.
final class DesktopSession:NSObject,SCStreamOutput,SCStreamDelegate {
    private let queue=DispatchQueue(label:"Lumen.capture",qos:.userInteractive)
    private let soundQueue=DispatchQueue(label:"Lumen.desktop.audio",qos:.userInteractive)
    private let sendAudio=DispatchQueue(label:"Lumen.desktop.sendAudio",qos:.userInteractive)
    private let audioSlots=DispatchSemaphore(value:4)
    private let lock=NSLock()
    private var stopped=false, pointer=DesktopPointer()
    private var blockedUntilUp=false
    private var flow=DesktopFlow(12,limited:false,feedback:false)
    private var pending=false,forceNext=false,lastKey=0.0,configured=0,frameCount=0,lastMeter=0.0
    var limited=false,feedback=false,smooth=false
    private var schedule:DispatchSourceTimer?
    private var lastTick=0.0
    var measured:((String)->Void)?
    var inputStatus:((Int,WindowGate.Status)->Void)?
    private var stream:SCStream?, encoder:VTCompressionSession?
    private var lastFrame:CVPixelBuffer?, lastTime=0.0
    private var pcm=Data()
    private let channel:Channel
    let access:DesktopAccess, quality:DesktopQuality
    let id=UUID().uuidString
    var source=DeskSource.primary
    var slot=0
    var display:CGDirectDisplayID{source.display}
    var sourceLive:Bool{source.window != 0 || CGDisplayIsOnline(display) != 0}
    let audio:Bool
    let gain:()->Float
    var onFailure:(()->Void)?
    var live:Bool {lock.withLock{!stopped}}
    init(_ channel:Channel,_ access:DesktopAccess,_ quality:DesktopQuality,_ audio:Bool,_ gain:@escaping ()->Float) {
        self.channel=channel;self.access=access;self.quality=quality;self.audio=audio;self.gain=gain
    }
    func input(_ m:Message){
        guard access == .control,m["id"] as? String==id,DesktopPermission.canControl([source]),sourceLive,live else{return}
        if source.window==0{
            lock.withLock{if !stopped {pointer.handle(m,CGDisplayBounds(display))}}
            return
        }
        let button=m["button"] as? Int ?? 0
        guard (0...2).contains(button) else{return}
        // A rejected down or an interrupted drag cannot become a fresh
        // click when the pointer re-enters the window while still held.
        let key=m["key"] != nil
        if !key && lock.withLock({
            if button==0 {blockedUntilUp=false}
            return blockedUntilUp
        }) {return}
        let beginning=lock.withLock{pointer.held==0 && button != 0}
        var status=WindowGate.Status.unavailable
        let rect=WindowGate.check(source,m,begin:beginning,status:&status)
        lock.withLock{
            guard !stopped else{return}
            if beginning || key {inputStatus?(slot,rect==nil ? status:.sent)}
            pointer.window=source
            guard let rect else{
                blockedUntilUp=blockedUntilUp || button != 0 || pointer.held != 0
                pointer.release();return
            }
            pointer.handle(m,rect)
        }
    }
    func stop(){
        guard lock.withLock({if stopped{return false};stopped=true;pointer.release();return true}) else{return}
        queue.async { [self] in
            schedule?.cancel();schedule=nil
            stream?.stopCapture(completionHandler:nil);stream=nil;lastFrame=nil
            if let encoder {VTCompressionSessionInvalidate(encoder)}
            encoder=nil
        }
    }
    func fail(){if live {stop();onFailure?()}}
    func stream(_ stream:SCStream,didStopWithError error:Error){fail()}
    func start(_ limit:Int){
        guard access != .off,CGPreflightScreenCaptureAccess() else{fail();return}
        SCShareableContent.getExcludingDesktopWindows(false,onScreenWindowsOnly:true){[weak self] content,_ in
            guard let self else{return}
            self.queue.async {
                guard self.live else{return}
                do{
                    if self.source.window != 0 {
                        guard let w=content?.windows.first(where:{$0.windowID==self.source.window && $0.owningApplication?.processID==self.source.pid}),
                            w.isOnScreen,!self.audio else{throw Failure.unavailable}
                        let filter=SCContentFilter(desktopIndependentWindow:w)
                        try self.configure(filter,Int(w.frame.width*CGFloat(filter.pointPixelScale)),Int(w.frame.height*CGFloat(filter.pointPixelScale)),limit)
                    }else{
                        guard let d=content?.displays.first(where:{$0.displayID==self.display}),
                              let mode=CGDisplayCopyDisplayMode(self.display) else{throw Failure.unavailable}
                        try self.configure(SCContentFilter(display:d,excludingWindows:[]),mode.pixelWidth,mode.pixelHeight,limit)
                    }
                }catch{self.fail()}
            }
        }
    }
    private func configure(_ filter:SCContentFilter,_ sw:Int,_ sh:Int,_ limit:Int)throws {
        guard sw>1,sh>1 else{throw Failure.invalid}
        let (w,h)=quality.size(sw,sh,mbps:limited ? 24:limit)
        flow=DesktopFlow(min(smooth ? 9:limit,max(12,w*h/100000)),limited:limited,feedback:feedback)
        guard max(w,h)<=8192,w*h<=33554432 else{throw Failure.invalid}
        let config=SCStreamConfiguration()
        config.width=w;config.height=h;config.showsCursor=true
        if source.window != 0{
            config.ignoreShadowsSingleWindow=true
            config.shouldBeOpaque=false
            config.backgroundColor=CGColor.clear
            config.pixelFormat=kCVPixelFormatType_32BGRA
        }else{config.pixelFormat=kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange}
        config.minimumFrameInterval=CMTime(value:1,timescale:60);config.queueDepth=3
        config.capturesAudio=audio;config.sampleRate=48000;config.channelCount=2;config.excludesCurrentProcessAudio=true
        let s=SCStream(filter:filter,configuration:config,delegate:self)
        stream=s
        try s.addStreamOutput(self,type:.screen,sampleHandlerQueue:queue)
        if audio {try s.addStreamOutput(self,type:.audio,sampleHandlerQueue:soundQueue)}
        let spec=[kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder:true] as CFDictionary
        guard VTCompressionSessionCreate(allocator:nil,width:Int32(w),height:Int32(h),codecType:kCMVideoCodecType_HEVC,encoderSpecification:spec,imageBufferAttributes:nil,compressedDataAllocator:nil,outputCallback:nil,refcon:nil,compressionSessionOut:&encoder)==noErr,let encoder else{throw Failure.unavailable}
        VTSessionSetProperty(encoder,key:kVTCompressionPropertyKey_RealTime,value:kCFBooleanTrue)
        VTSessionSetProperty(encoder,key:kVTCompressionPropertyKey_AllowFrameReordering,value:kCFBooleanFalse)
        VTSessionSetProperty(encoder,key:kVTCompressionPropertyKey_ExpectedFrameRate,value:(smooth ? 36:60) as CFNumber)
        VTSessionSetProperty(encoder,key:kVTCompressionPropertyKey_MaxKeyFrameInterval,value:180 as CFNumber)
        configured=flow.target
        VTSessionSetProperty(encoder,key:kVTCompressionPropertyKey_AverageBitRate,value:(configured*1000000) as CFNumber)
        guard VTCompressionSessionPrepareToEncodeFrames(encoder)==noErr,live else{throw Failure.unavailable}
        try channel.reply(["op":"desktopReady","id":id,"width":w,"height":h,"sourceWidth":sw,"sourceHeight":sh,"slot":slot,"window":source.window != 0,"control":access == .control,"audio":audio,"ack":feedback,"limited":limited,"smooth":smooth])
        // The 2.4 GHz radio can deliver packets in bursts. Sample the newest
        // uncompressed frame at half the room refresh. A late ACK only frees
        // a slot. It must not immediately launch a burst of renders.
        if smooth {
            let timer=DispatchSource.makeTimerSource(flags:.strict,queue:queue)
            timer.schedule(deadline:.now(),repeating:.nanoseconds(1_000_000_000/36),leeway:.milliseconds(1))
            timer.setEventHandler{[weak self] in
                guard let self else{return}
                let now=ProcessInfo.processInfo.systemUptime
                if now-self.lastTick<0.020 {return}
                self.lastTick=now;self.flush()
            }
            schedule=timer;timer.resume()
        }
        s.startCapture{[weak self] err in if err != nil {self?.fail()}}
        heartbeat()
    }
    // Static desktops may only produce a single sample. Periodically resend it
    // so the decoder can recover without needing local pointer activity.
    private func heartbeat(){
        // TCC and WindowServer queries may block. Do not run these on
        // either the capture or the acknowledgement path.
        DispatchQueue.global(qos:.utility).asyncAfter(deadline:.now()+0.5){[weak self] in
            guard let self,self.live else{return}
            guard self.sourceLive,CGPreflightScreenCaptureAccess(),
                self.access != .control || DesktopPermission.canControl([self.source]) else{self.fail();return}
            self.queue.async {
                guard self.live else{return}
                let now=ProcessInfo.processInfo.systemUptime
                if self.flow.expired(now){self.fail();return}
                if now-self.lastTime>1.8 && self.lastFrame != nil {
                    self.pending=true
                    if !self.smooth {self.flush()}
                }
                self.heartbeat()
            }
        }
    }
    func stream(_ stream:SCStream,didOutputSampleBuffer sample:CMSampleBuffer,of type:SCStreamOutputType){
        guard sample.isValid,live else{return}
        if type == .audio {sound(sample);return}
        guard type == .screen,let attachments=CMSampleBufferGetSampleAttachmentsArray(sample,createIfNecessary:false) as? [[SCStreamFrameInfo:Any]],
              let value=attachments.first?[.status] as? Int else{return}
        if value==SCFrameStatus.blank.rawValue || value==SCFrameStatus.suspended.rawValue {fail();return}
        guard value==SCFrameStatus.complete.rawValue,let pb=sample.imageBuffer else{return}
        lastFrame=pb;pending=true;if !smooth {flush()}
    }
    func acknowledge(_ data:Data){
        guard data.count==9 else{return}
        let key=data.withUnsafeBytes{UInt64(littleEndian:$0.loadUnaligned(as:UInt64.self))}
        let time=ProcessInfo.processInfo.systemUptime
        queue.async{[weak self] in
            guard let self,self.live,self.feedback,self.flow.acknowledge(key,time) else{return}
            if data[8] != 0 && time-self.lastKey>0.25 {self.forceNext=true;self.pending=true}
            self.frameCount+=1
            if self.lastMeter==0 {self.lastMeter=time}
            if time-self.lastMeter>1 {
                let fps=Int((Double(self.frameCount)/(time-self.lastMeter)).rounded())
                self.measured?("\(fps) FPS   ·   \(self.flow.target) Mbps   ·   ACK \(Int(self.flow.meanMS)) ms")
                self.frameCount=0;self.lastMeter=time
            }
            if !self.smooth {self.flush()}
        }
    }
    private func flush(){
        guard pending,live,let encoder,let pb=lastFrame else{return}
        let now=ProcessInfo.processInfo.systemUptime
        guard let key=flow.submit(now) else{return}
        if configured != flow.target {
            configured=flow.target
            VTSessionSetProperty(encoder,key:kVTCompressionPropertyKey_AverageBitRate,value:(configured*1000000) as CFNumber)
        }
        let force=forceNext || now-lastTime>1.8
        pending=false;forceNext=false;lastTime=now
        if force {lastKey=now}
        let opts=force ? [kVTEncodeFrameOptionKey_ForceKeyFrame:true] as CFDictionary:nil
        // HEVC discards alpha. Send the measured rounded-corner radii
        // in the reserved desktop metadata, matched to this exact frame.
        let corners=source.window==0 ? nil:Self.windowCorners(pb)
        let status=VTCompressionSessionEncodeFrame(encoder,imageBuffer:pb,presentationTimeStamp:CMTime(seconds:lastTime,preferredTimescale:60000),duration:.invalid,frameProperties:opts,infoFlagsOut:nil){[weak self] err,_,sample in
            guard let self else{return}
            guard self.live else{return}
            if err != noErr {self.fail();return}
            guard let sample else{
                self.queue.async{self.flow.cancel(key);if !self.smooth {self.flush()}}
                return
            }
            guard var packet=Self.annexB(sample) else{self.fail();return}
            packet.replaceSubrange(0..<8,with:raw(key.littleEndian))
            if let corners{packet.replaceSubrange(8..<12,with:corners)}
            do {
                try self.channel.send(self.slot==0 ? 6:UInt8(11+self.slot),packet,allow:{self.live})
                if !self.feedback {self.queue.async{self.flow.cancel(key);if !self.smooth {self.flush()}}}
            }catch{self.fail()}
        }
        if status != noErr {fail()}
    }
    static func windowCorners(_ pb:CVPixelBuffer)->[UInt8]?{
        guard CVPixelBufferGetPixelFormatType(pb)==kCVPixelFormatType_32BGRA,
              CVPixelBufferLockBaseAddress(pb,.readOnly)==kCVReturnSuccess else{return nil}
        defer{CVPixelBufferUnlockBaseAddress(pb,.readOnly)}
        guard let ptr=CVPixelBufferGetBaseAddress(pb)?.assumingMemoryBound(to:UInt8.self) else{return nil}
        let w=CVPixelBufferGetWidth(pb),h=CVPixelBufferGetHeight(pb),row=CVPixelBufferGetBytesPerRow(pb)
        let limit=min(48,min(w,h)/8)
        return (0..<4).map{side in
            var k=0
            while k<limit {
                let x=side&1==0 ? k:w-1-k,y=side&2==0 ? k:h-1-k
                if ptr[y*row+4*x+3]>=240{break}
                k+=1
            }
            // Diagonal inset = radius * (1 - 1/sqrt(2)). Allow for the
            // chroma filter at the boundary, never test RGB for black.
            return UInt8(min(176,Int(ceil(Double(k)*3.414214))+3))
        }
    }
    static func annexB(_ s:CMSampleBuffer)->Data? {
        guard let format=s.formatDescription,let block=s.dataBuffer else{return nil}
        var bytes=Data(count:88)
        let prefix:[UInt8]=[0,0,0,1]
        let flags=CMSampleBufferGetSampleAttachmentsArray(s,createIfNecessary:false) as? [[CFString:Any]]
        if flags?.first?[kCMSampleAttachmentKey_NotSync] as? Bool != true {
            for i in 0..<3 {
                var ptr:UnsafePointer<UInt8>?,size=0
                guard CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(format,parameterSetIndex:i,parameterSetPointerOut:&ptr,parameterSetSizeOut:&size,parameterSetCountOut:nil,nalUnitHeaderLengthOut:nil)==noErr,let ptr else{return nil}
                bytes.append(contentsOf:prefix);bytes.append(ptr,count:size)
            }
        }
        var raw=Data(count:CMBlockBufferGetDataLength(block))
        guard !raw.isEmpty,raw.count<4_194_000,raw.withUnsafeMutableBytes({CMBlockBufferCopyDataBytes(block,atOffset:0,dataLength:$0.count,destination:$0.baseAddress!)})==noErr else{return nil}
        var pos=0
        while pos+4<=raw.count{
            let len=raw.withUnsafeBytes{Int(UInt32(bigEndian:$0.loadUnaligned(fromByteOffset:pos,as:UInt32.self)))}
            pos+=4
            guard len>0,pos+len<=raw.count else{return nil}
            bytes.append(contentsOf:prefix);bytes.append(raw[pos..<pos+len]);pos+=len
        }
        return bytes
    }
    private func sound(_ sample:CMSampleBuffer){
        let volume=gain()
        guard volume>0,let format=sample.formatDescription,let desc=CMAudioFormatDescriptionGetStreamBasicDescription(format)?.pointee,
              desc.mFormatID==kAudioFormatLinearPCM,desc.mFormatFlags & kAudioFormatFlagIsFloat != 0,desc.mBitsPerChannel==32,desc.mSampleRate==48000,desc.mChannelsPerFrame==2 else{return}
        try? sample.withAudioBufferList{list,_ in
            guard list.count==1 || list.count==2 else{return}
            let planes=list.map{UnsafeBufferPointer(start:$0.mData?.assumingMemoryBound(to:Float.self),count:Int($0.mDataByteSize)/4)}
            let stride=2/planes.count
            guard planes.allSatisfy({$0.count>=sample.numSamples*stride}) else{return}
            for i in 0..<sample.numSamples {
                for ch in 0..<2 {
                    let f=planes[ch/stride][i*stride+ch%stride]*volume
                    var n=Int16(min(1,max(-1,f))*32767)
                    withUnsafeBytes(of:&n){pcm.append(contentsOf:$0)}
                }
                if pcm.count==1920 {
                    let block=pcm;pcm=Data()
                    if audioSlots.wait(timeout:.now()) == .success {
                        sendAudio.async{ [self] in
                            defer{audioSlots.signal()}
                            do {try channel.send(7,block,allow:{self.live})}catch{fail()}
                        }
                    }
                }
            }
        }
    }
}
