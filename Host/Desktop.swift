import Foundation
import CoreGraphics
import ScreenCaptureKit
import VideoToolbox
import CoreMedia
import AudioToolbox

enum DesktopAccess:Int { case off, view, control }
enum DesktopQuality:Int, CaseIterable {
    case automatic, hd, qhd, uhd, native
    func size(_ w:Int,_ h:Int,mbps:Int)->(Int,Int) {
        let edge=[mbps>=48 ? 1440:1080,1080,1440,2160,max(w,h)][rawValue]
        let factor=min(1,Double(edge)/Double(min(w,h)))
        func scaled(_ v:Int)->Int { max(2,Int((Double(v)*factor/2).rounded())*2) }
        return (scaled(w),scaled(h))
    }
}
struct DesktopPointer {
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
        e?.post(tap:.cghidEventTap)
    }
    mutating func handle(_ m:Message,_ bounds:CGRect) {
        if let key=m["key"] as? String {
            let special:[String:CGKeyCode]=["Return":36,"Delete":51,"Tab":48,"Esc":53,"Left":123,"Right":124,"Up":126,"Down":125]
            let code=special[key]
            guard code != nil || (key.count==1 && key.utf8.count<=4 && !key.unicodeScalars.contains{CharacterSet.controlCharacters.contains($0)}) else{return}
            for down in [true,false] {
                let event=CGEvent(keyboardEventSource:nil,virtualKey:code ?? 0,keyDown:down)
                event?.flags=[]
                if code==nil {let chars=Array(key.utf16);event?.keyboardSetUnicodeString(stringLength:chars.count,unicodeString:chars)}
                event?.post(tap:.cghidEventTap)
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
            mouse(button==1 ? .leftMouseDown:.rightMouseDown,button,p)
        }else{mouse(held==0 ? .mouseMoved:held==1 ? .leftMouseDragged:.rightMouseDragged,held,p)}
        if let delta=m["scroll"] as? Int,delta != 0 {
            CGEvent(scrollWheelEvent2Source:nil,units:.pixel,wheelCount:1,wheel1:Int32(clamping:max(-180,min(delta,180))),wheel2:0,wheel3:0)?.post(tap:.cghidEventTap)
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
    private var flow=DesktopFlow(12,limited:false,feedback:false)
    private var pending=false,forceNext=false,lastKey=0.0,configured=0,frameCount=0,lastMeter=0.0
    var limited=false,feedback=false,smooth=false
    private var schedule:DispatchSourceTimer?
    private var lastTick=0.0
    var measured:((String)->Void)?
    private var stream:SCStream?, encoder:VTCompressionSession?
    private var lastFrame:CVPixelBuffer?, lastTime=0.0
    private var pcm=Data()
    private let channel:Channel
    let access:DesktopAccess, quality:DesktopQuality
    let id=UUID().uuidString
    let display=CGMainDisplayID()
    let audio:Bool
    let gain:()->Float
    var onFailure:(()->Void)?
    var live:Bool {lock.withLock{!stopped}}
    init(_ channel:Channel,_ access:DesktopAccess,_ quality:DesktopQuality,_ audio:Bool,_ gain:@escaping ()->Float) {
        self.channel=channel;self.access=access;self.quality=quality;self.audio=audio;self.gain=gain
    }
    func input(_ m:Message){
        guard access == .control,m["id"] as? String==id,CGPreflightPostEventAccess(),CGMainDisplayID()==display else{return}
        lock.withLock{if !stopped {pointer.handle(m,CGDisplayBounds(display))}}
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
                    guard let d=content?.displays.first(where:{$0.displayID==self.display}),
                          let mode=CGDisplayCopyDisplayMode(self.display) else{throw Failure.unavailable}
                    try self.configure(d,mode,limit)
                }catch{self.fail()}
            }
        }
    }
    private func configure(_ d:SCDisplay,_ mode:CGDisplayMode,_ limit:Int)throws {
        let (w,h)=quality.size(mode.pixelWidth,mode.pixelHeight,mbps:limited ? 24:limit)
        flow=DesktopFlow(min(smooth ? 9:limit,max(12,w*h/100000)),limited:limited,feedback:feedback)
        guard max(w,h)<=8192,w*h<=33554432 else{throw Failure.invalid}
        let config=SCStreamConfiguration()
        config.width=w;config.height=h;config.showsCursor=true
        config.pixelFormat=kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange
        config.minimumFrameInterval=CMTime(value:1,timescale:60);config.queueDepth=3
        config.capturesAudio=audio;config.sampleRate=48000;config.channelCount=2;config.excludesCurrentProcessAudio=true
        let s=SCStream(filter:SCContentFilter(display:d,excludingWindows:[]),configuration:config,delegate:self)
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
        try channel.reply(["op":"desktopReady","id":id,"width":w,"height":h,"sourceWidth":mode.pixelWidth,"sourceHeight":mode.pixelHeight,"control":access == .control,"audio":audio,"ack":feedback,"limited":limited,"smooth":smooth])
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
            guard self.display==CGMainDisplayID(),CGPreflightScreenCaptureAccess(),
                self.access != .control || CGPreflightPostEventAccess() else{self.fail();return}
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
            do {
                try self.channel.send(6,packet,allow:{self.live})
                if !self.feedback {self.queue.async{self.flow.cancel(key);if !self.smooth {self.flush()}}}
            }catch{self.fail()}
        }
        if status != noErr {fail()}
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
