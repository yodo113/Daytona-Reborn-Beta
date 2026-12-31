"""Build personal, optional garage data. Never ship the generated .car files.
Texture layout reference: github.com/AJBats/daytona-cce95 (car_model.md, car_convert.py).
Coordinates throughout are metres, Y up, Z towards the front of the vehicle.
"""
from pathlib import Path
from struct import pack, unpack_from
import argparse
import math
import hashlib
import os
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
# Local texture numbers, start offsets, dimensions and colour-table indices.
SAT = {
    1: (0x299b, 8, 8, 0),
    2: (0x29a3, 64, 16, 0),
    3: (0x2a53, 40, 18, 0),
    4: (0x2b27, 64, 60, 0),
    5: (0x2e73, 40, 25, 0),
    6: (0x2f93, 64, 15, 0),
    7: (0x3027, 56, 56, 1),
    10: (0x3457, 80, 40, 15),
    16: (0x640, 16, 40, 2),
    17: (0x6ac, 32, 40, 2),
    18: (0x74c, 32, 24, 2),
    19: (0x7e4, 64, 32, 2),
    20: (0x9b4, 40, 24, 2),
    21: (0xa34, 40, 24, 2),
    22: (0xaa4, 40, 8, 3),
    23: (0xad8, 104, 16, 2),
    24: (0xc14, 32, 28, 7),
    25: (0xd7c, 24, 72, 4),
    26: (0xf58, 24, 72, 4),
    27: (0x1140, 24, 72, 4),
    28: (0x12f8, 48, 48, 7),
    29: (0x1484, 80, 40, 4),
    30: (0x1890, 96, 8, 6),
    31: (0x1908, 96, 16, 6),
    32: (0x1ac4, 24, 8, 3),
    33: (0x1b04, 32, 16, 3),
    34: (0x1b9c, 24, 8, 3),
    35: (0x1bc8, 24, 8, 3),
    36: (0x1c04, 32, 16, 3),
    37: (0x1cc8, 48, 12, 5),
    38: (0x1d2c, 48, 12, 5),
    39: (0x1d84, 48, 16, 3),
    40: (0x1e20, 40, 16, 5),
    41: (0x1e8c, 24, 16, 5),
    42: (0x1efc, 72, 12, 5),
    43: (0x1fc8, 64, 12, 5),
    44: (0x2060, 8, 16, 3),
    45: (0x2080, 8, 16, 3),
    46: (0x20a0, 40, 16, 5),
    47: (0x211c, 24, 16, 5),
    48: (0x2194, 72, 12, 5),
    49: (0x225c, 64, 12, 5),
    50: (0x22f4, 8, 8, 5),
    51: (0x22fc, 8, 8, 5),
    52: (0x2304, 8, 8, 5),
    53: (0x230c, 8, 8, 5),
    54: (0x2314, 8, 8, 4),
    55: (0x231c, 8, 8, 7),
    56: (0x2324, 8, 8, 2),
    57: (0x232c, 8, 8, 4),
}
BODY, DETAIL, PANE, WHEEL, INNER, WINDSCREEN = range(6)


def require(condition, msg):
    if not condition:
        raise ValueError(msg)


def write(directory, number, tiles, faces, damage=()):
    # Revision 2 appends three bounded exterior meshes sharing the base atlas.
    require(len(damage) in (0,3), 'Incomplete damage set')
    stream = bytearray(pack('<4I', number, len(tiles), len(faces), 2 if damage else 1))
    require(0 < len(tiles) <= 64 and 1 <= len(faces) <= 6000, "Invalid car")
    for w, h, data in tiles:
        require(0 < w <= 1024 and 0 < h <= 1024 and len(data) == 4*w*h, "Invalid tile")
        stream += pack('<HH', w, h) + data
    for part,mesh in enumerate((faces,*damage)):
        if part:
            require(1<=len(mesh)<=512,'Invalid alternate mesh')
            stream += pack('<I',len(mesh))
        for layer, tile, verts in mesh:
            require(len(verts) in (3,4) and 0 <= tile < len(tiles), "Invalid face")
            stream += pack('<4B', layer, tile, len(verts), 0)
            for vertex in verts:
                require(all(math.isfinite(v) and abs(v) < 128 for v in vertex), "Invalid vertex")
                stream += pack('<5f', *vertex)
    require(len(stream) < 32*1024*1024, "Car too large")
    directory.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=directory,delete=False) as file:
        file.write(b'RUC1'+pack('<I',zlib.crc32(stream))+stream)
    os.replace(file.name, directory/f'{number}.car')
    print(number,len(faces),len(tiles),len(stream),sum(f[0]==PANE for f in faces),flush=True)


