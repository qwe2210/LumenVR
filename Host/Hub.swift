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
    func format(_ choice:Int)->String{
        if width==2064 || choice==2{return "HEVC"}
        #if arch(arm64)
        // The large AVC streams can add several frames on both ends.
        // Preserve the explicit AVC setting and legacy Intel default.
        if choice==0 && width>=1832{return "HEVC"}
        #endif
        return "H.264"
    }
    var codec:String {format(UserDefaults.standard.integer(forKey:"codec19"))}
}
final class Game {
    let process=Process()
    let stream:FileHandle
    var fd:Int32 {stream.fileDescriptor}
    let isDemo: Bool
    var done=false
    let feed:Feed
    var budget=Budget(64)
    var maxRate=64,hz=72,index=0,writeMS=0.0,encodeMS=0.0,drops=0
    var monitoring=false,adaptive=true
    var requestBits:UInt8=0,lastShot=0.0
    let sound:SoundLink?
    init(_ exe:URL,_ manifest:URL,_ demo:Bool,sound:SoundLink?=nil,capture:Bool=false,mbps:Int=64,eye:Int=1920,trace:Bool=true,hz:Int=72,monitoring:Bool=false,feed:Feed=Feed()) throws {
        self.sound=sound;self.feed=feed
        self.hz=hz;self.monitoring=monitoring;budget=Budget(mbps)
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
        process.environment?["LUMEN_HEVC"]=profile.codec=="HEVC" ? "1":"0"
        process.environment?["LUMEN_FOVEA"]=prefs.bool(forKey:"fovea19") ? "1":"0"
        process.environment?["LUMEN_DYNAMIC"]=prefs.bool(forKey:"dynamic19") ? "1":"0"
        process.environment?["LUMEN_EYE_PX"]=String(profile.width)
        process.environment?["LUMEN_EYE_HEIGHT"]=String(profile.height)
        process.environment?["LUMEN_HZ"]=String(hz)
        process.environment?["LUMEN_STATS"]=monitoring ? "1":"0"
        process.environment?["LUMEN_MBPS"]=String(mbps)
        process.environment?["LUMEN_TRACE"]=trace ? "1":"0"
        if prefs.bool(forKey:"shots19"),let root=FileManager.default.urls(for:.picturesDirectory,in:.userDomainMask).first{
            let folder=root.appendingPathComponent("Lumen")
            if (try? FileManager.default.createDirectory(at:folder,withIntermediateDirectories:true)) != nil{
                process.environment?["LUMEN_SHOTS"]=folder.path
            }
        }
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
    private var parked:Game?,owner:String?,expiry:UUID?
    private let desktopEvents=DispatchQueue(label:"Lumen.desktop.events")
    private var desktop:DesktopSession?,grant=DesktopAccess.off,quality=DesktopQuality.automatic,desktopAudio=true
    private var liveGame:Game?
    private var sources=[DeskSource.primary],extra=[DesktopSession]()
    private func stopExtra(){extra.forEach{$0.stop()};extra=[]}
    private func closeExtra(_ s:DesktopSession){
        let link=state.withLock{()->Channel? in
            guard extra.contains(where:{$0 === s}) else{return nil}
            extra.removeAll{$0 === s};s.stop();return client
        }
        try? link?.reply(["op":"hideScreen","slot":s.slot])
    }
    var linkSpeed:((Int)->Void)?
    var voiceState:((Bool)->Void)?
    var battery:((Int,Int,Int)->Void)?
    var transport:((String)->Void)?
    var cards=[Message]()
    var started:((URL)->Void)?
    var refresh=90,adaptive=true
    var shared:((DesktopAccess,Bool)->Void)?
    var desktopMeter:((String)->Void)?
    var inputStatus:((Int,WindowGate.Status)->Void)?
    var telemetry:((Int,Int,Double,Double,Int)->Void)?
    func policy(_ url:URL)->StreamPolicy {StreamPolicy(url,eye:eye,cap:mbps,hz:refresh,trace:trace,adaptive:adaptive)}
    func share(_ access:DesktopAccess,_ selected:DesktopQuality,_ audio:Bool,_ chosen:[DeskSource]=[.primary]) {
        let (link,old)=state.withLock{()->(Channel?,DesktopSession?) in
            let old=desktop;desktop=nil;stopExtra()
            sources=chosen.isEmpty ? [.primary]:Array(chosen.prefix(3))
            liveGame?.feed.desktop(false)
            grant=client==nil ? .off:access;quality=selected;desktopAudio=audio
            old?.stop()
            return (client,old)
        }
        guard let link else{return}
        desktopEvents.async{[weak self] in
            guard let self,self.state.withLock({self.client === link}) else{return}
            if old != nil {try? link.reply(["op":"desktopClosed"])}
            let current=self.state.withLock{self.grant}
            try? link.reply(["op":"grant","access":current.rawValue])
            self.state.withLock {
                if self.client === link && self.desktop == nil && self.grant==current {self.shared?(current,false)}
            }
        }
    }
    private func closeDesktop(_ expected:DesktopSession?=nil,error:Bool=false){
        let snapshot=state.withLock{()->(Channel?,DesktopAccess)? in
            guard let old=desktop,expected==nil || old === expected else{return nil}
            desktop=nil;stopExtra();old.stop();liveGame?.feed.desktop(false)
            return (client,grant)
        }
        if let (link,access)=snapshot {
            try? link?.reply(["op":"desktopClosed","error":error])
            state.withLock {
                if client === link && desktop==nil && grant==access {shared?(access,false)}
            }
        }
    }
    private func openDesktop(_ link:Channel,_ msg:Message) throws {
        closeDesktop()
        let session=state.withLock{()->DesktopSession? in
            guard running,grant != .off,client === link else{return nil}
            let multiple=msg["multi"] as? Bool==true
            let audio=desktopAudio && sources.allSatisfy{$0.window==0}
            let s=DesktopSession(link,grant,quality,audio){[weak self] in
                guard let self else{return 0}
                return self.state.withLock{Float(self.volume)}
            }
            s.source=sources[0];s.inputStatus=inputStatus
            s.feedback=msg["ack"] as? Bool==true
            let band=msg["mhz"] as? Int ?? 0
            s.limited=direct && band<4900
            s.smooth=s.limited && (msg["smooth"] as? Bool ?? true)
            let prefix=direct ? (band==0 ? "Direct   ·   ":band<4900 ? "2.4 GHz   ·   ":"5 GHz   ·   "):""
            s.measured={ [weak self,weak s] text in
                guard let self,let s else{return}
                self.state.withLock{if self.desktop === s {self.desktopMeter?(prefix+text)}}
            }
            s.onFailure={ [weak self,weak s] in if let s {self?.closeDesktop(s,error:true)} }
            desktop=s;liveGame?.feed.desktop(audio)
            if multiple{
                for i in 1..<sources.count {
                    let child=DesktopSession(link,grant,.hd,false){0}
                    child.source=sources[i];child.inputStatus=inputStatus;child.slot=i;child.feedback=true;child.limited=s.limited;child.smooth=s.smooth
                    child.onFailure={ [weak self,weak child] in if let child{self?.closeExtra(child)} }
                    extra.append(child)
                }
            }
            return s
        }
        guard let session else{try link.reply(["op":"desktopClosed","denied":true]);return}
        state.withLock{if desktop === session {shared?(session.access,true)}}
        let children=state.withLock{desktop === session ? extra:[]}
        let cap=max(12,mbps/(children.count+1))
        session.start(cap)
        for child in children {child.start(cap)}
    }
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
    private var peerKey:String?
    func rememberLAN(_ finished:@escaping(Bool)->Void) {
        guard mode == .lan,let (peer,key)=state.withLock({()->(Channel,String)? in
            guard let client,let peerKey else{return nil};return(client,peerKey)
        }) else{finished(false);return}
        DispatchQueue.global().async{
            guard let token=LANTrust.add(key) else{finished(false);return}
            do {try peer.reply(["op":"trusted","token":token]);finished(true)}
            catch {LANTrust.revoke(String(token.prefix(32)));finished(false)}
        }
    }
    private weak var client:Channel?
    private var running=true
    private var peer:Int32 = -1
    init(lan:Bool,direct:Bool=false,games:[URL],resources:URL,mbps:Int=64,eye:Int=1920,trace:Bool=true,capture:Bool=false,event:@escaping (String,Bool)->Void) throws {
        mode=direct ? .direct:lan ? .lan:.usb
        secret=direct ? "":lan ? Hub.digits():randomBytes(32).map{String(format:"%02x",$0)}.joined()
        self.lan=lan;self.direct=direct;self.event=event;self.games=games;self.mbps=mbps;self.eye=eye;self.trace=trace;self.capture=capture; self.resources=resources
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
        running=false;pending?.answer(false);desktop?.stop();stopExtra();grant = .off
        if let game=parked {parked=nil;DispatchQueue.global().async{game.stop()}}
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
                if lan {
                    var service=Int32(NET_SERVICE_TYPE_VI)
                    setsockopt(f,SOL_SOCKET,SO_NET_SERVICE_TYPE,&service,4)
                }
                state.lock()
                if !running {state.unlock();close(f);return}
                peer=f;state.unlock()
                var paired=false
                do {
                    let channel=try Channel(f,mode,pin)
                    let identity=try channel.headset()
                    if let id=channel.enrolled {
                        guard let identity,LANTrust.ids[id]==identity else{throw Failure.invalid}
                    }
                    if state.withLock({parked != nil && owner != identity}) {throw Failure.invalid}
                    if direct {
                        guard let identity else{throw Failure.invalid}
                        try authorize(identity)
                    }else if mode == .usb,let identity {DirectTrust.remembered=identity}
                    guard state.withLock({if !running{return false};client=channel;peerKey=identity;return true}) else{throw Failure.link}
                    paired=true;failures=0
                    event("Quest 3 已连接",true)
                    try interact(channel,identity)
                } catch {
                    if mode == .lan {
                        if !paired{failures+=1}
                        let limited=failures>=5
                        if (paired && state.withLock({parked==nil})) || limited {
                            state.withLock{secret=Hub.digits()}
                            if limited{blockedUntil=Date().addingTimeInterval(5)}
                            failures=0
                        }
                        event(limited ? "配对码已更新 · 请等 5 秒":paired ? "等待连接":"请核对 6 位配对码",false)
                    }else{
                        event(direct ? "等待直连请求":"等待 USB 连接",false)
                    }
                }
                state.lock();peer = -1;client=nil;peerKey=nil;shutdown(f,SHUT_RDWR);close(f);state.unlock()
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
    private func detach(_ game:Game?,_ identity:String?){
        let ticket=UUID()
        let keep=state.withLock{()->Bool in
            desktop?.stop();desktop=nil;stopExtra();grant = .off;liveGame=nil;client=nil
            guard let game else{return false}
            game.feed.attach(nil)
            guard running,!game.done,game.monitoring,identity != nil else{return false}
            parked=game;owner=identity;expiry=ticket;return true
        }
        shared?(.off,false)
        guard keep else{game?.stop();stats?("",0,0,0,"待机");return}
        DispatchQueue.global().asyncAfter(deadline:.now()+15){[weak self] in
            guard let self else{return}
            let stale=self.state.withLock{()->Game? in
                guard self.expiry==ticket,let g=self.parked else{return nil}
                self.parked=nil;self.owner=nil
                if self.mode == .lan {self.secret=Hub.digits()}
                return g
            }
            if let stale {stale.stop();self.stats?("",0,0,0,"待机");self.event("等待连接",false)}
        }
    }
    func interact(_ channel:Channel,_ identity:String?) throws {
        var active=state.withLock{()->Game? in
            defer{parked=nil;owner=nil;expiry=nil}
            return parked?.done==false && owner==identity ? parked:nil
        }
        let mic=Voice()
        var speaking=false
        func muteMic(){mic.stop();speaking=false;voiceState?(false)}
        defer {muteMic();detach(active,identity)}
        var welcome:Message=["op":"home","name":Host.current().localizedName ?? "Mac","root":"","desktop":true]
        welcome["games"]=games.map{title($0)}
        if cards.count==games.count {welcome["cards"]=cards}
        welcome["profiles"]=games.map{policy($0).json}
        if let game=active {welcome["resume"]=game.index}
        welcome["mbps"]=mbps
        welcome["tracking"]=2
        welcome["v19"]=true
        welcome["datagrams"]=lan && UserDefaults.standard.bool(forKey:"udp19")
        var tested=false
        let profile=EyeProfile.profile(eye)
        welcome["eye"]=profile.width
        welcome["eyeHeight"]=profile.height
        welcome["codec"]=profile.codec=="HEVC" ? "hevc":"avc"
        welcome["sound"]=capture || games.contains{pcmEnabled($0)}
        try channel.reply(welcome)
        state.withLock{liveGame=active;active?.feed.attach(channel)}
        while true {
            let (kind,data)=try channel.read()
            if let game=active,state.withLock({game.done}) {game.stop();active=nil;muteMic()}
            if kind==11 {
                if active != nil && speaking {mic.put(data)}
                continue
            }
            if kind==8 {
                guard data.count==9 else{throw Failure.invalid}
                let visible=state.withLock{[desktop].compactMap{$0}+extra}
                for s in visible{s.acknowledge(data)}
                continue
            }
            if kind==2 {
                guard data.count==240 || data.count==432 || data.count==2304 else {throw Failure.invalid}
                if let game=active {
                    var sample=data
                    // Bit 31 of the left button mask frames local IPC only.
                    sample[163] = (sample[163] & 63) | (data.count==2304 ? 192:data.count==432 ? 128:0)
                    if sample.count>=432 {
                        sample[420] &= 63
                        sample[421]=UInt8(game.budget.target);sample[422]=UInt8(game.hz);sample[423]=game.requestBits;game.requestBits=0
                    }
                    do {try output(game.fd,sample)} catch {game.stop();active=nil}
                }
                continue
            }
            guard kind==1,let msg=try JSONSerialization.jsonObject(with:data) as? Message,let op=msg["op"] as? String else {throw Failure.invalid}
            switch op {
            case "probe":
                if lan && UserDefaults.standard.bool(forKey:"udp19") {channel.probe(msg["port"] as? Int ?? 0)}
            case "route":
                if channel.validate(msg["proof"] as? String ?? "") {
                    transport?("UDP + FEC")
                    try channel.reply(["op":"route","udp":true])
                }
            case "tcp":
                channel.tcpOnly();transport?("TCP")
                try channel.reply(["op":"route","udp":false])
            case "measure":
                if !tested && active==nil && state.withLock({desktop==nil}){
                    tested=true
                    try channel.send(10,Data(count:1024))
                    try channel.send(10,randomBytes(262144))
                }
            case "speed":
                let rate=min(999,max(0,msg["mbps"] as? Int ?? 0))
                linkSpeed?(rate)
            case "profile","saved":
                let name=msg["name"] as? String ?? ""
                report?(String(name.prefix(22)),op=="saved" ? msg["error"] as? String : nil)
            case "ping": try channel.reply(["op":"pong"])
            case "desktop":try openDesktop(channel,msg)
            case "closeDesktop":closeDesktop()
            case "closeScreen":
                if let slot=msg["slot"] as? Int,let s=state.withLock({extra.first{$0.slot==slot}}){closeExtra(s)}
            case "input":
                let visible=state.withLock{[desktop].compactMap{$0}+extra}
                if let target=visible.first(where:{$0.id==msg["id"] as? String}){
                    desktopEvents.async { [weak target] in target?.input(msg) }
                }
            case "battery":
                func percent(_ key:String)->Int{min(100,max(-1,msg[key] as? Int ?? -1))}
                battery?(percent("level"),percent("left"),percent("right"))
            case "voice":
                muteMic()
                if msg["on"] as? Bool==true{
                    speaking=active != nil && UserDefaults.standard.bool(forKey:"voice19") && mic.start()
                    voiceState?(speaking)
                    try channel.reply(["op":"voice","ok":speaking])
                }
            case "shot":
                let now=ProcessInfo.processInfo.systemUptime
                if let game=active,now-game.lastShot>1,game.process.environment?["LUMEN_SHOTS"] != nil {
                    game.requestBits |= 1;game.lastShot=now
                    try channel.reply(["op":"shot","ok":true])
                }else{try channel.reply(["op":"shot","ok":false])}
            case "repair":active?.requestBits |= 2
            case "liveRate":
                if let g=active,let cap=msg["value"] as? Int,(12...min(g.maxRate,100)).contains(cap){g.budget=Budget(cap)}
            case "feedback":
                guard let game=active,game.monitoring else{continue}
                let rtt=min(2000,max(0,msg["rtt"] as? Double ?? 0))
                let late=max(0,msg["late"] as? Int ?? 0)
                let hz=msg["hz"] as? Int ?? 0
                if StreamPolicy.rates.contains(hz){game.hz=hz}
                let values=state.withLock{(game.writeMS,game.encodeMS,game.drops)}
                if game.adaptive {game.budget.update(writeMS:values.0,rtt:rtt,late:late,hz:game.hz)}
                telemetry?(game.hz,game.budget.target,rtt,values.1,values.2)
                try channel.reply(["op":"quality","sent":msg["sent"] as? Int ?? 0,"write":values.0,"encode":values.1,"drops":values.2,"target":game.budget.target])
            case "play":
                guard active==nil else {continue}
                guard let id=Int(msg["game"] as? String ?? ""),games.indices.contains(id) else{
                    try channel.reply(["op":"error","text":"请在 Mac 游戏库里添加游戏并重新连接"]);continue
                }
                let binary=games[id],demo=pcmEnabled(binary),name=title(binary)
                let profile=policy(binary)
                let negotiated=msg["hz"] as? Int ?? 0
                let hz=StreamPolicy.rates.contains(negotiated) ? negotiated:72
                let metrics=msg["v"] as? Int==17
                closeDesktop()
                let sink=Feed()
                do {
                    let sound:SoundLink? = demo || capture ? SoundLink{[weak self] data in
                        guard let self else{return}
                        let scale=self.state.withLock{Float(self.volume)}
                        if scale<=0{return}
                        var pcm=data
                        pcm.withUnsafeMutableBytes{raw in
                            let samples=raw.bindMemory(to:Int16.self)
                            for i in samples.indices{samples[i]=Int16(Float(samples[i])*scale)}
                        }
                        sink.send(4,pcm)
                    } : nil
                    let game=try Game(binary,resources.appendingPathComponent("runtime.json"),demo,sound:sound,capture:capture,mbps:profile.cap,eye:profile.eye,trace:profile.trace,hz:hz,monitoring:metrics,feed:sink)
                    started?(binary)
                    game.maxRate=profile.cap;game.index=id;game.adaptive=profile.adaptive
                    state.withLock{liveGame=game;sink.attach(channel)}
                    stats?(name,0,0,0,"正在启动")
                    active=game
                    try channel.reply(["op":"starting"])
                    DispatchQueue.global(qos:.userInteractive).async { [self] in
                        var count=0,bytes=0,last=Date(),receivedFrame=false
                        do {
                            while true {
                                let length=try number(game.fd)
                                if length==12 && metrics {
                                    let data=try receive(game.fd,length)
                                    data.withUnsafeBytes{ (p:UnsafeRawBufferPointer) in
                                        state.withLock{
                                            game.encodeMS=Double(p.loadUnaligned(as:UInt32.self))/1000
                                            game.drops=Int(p.loadUnaligned(fromByteOffset:4,as:UInt32.self))
                                        }
                                    }
                                    continue
                                }
                                if length == 16 {
                                    let pulse=try receive(game.fd,length)
                                    if state.withLock({!game.done}) {game.feed.send(5,pulse)}
                                    continue
                                }
                                guard (89...4_194_304).contains(length) else {throw Failure.invalid}
                                let frame=try receive(game.fd,length)
                                guard game.feed.channel() != nil else{continue}
                                let start=ProcessInfo.processInfo.systemUptime
                                game.feed.send(3,frame)
                                let ms=(ProcessInfo.processInfo.systemUptime-start)*1000
                                state.withLock{game.writeMS=0.85*game.writeMS+0.15*ms}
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
                            if let current=game.feed.channel(),state.withLock({client === current && liveGame === game}) {
                                let panel=state.withLock{liveGame === game ? desktop:nil}
                                if let panel {closeDesktop(panel)}
                                try? current.reply(["op":"ended"])
                                stats?("",0,0,0,"待机")
                                event(!receivedFrame ? "游戏启动后没有画面 · 请重试":"Quest 3 已连接",true)
                            }
                        }
                    }
                } catch {try channel.reply(["op":"error","text":"启动失败，请在 Mac 上检查游戏"])}
            case "stop": muteMic();closeDesktop();active?.stop()
            default: throw Failure.invalid
            }
        }
    }
}
