import SwiftUI
import AppKit
import UniformTypeIdentifiers

func localAddresses()->[String] {
    var head:UnsafeMutablePointer<ifaddrs>?
    guard getifaddrs(&head)==0,let first=head else {return []}
    defer {freeifaddrs(head)}
    var values=[(String,String)]()
    for ptr in sequence(first:first,next:{$0.pointee.ifa_next}) {
        let i=ptr.pointee
        guard let a=i.ifa_addr,a.pointee.sa_family==AF_INET,
              i.ifa_flags & UInt32(IFF_UP) != 0, i.ifa_flags & UInt32(IFF_LOOPBACK)==0 else {continue}
        let name=String(cString:i.ifa_name)
        guard name.hasPrefix("en") || name.hasPrefix("bridge") else {continue}
        var buf=[CChar](repeating:0,count:Int(NI_MAXHOST))
        if getnameinfo(a,socklen_t(a.pointee.sa_len),&buf,socklen_t(buf.count),nil,0,NI_NUMERICHOST)==0 {
            values.append((name,String(cString:buf)))
        }
    }
    return values.sorted{$0.0<$1.0}.map{$0.1}
}

func adbUSB(_ pin:String,_ ip:String?)->String? {
    let paths=["/opt/homebrew/bin/adb","/usr/local/bin/adb",NSHomeDirectory()+"/Library/Android/sdk/platform-tools/adb","/Applications/Genymotion.app/Contents/MacOS/tools/adb"]
    guard let tool=paths.first(where:{FileManager.default.isExecutableFile(atPath:$0)}) else {
        return "找不到 ADB，请安装 Android Platform Tools。"
    }
    func invoke(_ args:[String])->Bool{
        let p=Process();p.executableURL=URL(fileURLWithPath:tool);p.arguments=["-d"]+args
        p.standardOutput=FileHandle.nullDevice;p.standardError=FileHandle.nullDevice
        do{try p.run();p.waitUntilExit();return p.terminationStatus==0}catch{return false}
    }
    guard ip != nil || invoke(["reverse","tcp:\(port)","tcp:\(port)"]) else{return "未找到已授权的 USB 设备，请检查数据线和调试权限。"}
    var args=["shell","am","start","-a","android.intent.action.MAIN","-c","android.intent.category.LAUNCHER",
              "-c","com.oculus.intent.category.VR","-n","studio.lumen.bridge/.Lumen","--es","lumenUSB",pin]
    if let ip {args += ["--es","lumenLAN",ip]}
    guard invoke(args) else{return "请先在 Quest 上安装 Lumen。"}
    return nil
}

final class Control:ObservableObject {
    @Published var route="TCP"
    @Published var speed=0
    @Published var battery = -1
    @Published var controllerPower="L —   R —"
    @Published var speaking=false
    @Published var available=[DeskSource]()
    @Published var chosen=[DeskSource.primary]
    @Published var times=UserDefaults.standard.dictionary(forKey:"minutes19") as? [String:Int] ?? [:]
    var playingKey:String?,lastCredit=Date(),polling=false,usbPresent=false
    let updater=ReleaseCheck()
    func credit(){
        guard let key=playingKey else{return}
        let n=Int(Date().timeIntervalSince(lastCredit))
        if n>0{
            times[key,default:0]+=min(15,n)
            UserDefaults.standard.set(times,forKey:"minutes19");lastCredit=Date()
        }
    }
    @Published var favorites=Set(UserDefaults.standard.stringArray(forKey:"favorites") ?? []){
        didSet{UserDefaults.standard.set(Array(favorites),forKey:"favorites")}
    }
    @Published var recents=UserDefaults.standard.stringArray(forKey:"recents") ?? []{
        didSet{UserDefaults.standard.set(recents,forKey:"recents")}
    }
    @Published var mode=0
    var lan:Bool{mode != 0}
    var direct:Bool{mode == 2}
    @Published var games:[URL] = [] {didSet{UserDefaults.standard.set(games.map{$0.path},forKey:"allowedGames")}}
    @Published var section=0
    @Published var mbps=64.0 {didSet{UserDefaults.standard.set(mbps,forKey:"videoMbps")}}
    var profile:EyeProfile {EyeProfile.profile(eye)}
    @Published var eye=1920 {didSet{UserDefaults.standard.set(eye,forKey:"perEyePixels")}}
    @Published var trace=true
    @Published var capture=false
    @Published var enabled=true {didSet{hub?.gain(enabled ? volume:0)}}
    @Published var volume=0.8 {didSet{hub?.gain(enabled ? volume:0)}}
    @Published var fps=0
    @Published var actual=0.0
    @Published var level=0.0
    @Published var audioStatus="等待串流"
    @Published var current=""
    @Published var history=[Double]()
    init(){
        let wanted=UserDefaults.standard.integer(forKey:"refresh")
        if StreamPolicy.rates.contains(wanted){refresh=wanted}
        adaptive=UserDefaults.standard.object(forKey:"adaptive") as? Bool ?? true
        let n=UserDefaults.standard.integer(forKey:"perEyePixels")
        eye=EyeProfile.profile(n).width
        let rate=UserDefaults.standard.double(forKey:"videoMbps")
        if (12...100).contains(rate){mbps=rate}
        games=(UserDefaults.standard.stringArray(forKey:"allowedGames") ?? []).compactMap{
            FileManager.default.isExecutableFile(atPath:$0) ? URL(fileURLWithPath:$0):nil
        }
    }
    func bundle(_ exe:URL)->URL{
        let dir=exe.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        return dir.pathExtension=="app" ? dir:exe
    }
    func resetMeter(){credit();playingKey=nil;rate=0;budget=0;drops=0;latency=0;encode=0;history=[];fps=0;actual=0;level=0;current="";audioStatus="等待串流"}

