import Foundation
import CryptoKit
@main struct PacketFixture {
    static func main()throws{
        let key=SymmetricKey(data:Data(repeating:1,count:32))
        for (i,n) in [17,1152,1153,9216,9217,65536,220123,524305].enumerated(){
            let seq=UInt64(i+1)
            let nonce=try AES.GCM.Nonce(data:raw(UInt32(3).bigEndian)+raw(seq.bigEndian))
            let src=Data((0..<(n-16)).map{UInt8($0%251)})
            let box=try AES.GCM.seal(src,using:key,nonce:nonce)
            precondition(Shards.send(box.ciphertext+box.tag,sequence:seq){d in
                FileHandle.standardOutput.write(raw(UInt32(d.count).bigEndian)+d)
                return true
            })
        }
    }
}
