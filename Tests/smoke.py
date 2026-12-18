"""Exercise the actual Khronos loader, runtime, OpenXR application and VT encoder."""
import os, socket, subprocess, struct, time, sys, pathlib
root=pathlib.Path(os.environ.get("LUMEN_APP_PATH",pathlib.Path(__file__).resolve().parents[1]/"build/Lumen.app")).resolve()/"Contents/Resources"
host, game=socket.socketpair()
env=dict(os.environ, XR_RUNTIME_JSON=str(root/'runtime.json'))
app=sys.argv[2:] or [str(root.parents[2]/'Lumen-Graphics/Lumen Metal')]
p=subprocess.Popen([str(root/'Launch')]+app,env=env,stdin=game)
game.close()
host.settimeout(18)
def read(n):
    b=b''
    while len(b)<n:
        v=host.recv(n-len(b))
        if not v:raise EOFError('VR application closed the stream')
        b+=v
    return b
def pose(x):return [0,0,0,1,x,0,0]
asymmetric=os.getenv("LUMEN_ASYMMETRIC")
def eye(x,i):
    if not asymmetric:return pose(x)+[-.8,.8,.8,-.8]
    import math
    # Deliberately unequal horizontal and vertical frusta. Pan midway through
    # the test to ensure the same world location is still being projected.
    yaw=(.017 if x<0 else -.017)+(.07 if i>=40 else 0)
    return [0,math.sin(yaw/2),0,math.cos(yaw/2),x,.028 if i>=40 else 0,0]+(
        [-.99,.74,.83,-.93] if x<0 else [-.755,1.005,.815,-.96])
def hand(x,press):return struct.pack('<18fI',*pose(x),*pose(x),press,0,0,0,24)
start=time.monotonic()
record=open(os.environ["LUMEN_RECORD_PACKETS"],"wb") if os.getenv("LUMEN_RECORD_PACKETS") else None
try:
    vr=os.getenv("LUMEN_OPENVR_PROBE")
    fingers=os.getenv("LUMEN_JOINT_TEST")
    pulses=[]
    layers=os.getenv("LUMEN_LAYER_TEST")
    with open(sys.argv[1] if len(sys.argv)>1 else os.devnull,'wb') as f:
        for i in range(100):
            sample=bytearray(struct.pack('<22f',*eye(-.031,i),*eye(.031,i))+hand(0,0)+hand(0,4<=i<10))
            # Tag each synthetic pose by translating it 0.1 mm per sample.
            # An encoder may drop a busy frame, so submitted and decoded
            # frame ordinals need not match.
            if layers:
                for pos in (24,68):struct.pack_into('<f',sample,pos,i*.0001)
            if layers and 78<=i<87:sample[145-1:145+3]=struct.pack("<f",1.)
            if vr or layers or fingers:
                sample[163]|=128
                sample+=b''.join(struct.pack('<6fI',j+1,0,0,0,1,0,3) for j in range(5))
                sample+=struct.pack('<10fIIf',0,0,0,1,0,-1.7,0,2,3,-1.7,23|(32 if layers and 14<=i<20 else 0),1,0)
            if fingers:
                if i==12:sample[423]|=1
                if i<36 or i>=62:
                    sample[163]|=64
                    for side in (-1,1):
                        for joint in range(26):
                            sample+=struct.pack("<8fI",0,0,0,1,.2*side,.01*joint,-.35,.007,15)
                    assert len(sample)==2304
                    host.sendall(sample[:320]);host.sendall(sample[320:700]);sample=sample[700:]
            host.sendall(sample)
            while True:
                length,=struct.unpack('!I',read(4))
                b=read(length)
                if length!=16:break
                pulses.append(struct.unpack('<IffI',b))
            assert b[88:92]==b'\0\0\0\1'
            if i>=6:assert abs(struct.unpack('<22f',b[:88])[4]+.031)<.00001
            f.write(b[88:])
            if record:record.write(struct.pack('!I',len(b)+1)+bytes([3])+b)
            if not i:
                hevc=os.getenv('LUMEN_EYE_PX')=='2064' or os.getenv('LUMEN_HEVC')=='1'
                assert (b[92]==0x40 if hevc else b[92]&31==7), 'Expected codec parameter sets'
                print('First frame:',length,'HEVC' if hevc else 'AVC')
            if i==10:start=time.monotonic()
        if vr:
            assert pulses==[(1,1.0,0.,1500),(2,.5,80.,125000)],pulses
        if layers and pathlib.Path(app[0]).name in ('Lumen Layers','Lumen OpenVR'):
            assert [v[0] for v in pulses]==[2,1],pulses
            print("Two haptic pulses OK")
        print('89 frames at %.1f FPS'%(89/(time.monotonic()-start)))
finally:
    if record:record.close()
    if os.getenv("LUMEN_TEST_SHUTDOWN"):
        try:host.shutdown(socket.SHUT_WR)
        except OSError:pass
        try:
            # Drain in-flight VideoToolbox callbacks before waiting for the
            # process. A final HEVC packet can exceed the socket buffer.
            deadline=time.monotonic()+6
            try:
                while time.monotonic()<deadline:
                    host.settimeout(max(.01,deadline-time.monotonic()))
                    if not host.recv(262144):break
            except ConnectionResetError:pass
            status=p.wait(timeout=max(.1,deadline-time.monotonic()))
            assert status==0, ('Unclean shutdown',status)
        finally:
            if p.poll() is None:p.terminate();p.wait()
            host.close()
    else:
        p.terminate();p.wait();host.close()
