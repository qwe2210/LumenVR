import Foundation
#if PAIRING_TEST && LUMEN_TEST
// Runs only on the test loopback port. All credentials live in this process.
@main struct PairHost {
    static func main()throws{
        let mode=CommandLine.arguments[1]
        var approvals=0
        let hub=try Hub(lan:mode != "usb",direct:mode=="direct",shelf:nil,games:[],resources:URL(fileURLWithPath:".")){_,_ in}
        hub.confirm={request in
            guard let request else{return}
            approvals+=1
            request.answer(approvals==1)
        }
        hub.run()
        while let command=readLine(){
            if command=="quit"{break}
            if command=="secret"{print(hub.pin)}
            if command=="trust"{print(DirectTrust.remembered != nil ? "remembered":"none")}
            fflush(stdout)
        }
        hub.stop()
    }
}
#endif