    @Published var hub:Hub?
    @Published var addresses=[String]()
    @Published var status="主机已就绪"
    @Published var request:DirectRequest?
    @Published var online=false
    @Published var network=""
    @Published var editing=false
    @Published var saveResult=""
    @Published var saving=false
    @Published var issue=""
    @Published var starting=false
    var generation=UUID()
    @Published var refresh=90 {didSet{UserDefaults.standard.set(refresh,forKey:"refresh")}}
    @Published var adaptive=true {didSet{UserDefaults.standard.set(adaptive,forKey:"adaptive")}}
    @Published var rate=0
    @Published var budget=0
    @Published var drops=0
    @Published var latency=0.0
    @Published var encode=0.0
    @Published var access=DesktopAccess.off
    @Published var sharing=false
    @Published var desktopStats=""
    @Published var inputNotice=""
    @Published var quality=DesktopQuality.automatic
    @Published var systemAudio=true
    func grant(_ level:DesktopAccess) {
        issue=""
        if level != .off {
            guard online else{return}
            if !CGPreflightScreenCaptureAccess(){
                _=CGRequestScreenCaptureAccess()
                issue="请在系统设置中允许屏幕录制，重新打开 Lumen 后重试。"
                return
            }
            if level == .control && !DesktopPermission.canControl(chosen){
                DesktopPermission.requestControl()
                issue=bi("请在辅助功能中允许当前应用，再选择「允许控制」。可到「设备与维护」定位这个版本。","Allow this copy in Accessibility, then choose Allow control again. Locate the app in Devices & tools.")
                return
            }
        }
        access=level;sharing=false;hub?.share(level,quality,systemAudio,chosen)
    }
    func chooseGame(){
        let panel=NSOpenPanel();panel.allowedContentTypes=[.applicationBundle,.unixExecutable]
        panel.prompt=L("添加游戏");panel.message=L("配对的 Quest 将可以启动你选择的程序。支持可信的 Mac OpenXR 或 OpenVR 应用。Intel 程序在 Apple 芯片上需要 Rosetta。")
        panel.allowsMultipleSelection=true
        guard panel.runModal() == .OK else{return}
        for url in panel.urls {
            let bin=url.pathExtension=="app" ? Bundle(url:url)?.executableURL : url
            if let bin,FileManager.default.isExecutableFile(atPath:bin.path) {if !games.contains(bin){games.append(bin)};issue=""}
            else {issue="没有找到可执行文件。"}
        }
    }
    func usb(){
        guard !direct,let code=hub?.pin,!starting else {return}
        let id=generation
        let address=lan ? addresses.first : nil
        starting=true;issue=""
        DispatchQueue.global(qos:.userInitiated).async { [weak self] in
            let err=adbUSB(code,address)
            DispatchQueue.main.async{[weak self] in
                guard let self,self.generation==id else{return}
                self.starting=false
                if let err,!self.online {self.issue=err}
            }
        }
    }
    func start(){
        guard hub==nil else{return}
        issue="";addresses=localAddresses()
        if lan&&addresses.isEmpty {issue="没有可用的局域网地址，请检查网络。";return}
        let id=UUID();generation=id
        do{
            let h=try Hub(lan:lan,direct:direct,games:games,resources:Bundle.main.resourceURL!,mbps:Int(mbps),eye:eye,trace:trace,capture:capture){[weak self] msg,on in
                DispatchQueue.main.async {
                    guard let self,self.generation==id else{return}
                    self.online=on;self.status=msg
                    if !on {self.speaking=false;self.battery = -1;self.route="TCP";self.speed=0;self.available=[];self.chosen=[.primary]}
                    if !on {self.access = .off;self.sharing=false;self.editing=false;self.network="";self.saving=false}
                    if on{self.issue=""}
                }
            }
            h.cards=cards()
            h.battery={ [weak self] value,l,r in DispatchQueue.main.async{if self?.generation==id {
                self?.battery=value
                self?.controllerPower="L "+(l<0 ? "—":"\(l)%")+"   R "+(r<0 ? "—":"\(r)%")
            }}}
            h.linkSpeed={ [weak self] value in DispatchQueue.main.async{if self?.generation==id {self?.speed=value}}}
            h.transport={ [weak self] value in DispatchQueue.main.async{if self?.generation==id {self?.route=value}}}
            h.voiceState={ [weak self] on in DispatchQueue.main.async{if self?.generation==id {self?.speaking=on}}}
            h.started={ [weak self] url in DispatchQueue.main.async{
                guard let self,self.generation==id else{return}
                self.credit();self.playingKey=Covers.id(url);self.lastCredit=Date()
                self.remember(url)
            }}
            h.refresh=refresh;h.adaptive=adaptive
            h.desktopMeter={ [weak self] text in
                DispatchQueue.main.async{
                    guard let self,self.generation==id,self.sharing else{return}
                    self.desktopStats=text
                }
            }
            h.inputStatus={ [weak self] slot,status in
                DispatchQueue.main.async{
                    guard let self,self.generation==id,self.sharing else{return}
                    let message:String
                    switch status {
                    case .sent:message=bi("已发送输入","Input sent")
                    case .covered:message=bi("点击位置被遮挡或已移动","Target covered or moved")
                    case .focus:message=bi("未取得焦点，请先将窗口置于前台","Bring this window to the front")
                    case .ambiguous:message=bi("无法区分窗口，请移动其中一个","Move one of the overlapping windows")
                    case .unavailable:message=bi("窗口不可用，请重新选择","Window unavailable, select it again")
                    }
                    self.inputNotice=bi("窗口 ","Window ")+String(slot+1)+"  ·  "+message
                }
            }
            h.shared={ [weak self] access,active in
                DispatchQueue.main.async{
                    guard let self,self.generation==id else{return}
                    self.access=access;self.sharing=active;self.desktopStats="";self.inputNotice=""
                }
            }
            h.telemetry={ [weak self] rate,budget,rtt,encode,drops in
                DispatchQueue.main.async{
                    guard let self,self.generation==id else{return}
                    self.rate=rate;self.budget=budget;self.latency=rtt;self.encode=encode;self.drops=drops
                }
            }
            h.confirm={ [weak self] request in
                DispatchQueue.main.async{
                    guard let self,self.generation==id else{request?.answer(false);return}
                    self.request=request
                    if request != nil {self.section=0}
                }
            }
            h.report={ [weak self] name,error in
                DispatchQueue.main.async {
                    guard let self,self.generation==id else{return}
                    self.network=name
                    if let error {
                        self.saving=false
                        self.saveResult=error.isEmpty ? "已保存到头显，下次建立直连时生效。":error
                    }
                }
            }
            h.gain(enabled ? volume:0)
            h.stats={ [weak self] title,frames,rate,peak,info in
                DispatchQueue.main.async{
                    guard let self,self.generation==id else{return}
                    if title.isEmpty{self.resetMeter();return}
                    self.current=title;self.fps=frames;self.actual=rate;self.level=min(1,peak*1.6);self.audioStatus=info
                    self.history=Array((self.history+[Double(frames)]).suffix(30))
                }
            }
            section=0;hub=h;status="等待 Quest 连接";h.run()
            if !lan{usb()}
        }catch{issue="端口 48732 正在使用，请先关闭其他 Lumen 主机。"}
    }
    func stop(){
        chosen=[.primary];available=[];route="TCP";speed=0;battery = -1;speaking=false
        access = .off;sharing=false;resetMeter();generation=UUID();request=nil;network="";editing=false;saving=false;hub?.stop();hub=nil;online=false;issue="";starting=false;status="主机已就绪"
    }
}

