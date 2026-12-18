import Foundation
import Darwin
@main struct LaneHost {
    static func main()throws{
        let listener=socket(AF_INET,SOCK_STREAM,0)
        defer {close(listener)}
        var a=sockaddr_in()
        a.sin_len=16;a.sin_family=sa_family_t(AF_INET);a.sin_addr.s_addr=inet_addr("127.0.0.1")
        var count:socklen_t=16
        withUnsafeMutablePointer(to:&a){$0.withMemoryRebound(to:sockaddr.self,capacity:1){
            precondition(bind(listener,$0,16)==0 && listen(listener,1)==0 && getsockname(listener,$0,&count)==0)
        }}
        print(a.sin_port.bigEndian);fflush(stdout)
        let fd=accept(listener,nil,nil)
        defer {close(fd)}
        socketOptions(fd)
        let c=try Channel(fd,.lan,"123456")
        _=try c.headset()
        let (_,num)=try c.read()
        c.probe(Int(String(decoding:num,as:UTF8.self))!)
        let (_,valid)=try c.read()
        precondition(!c.validate("bogus")&&c.validate(valid.base64EncodedString()))
        for i in [3,4,6,7] {
            var data=Data(repeating:UInt8(i),count:i%3==0 ? 23133:1920)
            data[92]=1
            try c.send(UInt8(i),data)
            _=try c.read()
        }
        var idr=Data(repeating:0,count:1000);idr[92]=0x40
        try c.send(3,idr)
        c.tcpOnly()
        try c.send(4,Data(repeating:1,count:1920))
    }
}
