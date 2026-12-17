import Foundation
import CoreGraphics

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
        var budget=Budget(64)
        for _ in 0..<4 {budget.update(writeMS:1,rtt:3,late:0,hz:90)}
        for _ in 0..<2 {budget.update(writeMS:10,rtt:45,late:5,hz:90)}
        precondition(budget.target==51)
        for _ in 0..<50 {budget.update(writeMS:1,rtt:40,late:0,hz:90)}
        precondition(budget.target==12)
        for _ in 0..<80 {budget.update(writeMS:1,rtt:4,late:0,hz:90)}
        precondition(budget.target==64)
        print("Desktop dimensions, input bounds, adaptive decrease and recovery OK")
    }
}
