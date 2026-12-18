# SPDX-License-Identifier: Apache-2.0
# Blender 4.5 --background --factory-startup --python Artwork/Rooms.py
# Static interior meshes, metres. Cycles diffuse transport baked at face corners.
import bpy, bmesh, math, sys, random, struct, os
from mathutils import Vector, Matrix, Euler
from pathlib import Path
from math import sin, cos, pi
dest=Path(__file__).resolve().parents[1]/'Quest/Environments'
dest.mkdir(exist_ok=True)
def build(city):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s=bpy.context.scene
    s.render.engine='CYCLES'
    s.cycles.samples=24
    s.cycles.max_bounces=3
    s.cycles.diffuse_bounces=2
    s.world=bpy.data.worlds.new("Blue hour")
    s.world.color=(.18,.22,.38) if city else (.40,.36,.48)
    random.seed(52+city)
    rng=random.uniform
    parts=[]; faces=[]; slots=[]; palette=[]; types=[]
    def mat(name,rgb,kind=0,rough=.6,metal=0):
        m=bpy.data.materials.new(name)
        m.use_nodes=True
        bs=m.node_tree.nodes.get('Principled BSDF')
        bs.inputs['Base Color'].default_value=(*rgb,1)
        bs.inputs['Roughness'].default_value=rough
        bs.inputs['Metallic'].default_value=metal
        if kind==3:
            bs.inputs['Emission Color'].default_value=(*rgb,1)
            bs.inputs['Emission Strength'].default_value=2
        palette.append(m);types.append(kind)
        return len(palette)-1
    walnut=mat('Smoked walnut',(.23,.095,.044),1,.38)
    oak=mat('Blonde ash',(.45,.25,.115),1,.44)
    stone=mat('Basalt',(.067,.082,.11),4,.33)
    trim=mat('Anodised bronze',(.055,.059,.074),0,.28,.18)
    brass=mat('Brushed brass',(.58,.29,.098),0,.32,.28)
    warm=mat('Opal light',(1,.64,.31),3)
    linen=mat('Boucle',(.68,.57,.45),2)
    teal=mat('Velour',(.055,.18,.19),2)
    rust=mat('Woven clay',(.53,.13,.06),2)
    carpet=mat('Wool',(.115,.16,.2),2)
    leaf=mat('Evergreen',(.054,.21,.103))
    paper=mat('Porcelain',(.77,.73,.60))
    indigo=mat('Midnight',(.06,.09,.19))
    def add(b,pos,col,angle=(0,0,0)):
        b.verts.index_update()
        R=Euler(angle).to_matrix()
        n=len(parts)
        parts.extend(R@v.co+Vector(pos) for v in b.verts)
        for f in b.faces:
            faces.append(tuple(n+v.index for v in f.verts))
            slots.append(col)
        b.free()
    def box(p,d,col,r=0,a=(0,0,0),cuts=0):
        b=bmesh.new()
        bmesh.ops.create_cube(b,size=1,matrix=Matrix.Diagonal(Vector((*d,1))))
        if cuts:
            bmesh.ops.subdivide_edges(b,edges=b.edges[:],cuts=cuts,use_grid_fill=True)
        if r:
            bmesh.ops.bevel(b,geom=b.edges[:],offset=r,segments=3,affect='EDGES')
        add(b,p,col,a)
    def drum(p,r,h,col,top=None):
        b=bmesh.new()
        bmesh.ops.create_cone(b,cap_ends=True,segments=40,radius1=r,radius2=r if top==None else top,depth=h)
        add(b,p,col)
    def ball(p,scale,col,a=(0,0,0)):
        b=bmesh.new()
        bmesh.ops.create_uvsphere(b,u_segments=12,v_segments=7,radius=1,matrix=Matrix.Diagonal(Vector((*scale,1))))
        add(b,p,col,a)
    def light(p,power,color,rad=.32):
        data=bpy.data.lights.new('Light','POINT');data.energy=power;data.color=color;data.shadow_soft_size=rad
        obj=bpy.data.objects.new('Light',data);s.collection.objects.link(obj);obj.location=p
    # Open gallery facing +Y. Camera at (0,0,1.58).
    base=stone if city else walnut
    frame=trim if city else walnut
    for i in range(32):
        box((i*.32-4.96,0,-.055),(.316,9.4,.11),base if city or i%4 else oak,cuts=6)
    box((0,0,3.98),(10.4,9.6,.18),stone if city else walnut,cuts=10)
    for i in range(-9,10):
        box((i*.54,0,3.85),(.044,9.4,.12),frame)
    for j in [-1,1]:
        box((0,j*4.62,3.63),(10.3,.24,.31),frame,cuts=3)
        box((0,j*4.48,3.58),(10.28,.022,.026),warm)
        box((0,j*4.56,.135),(10.3,.22,.27),frame,cuts=2)
        box((j*5,0,1.93),(.2,9.4,3.9),base,cuts=9)
        for x in [-4.94,-3.15,3.15,4.94]:
            box((x,j*4.58,1.95),(.115,.15,3.9),trim)
        if not city:
            box((0,j*4.67,.75),(10.22,.19,.09),walnut,.02)
            for x in range(-19,20):
                box((x*.26,j*4.69,.42),(.032,.032,.64),trim)
        box((j*4.7,0,3.55),(.39,9.4,.53),frame,cuts=4)
        box((j*4.5,0,3.36),(.01,9.3,.045),warm)
        for k in range(32):
            box((j*4.83,k*.245-3.85,1.7),(.16,.18,3.4),frame)
        for k in range(3):
            x,y=j*(2.76+.25*k),3.88-.18*k
            z=2.89+.21*k
            if city and j==1:
                x,y,z=2.71+.245*k,3.54-.09*k,2.52+.25*k
            drum((x,y,(3.94+z)/2),.009,3.94-z,brass)
            if city:
                drum((x,y,z),.039,.42,brass)
                drum((x,y,z-.34),.037,.26,warm)
            else:
                drum((x,y,z),.135,.19,brass,.05)
                ball((x,y,z-.101),(.10,.10,.06),warm)
        light((j*3.12,3.42,2.49),62,(1,.52,.24))
        # Tapered ceramic planter and individual leaves
        px,py=j*3.1,3.67
        if city and j==1:
            # Instead of a second planter, a reading table with a linen lamp.
            drum((px,py,.35),.095,.7,trim,.038)
            drum((px,py,.027),.245,.049,trim)
            drum((px,py,.7),.429,.04,walnut)
            drum((px,py,.878),.061,.326,brass)
            drum((px,py,1.14),.205,.248,linen,.144)
            drum((px,py,1.021),.191,.019,warm)
            light((px,py,.98),19,(1,.55,.3),.15)
            for k in range(2):box((px+.20,py-.18,.742+k*.041),(.18,.244,.04),[teal,paper][k],.006,(0,0,k*.3))
            continue
        drum((px,py,.245),.187,.49,trim if city else paper,.258)
        drum((px,py,.048),.196,.036,brass)
        drum((px,py,.48),.236,.03,stone)
        for k in range(29):
            a=k*2.4;h=rng(.39,1.11);r=rng(.15,.43)
            ball((px+r*cos(a)*.56,py+r*sin(a)*.56,.47+h*.42),(.086,.025,h*.53),leaf,(0,r/h,a))
    # Inlaid area rug and two low tables
    drum((0,0,.013),2.42,.022,carpet)
    drum((0,0,.026),2.26,.003,oak)
    drum((0,0,.029),2.237,.003,carpet)
    for x,y,z,r in [(-2.51,.1,.48,.54),(2.81,-2.31,.55,.44)]:
        drum((x,y,z/2),r*.57,z,walnut,r*.42)
        drum((x,y,z),r,.05,stone)
        drum((x,y,z-.029),r,.012,brass)
        for k in range(3):box((x,y,z+.046+k*.039),(.25,.33,.036),[rust,paper,indigo][k],.006,(0,0,k*.13))
        drum((x-.037,y,z+.214),.072,.13,paper,.061)
    # Upholstered sofa, piping, backrests and loose cushions
    for i in range(3):
        y=i*1.03-1
        box((-3.83,y,.24),(1.24,1.025,.29),teal,.083)
        box((-3.72,y,.478),(.96,1.014,.24),linen,.095)
        box((-4.18,y,.817),(.32,1.01,.82),linen,.126,(0,-.15,0))
        box((-3.24,y,.484),(.011,.85,.014),oak)
        box((-3.911,y+.22,.825),(.255,.53,.525),[teal,rust,carpet][i],.088,(.21,-.31,.14))
    for j in (-1,1):box((-3.81,j*1.615,.466),(1.26,.16,.736),linen,.065)
    # Backlit bookshelf and two gallery prints
    for k in range(4):
        z=.45+.435*k
        box((4.36,0,z),(.78,4.87,.058),oak,.018)
        box((4.11,0,z-.046),(.034,4.72,.016),warm)
        if k<3:
            for i in range(15):
                h=rng(.17,.357)
                box((4.31,-2.15+i*.097+(.85 if k==1 else 0),z+.033+h*.5),(.287,.089,h),random.choice([paper,teal,indigo,rust,stone]))
        drum((4.29,1.61,z+.175),.157,.29,paper,.072)
    for j in (-1,1):
        box((4.62,j*1.08,2.61),(.09,1.76,1.23),trim,.025)
        box((4.56,j*1.08,2.61),(.03,1.66,1.12),linen)
        ball((4.53,j*1.08,2.66),(.03,.43,.43),rust if j==1 else indigo)
        light((j*3.74,-.27,2.63),169,(1,.65,.36),.72)
    light((0,1.6,3.1),155 if city else 305,(.61,.71,1) if city else (1,.82,.65),1.2)
    light((-1.4,5.63,2.66),820 if not city else 280,(1,.48,.24) if not city else (.21,.45,1),2.15)
    me=bpy.data.meshes.new('Room');me.from_pydata(parts,[],faces)
    for m in palette:me.materials.append(m)
    for f,k in zip(me.polygons,slots):f.material_index=k
    obj=bpy.data.objects.new('Room',me);s.collection.objects.link(obj)
    bpy.context.view_layer.objects.active=obj;obj.select_set(True)
    attr=me.color_attributes.new(name='Bounce',type='FLOAT_COLOR',domain='CORNER')
    me.color_attributes.active_color=attr
    s.render.bake.target='VERTEX_COLORS'
    bpy.ops.object.bake(type='DIFFUSE',pass_filter={'DIRECT','INDIRECT','COLOR'},target='VERTEX_COLORS')
    packed=bytearray()
    for tri in me.loop_triangles:
        ix=me.polygons[tri.polygon_index].material_index
        for vi,li in zip(tri.vertices,tri.loops):
            x,y,z=me.vertices[vi].co
            c=attr.data[li].color
            rgb=[255,203,136] if types[ix]==3 else [round(255*min(.98,max(.003,v*1.10))**.45) for v in c[:3]]
            packed.extend(struct.pack('<fff4B',x,z-1.58,-y,*rgb,types[ix]))
    name='loft' if city else 'lodge'
    (dest/(name+'.room')).write_bytes(packed)
    print(name,len(packed)//48,'triangles',flush=True)
    if os.getenv('LUMEN_BLENDS'):bpy.ops.wm.save_as_mainfile(filepath=os.path.join(os.environ['LUMEN_BLENDS'],name+'.blend'))
for city in (False,True):build(city)
