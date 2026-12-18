#pragma once
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <spawn.h>
#include <dlfcn.h>
#include <mach/machine.h>
#include <string>

// This channel is only needed for translated, 4128-wide HEVC. An unlinked
// shared-memory object holds a single BGRA frame. The producer waits for
// acknowledgment before reusing it. The arm64 process owns all socket writes.
namespace nativeVideo {
static size_t bytes(){return size_t(W)*8*H;}
static size_t mapped(){return (bytes()+16383)&~size_t(16383);}
static bool transfer(int fd,void* p,size_t n,bool writing){
    auto b=(unsigned char*)p;
    while(n){
        ssize_t r=writing?send(fd,b,n,0):recv(fd,b,n,0);
        if(r<0&&errno==EINTR)continue;
        if(r<=0)return false;
        b+=r;n-=r;
    }
    return true;
}
static void options(int fd){
    int yes=1;setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof yes);
    timeval tv{5,0};
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);
}
struct Request { Capture capture;Rumble buzz;uint32_t haptic,rate,hz; };
static_assert(sizeof(Request)==116);
#ifdef __x86_64__
struct Bridge {
    pid_t pid=-1;
    int socket=-1;
    void* memory=MAP_FAILED;
    CVPixelBufferRef target=nullptr;
    ~Bridge(){
        if(socket>=0){shutdown(socket,SHUT_RDWR);close(socket);}
        if(pid>0)while(waitpid(pid,nullptr,0)<0&&errno==EINTR){}
        if(memory!=MAP_FAILED)munmap(memory,mapped());
        if(target)CFRelease(target);
    }
    bool ready(){char r=0;return transfer(socket,&r,1,false)&&r==1;}
    bool request(Request r){return transfer(socket,&r,sizeof r,true)&&ready();}
    bool open(int game,NSDictionary *attrs){
        int translated=0;size_t len=sizeof translated;
        if(!wideHEVC||sysctlbyname("sysctl.proc_translated",&translated,&len,nullptr,0)||!translated)return false;
        Dl_info info{};
        if(!dladdr((const void*)&transfer,&info)||!info.dli_fname)return false;
        std::string path=info.dli_fname;
        size_t pos=path.rfind("/Contents/");
        if(pos==std::string::npos)return false;
        path.resize(pos);path+="/Contents/Resources/LumenEncode";
        if(access(path.c_str(),X_OK))return false;
        if(CVPixelBufferCreate(nullptr,2*W,H,kCVPixelFormatType_32BGRA,(__bridge CFDictionaryRef)attrs,&target))return false;
        char name[32];snprintf(name,sizeof name,"/lumen-%08x%08x",arc4random(),arc4random());
        int fd=shm_open(name,O_RDWR|O_CREAT|O_EXCL,0600);
        if(fd<0)return false;
        shm_unlink(name);
        if(!ftruncate(fd,mapped()))memory=mmap(nullptr,mapped(),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        int pair[2];
        if(memory==MAP_FAILED||socketpair(AF_UNIX,SOCK_STREAM,0,pair)){close(fd);return false;}
        socket=pair[0];options(socket);
        posix_spawnattr_t attr;posix_spawn_file_actions_t actions;
        cpu_type_t cpu=CPU_TYPE_ARM64;
        posix_spawnattr_init(&attr);posix_spawn_file_actions_init(&actions);
        char bitrate[48];snprintf(bitrate,sizeof bitrate,"LUMEN_MBPS=%d",getenv("LUMEN_MBPS")?atoi(getenv("LUMEN_MBPS")):64);
        char refresh[48];snprintf(refresh,sizeof refresh,"LUMEN_HZ=%d",initialHz);
        char telemetry[32];snprintf(telemetry,sizeof telemetry,"LUMEN_STATS=%d",getenv("LUMEN_STATS")?atoi(getenv("LUMEN_STATS")):0);
        char preset[48];snprintf(preset,sizeof preset,"LUMEN_EYE_PX=%d",W);
        char codec[]="LUMEN_HEVC=1";char *env[]={preset,codec,bitrate,refresh,telemetry,nullptr};
        char *args[]={path.data(),nullptr};
        // Duplicate to high descriptors first to avoid source/destination aliases.
        int gameFD=fcntl(game,F_DUPFD_CLOEXEC,30),pipeFD=fcntl(pair[1],F_DUPFD_CLOEXEC,30),shmFD=fcntl(fd,F_DUPFD_CLOEXEC,30);
        bool ok=gameFD>=0&&pipeFD>=0&&shmFD>=0&&
            !posix_spawnattr_setflags(&attr,POSIX_SPAWN_CLOEXEC_DEFAULT)&&
            !posix_spawnattr_setbinpref_np(&attr,1,&cpu,nullptr)&&
            !posix_spawn_file_actions_adddup2(&actions,gameFD,27)&&
            !posix_spawn_file_actions_adddup2(&actions,pipeFD,28)&&
            !posix_spawn_file_actions_adddup2(&actions,shmFD,29)&&
            !posix_spawn(&pid,path.c_str(),&actions,&attr,args,env);
        posix_spawn_file_actions_destroy(&actions);posix_spawnattr_destroy(&attr);
        close(fd);close(pair[1]);if(gameFD>=0)close(gameFD);if(pipeFD>=0)close(pipeFD);if(shmFD>=0)close(shmFD);
        return ok&&ready();
    }
    bool submit(Capture cap){
        if(CVPixelBufferLockBaseAddress(target,kCVPixelBufferLock_ReadOnly))return false;
        const auto src=(char*)CVPixelBufferGetBaseAddress(target);
        size_t row=CVPixelBufferGetBytesPerRow(target);
        if(row==size_t(W)*8)memcpy(memory,src,bytes());
        else for(int y=0;y<H;y++)memcpy((char*)memory+y*W*8,src+y*row,W*8);
        CVPixelBufferUnlockBaseAddress(target,kCVPixelBufferLock_ReadOnly);
        return request({cap,{},0,uint32_t(liveMbps.load()),uint32_t(liveHz.load())});
    }
};
#endif
}
