import Foundation
@main struct Test {
    static func main() throws {
        let cwd=URL(fileURLWithPath:FileManager.default.currentDirectoryPath)
        let shelf=Shelf(cwd.appendingPathComponent("Tests/Sample"))!
        let app=cwd.appendingPathComponent("build/Lumen.app/Contents/Resources")
        let hub=try Hub(lan:false,shelf:shelf,games:[cwd.appendingPathComponent(".build/verification/Fixture.app/Contents/MacOS/Fixture")],resources:app){msg,on in print(msg);fflush(stdout)}
        print(hub.pin);fflush(stdout)
        hub.run()
        while let command=readLine(){if command=="quit"{break};if command=="demo"{hub.command("0")}}
        hub.stop()
    }
}
