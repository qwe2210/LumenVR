import Foundation
import CoreGraphics
import ImageIO

func color(_ n:Int,_ a:CGFloat=1)->CGColor {
    CGColor(red:CGFloat(n>>16)/255,green:CGFloat((n>>8)&255)/255,blue:CGFloat(n&255)/255,alpha:a)
}
let space=CGColorSpaceCreateDeviceRGB()
let output=URL(fileURLWithPath:CommandLine.arguments[1])
func draw(_ length:Int,_ suffix:String){
    let c=CGContext(data:nil,width:length,height:length,bitsPerComponent:8,bytesPerRow:length*4,space:space,bitmapInfo:CGImageAlphaInfo.premultipliedLast.rawValue)!
    c.scaleBy(x:CGFloat(length)/1024,y:CGFloat(length)/1024)
    let mask=CGPath(roundedRect:CGRect(x:72,y:72,width:880,height:880),cornerWidth:194,cornerHeight:194,transform:nil)
    c.addPath(mask);c.clip()
    c.drawLinearGradient(CGGradient(colorsSpace:space,colors:[color(0x122243),color(0x604e89),color(0xff9a73)] as CFArray,locations:[0,0.57,1])!,start:CGPoint(x:512,y:952),end:CGPoint(x:512,y:280),options:.drawsAfterEndLocation)
    func disc(_ x:CGFloat,_ y:CGFloat,_ r:CGFloat,_ col:CGColor){
        c.setFillColor(col);c.fillEllipse(in:CGRect(x:x-r,y:y-r,width:r*2,height:r*2))
    }
    for i in 0..<38 {disc(CGFloat((i*317+45)%834+92),CGFloat((i*i*127+13)%450+490),CGFloat(i%4+2),color(0xffedcd,0.84))}
    disc(512,553,225,color(0xffcb97,0.10));disc(512,553,182,color(0xffdaa4))
    c.setLineWidth(4);c.setStrokeColor(color(0xffdfae,0.56));c.strokeEllipse(in:CGRect(x:247,y:288,width:530,height:530))
    func peak(_ pts:[(CGFloat,CGFloat)],_ rgb:Int){
        c.setFillColor(color(rgb));c.move(to:.zero)
        for (x,y) in pts{c.addLine(to:CGPoint(x:x,y:y))}
        c.addLine(to:CGPoint(x:1024,y:0));c.closePath();c.fillPath()
    }
    peak([(0,545),(218,636),(470,390),(692,555),(757,504),(959,644),(1024,556)],0x524678)
    peak([(0,574),(195,442),(307,488),(583,291),(768,482),(840,447),(1024,515)],0x263967)
    peak([(0,355),(200,420),(412,340),(608,393),(749,350),(1024,457)],0x10213e)
    c.setStrokeColor(color(0x91f6db));c.setLineWidth(38);c.setLineJoin(.round);c.setLineCap(.round)
    c.move(to:CGPoint(x:252,y:405))
    c.addCurve(to:CGPoint(x:367,y:238),control1:CGPoint(x:257,y:275),control2:CGPoint(x:258,y:238))
    c.addCurve(to:CGPoint(x:512,y:320),control1:CGPoint(x:427,y:238),control2:CGPoint(x:449,y:320))
    c.addCurve(to:CGPoint(x:657,y:238),control1:CGPoint(x:575,y:320),control2:CGPoint(x:597,y:238))
    c.addCurve(to:CGPoint(x:772,y:405),control1:CGPoint(x:766,y:238),control2:CGPoint(x:767,y:275))
    c.addQuadCurve(to:CGPoint(x:512,y:460),control:CGPoint(x:778,y:460))
    c.addQuadCurve(to:CGPoint(x:252,y:405),control:CGPoint(x:246,y:460))
    c.closePath();c.setFillColor(color(0x10213e));c.drawPath(using:.fillStroke)
    let file=output.appendingPathComponent("icon_"+suffix+".png")
    let dest=CGImageDestinationCreateWithURL(file as CFURL,"public.png" as CFString,1,nil)!
    CGImageDestinationAddImage(dest,c.makeImage()!,nil);precondition(CGImageDestinationFinalize(dest))
}
for s in [16,32,128,256,512] {
    draw(s,"\(s)x\(s)");draw(s*2,"\(s)x\(s)@2x")
}
