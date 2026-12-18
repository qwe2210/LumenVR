// SPDX-License-Identifier: Apache-2.0
import AppKit
import SwiftUI
import CryptoKit
import UniformTypeIdentifiers

enum Covers {
    static func id(_ exe:URL)->String{
        SHA256.hash(data:Data(exe.standardizedFileURL.path.utf8)).prefix(12).map{String(format:"%02x",$0)}.joined()
    }
    static func thumbnail(_ original:NSImage)->Data? {
        // Redraw into a fresh bitmap so no source path or image metadata leaves the host.
        guard original.size.width>0,original.size.height>0,
              let rep=NSBitmapImageRep(bitmapDataPlanes:nil,pixelsWide:192,pixelsHigh:192,
                bitsPerSample:8,samplesPerPixel:4,hasAlpha:true,isPlanar:false,colorSpaceName:.deviceRGB,bytesPerRow:0,bitsPerPixel:0),
              let ctx=NSGraphicsContext(bitmapImageRep:rep) else{return nil}
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current=ctx
        ctx.imageInterpolation = .high
        let ratio=192/max(original.size.width,original.size.height)
        let w=original.size.width*ratio,h=original.size.height*ratio
        NSColor(calibratedRed:0.14,green:0.19,blue:0.26,alpha:1).setFill()
        NSRect(x:0,y:0,width:192,height:192).fill()
        original.draw(in:NSRect(x:(192-w)/2,y:(192-h)/2,width:w,height:h),from:.zero,operation:.sourceOver,fraction:1)
        NSGraphicsContext.restoreGraphicsState()
        return rep.representation(using:.jpeg,properties:[.compressionFactor:0.86])
    }
}
extension Control {
    func art(_ url:URL)->NSImage{
        if let data=UserDefaults.standard.data(forKey:"art."+Covers.id(url)),let image=NSImage(data:data){return image}
        if bundle(url).pathExtension=="app"{return NSWorkspace.shared.icon(forFile:bundle(url).path)}
        let title=url.lastPathComponent
        let hue=CGFloat(title.utf8.reduce(0){($0*31+Int($1))%360})/360
        let symbol=title.contains("Layers") ? "square.3.layers.3d":title.contains("OpenVR") ? "visionpro":title.contains("Metal") ? "cube":"gamecontroller"
        return NSImage(size:NSSize(width:192,height:192),flipped:false){ r in
            let a=NSColor(calibratedHue:hue,saturation:0.43,brightness:0.91,alpha:1)
            let b=NSColor(calibratedHue:hue,saturation:0.67,brightness:0.38,alpha:1)
            NSGradient(starting:a,ending:b)?.draw(in:r,angle:240)
            if let icon=NSImage(systemSymbolName:symbol,accessibilityDescription:nil)?.withSymbolConfiguration(.init(hierarchicalColor:.white)){
                let scale=116/max(icon.size.width,icon.size.height)
                let w=icon.size.width*scale,h=icon.size.height*scale
                icon.draw(in:NSRect(x:(192-w)/2,y:(192-h)/2,width:w,height:h))
            }
            return true
        }
    }
    func chooseCover(_ url:URL){
        let panel=NSOpenPanel()
        panel.allowedContentTypes=[.png,.jpeg,.heic,.tiff]
        panel.message=L("选择一张封面。缩略图会随应用库发到配对的头显。")
        guard panel.runModal() == .OK,let src=panel.url else{return}
        guard let image=NSImage(contentsOf:src),let data=Covers.thumbnail(image) else{issue="无法读取封面";return}
        UserDefaults.standard.set(data,forKey:"art."+Covers.id(url))
        objectWillChange.send()
    }
    func clearCover(_ url:URL){
        UserDefaults.standard.removeObject(forKey:"art."+Covers.id(url))
        objectWillChange.send()
    }
    func cards()->[Message]{
        var remaining=1_600_000
        return games.enumerated().map { index,url in
            let key=Covers.id(url)
            var tile:Message=["id":key,"favorite":favorites.contains(key)]
            if index<64,remaining>0,let data=Covers.thumbnail(art(url)),data.count<=min(remaining,64000){
                remaining-=data.count;tile["jpeg"]=data.base64EncodedString()
            }
            return tile
        }
    }
    func favorite(_ url:URL){
        let key=Covers.id(url)
        if favorites.contains(key){favorites.remove(key)}else{favorites.insert(key)}
    }
    var sortedGames:[URL] {
        games.sorted{ a,b in
            let k=Covers.id(a),j=Covers.id(b)
            if favorites.contains(k) != favorites.contains(j){return favorites.contains(k)}
            return (recents.firstIndex(of:k) ?? Int.max)<(recents.firstIndex(of:j) ?? Int.max)
        }
    }
    func remember(_ url:URL){
        let k=Covers.id(url)
        recents=Array(([k]+recents.filter{$0 != k}).prefix(30))
    }
}
struct Rail:View {
    @ObservedObject var model:Control
    var body:some View {
        VStack(alignment:.leading,spacing:9) {
            HStack(spacing:9){
                Image(nsImage:NSApp.applicationIconImage).resizable().frame(width:44,height:44)
                Text("Lumen").font(.system(size:25,weight:.bold))
            }.padding(.bottom,23)
            ForEach(0..<5,id:\.self){section in
                let selected = section==model.section
                Button{withAnimation(.easeOut(duration:0.17)){model.section=section}}label:{
                    HStack(spacing:12){
                        Image(systemName:["rectangle.on.rectangle","square.grid.2x2","display","slider.horizontal.3","wrench.and.screwdriver"][section]).frame(width:21)
                        Text([L("串流总览"),L("应用库"),L("Mac 桌面"),L("串流设置"),bi("设备与维护","Devices & tools")][section])
                        Spacer()
                        if section==2 && model.access != .off{Circle().fill(.orange).frame(width:7,height:7)}
                    }.font(.system(size:14,weight:.medium)).padding(.horizontal,13).frame(height:44)
                    .foregroundStyle(selected ? .sea:Color.white.opacity(0.82))
                    .background(selected ? Color.sea.opacity(0.13):.clear,in:RoundedRectangle(cornerRadius:13))
                    .contentShape(Rectangle())
                }.buttonStyle(.plain)
            }
            Spacer()
            HStack(spacing:9){
                Circle().fill(model.online ? Color.sea:Color.mist).frame(width:8,height:8)
                Text(model.online ? "Meta Quest 3":L("等待连接")).foregroundStyle(Color.mist)
            }.font(.system(size:13,weight:.medium))
            if model.online{Text(model.route+(model.battery>=0 ? "   ·   \(model.battery)%":"")+(model.speaking ? "   ·   MIC":"")).font(.caption.monospacedDigit()).foregroundStyle(Color.sea)}
            Text("Lumen VR   ·   1.9").font(.caption).foregroundStyle(Color.mist.opacity(0.78))
        }.padding(.horizontal,15).padding(.top,40).padding(.bottom,24).frame(width:201)
         .background(Color.black.opacity(0.16))
    }
}

