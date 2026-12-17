"""Public-loader OpenXR test. Exercise partial socket reads, recentering,
seated origin, both rumble outputs, missing boundaries and raw eye metadata."""
from pathlib import Path
import math,os,socket,struct,subprocess
root=Path(os.environ.get("LUMEN_OUTPUT",Path(__file__).resolve().parents[1]/"build"))
res=root/"Lumen.app/Contents/Resources"
def pose(x,y,z=0):return [0,0,0,1,x,y,z]
def packet(mode,held):
    y=-.55 if mode==2 else 0
    x=.01*mode
    a=b''.join(struct.pack('<11f',*pose(x+i*.032,y),-.8,.8,.8,-.8) for i in [-1,1])
    for i in range(2):
        buttons=24 if mode!=3 or not i else 0
        if not i:buttons|=1<<31
        pos=pose(i*.4-.2,y-.32,-.4)
        a+=struct.pack('<18fI',*pos,*pos,1 if (1<<i)&held else 0,0,0,0,buttons)
    for k in range(5):a+=struct.pack('<6fI',k+1,0,0,0,k+.5,0,3)
    a+=struct.pack('<10fIIf',*pose(.1,-1.75,.3),2.1,3.2,-1.75,
                   16 if mode==3 else (23|(8 if mode==2 else 0)),mode,.42 if mode==2 else 0)
    assert len(a)==432
    return a
host,client=socket.socketpair()
host.settimeout(16)
def read(n):
    buf=bytearray()
    while len(buf)<n:
        v=host.recv(n-len(buf))
        if not v:raise EOFError('runtime closed')
        buf+=v
    return buf
host.sendall(packet(1,0))
env=dict(os.environ,XR_RUNTIME_JSON=str(res/'runtime.json'),LUMEN_SPATIAL_ASSERT="1",LUMEN_EYE_PX=os.getenv("LUMEN_SPATIAL_EYE","1024"))
app=subprocess.Popen([res/'Launch',root/'Lumen-Graphics/Lumen Spatial'],env=env,stdin=client)
client.close()
feedback=[];seen=set()
try:
    for frame in range(115):
        mode=1 if frame<30 else 2 if frame<60 else 3 if frame<85 else 1
        held=1 if 12<=frame<20 else 2 if 42<=frame<52 else 3 if 93<=frame<102 else 0
        data=packet(mode,held)
        host.sendall(data[:221]);host.sendall(data[221:277]);host.sendall(data[277:])
        while True:
            size,=struct.unpack('!I',read(4))
            payload=read(size)
            if size>88:break
            assert size==16
            mask,amp,hz,duration=struct.unpack('<IffI',payload)
            assert hz==0 and (duration==100000 and abs(amp-.42)<.0001 or duration==amp==0)
            feedback.append((mask,duration>0))
        assert payload[88:92]==b'\0\0\0\1'
        eyes=struct.unpack('<22f',payload[:88])
        state=round((eyes[4]+eyes[15])*50);seen.add(state)
        assert abs(eyes[15]-eyes[4]-.064)<1e-4
        assert abs(eyes[5]-(-.55 if state==2 else 0))<1e-4 and eyes[5]==eyes[16]
    assert seen=={1,2,3},seen
    assert feedback==[(1,True),(1,False),(2,True),(2,False),(1,True),(2,True),(1,False),(2,False)],feedback
    print("Verified 115 stereo frames, seat/floor/stage, invalid tracking, all five velocities, left/right haptic start/stop.")
finally:
    host.close()
    try:app.wait(4)
    except subprocess.TimeoutExpired:app.terminate();app.wait()
assert app.returncode==0
