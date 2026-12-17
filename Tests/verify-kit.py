"""Run the OpenXR and OpenVR calibration clients, decode the stream, and verify eye order and orientation.
Set LUMEN_OUTPUT to the folder containing Lumen.app and Lumen-Graphics.
FFMPEG may point to a local ffmpeg executable. No connected device needed.
"""
from pathlib import Path
import tempfile, os, subprocess as sp, sys, re, math

src = Path(__file__).resolve().parents[1]
output = Path(os.environ.get("LUMEN_OUTPUT",src/"build")).resolve()
temp = tempfile.TemporaryDirectory(prefix="lumen-kit-")
scratch = Path(temp.name)
ffmpeg = os.environ.get("FFMPEG","ffmpeg")

def verify(clip, width, height):
    # Decode early and late frames from the elementary stream itself.
    command = [ffmpeg,"-hide_banner","-xerror","-i",str(clip),
        "-vf",r"select=eq(n\,9)+eq(n\,71),scale=2000:1000","-fps_mode","passthrough",
        "-pix_fmt","rgb24","-f","rawvideo","pipe:1"]
    proc = sp.run(command,stdout=sp.PIPE,stderr=sp.PIPE,check=True)
    stream = proc.stderr.decode(errors="replace").split("Stream mapping:")[0]
    assert re.search(r"Video: (hevc|h264).*?\b"+str(2*width)+"x"+str(height)+r"\b",stream),stream
    pixels=proc.stdout
    assert len(pixels)==2*2000*1000*3
    errors=[]
    for frame in range(2):
        def rgb(x,y):
            i=(frame*2000*1000+y*2000+x)*3
            return tuple(pixels[i:i+3])
        for eye in [0,1]:
            yaw=(.017 if not eye else -.017)+(.07 if frame else 0)
            l,r,u,b=map(math.tan,[-.99,.74,.83,-.93] if not eye else [-.755,1.005,.815,-.96])
            def project(x,y):
                # Independent pinhole projection of a point on the fixed board.
                x-=.031 if eye else -.031
                y-=.028 if frame else 0
                depth=1.85*math.cos(yaw)-x*math.sin(yaw)
                tx=(x*math.cos(yaw)+1.85*math.sin(yaw))/depth
                return (eye+(tx-l)/(r-l))*1000,(u-y/depth)/(u-b)*1000
            def sample(x,y):
                a,b=project(x,y)
                return rgb(int(a),int(b))
            red=sample(-.805,.445);blue=sample(.805,.445)
            assert red[0]>195 and red[2]<120 and blue[0]<120 and blue[2]>190,(red,blue)
            assert sample(0,.443)[1]>155
            gray=[sum(sample((j-3.5)*.1,-.431))//3 for j in range(8)]
            assert all(b-a>5 for a,b in zip(gray,gray[1:])),gray
            cx,cy=project(0,0)
            hits=[(i+.5,j+.5) for i in range(int(cx)-18,int(cx)+19)
                  for j in range(int(cy)-18,int(cy)+19) if min(rgb(i,j))>180]
            assert len(hits)>35,(eye,frame,cx,cy,len(hits))
            err=math.hypot(*(sum(t[k] for t in hits)/len(hits)-c for k,c in enumerate([cx,cy])))
            assert err<1.6,(frame,eye,"cross misaligned",err)
            errors.append(err)
    print("Maximum decoded center error at 1000 px/eye: %.2f px"%max(errors))

for width,height,options in [(1832,1920,["array","linear"]),(2064,2208,[]),(1024,1024,["array","linear"])]:

    for api in ["Metal","OpenGL","Vulkan","OpenVR"]:
        if api=="OpenVR" and width==1024:continue
        args=[a for a in options if not (a=="array" and api=="Metal")]
        name=api+str(width)
        clip=scratch/(name+".es")
        env=dict(os.environ,LUMEN_EYE_PX=str(width),LUMEN_TEST_SHUTDOWN="1",LUMEN_ASYMMETRIC="1",
            LUMEN_APP_PATH=str(output/"Lumen.app"),LUMEN_RECORD_PACKETS=str(clip)+".pack")
        if width==1024:
            env.update(LUMEN_HALF_TEST="1",LUMEN_IMPLICIT_CGL="1")
        if api=="OpenVR":
            env["LUMEN_OPENVR_ROOT"]=str(output/"Lumen.app/Contents/Frameworks/OpenVR")
        client=output/"Lumen-Graphics"/("Lumen "+api)
        with open(scratch/(name+".log"),"w") as log:
            result=sp.run([sys.executable,str(src/"Tests/smoke.py"),str(clip),str(client),*args],
                stdout=sp.PIPE,stderr=log,env=env,text=True,timeout=40)
        if result.returncode:
            print((scratch/(name+".log")).read_text()[-1200:])
            result.check_returncode()
        if width==1024:
            assert "Static color, depth and image ordering OK" in (scratch/(name+".log")).read_text()
        if api in ("Metal","OpenVR"):
            info=(scratch/(name+".log")).read_text()
            assert "Runtime: Lumen" in info,info
            assert "Trigger pressed" in info,info
            print(api,"trigger observed",flush=True)
        verify(clip,width,height)
        print(name,"OK",result.stdout.strip().replace("\n"," | "),flush=True)
