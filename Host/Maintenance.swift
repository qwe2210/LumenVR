// SPDX-License-Identifier: Apache-2.0
import SwiftUI
import AppKit
import ServiceManagement
import CryptoKit
import ScreenCaptureKit
import ApplicationServices

func bi(_ zh:String,_ en:String)->String {englishUI ? en:zh}
enum Tools {
    static func run(_ exe:String,_ args:[String])->String?{
        let p=Process(),pipe=Pipe()
        p.executableURL=URL(fileURLWithPath:exe);p.arguments=args
        p.standardOutput=pipe;p.standardError=FileHandle.nullDevice
        do{
            try p.run()
            let data=pipe.fileHandleForReading.readDataToEndOfFile()
            p.waitUntilExit()
            guard p.terminationStatus==0 else{return nil}
            return String(decoding:data,as:UTF8.self).trimmingCharacters(in:.whitespacesAndNewlines)
        }catch{return nil}
    }
    static var adb:String? {
        ["/opt/homebrew/bin/adb","/usr/local/bin/adb",NSHomeDirectory()+"/Library/Android/sdk/platform-tools/adb","/Applications/Genymotion.app/Contents/MacOS/tools/adb"].first{FileManager.default.isExecutableFile(atPath:$0)}
    }
    static func ready()->Bool{guard let adb else{return false};return run(adb,["-d","get-state"])=="device"}
    static func compatibility(_ url:URL)->String {
        let cpu=CFBundleCopyExecutableArchitecturesForURL(url as CFURL) as? [NSNumber] ?? []
        var rows=[String]()
        let arm=cpu.contains(NSNumber(value:CPU_TYPE_ARM64)),intel=cpu.contains(NSNumber(value:CPU_TYPE_X86_64))
        rows.append((arm||intel) ? [arm ? "arm64":"",intel ? "x86_64":""].filter{!$0.isEmpty}.joined(separator:" · "):bi("架构未知，可能是启动脚本","Unknown architecture or launcher"))
        let fw=Tools.run("/usr/bin/otool",["-L",url.path])?.lowercased() ?? ""
        let interfaces=["OpenXR","OpenVR","Vulkan","MoltenVK","OpenGL","Metal"].filter{fw.contains($0.lowercased())}
        rows.append(interfaces.isEmpty ? bi("未发现静态链接线索，可能运行时加载。","No linked VR or graphics libraries detected. May load dynamically."):interfaces.joined(separator:" · "))
        if let file=try? FileHandle(forReadingFrom:url){
            defer{try? file.close()}
            if let data=try? file.read(upToCount:16*1024*1024) {
                let found=["XR_EXT_hand_tracking","XR_KHR_composition_layer_depth","XR_KHR_vulkan_enable2","XR_KHR_metal_enable","XR_KHR_opengl_enable","XR_KHR_composition_layer_cylinder","XR_EXT_eye_gaze_interaction","XR_FB_passthrough","XR_KHR_D3D11_enable","XR_KHR_D3D12_enable"].enumerated().compactMap{index,key in
                    data.range(of:Data(key.utf8)) == nil ? nil:((index<6 ? "✓ ":"? ")+key)
                }
                rows.append(contentsOf:found)
            }
        }
        rows.append(bi("仅检查可执行文件。? 表示未支持的接口线索。需实际启动确认。","Executable scan only. ? marks unsupported interface hints. Verify by launching."))
        return rows.joined(separator:"\n")
    }
}

struct Preflight:View{
    let url:URL
    final class Draft:ObservableObject {
        @Published var details=""
    }
    @StateObject private var draft=Draft()
    var body:some View {
        Button{DispatchQueue.global().async{
            let info=Tools.compatibility(url)
            DispatchQueue.main.async{draft.details=info}
        }}label:{Image(systemName:"stethoscope")}.help(bi("兼容性检查","Compatibility report"))
        .popover(isPresented:Binding(get:{!draft.details.isEmpty},set:{if !$0{draft.details=""}})){
            VStack(alignment:.leading,spacing:12){
                Text(url.lastPathComponent).font(.headline)
                Text(draft.details).font(.callout).textSelection(.enabled)
            }.padding(20).frame(width:380)
        }
    }
}

