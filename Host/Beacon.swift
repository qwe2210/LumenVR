import Foundation
import Darwin
import CoreWLAN

// Only session identifier, mode and fixed protocol version are public.
// The receiving headset gets the source IP from the datagram.
enum Beacon {
    // Limit direct mode to the Wi-Fi interface and the headset's local subnet.
    // The device signature and explicit trust check are still required.
    static func isDirectPeer(_ fd:Int32)->Bool{
        var peer=sockaddr_in(),local=sockaddr_in(),size=socklen_t(MemoryLayout<sockaddr_in>.size)
        guard withUnsafeMutablePointer(to:&peer,{$0.withMemoryRebound(to:sockaddr.self,capacity:1){getpeername(fd,$0,&size)}})==0,
              withUnsafeMutablePointer(to:&local,{$0.withMemoryRebound(to:sockaddr.self,capacity:1){getsockname(fd,$0,&size)}})==0 else{return false}
        let a=UInt32(bigEndian:peer.sin_addr.s_addr),b=UInt32(bigEndian:local.sin_addr.s_addr)
        #if LUMEN_TEST
        if a==0x7f000001 && b==a{return true}
        #endif
        guard a != b,a>>8==b>>8,a>>24==10 || a>>20==0xac1 || a>>16==0xc0a8,
              let name=CWWiFiClient.shared().interface()?.interfaceName else{return false}
        var head:UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&head)==0,let first=head else{return false}
        defer{freeifaddrs(head)}
        return sequence(first:first,next:{$0.pointee.ifa_next}).contains{ptr in
            guard let addr=ptr.pointee.ifa_addr,addr.pointee.sa_family==AF_INET,
                  String(cString:ptr.pointee.ifa_name)==name else{return false}
            return addr.withMemoryRebound(to:sockaddr_in.self,capacity:1){$0.pointee.sin_addr.s_addr==local.sin_addr.s_addr}
        }
    }
    static func send(id:String,direct:Bool) {
        var head:UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&head)==0,let first=head else{return}
        defer {freeifaddrs(head)}
        let wifi=direct ? CWWiFiClient.shared().interface()?.interfaceName:nil
        for ptr in sequence(first:first,next:{$0.pointee.ifa_next}) {
            let item=ptr.pointee
            guard let a=item.ifa_addr,let mask=item.ifa_netmask,
                  a.pointee.sa_family==AF_INET,
                  item.ifa_flags & UInt32(IFF_UP|IFF_BROADCAST)==UInt32(IFF_UP|IFF_BROADCAST),
                  String(cString:item.ifa_name).hasPrefix("en") || String(cString:item.ifa_name).hasPrefix("bridge") else {continue}
            if direct && String(cString:item.ifa_name) != wifi{continue}
            var local=a.withMemoryRebound(to:sockaddr_in.self,capacity:1){$0.pointee}
            let netmask=mask.withMemoryRebound(to:sockaddr_in.self,capacity:1){$0.pointee.sin_addr.s_addr}
            let address=local.sin_addr.s_addr
            guard netmask != 0 && netmask != UInt32.max else{continue}
            let s=socket(AF_INET,SOCK_DGRAM,0)
            guard s>=0 else{continue}
            defer{close(s)}
            var on:Int32=1
            setsockopt(s,SOL_SOCKET,SO_BROADCAST,&on,4)
            local.sin_port=0
            guard withUnsafePointer(to:&local,{$0.withMemoryRebound(to:sockaddr.self,capacity:1){bind(s,$0,16)}})==0 else{continue}
            let bytes=Array(("LUMEN-2 "+(direct ? "P2P ":"LAN ")+id).utf8)
            var destinations=[address | ~netmask]
            let commonGO=inet_addr("192.168.49.1")
            if direct && address & netmask == commonGO & netmask {destinations.append(commonGO)}
            for target in destinations {
                var dest=local;dest.sin_port=UInt16(48733).bigEndian;dest.sin_addr.s_addr=target
                _=withUnsafePointer(to:&dest){p in p.withMemoryRebound(to:sockaddr.self,capacity:1){
                    sendto(s,bytes,bytes.count,0,$0,16)
                }}
            }
        }
    }
}
