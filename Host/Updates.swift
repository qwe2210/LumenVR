// SPDX-License-Identifier: Apache-2.0
import SwiftUI
import CryptoKit

struct ReleaseInfo:Decodable {
    struct Asset:Decodable {let name,digest:String?;let size:Int}
    let tag_name:String,assets:[Asset]
    var asset:Asset? {assets.first{$0.name=="Lumen-Quest-"+tag_name+".apk"}}
    var file:URL?{
        guard tag_name.range(of:"^v[0-9]+\\.[0-9]+\\.[0-9]+$",options:.regularExpression) != nil,
              let name=asset?.name else{return nil}
        return URL(string:"https://github.com/qwe2210/LumenVR/releases/download/"+tag_name+"/"+name)
    }
    static let api=URL(string:"https://api.github.com/repos/qwe2210/LumenVR/releases/latest")!
    static func fetch(_ url:URL)async throws->Data{
        let (data,reply)=try await URLSession.shared.data(from:url)
        guard (reply as? HTTPURLResponse)?.statusCode==200,reply.url?.scheme=="https" else{throw Failure.link}
        return data
    }
    func install()async throws{
        let root=NSHomeDirectory()+"/Library/Android/sdk/build-tools"
        let dirs=try FileManager.default.contentsOfDirectory(atPath:root).sorted{$0.compare($1,options:.numeric) == .orderedDescending}
        guard let dir=dirs.map({root+"/"+$0}).first(where:{FileManager.default.isExecutableFile(atPath:$0+"/apksigner")}),
            let url=file,let expected=asset?.digest,let size=asset?.size,(1...67108864).contains(size),let adb=Tools.adb else{throw Failure.invalid}
        let data=try await Self.fetch(url)
        let hash=SHA256.hash(data:data).map{String(format:"%02x",$0)}.joined()
        guard data.count==size,expected=="sha256:"+hash else{throw Failure.invalid}
        let path=FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString+".apk")
        try data.write(to:path,options:.withoutOverwriting)
        defer{try? FileManager.default.removeItem(at:path)}
        let fingerprint="9b55ec9833a615682762df4783bcb0c91c0fda9dc482c045f59480c7c5d93edd"
        guard let signer=Tools.run(dir+"/apksigner",["verify","--print-certs",path.path]),
            signer.contains("Signer #1 certificate SHA-256 digest: "+fingerprint),
            let manifest=Tools.run(dir+"/aapt2",["dump","badging",path.path]),
            manifest.hasPrefix("package: name='studio.lumen.bridge' "),
            manifest.contains("versionName='"+String(tag_name.dropFirst())+"'"),
            let new=Self.code(manifest.replacingOccurrences(of:"versionCode='",with:"versionCode=")),
            let dump=Tools.run(adb,["-d","shell","dumpsys","package","studio.lumen.bridge"]),
            let old=Self.code(dump),new>old,
            Tools.run(adb,["-d","install","-r",path.path])?.contains("Success")==true else{throw Failure.invalid}
    }
    static func code(_ s:String)->Int?{
        guard let r=s.range(of:"versionCode=") else{return nil}
        return Int(s[r.upperBound...].prefix{$0.isNumber})
    }
}
final class ReleaseCheck:ObservableObject{
    @Published var text=""
    @Published var confirm=false
    @Published var busy=false
    @Published var info:ReleaseInfo?
    @MainActor func check(){
        guard !busy else{return}
        busy=true;info=nil
        Task{
            defer{busy=false}
            do{
                let data=try await ReleaseInfo.fetch(ReleaseInfo.api)
                let r=try JSONDecoder().decode(ReleaseInfo.self,from:data)
                guard r.file != nil else{throw Failure.invalid}
                let local=Bundle.main.object(forInfoDictionaryKey:"CFBundleShortVersionString") as? String ?? ""
                let order=r.tag_name.compare("v"+local,options:.numeric)
                text=bi("GitHub 正式版 ","Latest stable ")+r.tag_name+"   ·   "+bi("本机 ","Local ")+local
                if order != .orderedAscending {info=r}
            }catch{text=bi("检查失败，请稍后重试","Unable to check for updates")}
        }
    }
    @MainActor func update(){
        guard let info,!busy else{return};busy=true
        Task{
            defer{busy=false}
            do{try await info.install();text=bi("头显已更新","Quest updated")}
            catch{text=bi("未安装。请检查设备、SDK、签名和构建号。","Not installed. Check USB, SDK, signing and build number.")}
        }
    }
}
struct UpdateCard:View{
    @ObservedObject var model:Control
    @ObservedObject var checker:ReleaseCheck
    @AppStorage("check19") var automatic=false

    var body:some View{
        VStack(alignment:.leading,spacing:12){
            HStack{
                Label(bi("版本更新","Software update"),systemImage:"arrow.down.circle").font(.headline)
                Spacer()
                Link("GitHub",destination:URL(string:"https://github.com/qwe2210/LumenVR/releases/latest")!)
                Button(bi("检查更新","Check now")){checker.check()}.disabled(checker.busy)
                Button(bi("更新 Quest","Update Quest")){checker.confirm=true}
                    .disabled(checker.info==nil||model.hub != nil||checker.busy||Bundle.main.bundleIdentifier != "studio.lumen.host")
                    .confirmationDialog(bi("通过 USB 更新已安装的正式版？","Update the installed release over USB?"),isPresented:$checker.confirm){
                        Button(bi("验证并安装","Verify and install")){checker.update()}
                    }
            }
            Toggle(bi("启动时检查 GitHub 正式版","Check GitHub on launch"),isOn:$automatic).toggleStyle(.switch)
            if !checker.text.isEmpty{Text(checker.text).foregroundStyle(Color.sea)}
            Text(bi("USB 更新只在正式版可用，需 Android SDK Build Tools。验证 SHA-256、签名、包名和构建号后才安装。","USB update requires the stable app and Android SDK Build Tools. Verifies SHA-256, signer, package and build first.")).font(.caption).foregroundStyle(Color.mist)
        }.panel()
    }
}