extension Control{
    func scan(){
        if !CGPreflightScreenCaptureAccess(){_ = CGRequestScreenCaptureAccess();return}
        SCShareableContent.getExcludingDesktopWindows(true,onScreenWindowsOnly:true){[weak self] content,_ in
            DispatchQueue.main.async{
                guard let self,let content,self.access == .off else{return}
                self.available=DeskSource.choices(content)
            }
        }
    }
    func diagnostics(){
        let save=NSSavePanel();save.nameFieldStringValue="Lumen-diagnostics.txt"
        guard save.runModal() == .OK,let url=save.url else{return}
        let lines=[
            "Lumen 1.9.0 (25) · macOS \(ProcessInfo.processInfo.operatingSystemVersion.majorVersion)",
            "Mode \(mode) · \(route) · battery \(battery) · probe \(speed) Mbps",
            "Actual Hz \(rate) · bitrate \(budget) Mbps · FPS \(fps) · drops \(drops)",
            "RTT ms \(latency) · VT ms \(encode) · screen grant \(access.rawValue)",
            "FPS history "+history.map{String(Int($0))}.joined(separator:","),
            "Screen recording \(CGPreflightScreenCaptureAccess()) · input \(CGPreflightPostEventAccess())"
        ]
        do{try lines.joined(separator:"\n").write(to:url,atomically:true,encoding:.utf8)}
        catch{issue=bi("无法写入诊断文件","Could not write diagnostics")}
    }
    func watchUSB(){
        guard !polling,UserDefaults.standard.bool(forKey:"autoUSB19"),!lan,!starting,!online else{return}
        polling=true
        DispatchQueue.global(qos:.utility).async{[weak self] in
            let connected=Tools.ready()
            DispatchQueue.main.async{[weak self] in
                guard let self else{return}
                self.polling=false
                defer{self.usbPresent=connected}
                guard connected,!self.usbPresent,!self.online,!self.lan,UserDefaults.standard.bool(forKey:"autoUSB19") else{return}
                if self.hub==nil{self.start()}else{self.usb()}
            }
        }
    }
}

struct CapturePicker:View {
    @ObservedObject var model:Control
    var body:some View{
        VStack(alignment:.leading,spacing:12){
            HStack{
                Label(bi("共享来源","Shared sources"),systemImage:"macwindow.on.rectangle").font(.headline)
                Spacer()
                Button(bi("选择显示器与窗口","Displays and windows")){model.scan()}
            }
            if !model.available.isEmpty{
                ForEach(0..<3,id:\.self){pos in
                    Picker("\(pos+1)",selection:Binding(get:{model.chosen.indices.contains(pos) ? model.chosen[pos].id:""},set:{id in
                        var list=model.chosen
                        if let source=model.available.first(where:{$0.id==id}){
                            if pos<list.count{list[pos]=source}else if pos==list.count{list.append(source)}
                        }else if pos>0 && pos<list.count{list.remove(at:pos)}
                        model.chosen=list
                        if list.contains(where:{$0.window != 0}){model.systemAudio=false}
                    })){
                        if pos>0{Text("—").tag("")}
                        ForEach(model.available.filter{source in !model.chosen.enumerated().contains{$0.offset != pos && $0.element.id==source.id}}){source in
                            Text(source.title).lineLimit(1).tag(source.id)
                        }
                    }.disabled(pos>model.chosen.count)
                }
            }else{Text(L("主显示器")).foregroundStyle(Color.mist)}
            Text(bi("最多三个来源。允许控制后，点击可将对应的窗口带到前台。共享窗口时关闭系统声音。","Up to three sources. With control enabled, a click can bring the window forward. Sharing windows disables system audio.")).font(.caption).foregroundStyle(Color.mist)
        }.disabled(model.access != .off).frame(maxWidth:.infinity,alignment:.leading).panel()
    }
}

