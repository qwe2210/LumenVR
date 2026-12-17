import Foundation

struct StreamPolicy {
    let eye:Int, cap:Int, hz:Int, trace:Bool, adaptive:Bool
    static let rates=[72,80,90,120]
    init(_ exe:URL,eye:Int,cap:Int,hz:Int,trace:Bool,adaptive:Bool){
        let prefs=UserDefaults.standard
        func value(_ key:String)->Int{prefs.integer(forKey:"game."+key+"."+exe.path)}
        let w=value("eye"), rate=value("hz"), budget=value("mbps")
        self.eye=EyeProfile.profile(w==0 ? eye:w).width
        self.cap=(12...100).contains(budget) ? budget:cap
        self.hz=Self.rates.contains(rate) ? rate:hz
        self.trace=value("trace")==0 ? trace:value("trace")==1
        self.adaptive=value("adaptive")==0 ? adaptive:value("adaptive")==1
    }
    var json:Message {["eye":eye,"eyeHeight":EyeProfile.profile(eye).height,"hz":hz,"mbps":cap]}
}

// Feedback is local to one launch. Do not equate render stalls with network loss.
// Reduce quickly on persistent backpressure and probe upward after clean windows.
struct Budget {
    let ceiling:Int
    var target:Int, healthy=0, pressure=0
    var baseRTT=Double.infinity
    init(_ cap:Int){ceiling=cap;target=cap}
    mutating func update(writeMS:Double,rtt:Double,late:Int,hz:Int) {
        if rtt>0 {baseRTT=min(baseRTT,rtt)}
        let period=1000.0/Double(hz)
        let slow=writeMS>period*0.75 || rtt>baseRTT+max(16,period*2) || late>=3
        pressure=slow ? pressure+1:0
        healthy=slow ? 0:healthy+1
        if pressure>=2 {target=max(12,target*4/5);pressure=0}
        if healthy>=4 {target=min(ceiling,target+max(2,ceiling/16));healthy=0}
    }
}
final class Feed {
    let guardLock=NSLock()
    private var target:Channel?
    private var share=false
    func attach(_ channel:Channel?) {guardLock.withLock{target=channel;share=false}}
    func desktop(_ active:Bool){guardLock.withLock{share=active}}
    func channel(audio:Bool=false)->Channel?{guardLock.withLock{audio && share ? nil:target}}
    func send(_ kind:UInt8,_ bytes:Data){
        guard let channel=channel(audio:kind==4) else{return}
        do {try channel.send(kind,bytes)}
        catch{shutdown(channel.fd,SHUT_RDWR)}
    }
}
