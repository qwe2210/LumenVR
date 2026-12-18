// SPDX-License-Identifier: Apache-2.0
import Foundation
import CoreAudio
import AudioToolbox

// Use a duplex virtual device. Never fall back to speakers, or change defaults.
// BlackHole is an optional, separately installed loopback driver.
final class Voice {
    private var queue:AudioQueueRef?
    private let sync=NSLock()
    private var frames=[Data]()
    static func property(_ id:AudioObjectID,_ key:AudioObjectPropertySelector)->String?{
        var a=AudioObjectPropertyAddress(mSelector:key,mScope:kAudioObjectPropertyScopeGlobal,mElement:kAudioObjectPropertyElementMain)
        var v:Unmanaged<CFString>?
        var n=UInt32(MemoryLayout.size(ofValue:v))
        guard AudioObjectGetPropertyData(id,&a,0,nil,&n,&v)==noErr else{return nil}
        return v?.takeRetainedValue() as String?
    }
    static func destination()->String?{
        var a=AudioObjectPropertyAddress(mSelector:kAudioHardwarePropertyDevices,mScope:kAudioObjectPropertyScopeGlobal,mElement:kAudioObjectPropertyElementMain)
        let system=AudioObjectID(kAudioObjectSystemObject)
        var n:UInt32=0
        guard AudioObjectGetPropertyDataSize(system,&a,0,nil,&n)==noErr,n>0 else{return nil}
        var devices=[AudioDeviceID](repeating:0,count:Int(n)/4)
        guard AudioObjectGetPropertyData(system,&a,0,nil,&n,&devices)==noErr else{return nil}
        for id in devices where property(id,kAudioObjectPropertyName)=="BlackHole 2ch" {
            return property(id,kAudioDevicePropertyDeviceUID)
        }
        return nil
    }
    private func fill(_ q:AudioQueueRef,_ buf:AudioQueueBufferRef){
        let frame=sync.withLock{frames.isEmpty ? nil:frames.removeFirst()}
        let dst=buf.pointee.mAudioData.assumingMemoryBound(to:Int16.self)
        if let frame {
            frame.withUnsafeBytes{ (p:UnsafeRawBufferPointer) in
                for i in 0..<480 {
                    let x=p.loadUnaligned(fromByteOffset:i*2,as:Int16.self)
                    dst[2*i]=x;dst[2*i+1]=x
                }
            }
        }else{memset(dst,0,1920)}
        buf.pointee.mAudioDataByteSize=1920
        AudioQueueEnqueueBuffer(q,buf,0,nil)
    }
    func start()->Bool{
        guard let uid=Self.destination() else{return false}
        var fmt=AudioStreamBasicDescription(mSampleRate:48000,mFormatID:kAudioFormatLinearPCM,
            mFormatFlags:kAudioFormatFlagIsSignedInteger|kAudioFormatFlagIsPacked,mBytesPerPacket:4,
            mFramesPerPacket:1,mBytesPerFrame:4,mChannelsPerFrame:2,mBitsPerChannel:16,mReserved:0)
        var q:AudioQueueRef?
        guard AudioQueueNewOutput(&fmt,{ctx,q,buf in
            Unmanaged<Voice>.fromOpaque(ctx!).takeUnretainedValue().fill(q,buf)
        },Unmanaged.passUnretained(self).toOpaque(),nil,nil,0,&q)==noErr,let q else{return false}
        queue=q
        let target=uid as CFString
        let status=withExtendedLifetime(target){()->OSStatus in
            var ref=Unmanaged.passUnretained(target).toOpaque()
            return AudioQueueSetProperty(q,kAudioQueueProperty_CurrentDevice,&ref,UInt32(MemoryLayout.size(ofValue:ref)))
        }
        guard status==noErr else{stop();return false}
        for _ in 0..<3 {
            var b:AudioQueueBufferRef?
            guard AudioQueueAllocateBuffer(q,1920,&b)==noErr,let b else{stop();return false}
            fill(q,b)
        }
        guard AudioQueueStart(q,nil)==noErr else{stop();return false}
        return true
    }
    func put(_ frame:Data){
        guard frame.count==960 else{return}
        sync.withLock{if frames.count>=5 {frames.removeFirst()};frames.append(frame)}
    }
    func stop(){
        if let q=queue{AudioQueueStop(q,true);AudioQueueDispose(q,true);queue=nil}
        sync.withLock{frames=[]}
    }
    deinit{stop()}
}
