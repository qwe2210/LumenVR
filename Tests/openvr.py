"""Run a native OpenVR client via our direct API or an external Valve SDK loader."""
import os,pathlib,subprocess as sp,tempfile,json,sys
here=pathlib.Path(__file__).resolve().parent
app=pathlib.Path(os.environ.get("LUMEN_APP_PATH",here.parent/"build/Lumen.app")).resolve()
libs=app/"Contents/Frameworks"
api=pathlib.Path(sys.argv[1]).resolve() if len(sys.argv)>1 else libs/"libopenvr_api.dylib"
with tempfile.TemporaryDirectory(prefix="lumen-openvr-") as tmp:
    root=pathlib.Path(tmp)
    base="/actions/play"
    action=lambda s:base+"/in/"+s
    manifest={"actions":[dict(name=action(n),type=t) for n,t in [("Fire","boolean"),("Pull","vector1"),("Aim","pose")]],
        "action_sets":[{"name":base,"usage":"single"}],"default_bindings":[{"controller_type":"oculus_touch","binding_url":"touch.json"}]}
    manifest["actions"].append({"name":base+"/out/pulse","type":"vibration"})
    manifest["actions"].append({"name":action("Hand"),"type":"skeleton","skeleton":"/skeleton/hand/right"})
    bind={"bindings":{base:{"sources":[{"path":"/user/hand/right/input/trigger","mode":"trigger",
        "inputs":{"click":{"output":action("Fire")},"pull":{"output":action("Pull")}}}],
        "haptics":[{"path":"/user/hand/right/output/haptic","output":base+"/out/pulse"}],
        "skeleton":[{"path":"/user/hand/right/input/skeleton/right","output":action("Hand")}],
        "poses":[{"path":"/user/hand/right/pose/tip","output":action("Aim")}]}}}
    for path,doc in [("actions.json",manifest),("touch.json",bind)]:
        (root/path).write_text(json.dumps(doc))
    archs=sp.check_output(["lipo","-archs",api],text=True).split()
    for arch in archs:
        if arch not in ("arm64","x86_64"): continue
        client=root/"probe"
        sp.run(["clang++","-arch",arch,"-O2","-std=c++17","-fobjc-arc","-mmacosx-version-min=14",
            "-DVK_USE_PLATFORM_METAL_EXT","-I"+str(here.parent/"Vendor"),here/"OpenVR.mm",
            str(api),"-Wl,-rpath,"+str(api.parent),libs/"libMoltenVK.dylib",*(["-Wl,-rpath,"+str(libs)] if api.parent!=libs else []),
            "-framework","Metal","-framework","Foundation","-framework","OpenGL","-o",client],check=True)
        for renderer in ["Metal","OpenGL","Vulkan"]:
            print(arch,renderer,flush=True)
            clip=root/"video.h264"
            env=dict(os.environ,LUMEN_EYE_PX="1024",LUMEN_APP_PATH=str(app),LUMEN_TEST_SHUTDOWN="1",
                LUMEN_ASYMMETRIC="1",LUMEN_OPENVR_PROBE="1",LUMEN_JOINT_TEST="1",LUMEN_OPENVR_ROOT=str(libs/"OpenVR"),MVK_CONFIG_LOG_LEVEL="1")
            sp.run([sys.executable,here/"smoke.py",clip,client,renderer,root/"actions.json"],env=env,check=True)
            rgb=sp.check_output([os.getenv("FFMPEG","ffmpeg"),"-loglevel","error","-xerror","-i",clip,
                "-vf",r"select=eq(n\,9)+eq(n\,81),scale=160:80","-pix_fmt","rgb24","-fps_mode","passthrough","-f","rawvideo","pipe:1"])
            assert len(rgb)==2*160*80*3
            for i in [0,1]:
                j=(i*160*80+40*160+40)*3
                assert rgb[j]>210 and rgb[j+2]<35 and rgb[j+240]<35 and rgb[j+242]>210, (rgb[j:j+3],rgb[j+240:j+51])
                # A red texture submitted as a device-attached overlay appears
                # on top of the blue eye only until HideOverlay().
                k=(i*160*80+20*160+109)*3
                if i==0:assert rgb[k]>180 and rgb[k+2]<65,rgb[k:k+3]
                else:assert rgb[k]<40 and rgb[k+2]>210,rgb[k:k+3]
            print("Decoded both eyes OK, texture overlay and hide OK",flush=True)