struct StreamOptions:View{
    @ObservedObject var model:Control
    @AppStorage("codec19") var codec=0
    @AppStorage("fovea19") var fovea=false
    @AppStorage("dynamic19") var dynamic=false
    @AppStorage("udp19") var udp=false
    @AppStorage("shots19") var shots=false
    @AppStorage("voice19") var mic=false
    final class Draft:ObservableObject {
        @Published var preset=3
    }
    @StateObject private var draft=Draft()
    func apply(_ value:Int){
        guard value<3 else{return}
        model.eye=[1280,1536,2064][value];model.mbps=[32,56,86][value]
        model.refresh=[72,90,90][value];model.adaptive=true
        codec=0;fovea=value==0;dynamic=value==0
    }
    var body:some View{
        VStack(alignment:.leading,spacing:13){
            Picker("",selection:$draft.preset){
                Text(bi("流畅优先","Smooth")).tag(0)
                Text(bi("均衡","Balanced")).tag(1)
                Text(bi("画质优先","Quality")).tag(2)
                Text(bi("自定义","Custom")).tag(3)
            }.labelsHidden().pickerStyle(.segmented).onChange(of:draft.preset){_,n in apply(n)}
            HStack{
                Picker(bi("编码器","Codec"),selection:$codec){
                    Text(L("自动")).tag(0)
                    Text("H.264").tag(1).disabled(model.eye==2064)
                    Text("HEVC").tag(2)
                }.frame(width:213)
                Text(bi("Quest 3 原生分辨率强制使用 HEVC","Quest 3 native resolution always uses HEVC")).font(.caption).foregroundStyle(Color.mist)
            }.onChange(of:model.eye){_,n in if n==2064&&codec==1{codec=0}}
            Toggle(bi("固定中心，降低外围细节","Preserve center detail and simplify edges"),isOn:$fovea)
            Toggle(bi("动态渲染比例（需游戏接入）","Dynamic render scale (requires game support)"),isOn:$dynamic)
            Toggle(bi("无线 UDP + FEC（实验性，可自动回退 TCP）","Wireless UDP + FEC (experimental, falls back to TCP)"),isOn:$udp)
            Toggle(bi("允许游戏截图到「图片 / Lumen」","Allow game screenshots in Pictures / Lumen"),isOn:$shots)
            Toggle(bi("允许头显请求麦克风回传","Allow Quest microphone requests"),isOn:$mic)
            if mic{
                Text(bi("需单独安装 BlackHole 2ch，游戏中选它作为输入。请勿设为系统输出。","Requires BlackHole 2ch. Select it as the game input. Keep system output on your regular device.")).foregroundStyle(Color.mist)
            }
        }.toggleStyle(.switch).disabled(model.hub != nil).panel()
    }
}