struct StartPanel:View{
    @ObservedObject var model:Control
    var body:some View{
        HStack(spacing:22){
            Button{model.section=2}label:{
                ZStack(alignment:.bottomLeading){
                    if let image=Bundle.main.image(forResource:"Coast"){
                        Image(nsImage:image).resizable().scaledToFill().frame(width:334,height:231).clipped()
                    }
                    LinearGradient(colors:[.clear,Color(rgb:0x061629).opacity(0.88)],startPoint:.center,endPoint:.bottom)
                    VStack(alignment:.leading,spacing:5){
                        Label(model.access == .off ? L("共享已关闭"):model.access == .view ? L("仅查看"):L("允许控制"),
                              systemImage:model.access == .off ? "lock":"display")
                            .font(.subheadline.weight(.medium)).padding(.vertical,7).padding(.horizontal,12)
                            .background(.black.opacity(0.36),in:Capsule())
                        Spacer()
                        HStack{
                            Text(L("Mac 桌面")).font(.system(size:25,weight:.semibold));Spacer()
                            Image(systemName:"arrow.right").font(.headline).frame(width:36,height:36).foregroundStyle(Color.base).background(Color.sea,in:Circle())
                        }
                    }.padding(18)
                }.frame(width:334,height:231).clipShape(RoundedRectangle(cornerRadius:22))
            }.buttonStyle(.plain)
            VStack(alignment:.leading,spacing:8){
                HStack{
                    Text(L("常用应用")).font(.headline);Spacer()
                    Button(L("全部应用")+"  ›"){model.section=1}.buttonStyle(.plain).foregroundStyle(Color.sea)
                }.padding(.bottom,3)
                if model.games.isEmpty{
                    Spacer()
                    Button{model.section=1}label:{Label(L("添加应用…"),systemImage:"plus.circle")}
                    Spacer()
                }
                ForEach(model.sortedGames.prefix(3),id:\.self){url in
                    Button{
                        if model.online,let id=model.games.firstIndex(of:url){model.hub?.command(String(id))}
                        else {model.section=1}
                    }label:{
                        HStack(spacing:11){
                            Image(nsImage:model.art(url)).resizable().scaledToFit().frame(width:42,height:42).clipShape(RoundedRectangle(cornerRadius:10))
                            Text(model.bundle(url).deletingPathExtension().lastPathComponent).lineLimit(1).font(.system(size:15,weight:.medium))
                            Spacer()
                            Image(systemName:model.online ? "play.fill":"chevron.right").foregroundStyle(Color.mist)
                        }.padding(.horizontal,12).frame(height:59).background(.white.opacity(0.048),in:RoundedRectangle(cornerRadius:14))
                    }.buttonStyle(.plain)
                }
                Spacer(minLength:0)
            }.frame(maxWidth:.infinity).frame(height:231)
        }
    }
}

struct StatusCommands:View{
    @ObservedObject var model:Control
    @Environment(\.openWindow) var openWindow
    var body:some View{
        Text(L(model.status))
        if !model.current.isEmpty {Text(model.current+"  ·  \(model.fps) FPS")}
        Button(L("打开 Lumen")){openWindow(id:"main");NSApp.activate(ignoringOtherApps:true)}
        Divider()
        if model.access != .off {Button(L("撤销桌面权限")){model.grant(.off)}}
        Button(model.enabled ? L("静音"):L("取消静音")){model.enabled.toggle()}
        Button(model.hub==nil ? L("启动主机"):L("停止主机")){if model.hub==nil{model.start()}else{model.stop()}}
        Divider()
        Button(L("退出 Lumen")){NSApp.terminate(nil)}.keyboardShortcut("q")
    }
}
