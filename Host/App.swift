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
    var args=["shell","am","start","-n","studio.lumen.bridge/.Lumen","--es","lumenUSB",pin]
    if let ip {args += ["--es","lumenLAN",ip]}
    guard invoke(args) else{return "请先在 Quest 上安装 Lumen。"}
    return nil
}

final class Control:ObservableObject {
    @Published var mode=0
    var lan:Bool{mode != 0}
    var direct:Bool{mode == 2}
    @Published var folder:URL?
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
    func resetMeter(){history=[];fps=0;actual=0;level=0;current="";audioStatus="等待串流"}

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
    func chooseFolder(){
        let panel=NSOpenPanel()
        panel.canChooseDirectories=true;panel.canChooseFiles=false
        panel.prompt="只读共享";panel.message="只共享这个文件夹及其子目录。隐藏文件和符号链接不会显示。"
        if panel.runModal() == .OK {folder=panel.url}
    }
    func chooseGame(){
        let panel=NSOpenPanel();panel.allowedContentTypes=[.applicationBundle,.unixExecutable]
        panel.prompt="添加游戏";panel.message="配对的 Quest 将可以启动你选择的程序。支持可信的 Mac OpenXR 或 OpenVR 应用。Intel 程序在 Apple 芯片上需要 Rosetta。"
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
        let shared=folder.flatMap{Shelf($0)}
        if folder != nil && shared==nil {issue="共享文件夹不可读，请重新选择。";return}
        let id=UUID();generation=id
        do{
            let h=try Hub(lan:lan,direct:direct,shelf:shared,games:games,resources:Bundle.main.resourceURL!,mbps:Int(mbps),eye:eye,trace:trace,capture:capture){[weak self] msg,on in
                DispatchQueue.main.async {
                    guard let self,self.generation==id else{return}
                    self.online=on;self.status=msg
                    if !on {self.editing=false;self.network="";self.saving=false}
                    if on{self.issue=""}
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
        resetMeter();generation=UUID();request=nil;network="";editing=false;saving=false;hub?.stop();hub=nil;online=false;issue="";starting=false;status="主机已就绪"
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
                line.addLine(to:CGPoint(x:w*CGFloat(30-rates.count+i)/29,y:h*(1-min(1,v/80))))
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
    private let intel:Bool,arm:Bool
    init(_ url:URL){
        _xrOnly=AppStorage(wrappedValue:false,"xrOnly."+url.path)
        _forceIntel=AppStorage(wrappedValue:false,"intel."+url.path)
        let cpu=CFBundleCopyExecutableArchitecturesForURL(url as CFURL) as? [NSNumber] ?? []
        intel=cpu.contains(NSNumber(value:CPU_TYPE_X86_64))
        arm=cpu.contains(NSNumber(value:CPU_TYPE_ARM64))
    }
    var body:some View {
        Menu{
            Section("运行时"){
                Button{xrOnly=false}label:{Label("自动 · OpenXR / OpenVR",systemImage:xrOnly ? "circle":"checkmark.circle.fill")}
                Button{xrOnly=true}label:{Label("仅 OpenXR",systemImage:xrOnly ? "checkmark.circle.fill":"circle")}
            }
            if intel && arm {Toggle("使用 Intel 版本",isOn:$forceIntel)}
        } label:{
            Text((xrOnly ? "OpenXR":"自动")+" · "+(forceIntel||intel && !arm ? "Intel":arm ? (intel ? "通用":"ARM64"):"Mac"))
        }.fixedSize().help("按应用保存，下一次启动生效。Apple 芯片运行 Intel 游戏需要 Rosetta。")
    }
}
struct Desk:View {
    @StateObject private var model=Control()
    var live:Bool{model.hub != nil}
    var detail:String{
        if model.online{return model.current.isEmpty ? "已进入头显房间，等待选择应用。":"正在运行   "+model.current}
        if model.request != nil{return "有新头显请求直连。仅在你刚从头显发起连接时允许，允许后会记住这台头显。"}
        if model.direct{return "在 Mac 上加入头显的 DIRECT 网络，启动主机后在头显点「进入串流房间」。"}
        return model.lan ? "将两台设备连到同一网络，在头显选择这台主机并输入 6 位配对码。":"使用数据线连接 Quest，允许 USB 调试。启动后自动配对。"
    }
    var body:some View {
        VStack(spacing:16){
            HStack(spacing:12){
                Image(systemName:"waveform.path.ecg.rectangle.fill").font(.system(size:25)).foregroundStyle(Color.sea)
                Text("Lumen").font(.system(size:26,weight:.bold,design:.rounded))
                Text("VR   /   STREAM").font(.system(size:11,weight:.semibold,design:.monospaced)).foregroundStyle(Color.mist)
                Spacer()
                ForEach(0..<3,id:\.self){section in
                    Button{model.section=section}label:{
                        Text(["串流总览","应用库","串流设置"][section]).font(.system(size:14,weight:.semibold))
                            .padding(.horizontal,15).frame(height:34).foregroundStyle(section==model.section ? Color.sea:Color.mist)
                            .background(section==model.section ? Color.sea.opacity(0.1):.clear).clipShape(Capsule())
                    }.buttonStyle(.plain)
                }
            }.padding(.top,10)
            Divider()
            if model.section==0 {overview}
            if model.section==1 {library}
            if model.section==2 {settings}
            Spacer(minLength:0)
            HStack(spacing:12){
                if !model.issue.isEmpty{
                    Text(model.issue).foregroundStyle(Color.orange).font(.callout).fixedSize(horizontal:false,vertical:true)
                }else{
                    Image(systemName:"lock.shield").foregroundStyle(Color.sea)
                    Text(live ? "配对连接使用 AES-GCM 加密":"仅共享选定的应用和文件夹").foregroundStyle(Color.mist)
                }
                Spacer()
                if model.online && !model.current.isEmpty{
                    Button("结束游戏串流"){model.hub?.command(nil)}.controlSize(.large)
                }
                if live && !model.online && !model.direct {
                    Button(model.starting ? "正在启动…":model.lan ? "USB 辅助配对":"重试 USB"){model.usb()}.disabled(model.starting).controlSize(.large)
                }
                Button{if live{model.stop()}else{model.start()}}label:{
                    Label(live ? "停止主机":model.direct ? "启动直连主机":model.lan ? "启动无线主机":"连接 Quest 3",systemImage:live ? "stop.fill":"play.fill")
                        .font(.system(size:15,weight:.bold)).frame(width:176,height:46)
                        .background(live ? Color(rgb:0x28394c):Color.sea)
                        .foregroundStyle(live ? .white:Color.base).clipShape(RoundedRectangle(cornerRadius:13))
                }.buttonStyle(.plain)
            }.frame(height:50)
        }.padding(24).frame(width:820,height:620)
        .background(LinearGradient(colors:[Color(rgb:0x111f2e),Color(rgb:0x0b121e)],startPoint:.topLeading,endPoint:.bottomTrailing))
        .preferredColorScheme(.dark).tint(.sea)
        .sheet(isPresented:$model.editing){NetworkEditor(model:model)}
        .onReceive(Timer.publish(every:2,on:.main,in:.common).autoconnect()){_ in
            if model.lan && live && !model.online {model.addresses=localAddresses()}
        }
        .onReceive(NotificationCenter.default.publisher(for:NSApplication.willTerminateNotification)){_ in model.stop()}
    }
    var overview:some View {
        VStack(spacing:16){
            HStack(spacing:10){
                ForEach(0..<3,id:\.self){i in
                    Button {model.mode=i;model.issue=""} label:{
                        Label(["USB 数据线","无线局域网","无线直连"][i],systemImage:["cable.connector","wifi","antenna.radiowaves.left.and.right"][i])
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
                        Circle().fill(model.online ? Color.sea:live ? .orange:.mist).frame(width:7,height:7)
                        Text(model.status).font(.callout)
                    }
                    Text(detail).foregroundStyle(Color.mist).lineLimit(1)
                    if let request=model.request {
                        HStack{
                            Button("允许连接"){request.answer(true)}.buttonStyle(.borderedProminent)
                            Button("拒绝"){request.answer(false)}
                            Text("15 秒后自动拒绝").font(.caption).foregroundStyle(Color.mist)
                        }
                    }else if let h=model.hub,!model.online{
                        if h.mode == .lan {
                            let code=h.pin
                            HStack{
                                Text("Lumen "+h.beaconID+"   "+model.addresses.joined(separator:" / ")).foregroundStyle(Color.mist).lineLimit(1)
                                Spacer()
                                Text("配对码   "+String(code.prefix(3))+" "+String(code.suffix(3)))
                                    .font(.system(size:18,weight:.bold,design:.monospaced)).foregroundStyle(Color.sea).textSelection(.enabled)
                            }
                        }else{
                            Text(h.direct ? "Lumen "+h.beaconID+"   ·   已信任的头显可直接进入":"USB   ·   自动连接已授权的头显")
                                .font(.callout).foregroundStyle(Color.sea)
                        }
                    }else{
                        Text("VR    /    \(model.profile.codec)     ·     单眼 \(model.profile.dimensions)").font(.system(size:12,weight:.medium,design:.monospaced)).foregroundStyle(Color.sea)
                    }
                }
            }.panel()
            HStack(spacing:16){
                VStack(alignment:.leading,spacing:12){
                    HStack{Label("视频传输",systemImage:"chart.xyaxis.line").font(.headline);Spacer();Text("最近 30 秒").foregroundStyle(Color.mist)}
                    HStack(alignment:.lastTextBaseline,spacing:9){
                        metric(model.fps>0 ? String(model.fps):"—","FPS")
                        Spacer()
                        metric(model.fps>0 ? String(format:"%.1f",model.actual):"—","Mbps")
                    }
                    History(rates:model.history).frame(height:69)
                    HStack{Text("目标 72 FPS");Spacer();Text("码率目标  \(Int(model.mbps)) Mbps")}.font(.caption).foregroundStyle(Color.mist)
                }.frame(maxWidth:.infinity).panel()
                VStack(alignment:.leading,spacing:14){
                    HStack{
                        Label("头显音频",systemImage:"waveform").font(.headline);Spacer()
                        Toggle("声音",isOn:$model.enabled).labelsHidden().toggleStyle(.switch).controlSize(.small)
                    }
                    Text(model.enabled ? model.audioStatus:"已静音").foregroundStyle(Color.mist).frame(height:21)
                    HStack(spacing:4){
                        ForEach(0..<32,id:\.self){i in
                            Capsule().fill(model.enabled && Double(i)<model.level*32 ? Color.sea:.white.opacity(0.12)).frame(height:15)
                        }
                    }
                    HStack{Image(systemName:"speaker.wave.2");Slider(value:$model.volume,in:0...1);Text("\(Int(model.volume*100))%").monospacedDigit().frame(width:43)}.disabled(!model.enabled)
                    Text("48 kHz   /   立体声   /   PCM 16 位").font(.caption).foregroundStyle(Color.mist)
                }.frame(maxWidth:.infinity,minHeight:172).panel()
            }
        }
    }
    func metric(_ val:String,_ unit:String)->some View {
        HStack(alignment:.lastTextBaseline){Text(val).font(.system(size:32,weight:.medium,design:.rounded)).monospacedDigit();Text(unit).font(.caption).foregroundStyle(Color.mist)}
    }
    var library:some View{
        VStack(alignment:.leading,spacing:14){
            HStack{
                Text("VR 应用").font(.title2.bold());Spacer()
                Button("添加应用…",action:model.chooseGame).controlSize(.large).disabled(live)
            }
            Text(live ? "请先停止主机再修改应用列表。":"支持 Mac OpenXR 和 OpenVR（实验性）。Intel 游戏需要 Rosetta 或 Intel Mac。").foregroundStyle(Color.mist)
            ScrollView{
                if model.games.isEmpty{Text("尚未添加应用").foregroundStyle(Color.mist).padding(40)}
                ForEach(model.games,id:\.self){url in
                    HStack(spacing:16){
                        let root=model.bundle(url)
                        Image(nsImage:NSWorkspace.shared.icon(forFile:root.path)).resizable().frame(width:45,height:45)
                        VStack(alignment:.leading,spacing:5){
                            Text(root.deletingPathExtension().lastPathComponent).font(.headline)
                            Text(root.path).lineLimit(1).truncationMode(.middle).foregroundStyle(Color.mist)
                        }
                        Spacer()
                        TitleOptions(url).disabled(!model.current.isEmpty)
                        Button("开始串流"){if let i=model.games.firstIndex(of:url){model.hub?.command(String(i))}}.disabled(!model.online || !model.current.isEmpty)
                        Button{model.games.removeAll{$0==url}}label:{Image(systemName:"minus.circle")}.disabled(live).help("从应用库移除")
                    }.panel()
                }
            }.frame(height:242)
            HStack(spacing:14){
                Image(systemName:"folder.badge.gearshape").font(.title).foregroundStyle(Color.sea)
                VStack(alignment:.leading,spacing:5){Text("只读文件夹").font(.headline);Text(model.folder?.path ?? "未共享任何文件").foregroundStyle(Color.mist).lineLimit(1)}
                Spacer()
                if model.folder != nil{Button("移除"){model.folder=nil}.disabled(live)}
                Button("选择文件夹…",action:model.chooseFolder).disabled(live)
            }.panel()
        }
    }
    var settings:some View{
        VStack(alignment:.leading,spacing:16){
            Text("串流设置").font(.title2.bold())
            VStack(alignment:.leading,spacing:12){
                HStack(spacing:16){
                    VStack(alignment:.leading,spacing:4){
                        Label("单眼分辨率",systemImage:"rectangle.split.2x1").font(.headline)
                        Text("双眼 \(String(model.eye*2)) × \(String(model.profile.height))   ·   \(model.profile.codec)")
                            .font(.system(size:12,weight:.medium,design:.monospaced)).foregroundStyle(Color.sea)
                    }
                    Spacer()
                    Picker("单眼分辨率",selection:$model.eye){
                        ForEach(EyeProfile.all,id:\.width){p in
                            Text(p.label).tag(p.width)
                        }
                    }.labelsHidden().pickerStyle(.menu).controlSize(.large).frame(width:282)
                    .accessibilityLabel("单眼分辨率")
                }
                HStack{Label("视频码率",systemImage:"video");Slider(value:$model.mbps,in:12...100,step:2);Text("\(Int(model.mbps)) Mbps").monospacedDigit()}
                Divider()
                Toggle("在兼容游戏中启用 Metal 射线追踪",isOn:$model.trace)
                Text("如果双眼帧率不稳定，可以关闭反射光追。").font(.callout).foregroundStyle(Color.mist)
                Divider()
                Toggle("捕获外部游戏的声音",isOn:$model.capture)
                Text("仅捕获所选进程，需要 macOS 14.2 及音频录制权限。支持直接输出 PCM 的游戏无需授权。").font(.callout).foregroundStyle(Color.mist)
            }.toggleStyle(.switch).disabled(live).frame(maxWidth:.infinity,alignment:.leading).panel()
            HStack{
                VStack(alignment:.leading,spacing:6){
                    Text("无线直连").font(.headline)
                    Text(model.online ? "DIRECT-LM-"+model.network:"连接头显后，可修改网络名称和密码。").foregroundStyle(Color.mist)
                }
                Spacer()
                if DirectTrust.remembered != nil && !live{
                    Button("忘记直连头显"){DirectTrust.remembered=nil;model.status="已忘记直连头显"}.controlSize(.large)
                }
                Button("直连设置…"){model.saveResult="";model.editing=true}.controlSize(.large).disabled(!model.online)
            }.panel()
            Text(live ? "停止主机后可更改分辨率、码率和捕获选项。":"设置在下次启动主机时生效。").foregroundStyle(Color.mist)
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
            Label("无线直连设置",systemImage:"antenna.radiowaves.left.and.right")
                .font(.title2.bold()).foregroundStyle(Color.sea)
            Text("写入当前配对的 Quest。下次开启无线直连时使用。").foregroundStyle(Color.mist)
            Text("网络名称").font(.headline)
            HStack {
                Text("DIRECT-LM-").font(.body.monospaced())
                TextField("名称",text:$draft.name)
            }
            Text("名称后缀最多 22 字节，已用 \(draft.name.utf8.count) 字节。").font(.caption).foregroundStyle(Color.mist)
            Text("直连 Wi-Fi 密码").font(.headline)
            HStack {
                if draft.show {TextField("设置密码",text:$draft.password)}
                else {SecureField("设置密码",text:$draft.password)}
                Button {draft.show.toggle()} label:{Image(systemName:draft.show ? "eye.slash":"eye")}
                    .help("显示或隐藏密码")
            }
            Text("请输入 8–63 个英文字符、数字或符号。请勿使用其他账号的密码。").font(.caption).foregroundStyle(Color.mist)
            Text(model.saveResult).foregroundStyle(Color.sea).frame(minHeight:20)
            HStack {
                Spacer()
                Button("关闭"){dismiss()}.keyboardShortcut(.cancelAction)
                Button(model.saving ? "正在保存…":"保存到 Quest"){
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
    func applicationShouldTerminateAfterLastWindowClosed(_ sender:NSApplication)->Bool{true}
}
@main struct Lumen:App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) var delegate
    var body:some Scene {
        Window("Lumen VR",id:"main"){Desk()}.windowResizability(.contentSize).windowStyle(.hiddenTitleBar)
            .commands {
                CommandGroup(after: .appInfo) {
                    Button("许可证与第三方声明…") {
                        if let resources = Bundle.main.resourceURL {
                            let folder = resources.appendingPathComponent("Licenses")
                            NSWorkspace.shared.activateFileViewerSelecting([folder.appendingPathComponent("THIRD_PARTY_NOTICES.md")])
                        }
                    }
                }
            }
    }
}
