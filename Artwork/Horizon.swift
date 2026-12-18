// SPDX-License-Identifier: Apache-2.0
// Render original, seamless cylindrical backdrops. Run from the repository root.
import Foundation
import CoreGraphics
import ImageIO

func render(_ city:Bool){
    let w=4096,h=2048
    let ctx=CGContext(data:nil,width:w,height:h,bitsPerComponent:8,bytesPerRow:w*4,
                      space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGImageAlphaInfo.noneSkipLast.rawValue)!
    var seed:UInt64=18327
    func r()->Double{seed=(seed*16807)%2147483647;return Double(seed)/2147483647}
    func ink(_ rgb:Int,_ a:Double=1)->CGColor{
        CGColor(red:Double(rgb>>16)/255,green:Double((rgb>>8)&255)/255,blue:Double(rgb&255)/255,alpha:a)
    }
    func rect(_ x:Double,_ y:Double,_ a:Double,_ b:Double,_ rgb:Int,_ alpha:Double=1){
        ctx.setFillColor(ink(rgb,alpha));ctx.fill(CGRect(x:x,y:y,width:a,height:b))
    }
    func halo(_ x:Double,_ y:Double,_ size:Double,_ color:Int,_ intensity:Double){
        let grad=CGGradient(colorsSpace:nil,colors:[ink(color,intensity),ink(color,0)] as CFArray,locations:nil)!
        let pt=CGPoint(x:x,y:y)
        ctx.drawRadialGradient(grad,startCenter:pt,startRadius:0,endCenter:pt,endRadius:size,options:[])
    }
    let sky=city ? [0x11192b,0x423e61,0x815e74,0x2d3e64,0x121e3a,0x0b1021] : [0x172840,0x74749c,0xf4a789,0x916e96,0x404a79,0x142444]
    let grad=CGGradient(colorsSpace:nil,colors:sky.map{ink($0)} as CFArray,locations:[0,0.42,0.50,0.60,0.77,1])!
    ctx.drawLinearGradient(grad,start:.zero,end:CGPoint(x:0,y:h),options:[])
    let sx=city ? 2600.0:1520.0,sy=city ? 1325.0:1152.0
    halo(sx,sy,630,city ? 0xababee:0xff9a5c,0.62)
    for _ in 0..<5400{
        let x=r()*4096,y=1110+r()*930,d=r()*2.2
        rect(x,y,d,d,0xfffcf4,r()*min(0.9,(y-1110)/220))
    }
    ctx.setFillColor(ink(city ? 0xe6e5fe:0xffe6b5))
    ctx.fillEllipse(in:CGRect(x:sx-42,y:sy-42,width:84,height:84))
    halo(sx,sy,135,city ? 0xdde8ff:0xffefb8,0.67)
    for j in 0..<4{
        let tones=city ? [0x535475,0x464b6e,0x333e5b,0x273652]:[0xbe7985,0x8e6281,0x634e76,0x373c5d]
        let path=CGMutablePath();path.move(to:CGPoint(x:0,y:936))
        var heights=[Double](repeating:Double(1102-j*43),count:4097)
        for k in 0..<9{
            let d=512>>k
            let values=(0..<(4096/d)).map{_ in (r()-0.5)*pow(0.60,Double(k))*150}
            for x in 0...4096{
                let q=x/d,t=Double(x%d)/Double(d)
                heights[x]+=values[q%values.count]*(1-t)+values[(q+1)%values.count]*t
            }
        }
        for x in 0...4096{path.addLine(to:CGPoint(x:Double(x),y:heights[x]))}
        path.addLine(to:CGPoint(x:4096,y:936));path.closeSubpath()
        ctx.addPath(path);ctx.setFillColor(ink(tones[j]));ctx.fillPath()
    }
    if city {
        for j in 0..<4{
            var x=0.0
            while x<4096{
                let width=24+r()*Double(47+j*21),top=970+pow(r(),2.0)*Double(212+j*42)-Double(j*61)
                let step=Double(4+j*2)
                let color=[0x343858,0x242c4d,0x18223d,0x111b2e][j]
                rect(x,0,width,top,color)
                rect(x,0,width*0.26,top,0x8795b8,0.12)
                if r()<0.45{
                    rect(x+width*0.25,top,width*0.42,9,color)
                    rect(x+width*0.33,top,1,39,color)
                    rect(x+width*0.33,top+38,2,2,0xff766b);halo(x+width*0.33,top+38,7,0xff534a,0.7)
                }else{rect(x,top-5,width,2,0x87edff,0.51)}
                for yy in stride(from:top-step*1.6,through:460,by:-step){
                    for xx in stride(from:x+4,to:min(4093,x+width-step),by:step*0.83) where r()<0.4{
                        rect(xx,yy,step*0.54,step*0.42,r()<0.63 ? 0xffc486:0xbadfff,r()*0.72+0.12)
                    }
                }
                x+=width+1
            }
        }
    }else{
        for _ in 0..<19000{
            let x=r()*4096,y=r()*960,d=r()*19
            rect(x,y,d,0.5+r()*1.1,r()<0.5 ? 0xe7d2ca:0x414867,r()*0.21)
        }
        for _ in 0..<1350{
            let y=720+r()*237
            rect(sx+(r()-0.5)*(1920-y*1.97),y,4+r()*31,0.9,0xffce88,r()*0.75)
        }
        for i in 0..<1050{
            let x=Double(i)*3.91,h=36+r()*117+39*sin(x*0.0092)
            let path=CGMutablePath();path.move(to:CGPoint(x:x-32,y:0))
            path.addLine(to:CGPoint(x:x-17,y:732));path.addLine(to:CGPoint(x:x,y:732+h))
            path.addLine(to:CGPoint(x:x+17,y:732));path.addLine(to:CGPoint(x:x+32,y:0))
            ctx.addPath(path);ctx.setFillColor(ink(r()<0.5 ? 0x1b2c44:0x22334b));ctx.fillPath()
        }
    }
    let url=URL(fileURLWithPath:"Quest/Environments/"+(city ? "loft":"lodge")+".jpg")
    let target=CGImageDestinationCreateWithURL(url as CFURL,"public.jpeg" as CFString,1,nil)!
    CGImageDestinationAddImage(target,ctx.makeImage()!,[kCGImageDestinationLossyCompressionQuality:0.94] as CFDictionary)
    precondition(CGImageDestinationFinalize(target))
}
render(false)
render(true)
