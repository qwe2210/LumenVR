#include "Encoder.h"
using namespace nativeVideo;
int main(){
    @autoreleasepool {
        struct stat st{};
        if(fcntl(27,F_GETFD)<0||!wideHEVC||fstat(29,&st)||st.st_size!=mapped())return 2;
        void* memory=mmap(nullptr,mapped(),PROT_READ,MAP_SHARED,29,0);close(29);
        if(memory==MAP_FAILED)return 3;
        int yes=1;setsockopt(28,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof yes);
        options(27);
        Encoder encoder;
        if(!encoder.init([MTLCreateSystemDefaultDevice() newCommandQueue],27))return 4;
        char ok=1;
        Request msg{};
        while(!encoder.failed&&transfer(28,&ok,1,true)&&transfer(28,&msg,sizeof msg,false)){
            @autoreleasepool {
                if(msg.haptic){if(!encoder.vibrate(msg.buzz))break;continue;}
                liveMbps=msg.rate;liveHz=msg.hz;
                if(encoder.busy>=(liveHz.load()>72?4:3)){++encoder.dropped;continue;}
                CVPixelBufferRef pb=nullptr;
                if(CVPixelBufferPoolCreatePixelBuffer(nullptr,VTCompressionSessionGetPixelBufferPool(encoder.vt),&pb))break;
                if(CVPixelBufferLockBaseAddress(pb,0)){CFRelease(pb);break;}
                auto dst=(char*)CVPixelBufferGetBaseAddress(pb);
                size_t row=CVPixelBufferGetBytesPerRow(pb);
                if(row==size_t(W)*8)memcpy(dst,memory,bytes());
                else for(int y=0;y<H;y++)memcpy(dst+y*row,(char*)memory+y*W*8,W*8);
                CVPixelBufferUnlockBaseAddress(pb,0);
                if(!encoder.compress(msg.capture,pb))break;
            }
        }
        munmap(memory,mapped());close(28);
    }
}
