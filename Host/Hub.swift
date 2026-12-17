import Foundation
import Darwin

// The width is the stable preference key used by 1.1. Height is never inferred
// from arbitrary remote input. Each entry describes a per-eye transport target.
struct EyeProfile: Equatable {
    let width:Int
    let height:Int
    let headset:String
    init(_ w:Int,_ h:Int,_ title:String=""){width=w;height=h;headset=title}
    static let all=[EyeProfile(1024,1024),EyeProfile(1280,1280),EyeProfile(1536,1536),
                    EyeProfile(1920,1920),EyeProfile(1832,1920,"Quest 3S"),EyeProfile(2064,2208,"Quest 3")]
    static func profile(_ key:Int)->EyeProfile { all.first{$0.width==key} ?? EyeProfile(1920,1920) }
    var dimensions:String {"\(width) × \(height)"}
    var label:String {headset.isEmpty ? dimensions : headset+"   ·   "+dimensions}
    var hevc:Bool {width==2064}
    var codec:String {hevc ? "HEVC":"H.264"}
}
final class Game {
    let process=Process()
    let stream:FileHandle
    var fd:Int32 {stream.fileDescriptor}
    let isDemo: Bool
    var done=false
    let sound:SoundLink?
    init(_ exe:URL,_ manifest:URL,_ demo:Bool,sound:SoundLink?=nil,capture:Bool=false,mbps:Int=64,eye:Int=1920,trace:Bool=true) throws {
        self.sound=sound
        isDemo=demo
        var fds=[Int32](repeating:0,count:2)
        guard socketpair(AF_UNIX,SOCK_STREAM,0,&fds)==0 else {throw Failure.unavailable}
        stream=FileHandle(fileDescriptor:fds[0],closeOnDealloc:true)
        let child=FileHandle(fileDescriptor:fds[1],closeOnDealloc:true)
        socketOptions(fd,timeout:30)
        var buffer:Int32=262144
        setsockopt(fd,SOL_SOCKET,SO_SNDBUF,&buffer,4)
        setsockopt(fds[1],SOL_SOCKET,SO_RCVBUF,&buffer,4)
        var timeout=timeval(tv_sec:3,tv_usec:0)
        setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,socklen_t(MemoryLayout.size(ofValue:timeout)))
        process.executableURL=manifest.deletingLastPathComponent().appendingPathComponent("Launch")
        process.arguments=[exe.path]
        process.currentDirectoryURL=exe.deletingLastPathComponent()
        process.environment=ProcessInfo.processInfo.environment.merging(["XR_RUNTIME_JSON":manifest.path]) {_,v in v}
        let prefs=UserDefaults.standard
        let runtime=manifest.deletingLastPathComponent().deletingLastPathComponent().appendingPathComponent("Frameworks/OpenVR")
        if !prefs.bool(forKey:"xrOnly."+exe.path),FileManager.default.fileExists(atPath:runtime.appendingPathComponent("bin/vrclient.dylib").path){
            process.environment?["LUMEN_OPENVR_ROOT"]=runtime.path
        }
        if prefs.bool(forKey:"intel."+exe.path){process.environment?["LUMEN_FORCE_INTEL"]="1"}
        process.standardInput=child
        let profile=EyeProfile.profile(eye)
        process.environment?["LUMEN_EYE_PX"]=String(profile.width)
        process.environment?["LUMEN_EYE_HEIGHT"]=String(profile.height)
        process.environment?["LUMEN_MBPS"]=String(mbps)
        process.environment?["LUMEN_TRACE"]=trace ? "1":"0"
        let audio=Pipe()
        if demo && sound != nil {
            process.standardOutput=audio; process.environment?["LUMEN_SOUND"]="1"
        }
        try process.run()
        if demo && sound != nil {sound?.pipe(audio.fileHandleForReading)}
        else if capture {sound?.capture(process.processIdentifier)}
        try? child.close()
    }
    func stop(){
        sound?.stop()
        shutdown(fd,SHUT_RDWR)
        if isDemo && process.isRunning {process.terminate()}
    }
}
// Only a digest of a public key is remembered. The signing key stays on Quest.
final class DirectRequest {
    private let signal=DispatchSemaphore(value:0)
    private let lock=NSLock()
    private var decision:Bool?
    func answer(_ yes:Bool) {
        lock.withLock{if decision==nil{decision=yes;signal.signal()}}
    }
    func wait()->Bool {
        guard signal.wait(timeout:.now()+15) == .success else{return false}
        return lock.withLock{decision==true}
    }
}
enum DirectTrust {
    #if LUMEN_TEST
    static var remembered:String?
    #else
    static var remembered:String?{
        get{UserDefaults.standard.string(forKey:"trustedDirectHeadset")}
        set{UserDefaults.standard.set(newValue,forKey:"trustedDirectHeadset")}
    }
    #endif
}
final class Hub {
    let beaconID=String(format:"%04X",UInt16.random(in:1...65535))
    let lan:Bool
    let direct:Bool
    static func digits()->String{String(format:"%06d",Int.random(in:0..<1000000))}
    private var secret:String
    var pin:String {state.withLock{secret}}
    let mode:Channel.Mode
    var confirm:((DirectRequest?)->Void)?
    private var pending:DirectRequest?
    private func authorize(_ fingerprint:String)throws {
        if DirectTrust.remembered==fingerprint{return}
        guard let confirm else{throw Failure.invalid}
        let request=DirectRequest()
        guard state.withLock({if !running{return false};pending=request;return true}) else{throw Failure.link}
        confirm(request)
        let allowed=request.wait()
        state.withLock{pending=nil}
        confirm(nil)
        guard allowed && state.withLock({running}) else {throw Failure.invalid}
        DirectTrust.remembered=fingerprint
    }
    let listener:Int32
    let shelf:Shelf?
    let games:[URL]
    let mbps:Int,eye:Int,trace:Bool,capture:Bool
    private var volume=0.8
    var stats:((String,Int,Double,Double,String)->Void)?
    func gain(_ value:Double){state.withLock{volume=max(0,min(1,value))}}
    func command(_ id:String?){
        guard let link=state.withLock({client}) else{return}
        DispatchQueue.global().async{
            if let id {try? link.reply(["op":"launch","game":id])}
            else {try? link.reply(["op":"leave"])}
        }
    }
    let resources:URL
    let event:(String,Bool)->Void
    var report:((String,String?)->Void)?
    func configure(_ name:String,_ password:String){
        guard let link=state.withLock({client}) else{report?("","未连接");return}
        DispatchQueue.global().async{ [self] in
            do{try link.reply(["op":"configure","name":name,"secret":password])}
            catch{report?("","发送失败，请重新连接后再试")}
        }
    }
    private let state=NSLock()
    private weak var client:Channel?
    private var running=true
    private var peer:Int32 = -1
    init(lan:Bool,direct:Bool=false,shelf:Shelf?,games:[URL],resources:URL,mbps:Int=64,eye:Int=1920,trace:Bool=true,capture:Bool=false,event:@escaping (String,Bool)->Void) throws {
        mode=direct ? .direct:lan ? .lan:.usb
        secret=direct ? "":lan ? Hub.digits():randomBytes(32).map{String(format:"%02x",$0)}.joined()
        self.lan=lan;self.direct=direct;self.event=event;self.shelf=shelf;self.games=games;self.mbps=mbps;self.eye=eye;self.trace=trace;self.capture=capture; self.resources=resources
        let sock=socket(AF_INET,SOCK_STREAM,0)
        guard sock>=0 else {throw Failure.unavailable}
        var one:Int32=1
        setsockopt(sock,SOL_SOCKET,SO_REUSEADDR,&one,4)
        var addr=sockaddr_in()
        addr.sin_len=UInt8(MemoryLayout<sockaddr_in>.size)
        addr.sin_family=sa_family_t(AF_INET); addr.sin_port=port.bigEndian
        #if PAIRING_TEST
        addr.sin_addr.s_addr=inet_addr("127.0.0.1")
        #else
        addr.sin_addr.s_addr=lan ? INADDR_ANY : inet_addr("127.0.0.1")
        #endif
        guard withUnsafePointer(to:&addr, {$0.withMemoryRebound(to:sockaddr.self,capacity:1) {bind(sock,$0,16)}})==0,
              listen(sock,3)==0 else {close(sock);throw Failure.unavailable}
        listener=sock
    }
    func stop() {
        state.lock();defer{state.unlock()}
        guard running else{return}
        running=false;pending?.answer(false)
        if peer>=0 {shutdown(peer,SHUT_RDWR)}
        shutdown(listener,SHUT_RDWR)
    }
    func run() {
        DispatchQueue.global(qos:.userInitiated).async { [self] in
            defer {close(listener)}
            #if !PAIRING_TEST
            var next=Date.distantPast
            #endif
            var failures=0,blockedUntil=Date.distantPast
            while true {
                #if !PAIRING_TEST
                if lan && Date()>=next {
                    Beacon.send(id:beaconID,direct:direct)
                    next=Date().addingTimeInterval(0.9)
                }
                #endif
                var ready=pollfd(fd:listener,events:Int16(POLLIN),revents:0)
                let n=poll(&ready,1,300)
                if !state.withLock({running}) {return}
                if n<=0 {continue}
                let f=accept(listener,nil,nil)
                if f<0 {continue}
                if Date()<blockedUntil || (direct && !Beacon.isDirectPeer(f)){close(f);continue}
                socketOptions(f)
                state.lock()
                if !running {state.unlock();close(f);return}
                peer=f;state.unlock()
                var paired=false
                do {
                    let channel=try Channel(f,mode,pin)
                    let identity=try channel.headset()
                    if direct {
                        guard let identity else{throw Failure.invalid}
                        try authorize(identity)
                    }else if mode == .usb,let identity {DirectTrust.remembered=identity}
                    guard state.withLock({if !running{return false};client=channel;return true}) else{throw Failure.link}
                    paired=true;failures=0
                    event("Quest 3 已连接",true)
                    try interact(channel)
                } catch {
                    if mode == .lan {
                        if !paired{failures+=1}
                        let limited=failures>=5
                        if paired || limited {
                            state.withLock{secret=Hub.digits()}
                            if limited{blockedUntil=Date().addingTimeInterval(5)}
                            failures=0
                        }
                        event(limited ? "配对码已更新 · 请等 5 秒":paired ? "等待连接":"请核对 6 位配对码",false)
                    }else{
                        event(direct ? "等待直连请求":"等待 USB 连接",false)
                    }
                }
                state.lock();peer = -1;client=nil;shutdown(f,SHUT_RDWR);close(f);state.unlock()
                usleep(300000)
            }
        }
    }
    func pcmEnabled(_ url:URL)->Bool{
        // A title explicitly opts into the raw PCM pipe through its own Info.plist.
        let root=url.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        return root.pathExtension=="app" && Bundle(url:root)?.object(forInfoDictionaryKey:"LumenStereoPCM") as? Bool == true
    }
    func title(_ url:URL)->String{
        let root=url.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        if root.pathExtension=="app",let name=Bundle(url:root)?.object(forInfoDictionaryKey:"CFBundleDisplayName") as? String{return name}
        return url.lastPathComponent
    }
    func interact(_ channel:Channel) throws {
        var active:Game?
        defer {active?.stop();stats?("",0,0,0,"待机")}
        var welcome:Message=["op":"home","name":Host.current().localizedName ?? "Mac","root":shelf?.name ?? ""]
        welcome["games"]=games.map{title($0)}
        welcome["mbps"]=mbps
        welcome["tracking"]=2
        let profile=EyeProfile.profile(eye)
        welcome["eye"]=profile.width
        welcome["eyeHeight"]=profile.height
        welcome["codec"]=profile.hevc ? "hevc":"avc"
        welcome["sound"]=capture || games.contains{pcmEnabled($0)}
        try channel.reply(welcome)
        while true {
            let (kind,data)=try channel.read()
            if let game=active,state.withLock({game.done}) {game.stop();active=nil}
            if kind==2 {
                guard data.count==240 || data.count==432 else {throw Failure.invalid}
                if let game=active {
                    var sample=data
                    // Bit 31 of the left button mask frames local IPC only.
                    sample[163] = (sample[163] & 127) | (data.count==432 ? 128:0)
                    do {try output(game.fd,sample)} catch {game.stop();active=nil}
                }
                continue
            }
            guard kind==1,let msg=try JSONSerialization.jsonObject(with:data) as? Message,let op=msg["op"] as? String else {throw Failure.invalid}
            switch op {
            case "profile","saved":
                let name=msg["name"] as? String ?? ""
                report?(String(name.prefix(22)),op=="saved" ? msg["error"] as? String : nil)
            case "ping": try channel.reply(["op":"pong"])
            case "list","preview":
                guard let shelf,let path=msg["path"] as? [String] else {
                    try channel.reply(["op":"error","text":"请先在 Mac 上选择共享文件夹"]);continue
                }
                do {try channel.reply(shelf.read(path,list:op=="list",offset:msg["offset"] as? Int ?? 0))}
                catch {try channel.reply(["op":"error","text":"无法读取，请检查文件或权限"])}
            case "play":
                guard active==nil else {continue}
                guard let id=Int(msg["game"] as? String ?? ""),games.indices.contains(id) else{
                    try channel.reply(["op":"error","text":"请在 Mac 游戏库里添加游戏并重新连接"]);continue
                }
                let binary=games[id],demo=pcmEnabled(binary),name=title(binary)
                do {
                    let sound:SoundLink? = demo || capture ? SoundLink{[weak self,weak channel] data in
                        guard let self,let channel else{return}
                        let scale=self.state.withLock{Float(self.volume)}
                        if scale<=0{return}
                        var pcm=data
                        pcm.withUnsafeMutableBytes{raw in
                            let samples=raw.bindMemory(to:Int16.self)
                            for i in samples.indices{samples[i]=Int16(Float(samples[i])*scale)}
                        }
                        try channel.send(4,pcm)
                    } : nil
                    let game=try Game(binary,resources.appendingPathComponent("runtime.json"),demo,sound:sound,capture:capture,mbps:mbps,eye:eye,trace:trace)
                    stats?(name,0,0,0,"正在启动")
                    active=game
                    try channel.reply(["op":"starting"])
                    DispatchQueue.global(qos:.userInteractive).async { [self] in
                        var count=0,bytes=0,last=Date(),receivedFrame=false
                        do {
                            while true {
                                let length=try number(game.fd)
                                if length == 16 {
                                    let pulse=try receive(game.fd,length)
                                    if state.withLock({!game.done}) {try channel.send(5,pulse)}
                                    continue
                                }
                                guard (89...4_194_304).contains(length) else {throw Failure.invalid}
                                try channel.send(3,receive(game.fd,length))
                                receivedFrame=true;count+=1;bytes+=length-88
                                if Date().timeIntervalSince(last)>1 {
                                    let rate=Int((Double(count)/Date().timeIntervalSince(last)).rounded())
                                    let meter=sound?.status() ?? (0,"外部音频已关闭")
                                    stats?(name,rate,Double(bytes)*8e-6/Date().timeIntervalSince(last),meter.0,meter.1)
                                    bytes=0
                                    event("双眼串流中",true)
                                    last=Date();count=0
                                }
                            }
                        } catch {
                            game.sound?.stop()
                            state.withLock{game.done=true}
                            try? channel.reply(["op":"ended"])
                            if state.withLock({client === channel}) {
                                stats?("",0,0,0,"待机")
                                event(!receivedFrame ? "游戏启动后没有画面 · 请重试":"Quest 3 已连接",true)
                            }
                        }
                    }
                } catch {try channel.reply(["op":"error","text":"启动失败，请在 Mac 上检查游戏"])}
            case "stop": active?.stop()
            default: throw Failure.invalid
            }
        }
    }
}