extension Color {
    init(rgb:Int){self.init(red:Double(rgb>>16)/255,green:Double((rgb>>8)&255)/255,blue:Double(rgb&255)/255)}
    static let sea=Color(rgb:0x86efd2), mist=Color(rgb:0xa9bad0), base=Color(rgb:0x0d1828)
}
struct History:View {
    let rates:[Double]
    var body:some View {
        Canvas{ctx,size in
            let w=size.width,h=size.height
            for i in 0...4{
                var row=Path()
                row.move(to:.init(x:0,y:h*CGFloat(i)/4));row.addLine(to:.init(x:w,y:h*CGFloat(i)/4))
                ctx.stroke(row,with:.color(Color.white.opacity(0.085)),lineWidth:1)
            }
            var line=Path()
            line.move(to:.init(x:0,y:h))
            for (i,v) in rates.enumerated(){
                line.addLine(to:CGPoint(x:w*CGFloat(30-rates.count+i)/29,y:h*(1-min(1,v/120))))
            }
            ctx.stroke(line,with:.color(.sea),lineWidth:2)
            line.addLine(to:.init(x:w,y:h));line.closeSubpath()
            ctx.fill(line,with:.linearGradient(Gradient(colors:[Color.sea.opacity(0.21),.clear]),startPoint:.zero,endPoint:.init(x:0,y:h)))
        }
    }
}
extension View {
    func panel()->some View{
        self.padding(18).background(Color.white.opacity(0.048)).clipShape(RoundedRectangle(cornerRadius:16))
          .overlay(RoundedRectangle(cornerRadius:16).stroke(Color.white.opacity(0.072)))
    }
}
struct TitleOptions:View {
    @AppStorage private var xrOnly:Bool
    @AppStorage private var forceIntel:Bool
    @AppStorage private var eye:Int
    @AppStorage private var hz:Int
    @AppStorage private var mbps:Int
    @AppStorage private var trace:Int
    @AppStorage private var adaptive:Int
    private let intel:Bool,arm:Bool
    init(_ url:URL){
        _eye=AppStorage(wrappedValue:0,"game.eye."+url.path)
        _hz=AppStorage(wrappedValue:0,"game.hz."+url.path)
        _mbps=AppStorage(wrappedValue:0,"game.mbps."+url.path)
        _trace=AppStorage(wrappedValue:0,"game.trace."+url.path)
        _adaptive=AppStorage(wrappedValue:0,"game.adaptive."+url.path)
        _xrOnly=AppStorage(wrappedValue:false,"xrOnly."+url.path)
        _forceIntel=AppStorage(wrappedValue:false,"intel."+url.path)
        let cpu=CFBundleCopyExecutableArchitecturesForURL(url as CFURL) as? [NSNumber] ?? []
        intel=cpu.contains(NSNumber(value:CPU_TYPE_X86_64))
        arm=cpu.contains(NSNumber(value:CPU_TYPE_ARM64))
    }
    func triState(_ selection:Binding<Int>)->some View {
        Picker("",selection:selection){Text(L("跟随全局")).tag(0);Text(L("开启")).tag(1);Text(L("关闭")).tag(2)}.pickerStyle(.inline)
    }
    var body:some View {
        Menu{
            Menu(L("单眼分辨率")){
                Picker(L("单眼分辨率"),selection:$eye){
                    Text(L("跟随全局")).tag(0)
                    ForEach(EyeProfile.all,id:\.width){Text($0.label).tag($0.width)}
                }.pickerStyle(.inline)
            }
            Menu(L("刷新率")){
                Picker(L("刷新率"),selection:$hz){
                    Text(L("跟随全局")).tag(0)
                    ForEach(StreamPolicy.rates,id:\.self){Text("\($0) Hz").tag($0)}
                }.pickerStyle(.inline)
            }
            Menu(L("视频码率")){
                Picker(L("视频码率"),selection:$mbps){
                    Text(L("跟随全局")).tag(0)
                    ForEach([12,20,32,48,64,80,100],id:\.self){Text("\($0) Mbps").tag($0)}
                }.pickerStyle(.inline)
            }
            Menu(L("动态码率")){triState($adaptive)}
            Menu(L("Metal 射线追踪")){triState($trace)}
            Section(L("运行时")){
                Button{xrOnly=false}label:{Label(L("自动 · OpenXR / OpenVR"),systemImage:xrOnly ? "circle":"checkmark.circle.fill")}
                Button{xrOnly=true}label:{Label(L("仅 OpenXR"),systemImage:xrOnly ? "checkmark.circle.fill":"circle")}
            }
            if intel && arm {Toggle(L("使用 Intel 版本"),isOn:$forceIntel)}
        } label:{
            Text((xrOnly ? "OpenXR":L("自动"))+" · "+(forceIntel||intel && !arm ? "Intel":arm ? (intel ? L("通用"):"ARM64"):"Mac"))
        }.fixedSize().help(L("按应用保存，下一次启动生效。Apple 芯片运行 Intel 游戏需要 Rosetta。"))
    }
}
struct Desk:View {
    @ObservedObject var model:Control
    @AppStorage("language") var language="system"
    @AppStorage("codec19") var codecChoice=0
    var live:Bool{model.hub != nil}
    var detail:String{
        if model.online{return model.current.isEmpty ? L("已进入头显房间，等待选择应用。"):L("正在运行   ")+model.current}
        if model.request != nil{return L("有新头显请求直连。仅在你刚从头显发起连接时允许，允许后会记住这台头显。")}
        if model.direct{return L("在 Mac 上加入头显的 DIRECT 网络，启动主机后在头显点「进入串流房间」。")}
        return model.lan ? L("将两台设备连到同一网络，在头显选择这台主机并输入 6 位配对码。"):L("使用数据线连接 Quest，允许 USB 调试。启动后自动配对。")
    }
    var body:some View {
        HStack(spacing:0){
            Rail(model:model)
            VStack(spacing:16){
            HStack{
                Text([L("串流总览"),L("应用库"),L("Mac 桌面"),L("串流设置"),bi("设备与维护","Devices & tools")][model.section]).font(.system(size:24,weight:.semibold))
                Spacer()
                Circle().fill(model.online ? Color.sea:live ? Color.orange:Color.mist).frame(width:9,height:9)
                Text(L(model.status)).lineLimit(1).foregroundStyle(Color.mist)
            }.padding(.top,8)
            if model.section==0 {overview}
            if model.section==1 {library.id(language)}
            if model.section==2 {ScrollView{desktopPage.padding(.trailing,8)}}
            if model.section==3 {ScrollView{settings.padding(.trailing,8)}}
            if model.section==4 {Maintenance(model:model)}
            Spacer(minLength:0)
            HStack(spacing:12){
                if model.access != .off {
                    Button(model.sharing ? L("停止桌面共享"):L("撤销桌面权限")){model.grant(.off)}.tint(.orange).buttonStyle(.borderedProminent)
                }
                if !model.issue.isEmpty{
                    Text(L(model.issue)).foregroundStyle(Color.orange).font(.callout).fixedSize(horizontal:false,vertical:true)
                }else{
                    Image(systemName:"lock.shield").foregroundStyle(Color.sea)
                    Text(live ? L("配对连接使用 AES-GCM 加密"):L("桌面共享默认关闭")).foregroundStyle(Color.mist)
                }
                Spacer()
                if model.online && !model.current.isEmpty{
                    Button(L("结束游戏串流")){model.hub?.command(nil)}.controlSize(.large)
                }
                if live && !model.online && !model.direct {
                    Button(model.starting ? L("正在启动…"):model.lan ? L("USB 辅助配对"):L("重试 USB")){model.usb()}.disabled(model.starting).controlSize(.large)
                }
                Button{if live{model.stop()}else{model.start()}}label:{
                    Label(live ? L("停止主机"):model.direct ? L("启动直连主机"):model.lan ? L("启动无线主机"):L("连接 Quest 3"),systemImage:live ? "stop.fill":"play.fill")
                        .font(.system(size:15,weight:.bold)).frame(width:176,height:46)
                        .background(live ? Color(rgb:0x28394c):Color.sea)
                        .foregroundStyle(live ? .white:Color.base).clipShape(RoundedRectangle(cornerRadius:13))
                }.buttonStyle(.plain)
            }.frame(height:50)
        }.padding(.horizontal,26).padding(.vertical,24)
        }.frame(width:1060,height:719)
        .background(LinearGradient(colors:[Color(rgb:0x293345),Color(rgb:0x111b2b)],startPoint:.topLeading,endPoint:.bottomTrailing))
        .preferredColorScheme(.dark).tint(.sea)
        .sheet(isPresented:$model.editing){NetworkEditor(model:model)}
        .onReceive(Timer.publish(every:2,on:.main,in:.common).autoconnect()){_ in
            model.watchUSB();model.credit()
            if model.lan && live && !model.online {model.addresses=localAddresses()}
        }
        .onReceive(NotificationCenter.default.publisher(for:NSApplication.willTerminateNotification)){_ in model.stop()}
    }
    var overview:some View {
        VStack(spacing:16){
            HStack(spacing:10){
                ForEach(0..<3,id:\.self){i in
                    Button {model.mode=i;model.issue=""} label:{
                        Label([L("USB 数据线"),L("无线局域网"),L("无线直连")][i],systemImage:["cable.connector","wifi","antenna.radiowaves.left.and.right"][i])
                            .font(.system(size:14,weight:.semibold)).foregroundStyle(model.mode==i ? Color.sea:.mist)
                            .frame(maxWidth:.infinity).frame(height:42).background(model.mode==i ? Color.sea.opacity(0.1):Color.white.opacity(0.04))
                            .clipShape(RoundedRectangle(cornerRadius:11))
                            .overlay(RoundedRectangle(cornerRadius:11).stroke(model.mode==i ? Color.sea.opacity(0.52):.clear))
                    }.buttonStyle(.plain).disabled(live)
                }
            }
            HStack(spacing:20){
                Image(systemName:"visionpro").font(.system(size:50,weight:.light)).foregroundStyle(Color.sea).frame(width:98,height:90)
                    .background(Circle().fill(Color.sea.opacity(0.055)))
                VStack(alignment:.leading,spacing:9){
                    HStack{
                        Text("Meta Quest 3").font(.system(size:24,weight:.bold,design:.rounded))
                        Spacer()
                    }
                    Text(detail).foregroundStyle(Color.mist).lineLimit(2).fixedSize(horizontal:false,vertical:true)
                    if let request=model.request {
                        HStack{
                            Button(L("允许连接")){request.answer(true)}.buttonStyle(.borderedProminent)
                            Button(L("拒绝")){request.answer(false)}
                            Text(L("15 秒后自动拒绝")).font(.caption).foregroundStyle(Color.mist)
                        }
                    }else if let h=model.hub,!model.online{
                        if h.mode == .lan {
                            let code=h.pin
                            HStack{
                                Text("Lumen "+h.beaconID+"   "+model.addresses.joined(separator:" / ")).foregroundStyle(Color.mist).lineLimit(1)
                                Spacer()
                                Text(L("配对码   ")+String(code.prefix(3))+" "+String(code.suffix(3)))
                                    .font(.system(size:18,weight:.bold,design:.monospaced)).foregroundStyle(Color.sea).textSelection(.enabled)
                            }
                        }else{
                            Text(h.direct ? "Lumen "+h.beaconID+L("   ·   已信任的头显可直接进入"):L("USB   ·   自动连接已授权的头显"))
                                .font(.callout).foregroundStyle(Color.sea)
                        }
                    }else{
                        Text((englishUI ? "VR    /    \(model.profile.format(codecChoice))     ·     Per eye \(model.profile.dimensions)" : "VR    /    \(model.profile.format(codecChoice))     ·     单眼 \(model.profile.dimensions)")).font(.system(size:12,weight:.medium,design:.monospaced)).foregroundStyle(Color.sea)
                    }
                }
            }.panel()
            if !model.current.isEmpty {
                Text(String(format:"RTT  %.1f ms      VT  %.1f ms      Δ  %d",model.latency,model.encode,model.drops)).font(.body.monospaced()).foregroundStyle(Color.mist)
            }
            if model.current.isEmpty && !model.sharing {
                StartPanel(model:model)
                HStack{
                    Image(systemName:"speaker.wave.2")
                    Slider(value:$model.volume,in:0...1).frame(width:128).disabled(!model.enabled)
                    Toggle(L("头显音频"),isOn:$model.enabled).toggleStyle(.switch).controlSize(.small)
                    Spacer()
                    Text(model.profile.label+"   ·   "+String(model.refresh)+" Hz").foregroundStyle(Color.mist)
                }
            }else{
            if model.sharing {Text(bi("正在共享所选来源","Sharing selected sources")+"    "+model.desktopStats).foregroundStyle(Color.sea)}
            HStack(spacing:16){
                VStack(alignment:.leading,spacing:12){
                    HStack{Label(L("视频传输"),systemImage:"chart.xyaxis.line").font(.headline);Spacer();Text(L("最近 30 秒")).foregroundStyle(Color.mist)}
                    HStack(alignment:.lastTextBaseline,spacing:9){
                        metric(model.fps>0 ? String(model.fps):"—","FPS")
                        Spacer()
                        metric(model.fps>0 ? String(format:"%.1f",model.actual):"—","Mbps")
                    }
                    History(rates:model.history).frame(height:69)
                    HStack{Text("\(model.rate==0 ? model.refresh:model.rate) Hz");Spacer();Text("\(model.budget==0 ? Int(model.mbps):model.budget) Mbps")}.font(.caption).foregroundStyle(Color.mist)
                }.frame(maxWidth:.infinity).panel()
                VStack(alignment:.leading,spacing:14){
                    HStack{
                        Label(L("头显音频"),systemImage:"waveform").font(.headline);Spacer()
                        Toggle(L("声音"),isOn:$model.enabled).labelsHidden().toggleStyle(.switch).controlSize(.small)
                    }
                    Text(model.enabled ? L(model.audioStatus):L("已静音")).foregroundStyle(Color.mist).frame(height:21)
                    HStack(spacing:4){
                        ForEach(0..<32,id:\.self){i in
                            Capsule().fill(model.enabled && Double(i)<model.level*32 ? Color.sea:.white.opacity(0.12)).frame(height:15)
                        }
                    }
                    HStack{Image(systemName:"speaker.wave.2");Slider(value:$model.volume,in:0...1);Text("\(Int(model.volume*100))%").monospacedDigit().frame(width:43)}.disabled(!model.enabled)
                    Text("48 kHz   /   Stereo   /   PCM 16-bit").font(.caption).foregroundStyle(Color.mist)
                }.frame(maxWidth:.infinity,minHeight:172).panel()
            }
            }
        }
    }
    func metric(_ val:String,_ unit:String)->some View {
        HStack(alignment:.lastTextBaseline){Text(val).font(.system(size:32,weight:.medium,design:.rounded)).monospacedDigit();Text(unit).font(.caption).foregroundStyle(Color.mist)}
    }
    var library:some View{
        VStack(alignment:.leading,spacing:14){
            HStack{
                Text("\(model.games.count)  "+L("VR 应用")).font(.headline);Spacer()
                Button(L("添加应用…"),action:model.chooseGame).controlSize(.large).disabled(live)
            }
            Text(live ? L("请先停止主机再修改应用列表。"):L("支持 Mac OpenXR 和 OpenVR（实验性）。Intel 游戏需要 Rosetta 或 Intel Mac。")).foregroundStyle(Color.mist)
            ScrollView{
                if model.games.isEmpty{Text(L("尚未添加应用")).foregroundStyle(Color.mist).padding(40)}
                LazyVStack(spacing:4){
                    ForEach(model.sortedGames,id:\.self){url in
                        HStack(spacing:10){
                            let root=model.bundle(url)
                            // NSMenu uses the original image's point size. Keep the
                            // thumbnail in the row, independent of the menu label.
                            Button{model.chooseCover(url)}label:{
                                Image(nsImage:model.art(url)).resizable().scaledToFit()
                                    .frame(width:34,height:34).clipShape(RoundedRectangle(cornerRadius:8))
                            }.buttonStyle(.plain).disabled(live).help(L("更换封面…"))
                            .contextMenu{
                                Button(L("更换封面…")){model.chooseCover(url)}.disabled(live)
                                Button(L("恢复应用图标")){model.clearCover(url)}.disabled(live)
                            }
                            Button{model.favorite(url)}label:{
                                Image(systemName:model.favorites.contains(Covers.id(url)) ? "star.fill":"star")
                                    .foregroundStyle(model.favorites.contains(Covers.id(url)) ? Color.sea:Color.mist)
                                    .frame(width:22,height:28).contentShape(Rectangle())
                            }.buttonStyle(.plain).disabled(live).help(L("收藏"))
                            VStack(alignment:.leading,spacing:1){
                                Text(root.deletingPathExtension().lastPathComponent).font(.system(size:14,weight:.medium))
                                    .lineLimit(1).truncationMode(.middle).help(root.path)
                                Text(root.pathExtension=="app" ? "macOS" : L("可执行文件")).font(.caption).foregroundStyle(Color.mist).lineLimit(1)
                            }
                            Spacer()
                            if let secs=model.times[Covers.id(url)]{Text(String(format:"%d:%02d",secs/3600,secs/60%60)).font(.caption.monospacedDigit()).foregroundStyle(Color.mist)}
                            Preflight(url:url)
                            TitleOptions(url).disabled(live)
                            Button(L("开始串流")){if let i=model.games.firstIndex(of:url){model.hub?.command(String(i))}}.disabled(!model.online || !model.current.isEmpty)
                            Button{model.clearCover(url);model.favorites.remove(Covers.id(url));model.games.removeAll{$0==url}}label:{Image(systemName:"minus.circle")}.disabled(live).help(L("从应用库移除"))
                        }.padding(.horizontal,12).frame(height:44)
                            .background(Color.white.opacity(0.048),in:RoundedRectangle(cornerRadius:10))
                    }
                }.padding(.trailing,6)
            }.frame(maxHeight:.infinity)
            Text(L("点击应用右侧的运行时菜单，单独设置分辨率、刷新率、码率和光追。")).foregroundStyle(Color.mist)
        }
    }
    var desktopPage:some View{
        VStack(alignment:.leading,spacing:18){
            HStack{
                Label(bi("虚拟工作区","Workspace"),systemImage:"display").font(.headline)
                Spacer()
                if model.sharing {Text(model.desktopStats).font(.caption.monospaced()).foregroundStyle(Color.sea)}
                Text(model.sharing ? bi("共享中","Sharing"):model.online ? L("头显已连接"):L("请先连接头显")).foregroundStyle(model.sharing ? Color.orange:.mist)
            }
            if model.sharing && !model.inputNotice.isEmpty{
                Text(model.inputNotice).font(.callout).foregroundStyle(Color.mist)
            }
            CapturePicker(model:model)
            VStack(alignment:.leading,spacing:14){
                Text(L("本次连接的共享权限")).font(.headline)
                Picker("",selection:Binding(get:{model.access},set:{model.grant($0)})){
                    Text(L("关闭")).tag(DesktopAccess.off)
                    Text(L("仅查看")).tag(DesktopAccess.view)
                    Text(L("允许控制")).tag(DesktopAccess.control)
                }.labelsHidden().pickerStyle(.segmented).disabled(!model.online)
                Text(L("仅对当前头显生效，断线自动关闭。允许控制后，头显可点击、拖动、滚动和输入文字。")).foregroundStyle(Color.mist)
                Text(L("仅向可信设备开放。主屏幕上的通知和私人内容也会被看到。")).foregroundStyle(.orange)
            }.frame(maxWidth:.infinity,alignment:.leading).panel()
            VStack(alignment:.leading,spacing:14){
                HStack{
                    Text(L("桌面串流画质")).font(.headline)
                    Spacer()
                    Picker("",selection:$model.quality){
                        ForEach(DesktopQuality.allCases,id:\.self){q in
                            Text([L("自动"),"1080p","1440p","4K",L("原始分辨率")][q.rawValue]).tag(q)
                        }
                    }.frame(width:210)
                }
                Text(L("保持 Mac 显示设置、桌面布局和原始宽高比。更改后重新打开桌面生效。")).foregroundStyle(Color.mist)
                Divider()
                Toggle(L("共享桌面系统音频"),isOn:$model.systemAudio).toggleStyle(.switch).disabled(model.chosen.contains{$0.window != 0})
                Text(L("开启后将包括其他应用的声音。关闭桌面后恢复游戏音频。")).foregroundStyle(Color.mist)
            }.frame(maxWidth:.infinity,alignment:.leading).panel()
            .onChange(of:model.quality){_,_ in model.grant(model.access)}
            .onChange(of:model.systemAudio){_,_ in model.grant(model.access)}
            Text(L("在房间或游戏内 ☰ 菜单选择 Mac 桌面。")).foregroundStyle(Color.mist)
        }
    }
    var settings:some View{
        VStack(alignment:.leading,spacing:16){
            HStack{
                Text(L("显示与声音")).font(.headline)
                Spacer()
                Picker(L("语言"),selection:$language){
                    Text(L("系统语言")).tag("system");Text("English").tag("en");Text("简体中文").tag("zh")
                }.frame(width:250)
            }
            StreamOptions(model:model)
            VStack(alignment:.leading,spacing:12){
                HStack(spacing:16){
                    VStack(alignment:.leading,spacing:4){
                        Label(L("单眼分辨率"),systemImage:"rectangle.split.2x1").font(.headline)
                        Text((englishUI ? "Stereo \(String(model.eye*2)) × \(String(model.profile.height))   ·   \(model.profile.format(codecChoice))" : "双眼 \(String(model.eye*2)) × \(String(model.profile.height))   ·   \(model.profile.format(codecChoice))"))
                            .font(.system(size:12,weight:.medium,design:.monospaced)).foregroundStyle(Color.sea)
                    }
                    Spacer()
                    Picker(L("单眼分辨率"),selection:$model.eye){
                        ForEach(EyeProfile.all,id:\.width){p in
                            Text(p.label).tag(p.width)
                        }
                    }.labelsHidden().pickerStyle(.menu).controlSize(.large).frame(width:282)
                    .accessibilityLabel(L("单眼分辨率"))
                }
                HStack{Label(L("视频码率"),systemImage:"video");Slider(value:$model.mbps,in:12...100,step:2);Text("\(Int(model.mbps)) Mbps").monospacedDigit()}
                Divider()
                HStack{
                    Picker(L("刷新率"),selection:$model.refresh){
                        ForEach(StreamPolicy.rates,id:\.self){hz in Text("\(hz) Hz"+(hz==120 ? " *":"")).tag(hz)}
                    }.frame(width:200)
                    Text(L("* 实验性，以头显实际刷新率为准")).font(.caption).foregroundStyle(Color.mist)
                    Spacer()
                    Toggle(L("动态码率"),isOn:$model.adaptive)
                }
                Toggle(L("在兼容游戏中启用 Metal 射线追踪"),isOn:$model.trace)

                Divider()
                Toggle(L("捕获外部游戏的声音"),isOn:$model.capture)
                Text(L("仅捕获所选进程，需要 macOS 14.2 及音频录制权限。支持直接输出 PCM 的游戏无需授权。")).font(.callout).foregroundStyle(Color.mist)
            }.toggleStyle(.switch).disabled(live).frame(maxWidth:.infinity,alignment:.leading).panel()
            HStack{
                VStack(alignment:.leading,spacing:6){
                    Text(L("无线直连")).font(.headline)
                    Text(model.online ? "DIRECT-LM-"+model.network:L("连接头显后，可修改网络名称和密码。")).foregroundStyle(Color.mist)
                }
                Spacer()
                if DirectTrust.remembered != nil && !live{
                    Button(L("忘记直连头显")){DirectTrust.remembered=nil;model.status="已忘记直连头显"}.controlSize(.large)
                }
                Button(L("直连设置…")){model.saveResult="";model.editing=true}.controlSize(.large).disabled(!model.online)
            }.panel()
            Text(live ? L("停止主机后可更改分辨率、码率和捕获选项。"):L("设置在下次启动主机时生效。")).foregroundStyle(Color.mist)
        }
    }
}
struct NetworkEditor:View {
    @ObservedObject var model:Control
    final class Draft:ObservableObject {
        @Published var name=""
        @Published var password=""
        @Published var show=false
    }
    @StateObject private var draft=Draft()
    @Environment(\.dismiss) private var dismiss
    var valid:Bool {
        !draft.name.trimmingCharacters(in:.whitespacesAndNewlines).isEmpty && draft.name.utf8.count<=22 &&
        (8...63).contains(draft.password.utf8.count) && draft.password.utf8.allSatisfy{(32...126).contains($0)}
    }
    var body:some View {
        VStack(alignment:.leading,spacing:15){
            Label(L("无线直连设置"),systemImage:"antenna.radiowaves.left.and.right")
                .font(.title2.bold()).foregroundStyle(Color.sea)
            Text(L("写入当前配对的 Quest。下次开启无线直连时使用。")).foregroundStyle(Color.mist)
            Text(L("网络名称")).font(.headline)
            HStack {
                Text("DIRECT-LM-").font(.body.monospaced())
                TextField(L("名称"),text:$draft.name)
            }
            Text((englishUI ? "Suffix uses \(draft.name.utf8.count) of 22 bytes." : "名称后缀最多 22 字节，已用 \(draft.name.utf8.count) 字节。")).font(.caption).foregroundStyle(Color.mist)
            Text(L("直连 Wi-Fi 密码")).font(.headline)
            HStack {
                if draft.show {TextField(L("设置密码"),text:$draft.password)}
                else {SecureField(L("设置密码"),text:$draft.password)}
                Button {draft.show.toggle()} label:{Image(systemName:draft.show ? "eye.slash":"eye")}
                    .help(L("显示或隐藏密码"))
            }
            Text(L("请输入 8–63 个英文字符、数字或符号。请勿使用其他账号的密码。")).font(.caption).foregroundStyle(Color.mist)
            Text(L(model.saveResult)).foregroundStyle(Color.sea).frame(minHeight:20)
            HStack {
                Spacer()
                Button(englishUI ? "Close":"关闭"){dismiss()}.keyboardShortcut(.cancelAction)
                Button(model.saving ? L("正在保存…"):L("保存到 Quest")){
                    model.saveResult="";model.saving=true
                    model.hub?.configure(draft.name,draft.password)
                    draft.password=""
                    DispatchQueue.main.asyncAfter(deadline:.now()+6){
                        if model.saving {model.saving=false;model.saveResult="头显未确认，请检查连接和版本。"}
                    }
                }.disabled(!valid || model.saving || !model.online).buttonStyle(.borderedProminent).tint(.teal)
            }
        }.padding(26).frame(width:475).background(Color.base).preferredColorScheme(.dark)
        .onAppear{draft.name=model.network}
        .onChange(of:model.network){_,new in if draft.name.isEmpty{draft.name=new}}
    }
}
final class AppDelegate:NSObject,NSApplicationDelegate{
    func applicationDidFinishLaunching(_ notification:Notification){NSApp.setActivationPolicy(.regular);NSApp.activate(ignoringOtherApps:true)}
    func applicationShouldTerminateAfterLastWindowClosed(_ sender:NSApplication)->Bool{false}
}
@main struct Lumen:App {
    @AppStorage("language") var language="system"
    @NSApplicationDelegateAdaptor(AppDelegate.self) var delegate
    @StateObject private var model=Control()
    var body:some Scene {
        Window("Lumen VR",id:"main"){Desk(model:model).onAppear{if UserDefaults.standard.bool(forKey:"check19"){model.updater.check()}}}.windowResizability(.contentSize).windowStyle(.hiddenTitleBar)
            .commands {
                CommandGroup(after: .appInfo) {
                    Button(L("许可证与第三方声明…")) {
                        if let resources = Bundle.main.resourceURL {
                            let folder = resources.appendingPathComponent("Licenses")
                            NSWorkspace.shared.activateFileViewerSelecting([folder.appendingPathComponent("THIRD_PARTY_NOTICES.md")])
                        }
                    }
                }
            }
        MenuBarExtra("Lumen",systemImage:model.sharing ? "display.and.arrow.down":"visionpro"){
            StatusCommands(model:model).id(language)
        }
    }
}
