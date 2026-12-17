"""Verify the encoded stream, not just the API return codes. Run with both slices."""
from pathlib import Path
import tempfile, os, subprocess as sp, sys, struct
src=Path(__file__).resolve().parents[1]
output=Path(os.environ.get("LUMEN_OUTPUT",src/"build")).resolve()
ffmpeg=os.getenv("FFMPEG","ffmpeg")
def check(path,api):
    indices=[12,28,49,65,74,85,91] if api in ('Vulkan','OpenGL') else [12,28,49,65,91]
    samples=[]
    with open(str(path)+'.pack','rb') as f:
        while packet:=f.read(4):
            data=f.read(struct.unpack('!I',packet)[0])
            samples.append(round(struct.unpack_from('<f',data,25)[0]*10000))
    assert len(samples)==100 and samples==sorted(samples)
    frames=[min(range(100),key=lambda j:abs(samples[j]-k)) for k in indices]
    assert all(abs(samples[j]-k)<=3 for j,k in zip(frames,indices)),(api,frames,samples)
    select='select='+'+'.join(r'eq(n\,%d)'%i for i in frames)
    buf=sp.check_output([ffmpeg,'-loglevel','error','-xerror','-i',path,'-vf',select+',scale=800:400',
            '-pix_fmt','rgb24','-fps_mode','passthrough','-f','rawvideo','pipe:1'])
    assert len(buf)==len(indices)*800*400*3
    for j,k in enumerate(indices):
        for eye in [0,1]:
            # Top and bottom strips stay clear of the board's central cross.
            if k in (74,85) and api in ('OpenGL','Vulkan'):
                offset=((j*400+175)*800+400*eye+(260 if not eye else 150))*3
                r,g,b=buf[offset:offset+3]
                if k==74:assert 140<r<230 and 140<g<230 and b<55,(api,k,r,g,b)
                else:assert r<60 and g>200 and b<60,(api,k,r,g,b)
                continue
            mint=gold=background=0
            for y in range(65,305):
                s=((j*400+y)*800+400*eye)*3
                for x in range(35,365):
                    r,g,b=buf[s+3*x:s+3*x+3]
                    if y<120 and g>150 and g>r+55 and b>110:mint+=1
                    if y>225 and r>170 and g>70 and b<100:gold+=1
                    if 135<y<215 and g>36 and b>50:background+=1
            top=k!=65 and not (k==28 and (api=='OpenVR' or eye==1))
            bottom=k!=65
            board=k!=49 or api=='OpenVR'
            assert (mint>28)==top,(api,k,eye,'top',mint)
            assert (gold>32)==bottom,(api,k,eye,'bottom',gold)
            assert (background>3000)==board,(api,k,eye,'board',background)
with tempfile.TemporaryDirectory(prefix="lumen-layers-") as tmp:
    for api in ["Layers","OpenVR","OpenGL","Vulkan"]:
        args=["array"] if api in ("Vulkan","OpenGL") else []
        clip=Path(tmp)/"layers.es"
        env=dict(os.environ,LUMEN_EYE_PX=os.getenv("LUMEN_LAYER_WIDTH","1024"),LUMEN_LAYER_TEST="1",
            LUMEN_RECORD_PACKETS=str(clip)+".pack",LUMEN_ASYMMETRIC="1",LUMEN_TEST_SHUTDOWN="1",LUMEN_APP_PATH=str(output/"Lumen.app"),
            LUMEN_OPENVR_ROOT=str(output/"Lumen.app/Contents/Frameworks/OpenVR"),MVK_CONFIG_LOG_LEVEL="1")
        proc=sp.run([sys.executable,src/"Tests/smoke.py",clip,output/"Lumen-Graphics"/("Lumen "+api),*args],
            env=env,capture_output=True,text=True,timeout=45)
        if proc.returncode:print(proc.stderr[-1400:]);proc.check_returncode()
        if api in ("OpenVR","Layers"):
            assert "input suspended" in proc.stderr and "Two haptic pulses OK" in proc.stdout,proc.stderr
            assert "intersection OK" in proc.stderr if api=="OpenVR" else "layer limit OK" in proc.stderr
        else:assert "KHR batch space OK" in proc.stderr
        check(clip,api)
        print(api,env['LUMEN_EYE_PX'],"OK",proc.stdout.splitlines()[-1],flush=True)
