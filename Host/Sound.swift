import Foundation
import CoreAudio
import Darwin

// The included title writes its own stereo mix to a pipe. For external titles
// the private audio tap includes only the selected game's process, never a microphone.
final class SoundLink {
    private let sendQueue=DispatchQueue(label:"Lumen PCM",qos:.userInteractive)
    private let setup=DispatchQueue(label:"Lumen tap")
    private let lock=NSLock()
    private var stopped=false,level=0.0,packets=0
    private var reason="等待声音"
    private let limit=DispatchSemaphore(value:5)
    private var proc:AudioDeviceIOProcID?
    private var tap:AudioObjectID=0,aggregate:AudioObjectID=0
    private var reader:FileHandle?
    private let deliver:(Data)throws->Void
    init(_ deliver:@escaping(Data)throws->Void){self.deliver=deliver}
    func status()->(Double,String) {
        lock.withLock {
            let value=(level,packets>0 ? "48 kHz · 双声道":reason)
            level=0;packets=0
            return value
        }
    }
    func offer(_ bytes:Data) {
        guard bytes.count>=4,limit.wait(timeout:.now()) == .success else{return}
        sendQueue.async { [self] in
            defer {limit.signal()}
            if lock.withLock({stopped}){return}
            var maxV=0
            bytes.withUnsafeBytes { buf in
                for v in buf.bindMemory(to:Int16.self){maxV=max(maxV,abs(Int(v)))}
            }
            do{
                try deliver(bytes)
                lock.withLock{level=max(level,Double(maxV)/32768);packets+=1}
            }catch{}
        }
    }
    func pipe(_ file:FileHandle){
        reader=file
        DispatchQueue.global(qos:.userInteractive).async { [weak self] in
            var data=Data()
            while let next=try? file.read(upToCount:3840),!next.isEmpty {
                data.append(next)
                while data.count>=1920 {
                    self?.offer(Data(data.prefix(1920)));data.removeFirst(1920)
                }
                if self==nil{return}
            }
        }
    }
    func capture(_ pid:pid_t){
        setup.async{ [self] in
            guard #available(macOS 14.2,*) else {lock.withLock{reason="需要 macOS 14.2"};return}
            for _ in 0..<90 {
                if lock.withLock({stopped}){return}
                var addr=AudioObjectPropertyAddress(mSelector:kAudioHardwarePropertyTranslatePIDToProcessObject,mScope:kAudioObjectPropertyScopeGlobal,mElement:kAudioObjectPropertyElementMain)
                var process:AudioObjectID=0,bytes:UInt32=4,target=pid
                if AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject),&addr,4,&target,&bytes,&process)==noErr && process != 0 {
                    if !install(process) {lock.withLock{reason="音频捕获不可用 · 检查权限"};teardown()}
                    return
                }
                usleep(200000)
            }
            lock.withLock{reason="未找到游戏音频进程"}
        }
    }
    @available(macOS 14.2,*)
    private func install(_ process:AudioObjectID)->Bool{
        let desc=CATapDescription(stereoMixdownOfProcesses:[process])
        desc.name="Lumen · VR";desc.isPrivate=true
        guard AudioHardwareCreateProcessTap(desc,&tap)==noErr else{return false}
        var fmt=AudioStreamBasicDescription()
        var size=UInt32(MemoryLayout.size(ofValue:fmt))
        var addr=AudioObjectPropertyAddress(mSelector:kAudioTapPropertyFormat,mScope:kAudioObjectPropertyScopeGlobal,mElement:kAudioObjectPropertyElementMain)
        guard AudioObjectGetPropertyData(tap,&addr,0,nil,&size,&fmt)==noErr,
              fmt.mFormatID==kAudioFormatLinearPCM,fmt.mFormatFlags & kAudioFormatFlagIsFloat != 0,fmt.mBitsPerChannel==32,fmt.mSampleRate>0 else{return false}
        let settings:[String:Any]=[
            kAudioAggregateDeviceUIDKey:UUID().uuidString,kAudioAggregateDeviceNameKey:"Lumen Game Audio",
            kAudioAggregateDeviceIsPrivateKey:1,kAudioAggregateDeviceTapAutoStartKey:1,
            kAudioAggregateDeviceTapListKey:[[kAudioSubTapUIDKey:desc.uuid.uuidString,kAudioSubTapDriftCompensationKey:1] as [String:Any]]
        ]
        guard AudioHardwareCreateAggregateDevice(settings as CFDictionary,&aggregate)==noErr else{return false}
        let resampler=StereoPCM(rate:fmt.mSampleRate)
        let result=AudioDeviceCreateIOProcIDWithBlock(&proc,aggregate,DispatchQueue(label:"Lumen Core Audio",qos:.userInteractive)){
            [weak self] _,input,_,_,_ in
            let buffers=UnsafeMutableAudioBufferListPointer(UnsafeMutablePointer(mutating:input))
            guard let first=buffers.first,let a=first.mData?.assumingMemoryBound(to:Float.self) else{return}
            let stride=max(1,Int(first.mNumberChannels)),frames=Int(first.mDataByteSize)/4/stride
            let b=buffers.count>1 ? buffers[1].mData?.assumingMemoryBound(to:Float.self) : nil
            resampler.process(a,b,frames,stride){self?.offer($0)}
        }
        guard result==noErr,let proc else{return false}
        return AudioDeviceStart(aggregate,proc)==noErr
    }
    private func teardown(){
        if let proc {AudioDeviceStop(aggregate,proc);AudioDeviceDestroyIOProcID(aggregate,proc);self.proc=nil}
        if aggregate != 0 {AudioHardwareDestroyAggregateDevice(aggregate);aggregate=0}
        if #available(macOS 14.2,*),tap != 0 {AudioHardwareDestroyProcessTap(tap);tap=0}
    }
    func stop(){
        if lock.withLock({let old=stopped;stopped=true;return old}){return}
        setup.async{ [self] in teardown() }
    }
}
final class StereoPCM {
    var position=0.0
    var buffer=[Int16](repeating:0,count:960)
    var count=0
    let increment:Double
    init(rate:Double){increment=rate/48000}
    func process(_ left:UnsafePointer<Float>,_ right:UnsafePointer<Float>?,_ frames:Int,_ step:Int,_ cb:(Data)->Void){
        func quantize(_ f:Float)->Int16 {f.isFinite ? Int16(max(-1,min(1,f))*32767):0}
        while position<Double(frames){
            let i=Int(position),j=min(frames-1,i+1),t=Float(position-Double(i))
            let l=left[i*step],l2=left[j*step]
            let r=right?[i] ?? left[i*step+min(1,step-1)],r2=right?[j] ?? left[j*step+min(1,step-1)]
            buffer[count]=quantize(l+t*(l2-l));buffer[count+1]=quantize(r+t*(r2-r))
            position+=increment;count+=2
            if count==960{buffer.withUnsafeBytes{cb(Data($0))};count=0}
        }
        position-=Double(frames)
    }
}
