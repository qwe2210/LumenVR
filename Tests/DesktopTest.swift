import Foundation
import CoreGraphics
import CoreVideo

@main struct DesktopTest {
    static func main() {
        for (w,h) in [(3024,1964),(3456,2234),(2560,1440),(1920,1080),(1080,1920),(6016,3384)] {
            for quality in DesktopQuality.allCases {
                let (x,y)=quality.size(w,h,mbps:64)
                precondition(x%2==0 && y%2==0 && x<=w && y<=h)
                precondition(abs(Double(x*h-y*w)/Double(y*w))<0.002)
                if quality == .native {precondition(w==x && h==y)}
            }
        }
        let bounds=CGRect(x:-1200,y:100,width:1200,height:800)
        precondition(DesktopPointer.position(0,0,bounds)==CGPoint(x:-1200,y:100))
        precondition(DesktopPointer.position(1,1,bounds)==CGPoint(x:-1,y:899))
        for bad in [Double.nan,.infinity,-1,1.001] {precondition(DesktopPointer.position(bad,0,bounds)==nil)}
        let source=DeskSource(display:0,window:101,pid:202,title:"Test")
        let front=WindowGate.Entry(number:103,pid:202,rect:CGRect(x:-1100,y:150,width:250,height:350))
        let target=WindowGate.Entry(number:101,pid:202,rect:bounds)
        let replaced=WindowGate.Entry(number:101,pid:999,rect:bounds)
        let click:Message=["x":0.2,"y":0.2,"button":1]
        precondition(WindowGate.target(source,[target],click)==bounds)
        precondition(WindowGate.target(source,[front,target],click)==nil)
        let overlay=WindowGate.Entry(number:106,pid:303,rect:bounds,layer:15)
        precondition(WindowGate.target(source,[overlay,target],click)==nil)
        precondition(WindowGate.target(source,[overlay,target],click,verifiedOverlay:true)==bounds)
        precondition(WindowGate.target(source,[overlay,front,target],click,verifiedOverlay:true)==nil)
        precondition(WindowGate.target(source,[overlay,replaced],click,verifiedOverlay:true)==nil)
        precondition(WindowGate.target(source,[front,target],["x":0.8,"y":0.5])==bounds)
        precondition(WindowGate.target(source,[replaced],click)==nil)
        precondition(WindowGate.target(source,[target],["x":Double.nan,"y":0.2])==nil)
        precondition(WindowGate.target(source,[target],["key":"CmdTab"])==nil)
        let twin=WindowGate.Entry(number:105,pid:202,rect:bounds)
        precondition(WindowGate.target(source,[target,twin],["key":"A"])==nil)
        precondition(WindowGate.target(source,[target],["key":"A"])==bounds)
        var buffer:CVPixelBuffer?
        precondition(CVPixelBufferCreate(nil,128,96,kCVPixelFormatType_32BGRA,nil,&buffer)==kCVReturnSuccess)
        let pixels=buffer!
        CVPixelBufferLockBaseAddress(pixels,[])
        let stride=CVPixelBufferGetBytesPerRow(pixels)
        let ptr=CVPixelBufferGetBaseAddress(pixels)!.assumingMemoryBound(to:UInt8.self)
        memset(ptr,0,stride*96)
        for y in 0..<96 {for x in 0..<128 {ptr[y*stride+x*4+3]=255}}
        for d in 0..<5 {ptr[d*stride+(127-d)*4+3]=0}
        for d in 0..<3 {ptr[(95-d)*stride+d*4+3]=0}
        CVPixelBufferUnlockBaseAddress(pixels,[])
        precondition(DesktopSession.windowCorners(pixels)==[3,21,14,3])
        print("Window ownership, occlusion, invalid input and alpha-only corner detection OK")
        var budget=Budget(64)
        for _ in 0..<4 {budget.update(writeMS:1,rtt:3,late:0,hz:90)}
        for _ in 0..<2 {budget.update(writeMS:10,rtt:45,late:5,hz:90)}
        precondition(budget.target==51)
        for _ in 0..<50 {budget.update(writeMS:1,rtt:40,late:0,hz:90)}
        precondition(budget.target==12)
        for _ in 0..<80 {budget.update(writeMS:1,rtt:4,late:0,hz:90)}
        precondition(budget.target==64)
        var flow=DesktopFlow(24,limited:true,feedback:true)
        precondition(flow.target==9 && flow.ceiling==14)
        let a=flow.submit(0)!,b=flow.submit(0.01)!,c=flow.submit(0.02)!
        precondition(flow.full && flow.submit(0.03)==nil && flow.expired(4.01))
        precondition(flow.acknowledge(b,0.06))
        precondition(!flow.acknowledge(b,0.07))
        precondition(flow.acknowledge(a,0.08) && flow.acknowledge(c,0.09))
        for i in 1...40 {
            let time=Double(i)*0.1
            let key=flow.submit(time)!
            precondition(flow.acknowledge(key,time+0.08))
        }
        precondition(flow.target==4)
        for i in 1...1400 {
            let time=5+Double(i)/60
            let key=flow.submit(time)!
            precondition(flow.acknowledge(key,time+0.012))
        }
        precondition(flow.target==14)
        var legacy=DesktopFlow(24,limited:false,feedback:false)
        let one=legacy.submit(0)!
        precondition(legacy.submit(0.01) != nil && legacy.full)
        legacy.cancel(one)
        precondition(!legacy.full)
        print("Desktop dimensions, input bounds, adaptive decrease and recovery OK")
        print("Three-frame window, duplicate and reordered ACKs, stall timeout, 2.4 GHz recovery and legacy send OK")
    }
}
