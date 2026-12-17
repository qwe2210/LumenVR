import Foundation
import ImageIO
import UniformTypeIdentifiers

// Anchor to a directory descriptor. Never follow aliases or symlinks,
// even if an entry is replaced between enumeration and preview.
final class Shelf {
    let root:Int32
    let name:String
    init?(_ url:URL) {
        name=url.lastPathComponent
        root=open(url.path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)
        guard root>=0 else {return nil}
    }
    deinit {close(root)}
    func read(_ path:[String],list:Bool,offset:Int) throws -> Message {
        guard path.count<65 && offset>=0 else {throw Failure.invalid}
        var fd=openat(root,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC)
        guard fd>=0 else {throw Failure.unavailable}
        defer {if fd>=0 {close(fd)}}
        for (i,key) in path.enumerated() {
            guard !key.isEmpty && !key.hasPrefix(".") && !key.contains("/") && !key.utf8.contains(0) else {throw Failure.invalid}
            var st=stat()
            guard fstatat(fd,key,&st,AT_SYMLINK_NOFOLLOW)==0,
                  st.st_mode & S_IFMT == (i+1==path.count && !list ? S_IFREG:S_IFDIR) else {throw Failure.invalid}
            let next=openat(fd,key,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK)
            guard next>=0 else {throw Failure.unavailable}
            close(fd);fd=next
        }
        if list {
            guard let dir=fdopendir(fd) else {throw Failure.unavailable}
            defer {closedir(dir);fd = -1}
            var rows=[(String,Bool,Int64)]()
            while let ent=readdir(dir) {
                let key=withUnsafePointer(to:&ent.pointee.d_name) {String(cString:UnsafeRawPointer($0).assumingMemoryBound(to:CChar.self))}
                var st=stat()
                if key.hasPrefix(".") || fstatat(fd,key,&st,AT_SYMLINK_NOFOLLOW) != 0 {continue}
                let type=st.st_mode & S_IFMT
                if type==S_IFDIR || type==S_IFREG {rows.append((key,type==S_IFDIR,st.st_size))}
            }
            rows.sort {$0.1 != $1.1 ? $0.1 : $0.0.localizedStandardCompare($1.0) == .orderedAscending}
            let items:[Message]=rows.dropFirst(min(offset,rows.count)).prefix(6).map {["name":$0.0,"dir":$0.1,"size":$0.2]}
            return ["op":"list","root":name,"path":path,"items":items,"offset":offset,"total":rows.count]
        }
        var st=stat()
        guard fstat(fd,&st)==0, st.st_mode & S_IFMT == S_IFREG, let file=path.last else {throw Failure.invalid}
        let ext=(file as NSString).pathExtension.lowercased()
        var msg:Message=["op":"preview","name":file,"size":st.st_size,"text":"此类型仅显示文件信息"]
        let reader=FileHandle(fileDescriptor:fd,closeOnDealloc:false)
        if ["jpg","jpeg","png","heic","webp","gif","tiff"].contains(ext) {
            guard st.st_size<32*1024*1024, let data=try reader.read(upToCount:32*1024*1024),
                let src=CGImageSourceCreateWithData(data as CFData,nil),
                let thumb=CGImageSourceCreateThumbnailAtIndex(src,0,[kCGImageSourceCreateThumbnailFromImageAlways:true,kCGImageSourceCreateThumbnailWithTransform:true,kCGImageSourceThumbnailMaxPixelSize:1280] as CFDictionary) else {return msg}
            let jpeg=NSMutableData()
            if let dest=CGImageDestinationCreateWithData(jpeg,UTType.jpeg.identifier as CFString,1,nil) {
                CGImageDestinationAddImage(dest,thumb,[kCGImageDestinationLossyCompressionQuality:0.83] as CFDictionary)
                if CGImageDestinationFinalize(dest) {msg["image"]=jpeg.base64EncodedString()}
            }
        } else if ["txt","md","log","csv","json","xml","html","swift","cpp","py","js","css","yml","yaml","java","h","rs","tex","srt"].contains(ext) {
            let data=try reader.read(upToCount:32768) ?? Data()
            msg["text"]=String(decoding:data,as:UTF8.self)+(st.st_size>32768 ? "\n… 已截取前 32 KiB":"")
        }
        return msg
    }
}
