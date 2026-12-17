import Foundation
@main struct FileTests {
    static func main() throws {
        let fm=FileManager.default
        let root=fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        let dir=root.appendingPathComponent("示例")
        try fm.createDirectory(at:dir,withIntermediateDirectories:true)
        defer {try? fm.removeItem(at:root)}
        try Data("你好".utf8).write(to:dir.appendingPathComponent("测试.txt"))
        try Data("hidden".utf8).write(to:root.appendingPathComponent(".hidden"))
        try fm.createSymbolicLink(at:root.appendingPathComponent("link"),withDestinationURL:dir)
        for i in 1...8 {try Data().write(to:root.appendingPathComponent("\(i).txt"))}
        let shelf=Shelf(root)!
        let first=try shelf.read([],list:true,offset:0)
        precondition(first["total"] as! Int == 9)
        let more=try shelf.read([],list:true,offset:6)
        precondition((more["items"] as! [Message]).count==3)
        let preview=try shelf.read(["示例","测试.txt"],list:false,offset:0)
        precondition(preview["text"] as! String == "你好")
        for path in [[".."],["."],[".hidden"],["/"],["link","测试.txt"],["示例/测试.txt"],["示例\0"],["示例","..","1.txt"]] {
            precondition((try? shelf.read(path,list:false,offset:0))==nil,"Rejected path expected")
        }
        let samples=Shelf(URL(fileURLWithPath:"Quest/res/drawable"))!
        let jpg=try samples.read(["lumen.png"],list:false,offset:0)
        precondition((jpg["image"] as? String)?.isEmpty==false)
        print("Read-only sharing tests passed")
    }
}
