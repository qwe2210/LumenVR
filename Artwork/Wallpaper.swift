// SPDX-License-Identifier: Apache-2.0
// Render one shared illustration for the Mac and Quest launch surfaces.
import Foundation
import CoreGraphics
import ImageIO
let context=CGContext(data:nil,width:1120,height:816,bitsPerComponent:8,bytesPerRow:0,space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGImageAlphaInfo.premultipliedLast.rawValue)!
context.scaleBy(x:1.6,y:1.6)
context.translateBy(x:0,y:510);context.scaleBy(x:1,y:-1)
func layer(_ stops:[Int],_ start:CGPoint,_ end:CGPoint,_ draw:()->Void){
    context.saveGState();draw();context.clip()
    let colors=stops.map{CGColor(red:CGFloat($0>>16)/255,green:CGFloat(($0>>8)&255)/255,blue:CGFloat($0&255)/255,alpha:1)}
    let grad=CGGradient(colorsSpace:nil,colors:colors as CFArray,locations:nil)!
    context.drawLinearGradient(grad,start:start,end:end,options:[.drawsBeforeStartLocation,.drawsAfterEndLocation])
    context.restoreGState()
}
let ink=[0x71e4d7,0x148b9c,0x083b63,0x101947]
let c=context
layer([0x10425b,0x4ed0b8,0xb7eae1],.zero,.init(x:690,y:430)){c.addRect(.init(x:0,y:0,width:700,height:510))}
layer(ink,.init(x:185,y:-20),.init(x:580,y:320)){
    c.move(to:.init(x:-60,y:315));c.addCurve(to:.init(x:695,y:-90),control1:.init(x:250,y:286),control2:.init(x:256,y:-108));c.addLine(to:.init(x:800,y:545));c.addLine(to:.init(x:0,y:540))
}
layer([0xb0f9e8,0x3ec0c8,0x106391,0x12244c],.init(x:260,y:75),.init(x:370,y:453)){
    c.move(to:.init(x:-50,y:266));c.addCurve(to:.init(x:780,y:92),control1:.init(x:265,y:460),control2:.init(x:228,y:28));c.addLine(to:.init(x:757,y:550));c.addLine(to:.init(x:-50,y:520))
}
layer(ink,.init(x:0,y:100),.init(x:390,y:480)){
    c.move(to:.init(x:-35,y:94));c.addCurve(to:.init(x:776,y:309),control1:.init(x:290,y:188),control2:.init(x:80,y:428));c.addLine(to:.init(x:757,y:550));c.addLine(to:.init(x:-50,y:520))
}
layer([0xa3efde,0x2a97bc,0x114781,0x141849],.init(x:340,y:114),.init(x:520,y:489)){
    c.move(to:.init(x:118,y:536));c.addCurve(to:.init(x:765,y:142),control1:.init(x:551,y:416),control2:.init(x:421,y:180));c.addLine(to:.init(x:757,y:550))
}
let out=CGImageDestinationCreateWithURL(URL(fileURLWithPath:"Artwork/Coast.png") as CFURL,"public.png" as CFString,1,nil)!
CGImageDestinationAddImage(out,c.makeImage()!,nil);precondition(CGImageDestinationFinalize(out))
