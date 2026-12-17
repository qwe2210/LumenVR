// Foundation passes a duplex socket as FD 0. Move it away from stdio before
// exec, since games may poll stdin independently of their OpenXR runtime.
#include <stdlib.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <spawn.h>
#include <mach/machine.h>
extern char **environ;
int main(int argc,char **argv){
    int keyboard[2];
    if(argc<2 || dup2(STDIN_FILENO,27)<0 || pipe(keyboard)<0 ||
       dup2(keyboard[0],STDIN_FILENO)<0)return 1;
    close(keyboard[0]);
    setenv("LUMEN_FD","27",1);
    // Only the child inherits this optional portability driver. Preserve any
    // loader/ICD choices made by the application developer or the user.
    const char *manifest=getenv("XR_RUNTIME_JSON");
    if(manifest && !getenv("VK_DRIVER_FILES") && !getenv("VK_ICD_FILENAMES") && !getenv("VK_ADD_DRIVER_FILES")){
        char path[PATH_MAX];
        if(realpath(manifest,path)){
            char *sep=strrchr(path,'/');
            if(sep){
                sep[1]=0;
                if(strlcat(path,"MoltenVK_icd.json",sizeof path)<sizeof path && access(path,R_OK)==0)
                    setenv("VK_ADD_DRIVER_FILES",path,0);
            }
        }
    }
    // Valve's loader consults these three overrides process-locally. Never
    // edit the user's Steam registry or replace files inside a signed game.
    const char *root=getenv("LUMEN_OPENVR_ROOT");
    if(root && *root){
        setenv("VR_OVERRIDE",root,1);
        const char *tmp=getenv("TMPDIR");
        if(!tmp||!*tmp)tmp="/tmp";
        setenv("VR_CONFIG_PATH",tmp,1);setenv("VR_LOG_PATH",tmp,1);
        unsetenv("LUMEN_OPENVR_ROOT");
    }
    const char *intel=getenv("LUMEN_FORCE_INTEL");
    if(intel && !strcmp(intel,"1")){
        unsetenv("LUMEN_FORCE_INTEL");
        posix_spawnattr_t attr;cpu_type_t cpu=CPU_TYPE_X86_64;
        if(posix_spawnattr_init(&attr))return 2;
        if(posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETEXEC)||
           posix_spawnattr_setbinpref_np(&attr,1,&cpu,NULL))return 2;
        int err=posix_spawn(NULL,argv[1],NULL,&attr,argv+1,environ);
        posix_spawnattr_destroy(&attr);
        fprintf(stderr,"Intel launch: %s\n",strerror(err));return 2;
    }
    execv(argv[1],argv+1);
    perror("Lumen game launch");
    return 2;
}