def saturn_files(path):
    from garage_disc import read_disc
    data=read_disc(path)
    def extent(record):
        start=int.from_bytes(record[2:6],'little')*2048
        end=start+int.from_bytes(record[10:14],'little')
        require(end <= len(data), "Bad disc extent")
        return data[start:end]
    table=extent(data[32924:32958])
    pos=0
    result={}
    while pos<len(table):
        size=table[pos]
        if not size:
            pos=(pos//2048+1)*2048
            continue
        require(33<=size<=len(table)-pos, 'Truncated Saturn directory')
        ent=table[pos:pos+size]
        pos+=size
        name=ent[33:33+ent[32]].split(b';')[0].upper()
        if name in (b'POLYGON.BIN',b'APROG.BIN',b'TEX_PL.BIN'):
            require(name not in result, 'Duplicate Saturn data file')
            result[name]=extent(ent)
    require(len(result)==3, 'Expected the original Saturn edition')
    return (result[key] for key in (b'POLYGON.BIN',b'APROG.BIN',b'TEX_PL.BIN'))


def indices(blob, start, count):
    # The packed 4-bit stream uses a zero-initialized 4 KiB sliding history.
    out=bytearray(4096)
    while len(out)<4096+count//2:
        flags=blob[start]
        start+=1
        for bit in range(8):
            if flags & (1<<bit):
                out.append(blob[start])
                start+=1
            else:
                word=unpack_from('<H',blob,start)[0]
                require(word!=0,'Short texture stream')
                start+=2
                distance=4096-(word&4095)
                for _ in range(3+(word>>12)):
                    out.append(out[-distance])
            if len(out)>=4096+count//2:
                return [n for b in out[4096:4096+count//2] for n in (b>>4,b&15)]


def saturn(path, directory):
    poly,program,paint=saturn_files(path)
    # Two palettes on the EU disc start with the same pair of liveries.
    # Find the tested full table even if a regional build relocated it.
    # An unfamiliar table is usable only when all ten rows are unambiguous.
    require(len(paint)>=448, "Missing Saturn palettes")
    signature=paint[64:448]
    candidates=[]
    pos=program.find(signature)
    while pos>=0 and pos+1920<=len(program):
        block=program[pos:pos+1920]
        if hashlib.sha256(block).hexdigest()=="789dfd664ba3e9eeca68df7aa793b9e992aba7790bfc38eef4e8428a390b3306":
            candidates=[pos]
            break
        if len(set(block[k:k+192] for k in range(0,1920,192)))==10:
            candidates.append(pos)
        require(len(candidates)<64, "Invalid Saturn palettes")
        pos=program.find(signature,pos+1)
    require(len(candidates)==1, "Unrecognized Saturn palette layout")
    tables=candidates[0]
    coords=[(-x/65536,y/65536,-z/65536) for x,y,z in
            (unpack_from('>iii',poly,0x1e24+12*i) for i in range(142))]
    faces=[]
    slots={}
    for i in range(132):
        attr,tid,*idx=unpack_from('>6H',poly,0x24cc+24*i+12)
        flip_x,flip_y=bool(attr&128),bool(attr&64)
        slot=slots.setdefault((tid,bool(attr&16)),len(slots))
        verts=[(*coords[j], float(u^flip_x),float(v^flip_y))
               for j,(u,v) in zip(idx,((0,0),(1,0),(1,1),(0,1)))]
        rear=tid==10 and min(p[2] for p in verts)<-1.6 and min(p[0] for p in verts)<0<max(p[0] for p in verts)
        front=tid==10 and min(p[2] for p in verts)>0
        layer=PANE if rear else WINDSCREEN if front else DETAIL if attr&16 else BODY
        faces.append((layer,slot,verts))
    require(sum(layer==WINDSCREEN for layer,_,_ in faces)==3, 'Front glass not identified')
    require(sum(layer==PANE for layer,_,_ in faces)==1, 'Rear panel not identified')
    # Original tyre assemblies for the rotating preview, separate from live wheels.
    for z in (-1.40,1.412):
        for i in range(24):
            _,tid,*idx=unpack_from('>6H',poly,0x4050+40*12+i*24+12)
            def wheel(j,u,v):
                x,y,t=unpack_from('>iii',poly,0x4050+12*j)
                return x/65536,.37+y/65536,z-t/65536,float(u),float(v)
            slot=slots.setdefault((tid,tid==7),len(slots))
            faces.append((WHEEL,slot,[wheel(j,u,v) for j,(u,v) in zip(idx,((0,0),(1,0),(1,1),(0,1)))]))
    raw={k:indices(paint,pos,w*h) for k,(pos,w,h,pal) in SAT.items()}
    for variant in range(10):
        tiles=[]
        for tid,cutout in slots:
            _,w,h,pal=SAT[tid]
            if 2<=pal<=7:
                src,offset=program,tables+variant*192+(pal-2)*32
            else:
                src,offset=paint,32*pal
            colors=unpack_from('>16H',src,offset)
            lut=[bytes([*((component>>shift&31)*255//31 for shift in (0,5,10)),0 if cutout and not j else 255])
                 for j,component in enumerate(colors)]
            tiles.append((w,h,b''.join(lut[n] for n in raw[tid])))
        write(directory,variant+1,tiles,faces)


def dreamcast(path,directory,libs):
    sys.path[:0]=[str(ROOT/'extern/daytona-extended'),str(ROOT/'tools/dc_course_probe'),str(libs)]
    from dtools.dc import car,disc,pol,tex
    import pack_courses
    with tempfile.TemporaryDirectory() as tmp:
        if path.is_dir():  # developer fixture with only the ten car files and hub records
            read=lambda name:(path/name).read_bytes()
            program=bytes(car.HUBS_AT)+read('hubs.bin')
            return dc_build(directory,read,program,car,pol,tex)
        kind=pack_courses.disc_kind(path)
        if kind!='.cue':
            path={'.zip':pack_courses.unpack_zip,'.7z':pack_courses.unpack_us,'.chd':pack_courses.unpack_chd}[kind](path,Path(tmp))
        pack_courses.check_cue(path)
        with disc.DcDisc.open(path) as dc:
            dc_build(directory,dc.read,dc.read('1ST_READ.BIN'),car,pol,tex)


def dc_build(directory,read,program,car,pol,tex):
    for k in range(5):
        mf,tf=car.car_files(k,0)
        model=pol.decode_pol(read(mf))
        parts=car.car_parts(model)
        hubs=car.wheel_positions(program,k)
        tiles=[(1,1,bytes((38,43,54,255)))]
        material={-1:0}
        textures=tex.decode_tex(read(tf),model.textures)
        wanted=[parts.body,parts.lower,parts.inner,parts.trim,*parts.glass,parts.numbers[0],
                parts.wheels_left[0],parts.wheels_right[0]]
        groups={}
        for oi in wanted:
            for mesh in model.objects[oi].meshes:
                for strip in mesh.strips:
                    for v in strip.entries:
                        if isinstance(v,pol.Vertex): groups[id(v)]=mesh.texture
        faces=[]
        for a,b,c,index in pol.triangles(model):
            if index not in wanted:continue
            t=groups[id(a)]
            if t not in material:
                rgba=tex.to_rgba(textures[t])
                material[t]=len(tiles)
                h,w=rgba.shape[:2]
                tiles.append((w,h,rgba.tobytes()))
            wheel=index in (wanted[-2],wanted[-1])
            # The primary glass mesh includes side windows. Split out the entire
            # rear surface (including the Grasshopper's upper row) and the
            # swept front glass (including the Lightning's two outer corners).
            lo,hi=min(a.z,b.z,c.z),max(a.z,b.z,c.z)
            pane=index==parts.glass[0] and hi<-.70
            front=index==parts.glass[0] and lo>-.30 and hi>.15
            layer=(WHEEL if wheel else PANE if pane else WINDSCREEN if front else
                   DETAIL if index in (parts.trim,parts.numbers[0]) else
                   INNER if index==parts.inner else BODY)
            offsets=(hubs[0::2] if index==wanted[-2] else hubs[1::2]) if wheel else [(0,0,0)]
            for x,y,z in offsets:
                faces.append((layer,material[t],[(-(v.x+x),v.y+y,v.z+z,v.u,v.v) for v in (a,b,c)]))
        expected=((6,10),(20,12),(6,10),(10,12),(10,10))
        require(tuple(sum(layer==key for layer,_,_ in faces) for key in (PANE,WINDSCREEN))==expected[k],
                'Unexpected glass layout for car '+str(k))
        write(directory,11+k,tiles,faces)


def cce_disc(archive):
    from garage_disc import read_disc
    data=read_disc(archive)
    def extent(entry):
        start=int.from_bytes(entry[2:6],'little')*2048
        end=start+int.from_bytes(entry[10:14],'little')
        require(start<end<=len(data),'Out of range CCE data')
        return data[start:end]
    root=extent(data[32924:32958])
    needed={f'PLCAR{i:02d}.{ext}'.encode() for i in range(1,10) for ext in ('MDL','TEX')}
    pos=0
    found={}
    while pos<len(root):
        size=root[pos]
        if not size:
            pos=(pos//2048+1)*2048
            continue
        require(33<=size<=len(root)-pos,'Truncated CCE directory')
        ent=root[pos:pos+size]
        pos+=size
        name=ent[33:33+ent[32]].split(b';')[0].upper()
        if name in needed:
            require(name not in found,'Duplicate car')
            found[name]=extent(ent)
    require(set(found)==needed,'Incomplete CCE car collection')
    return found


def preview_tyres(tiles,faces):
    """Simple tyre and hub geometry for the menu. The game animates its own wheels."""
    dark=len(tiles)
    tiles.extend([(1,1,bytes(col)) for col in ((23,25,30,255),(158,164,173,255),(65,70,79,255))])
    for sign in (-1,1):
        for z in (-1.40,1.412):
            def rim(i,r,x):
                a=i*math.tau/24
                return (sign*x,.348+r*math.sin(a),z+r*math.cos(a),0.,0.)
            for i in range(24):
                a,b=rim(i,.348,.94),rim(i+1,.348,.94)
                c,d=rim(i,.216,.966),rim(i+1,.216,.966)
                e,f=rim(i,.182,.968),rim(i+1,.182,.968)
                h,l=rim(i,.057,.97),rim(i+1,.057,.97)
                faces.append((WHEEL,dark,[a,b,rim(i+1,.348,.725),rim(i,.348,.725)]))
                faces.append((WHEEL,dark,[a,b,d,c]))
                faces.append((WHEEL,dark+1,[c,d,f,e]))
                faces.append((WHEEL,dark+(1 if i%4==0 else 2),[e,f,l,h]))
                faces.append((WHEEL,dark+1,[h,l,rim(0,0,.97)]))


def cce_car(mdl,tex,number,section=44,atlas=None):
    # CCE uses a separate model directory and 16-colour lookup table per
    # texture. Entry 44 is the undamaged full-detail car. The other entries
    # include alternate damage states and distant meshes.
    n=unpack_from('>H',mdl)[0]
    require(1<=n<=80 and unpack_from('>I',mdl,len(mdl)-4)[0]==8,'Bad MDL count')
    entries=[unpack_from('>4H',mdl,8+i*8) for i in range(n)]
    base=32+max(e[1] for e in entries)*8
    end=len(mdl)-68
    sections=dict(unpack_from('>Ii',mdl,end+i*8) for i in range(8))
    root=end+sections.get(section,0)
    require(0<root<end,'Missing CCE body')
    nv,nf,vo,fo=unpack_from('>HHII',mdl,root)
    bonus=number==9
    crushed_bonus=bonus and section==41
    counts=(118,96) if crushed_bonus else (112,95) if bonus else (138,122)
    require((nv,nf)==counts and root+vo+nv*6<=end and root+fo<end,'Bad CCE vertex table')
    xyz=[(-x/1024,y/1024,-z/1024) for x,y,z in
         (unpack_from('>hhh',mdl,root+vo+i*6) for i in range(nv))]
    if not bonus and section!=44:
        # CCE raises all three alternate meshes by ~7 cm. Align the unchanged
        # chassis to the original tyres, preserving the bent parts of the roof.
        intact=end+sections[44]
        ref=unpack_from('>I',mdl,intact+4)[0]+intact
        shift=sorted(v[1]-unpack_from('>h',mdl,ref+i*6+2)[0]/1024
                     for i,v in enumerate(xyz))[nv//2]
        require(abs(shift)<.1,'Unexpected CCE chassis offset')
        xyz=[(x,y-shift,z) for x,y,z in xyz]
    tiles,slots=atlas if atlas is not None else ([],{})
    faces=[]
    def tex_slot(index):
        if index in slots:return slots[index]
        mode,pal,offset,size=entries[index]
        w,h=8*(size>>8),size&255
        require(0<w<=512 and h and mode in (0x14c8,0x1488),'Unsupported CCE tile')
        colors=unpack_from('>16H',tex,pal*8)
        lut=[bytes([*((v>>s&31)*255//31 for s in (0,5,10)),0 if mode==0x1488 and k==0 else 255])
             for k,v in enumerate(colors)]
        begin=base+offset*8
        require(begin+w*h//2<=len(tex)-20,'Incomplete CCE pixels')
        data=b''.join(lut[i] for byte in tex[begin:begin+w*h//2] for i in (byte>>4,byte&15))
        slots[index]=len(tiles)
        tiles.append((w,h,data))
        return slots[index]
    p=root+fo
    # The two sides share the same lettering. The right side is mirrored on
    # the original. Reverse its split wordmarks together, not letter by letter.
    decals={}
    for i in range(nf):
        flags,tid=unpack_from('>HH',mdl,p)
        k=3 if flags&1 else 4
        idx=unpack_from('>'+str(k)+'H',mdl,p+4)
        p+=4+2*k
        require(tid%8==0 and tid//8<n and all(v%16==0 and v//16<nv for v in idx),'Invalid CCE face')
        if (not bonus and i>=119) or (bonus and i==94):continue   # baked rear struts
        if not bonus and i in (46,84,98,44,60):
            decals[i]=len(faces)
        rear=i in ((95,) if crushed_bonus else (13,) if bonus else (9,33,69))
        front=i in ((89,90,91) if bonus else (40,49,102))
        layer=PANE if rear else WINDSCREEN if front else BODY
        flip_x=bool(flags&0x1000)
        flip_y=bool(flags&0x2000)
        if not bonus and i in (3,14,21,28,44,46,60,73,82,83,84,90,98):
            flip_x=not flip_x
        uv=[(0,0),(1,0),(1,1),(0,1)]
        if k==3:
            corner=(flags>>9)&3
            uv.pop(corner)
        vs=[(*xyz[v//16],float(u^flip_x),float(w^flip_y)) for v,(u,w) in zip(idx,uv)]
        if rear:require(max(a[2] for a in vs)<-1,'Unexpected CCE rear glass')
        if front:require(min(a[2] for a in vs)>.1,'Unexpected CCE front glass')
        faces.append((layer,tex_slot(tid//8),vs))
    if not bonus:
        words={1:(98,44,60), 2:(46,84,98), 3:(46,84), 4:(46,84,98),
               5:(44,60), 6:(44,60), 7:(44,60), 8:(84,98,44)}
        strip=[decals[i] for i in words[number]]
        for i,tid in zip(strip,[faces[idx][1] for idx in reversed(strip)]):
            faces[i]=(BODY,tid,faces[i][2])
    if section==44:preview_tyres(tiles,faces)
    return tiles,faces


def cce_pack(mdl,tex,number):
    atlas=([],{})
    tiles,base=cce_car(mdl,tex,number,44,atlas)
    damage=[cce_car(mdl,tex,number,s,atlas)[1] for s in (41,42,43)]
    return tiles,base,damage


def championship(path,directory):
    disc=cce_disc(path)
    packs=[cce_pack(disc[f'PLCAR{i:02d}.MDL'.encode()],disc[f'PLCAR{i:02d}.TEX'.encode()],i)
           for i in range(1,10)]
    for i,pack_data in enumerate(packs):
        write(directory,16+i,*pack_data)



if __name__=='__main__':
    arg=argparse.ArgumentParser(description=__doc__)
    arg.add_argument('--saturn',type=Path)
    arg.add_argument('--dreamcast',type=Path)
    arg.add_argument('--out',type=Path,required=True)
    arg.add_argument('--libs',type=Path,default=ROOT/'build-garage/converter-python-2.5.5')
    arg.add_argument('--championship',type=Path)
    opts=arg.parse_args()
    sys.path.insert(0,str(ROOT/'scripts'))
    if opts.championship:championship(opts.championship,opts.out)
    if opts.saturn:saturn(opts.saturn,opts.out)
    if opts.dreamcast:dreamcast(opts.dreamcast,opts.out,opts.libs)