struct Maintenance:View{
    @ObservedObject var model:Control
    @AppStorage("autoUSB19") var autoUSB=false
    final class Draft:ObservableObject {
        @Published var trusted=LANTrust.ids
        @Published var login=SMAppService.mainApp.status == .enabled
        @Published var message=""
        @Published var screen=CGPreflightScreenCaptureAccess()
        @Published var input=CGPreflightPostEventAccess()
        @Published var accessibility=AXIsProcessTrusted()
        func refreshPermissions(){
            screen=CGPreflightScreenCaptureAccess()
            input=CGPreflightPostEventAccess()
            accessibility=AXIsProcessTrusted()
        }
    }
    @StateObject private var draft=Draft()
    var body:some View{
        ScrollView{
            VStack(alignment:.leading,spacing:15){
                VStack(alignment:.leading,spacing:14){
                    Label(bi("连接与设备","Connections and devices"),systemImage:"network").font(.headline)
                    HStack{
                        Text(model.route)
                        if model.battery>=0 {Text("Quest  ·  \(model.battery)%  "+model.controllerPower)}
                        if model.speaking{Label("MIC",systemImage:"mic.fill").foregroundStyle(.orange)}
                        Spacer()
                        if model.speed>0 {
                            Text(bi("测速参考","Probe")+" \(model.speed) Mbps   ·   "+bi("建议上限","Try")+" \(min(100,max(12,model.speed/2))) Mbps").foregroundStyle(Color.sea)
                        }
                    }.monospacedDigit()
                    Toggle(bi("检测到已授权 USB 设备时连接","Connect when authorized USB is attached"),isOn:$autoUSB)
                    Toggle(bi("登录时启动","Open at login"),isOn:Binding(get:{draft.login},set:{v in
                        do{if v{try SMAppService.mainApp.register()}else{try SMAppService.mainApp.unregister()}
                            draft.login=SMAppService.mainApp.status == .enabled
                            if draft.login != v {draft.message=bi("请检查系统登录项权限","Check Login Items in System Settings")}
                        }catch{draft.message=bi("无法更改登录项","Could not update Login Items")}
                    }))
                    Button(bi("记住当前局域网头显","Trust this LAN headset")){model.hub?.rememberLAN{ok in DispatchQueue.main.async{
                        draft.trusted=LANTrust.ids;draft.message=ok ? bi("凭据已发送","Credential sent"):bi("未能保存配对","Pairing could not be saved")
                    }}}.disabled(!model.online||model.mode != 1)
                    ForEach(draft.trusted.keys.sorted(),id:\.self){id in
                        HStack{
                            Text("Quest  ·  "+String((draft.trusted[id] ?? "").prefix(12))).font(.body.monospaced())
                            Spacer()
                            Button(bi("撤销信任","Revoke trust")){LANTrust.revoke(id);draft.trusted=LANTrust.ids}.disabled(model.hub != nil)
                        }
                    }
                    if !draft.message.isEmpty{Text(draft.message).foregroundStyle(Color.sea)}
                }.toggleStyle(.switch).panel()
                VStack(alignment:.leading,spacing:12){
                    Label(bi("权限与诊断","Access and diagnostics"),systemImage:"checkmark.shield").font(.headline)
                    HStack{
                        Button((draft.screen ? "✓ ":"")+bi("屏幕录制","Screen recording")){draft.screen=CGRequestScreenCaptureAccess()}
                        Button((draft.input && draft.accessibility ? "✓ ":"")+bi("辅助功能","Accessibility")){
                            DesktopPermission.requestControl()
                            draft.refreshPermissions()
                        }
                        Spacer()
                        Button(bi("导出诊断报告","Export diagnostics")){model.diagnostics()}
                    }
                    HStack{
                        let app=Bundle.main.bundleURL
                        Text(app.deletingPathExtension().lastPathComponent).lineLimit(1)
                        Text((draft.accessibility ? "✓ ":"○ ")+bi("窗口焦点","Window focus"))
                        Text((draft.input ? "✓ ":"○ ")+bi("鼠标与键盘","Mouse & keyboard"))
                        Spacer()
                        Button(bi("在访达中显示","Show in Finder")){NSWorkspace.shared.activateFileViewerSelecting([app])}
                    }.font(.callout)
                    .onReceive(NotificationCenter.default.publisher(for:NSApplication.didBecomeActiveNotification)){_ in
                        draft.refreshPermissions()
                    }
                    Text(bi("诊断报告仅含设备状态和数值统计，不含地址、路径、应用名称或凭据。","Reports include counters and device status. Addresses, paths, app names and credentials are excluded.")).font(.callout).foregroundStyle(Color.mist)
                }.panel()
                UpdateCard(model:model,checker:model.updater)
            }.padding(.trailing,8)
        }
    }
}
