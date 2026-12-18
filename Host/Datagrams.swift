// SPDX-License-Identifier: Apache-2.0
import Foundation
import CryptoKit
import Darwin

// The authenticated TCP channel carries ordering, keyframes and repair requests.
// Media frames have separate nonce spaces from both directions of TCP.
enum Shards {
    static let mtu=1152, group=8
    static func send(_ bytes:Data,sequence:UInt64,_ emit:(Data)->Bool)->Bool {
        guard !bytes.isEmpty,bytes.count<=4194400 else{return false}
        let header=raw(sequence.bigEndian)+raw(UInt32(bytes.count).bigEndian)
        let count=(bytes.count+mtu-1)/mtu
        for base in stride(from:0,to:count,by:group) {
            var parity=Data(count:mtu)
            for i in base..<min(count,base+group) {
                let part=bytes[(bytes.startIndex+i*mtu)..<min(bytes.endIndex,bytes.startIndex+(i+1)*mtu)]
                parity.withUnsafeMutableBytes{(dst:UnsafeMutableRawBufferPointer) in
                    part.withUnsafeBytes{ (src:UnsafeRawBufferPointer) in
                        var j=0
                        while j+8<=src.count {
                            let q=dst.loadUnaligned(fromByteOffset:j,as:UInt64.self) ^ src.loadUnaligned(fromByteOffset:j,as:UInt64.self)
                            dst.storeBytes(of:q,toByteOffset:j,as:UInt64.self);j+=8
                        }
                        while j<src.count{dst[j] ^= src[j];j+=1}
                    }
                }
                if !emit(header+raw(UInt16(i).bigEndian)+part){return false}
            }
            if !emit(header+raw(UInt16(0x8000|base).bigEndian)+parity){return false}
        }
        return true
    }
}

final class MediaLane {
    private let fd:Int32
    let proof=randomBytes(24)
    private var seq:UInt64=0
    var active=false
    init?(_ tcp:Int32,_ port:Int){
        guard (1024...65535).contains(port) else{return nil}
        var remote=sockaddr_in(),size=socklen_t(16)
        let udp=socket(AF_INET,SOCK_DGRAM,0)
        guard udp>=0 else{return nil}
        let ok=withUnsafeMutablePointer(to:&remote){$0.withMemoryRebound(to:sockaddr.self,capacity:1){addr->Bool in
            guard getpeername(tcp,addr,&size)==0,addr.pointee.sa_family==AF_INET else{return false}
            addr.withMemoryRebound(to:sockaddr_in.self,capacity:1){$0.pointee.sin_port=UInt16(port).bigEndian}
            return connect(udp,addr,16)==0
        }}
        guard ok else{close(udp);return nil}
        fd=udp
        var n:Int32=512*1024
        setsockopt(udp,SOL_SOCKET,SO_SNDBUF,&n,4)
        _=emit(proof)
    }
    deinit{close(fd)}
    func emit(_ bytes:Data)->Bool {
        bytes.withUnsafeBytes{Darwin.send(fd,$0.baseAddress,$0.count,MSG_DONTWAIT)==$0.count}
    }
    func packet(_ type:UInt8,_ data:Data,key:SymmetricKey)throws->Data? {
        guard active,[3,4,6,7].contains(type),data.count<=524288 else{return nil}
        if type==3 || type==6 {
            guard data.count>92,data[92] != 0x40,data[92]&31 != 7 else{return nil}
        }
        seq+=1
        let nonce=try AES.GCM.Nonce(data:raw(UInt32(3).bigEndian)+raw(seq.bigEndian))
        let sealed=try AES.GCM.seal(Data([type])+data,using:key,nonce:nonce)
        guard Shards.send(sealed.ciphertext+sealed.tag,sequence:seq,emit) else {return nil}
        // Descriptor also returns the exact desktop receipt if a P frame is lost.
        return raw(seq.bigEndian)+Data([type])+data.prefix(8)
    }
}
