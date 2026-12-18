import Foundation
@main struct GameTests {
    static func main() throws {
        precondition(EyeProfile.profile(2064).format(1)=="HEVC")
        precondition(EyeProfile.profile(1920).format(1)=="H.264")
        precondition(EyeProfile.profile(1280).format(2)=="HEVC")
        precondition(EyeProfile.profile(1280).format(0)=="H.264")
        #if arch(arm64)
        precondition(EyeProfile.profile(1920).format(0)=="HEVC")
        #endif
        let cwd=URL(fileURLWithPath:FileManager.default.currentDirectoryPath)
        let res=cwd.appendingPathComponent("build/Lumen.app/Contents/Resources")
        let lock=NSLock()
        var bytes=0,stereo=false
        let mix=SoundLink { data in
            precondition(data.count==1920)
            lock.withLock{
                bytes+=data.count
                data.withUnsafeBytes { p in
                    let a=p.bindMemory(to:Int16.self)
                    if a[4] != a[5] {stereo=true}
                }
            }
        }
        let game=try Game(cwd.appendingPathComponent(".build/verification/Fixture.app/Contents/MacOS/Fixture"),res.appendingPathComponent("runtime.json"),true,sound:mix)
        defer {game.stop()}
        let eye:[Float]=[0,0,0,1,-0.032,0,0,-0.8,0.8,0.8,-0.8]
        var pose=eye+eye+Array(repeating:Float(0),count:38)
        pose[15]=0.032
        let tracking=pose.withUnsafeBytes {Data($0)}
        let start=Date()
        for i in 0..<120{
            try output(game.fd,tracking)
            let n=try number(game.fd)
            let frame=try receive(game.fd,n)
            precondition(frame[88...91].elementsEqual([0,0,0,1]))
            if i==0{print("First frame in",Date().timeIntervalSince(start))}
        }
        lock.withLock{print("PCM bytes",bytes,"stereo",stereo);precondition(bytes>100000 && stereo)}
        print("120 frames received over the game process socket")
    }
}
