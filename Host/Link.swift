import Foundation
import CryptoKit
import CommonCrypto

#if LUMEN_TEST
let port: UInt16 = 48738
#else
let port: UInt16 = 48732
#endif
typealias Message = [String:Any]
enum Failure: Error { case link, invalid, unavailable }
func randomBytes(_ length:Int) -> Data {
    var buf = [UInt8](repeating:0,count:length)
    precondition(SecRandomCopyBytes(kSecRandomDefault,length,&buf) == errSecSuccess)
    return Data(buf)
}
func raw<T>(_ value:T) -> Data { withUnsafeBytes(of: value) { Data($0) } }
func socketOptions(_ fd:Int32, timeout:Int=6) {
    var on:Int32=1, t=timeval(tv_sec:timeout,tv_usec:0)
    setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&on,4)
    setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&on,4)
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&t,socklen_t(MemoryLayout.size(ofValue:t)))
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&t,socklen_t(MemoryLayout.size(ofValue:t)))
}
func receive(_ fd:Int32,_ n:Int) throws -> Data {
    var result=Data(count:n)
    try result.withUnsafeMutableBytes { p in
        var i=0
        while i<n {
            let r=recv(fd,p.baseAddress!+i,n-i,0)
            if r<0 && errno==EINTR {continue}
            guard r>0 else {throw Failure.link}
            i+=r
        }
    }
    return result
}
func number(_ fd:Int32) throws -> Int {
    try receive(fd,4).withUnsafeBytes { Int(UInt32(bigEndian:$0.loadUnaligned(as:UInt32.self))) }
}
func output(_ fd:Int32,_ data:Data) throws {
    try data.withUnsafeBytes { p in
        var i=0
        while i<data.count {
            let r=send(fd,p.baseAddress!+i,data.count-i,0)
            if r<0 && errno==EINTR {continue}
            guard r>0 else {throw Failure.link}
            i+=r
        }
    }
}
func sessionKey(_ pin:String,_ salt:Data) -> SymmetricKey {
    let password=Array(pin.utf8), bytes=Array(salt)
    var key=[UInt8](repeating:0,count:32)
    let status=pin.withCString { CCKeyDerivationPBKDF(CCPBKDFAlgorithm(kCCPBKDF2),$0,password.count,bytes,bytes.count,CCPseudoRandomAlgorithm(kCCPRFHmacAlgSHA256),120000,&key,32) }
    precondition(status==0)
    return SymmetricKey(data:key)
}
// Enrolment is explicit on the Mac and bound to the peer signing key.
// An IP address is a discovery hint, never a credential.
enum LANTrust {
    static let service=(Bundle.main.bundleIdentifier ?? "studio.lumen.host")+".lan.v1"
    static var ids:[String:String]{UserDefaults.standard.dictionary(forKey:"paired19") as? [String:String] ?? [:]}
    static func query(_ id:String)->[String:Any]{
        [kSecClass as String:kSecClassGenericPassword,kSecAttrService as String:service,kSecAttrAccount as String:id]
    }
    static func revoke(_ id:String){
        var all=ids;all[id]=nil
        UserDefaults.standard.set(all,forKey:"paired19")
        SecItemDelete(query(id) as CFDictionary)
    }
    static func add(_ device:String)->String?{
        let id=randomBytes(16).map{String(format:"%02x",$0)}.joined()
        let pin=randomBytes(32).base64EncodedString()
        var q=query(id)
        q[kSecValueData as String]=Data(pin.utf8)
        q[kSecAttrAccessible as String]=kSecAttrAccessibleWhenUnlockedThisDeviceOnly
        guard SecItemAdd(q as CFDictionary,nil)==errSecSuccess else{return nil}
        for (old,peer) in ids where peer==device {revoke(old)}
        var all=ids;all[id]=device;UserDefaults.standard.set(all,forKey:"paired19")
        return id+pin
    }
    static func get(_ id:String)->String?{
        guard ids[id] != nil else{return nil}
        var q=query(id)
        q[kSecReturnData as String]=true
        var item:CFTypeRef?
        guard SecItemCopyMatching(q as CFDictionary,&item)==errSecSuccess,let d=item as? Data,d.count==44 else{return nil}
        return String(data:d,encoding:.utf8)
    }
}
final class Channel {
    private(set) var enrolled:String?
    let fd:Int32
    let key:SymmetricKey
    private var tx:UInt64=0, rx:UInt64=0
    private let lock=NSLock()
    enum Mode:UInt8 {case usb=1, lan=2, direct=3}
    let transcript:Data
    init(_ fd:Int32,_ mode:Mode,_ credential:String) throws {
        self.fd=dup(fd)
        guard self.fd>=0 else {throw Failure.link}
        do {
            let ephemeral=P256.KeyAgreement.PrivateKey()
            let hello=Data("LUM2".utf8)+Data([mode.rawValue])+ephemeral.publicKey.x963Representation
            try output(fd,hello)
            var credential=credential
            var client=try receive(fd,1)
            if mode == .lan && client.first==5 {
                let id=String(decoding:try receive(fd,32),as:UTF8.self)
                guard let token=LANTrust.get(id) else{throw Failure.invalid}
                credential=token;enrolled=id
                client=try receive(fd,1)
            }
            client += try receive(fd,64)
            let peer=try P256.KeyAgreement.PublicKey(x963Representation:client)
            let shared=try ephemeral.sharedSecretFromKeyAgreement(with:peer)
            transcript=hello+client
            var salt=Data(SHA256.hash(data:transcript))
            if mode != .direct {
                salt=sessionKey(credential,salt).withUnsafeBytes {Data($0)}
            }
            key=shared.hkdfDerivedSymmetricKey(using:SHA256.self,salt:salt,sharedInfo:transcript,outputByteCount:32)
        } catch {close(self.fd);throw error}
    }
    func headset() throws -> String? {
        let (kind,data)=try read()
        guard kind==1,data.starts(with:Data("hello".utf8)) else {throw Failure.invalid}
        if data.count==5{return nil}
        guard (135...142).contains(data.count) else {throw Failure.invalid}
        let rawKey=Data(data.dropFirst(5).prefix(65))
        let signing=try P256.Signing.PublicKey(x963Representation:rawKey)
        let signature=try P256.Signing.ECDSASignature(derRepresentation:Data(data.dropFirst(70)))
        guard signing.isValidSignature(signature,for:transcript) else{throw Failure.invalid}
        return Data(SHA256.hash(data:rawKey)).base64EncodedString()
    }
    deinit {close(fd)}
    private var lane:MediaLane?
    private var attempted=false
    func probe(_ port:Int){
        lock.withLock{if !attempted {attempted=true;lane=MediaLane(fd,port)}}
    }
    func validate(_ proof:String)->Bool {
        lock.withLock{
            guard let lane,!lane.active,proof==lane.proof.base64EncodedString() else{return false}
            lane.active=true;return true
        }
    }
    func tcpOnly(){lock.withLock{lane=nil}}
    func send(_ originalType:UInt8,_ originalData:Data,allow:()->Bool={true}) throws {
        lock.lock(); defer {lock.unlock()}
        guard allow() else{return}
        let tag=try lane?.packet(originalType,originalData,key:key)
        let type:UInt8=tag==nil ? originalType:9
        let data=tag ?? originalData
        let iv=try AES.GCM.Nonce(data:raw(UInt32(1).bigEndian)+raw(tx.bigEndian))
        tx+=1
        let box=try AES.GCM.seal(Data([type])+data,using:key,nonce:iv)
        try output(fd,raw(UInt32(box.ciphertext.count+16).bigEndian)+box.ciphertext+box.tag)
    }
    func reply(_ msg:Message) throws { try send(1,JSONSerialization.data(withJSONObject:msg)) }
    func read() throws -> (UInt8,Data) {
        let n=try number(fd)
        guard (17...65536).contains(n) else {throw Failure.invalid}
        let nonce=raw(UInt32(2).bigEndian)+raw(rx.bigEndian)
        rx+=1
        let box=try AES.GCM.SealedBox(combined:nonce+(try receive(fd,n)))
        let data=try AES.GCM.open(box,using:key)
        return (data.first!,Data(data.dropFirst()))
    }
}
