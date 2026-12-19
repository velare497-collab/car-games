import struct, sys
class Blend:
    def __init__(self, path):
        d = open(path,'rb').read(); self.d = d
        assert d[:7]==b'BLENDER'
        self.ptr = 8 if d[7:8]==b'-' else 4
        assert d[8:9]==b'v'
        self.version = d[9:12].decode()
        pos = 12; self.blocks=[]; self.by_addr={}
        hs = 16+self.ptr
        while True:
            code = d[pos:pos+4]; size,=struct.unpack_from('<i',d,pos+4)
            old,=struct.unpack_from('<Q',d,pos+8)
            sn,nr = struct.unpack_from('<ii',d,pos+8+self.ptr)
            b = dict(code=code.rstrip(b'\0').decode(), size=size, old=old, sn=sn, nr=nr, off=pos+hs)
            self.blocks.append(b)
            if old: self.by_addr.setdefault(old,[]).append(b)
            pos += hs+size
            if code==b'ENDB': break
        self.parse_dna()
    def parse_dna(self):
        d=self.d
        b=[x for x in self.blocks if x['code']=='DNA1'][0]; p=b['off']
        assert d[p:p+4]==b'SDNA'; p+=4
        assert d[p:p+4]==b'NAME'; n,=struct.unpack_from('<i',d,p+4); p+=8
        names=[]
        for _ in range(n):
            e=d.index(b'\0',p); names.append(d[p:e].decode()); p=e+1
        p=(p+3)&~3
        assert d[p:p+4]==b'TYPE'; n,=struct.unpack_from('<i',d,p+4); p+=8
        types=[]
        for _ in range(n):
            e=d.index(b'\0',p); types.append(d[p:e].decode()); p=e+1
        p=(p+3)&~3
        assert d[p:p+4]==b'TLEN'; p+=4
        tlen=list(struct.unpack_from('<%dh'%len(types),d,p)); p+=2*len(types); p=(p+3)&~3
        assert d[p:p+4]==b'STRC'; n,=struct.unpack_from('<i',d,p+4); p+=8
        structs=[]
        for _ in range(n):
            t,nf=struct.unpack_from('<hh',d,p); p+=4
            f=[]
            for _ in range(nf):
                ft,fn=struct.unpack_from('<hh',d,p); p+=4; f.append((ft,fn))
            structs.append((t,f))
        self.names,self.types,self.tlen,self.structs=names,types,tlen,structs
        self.sidx={types[t]:i for i,(t,f) in enumerate(structs)}
        # layouts
        self.layout={}
        P=self.ptr
        def fsize(ft,fn):
            nm=self.names[fn]
            cnt=1
            import re
            for m in re.findall(r'\[(\d+)\]',nm): cnt*=int(m)
            if nm.startswith('*') or nm.startswith('(*'): return P*cnt
            return tlen[ft]*cnt
        for i,(t,f) in enumerate(structs):
            off=0; fields={}
            for ft,fn in f:
                nm=self.names[fn]; sz=fsize(ft,fn)
                # alignment: pointers 8
                clean=nm.lstrip('*').split('[')[0].replace('(*','').replace(')','')
                fields[clean]=(off,self.types[ft],nm,sz)
                off+=sz
            self.layout[self.types[t]]=(off,fields)
    def read(self, block_or_addr, struct_name=None, index=0):
        b = block_or_addr if isinstance(block_or_addr,dict) else self.by_addr[block_or_addr][0]
        return b
    def field(self, base, sname, fname):
        off,fields=self.layout[sname]; o,t,nm,sz=fields[fname]
        return base+o,t,nm,sz
    def u64(self,p): return struct.unpack_from('<Q',self.d,p)[0]
    def i32(self,p): return struct.unpack_from('<i',self.d,p)[0]
    def cstr(self,p,n=64):
        return self.d[p:p+n].split(b'\0')[0].decode('latin1')
if __name__=='__main__':
    B=Blend(sys.argv[1]); print('version',B.version,'blocks',len(B.blocks))
    from collections import Counter
    print(Counter(b['code'] for b in B.blocks).most_common(30))

import numpy as np
def id_name(B,b): return B.cstr(b['off']+B.layout['ID'][1]['name'][0])[2:]
def get_ptr_block(B,addr):
    if not addr: return None
    return B.by_addr[addr][0]
def load_scene(B):
    objs={}
    mesh_blocks={id_name(B,b):b for b in B.blocks if b['code']=='ME'}
    mats={b['old']:id_name(B,b) for b in B.blocks if b['code']=='MA'}
    out=[]
    for b in B.blocks:
        if b['code']!='OB': continue
        p=b['off']; L=B.layout['Object'][1]
        name=id_name(B,b)
        mat=np.frombuffer(B.d,dtype='<f4',count=16,offset=p+L['obmat'][0]).reshape(4,4).copy()
        parent=B.u64(p+L['parent'][0]); data=B.u64(p+L['data'][0]); typ=struct.unpack_from('<h',B.d,p+L['type'][0])[0]
        out.append(dict(name=name,obmat=mat,parent=parent,data=data,type=typ,old=b['old'],blk=b))
    return out,mats
def load_mesh(B,mblk):
    p=mblk['off']; L=B.layout['Mesh'][1]
    totvert=B.i32(p+L['totvert'][0]); totpoly=B.i32(p+L['totpoly'][0]); totloop=B.i32(p+L['totloop'][0])
    if totvert==0 or not B.u64(p+L['mvert'][0]): return None
    mv=get_ptr_block(B,B.u64(p+L['mvert'][0])); mp=get_ptr_block(B,B.u64(p+L['mpoly'][0])); ml=get_ptr_block(B,B.u64(p+L['mloop'][0]))
    vt=np.frombuffer(B.d,dtype=np.dtype([('co','<f4',3),('no','<i2',3),('flag','u1'),('bw','u1')]),count=totvert,offset=mv['off'])
    po=np.frombuffer(B.d,dtype=np.dtype([('ls','<i4'),('nl','<i4'),('mat','<i2'),('flag','u1'),('pad','u1')]),count=totpoly,offset=mp['off'])
    lo=np.frombuffer(B.d,dtype=np.dtype([('v','<u4'),('e','<u4')]),count=totloop,offset=ml['off'])
    # uv layer
    cd=p+L['ldata'][0]; CL=B.layout['CustomData'][1]
    layers_ptr=B.u64(cd+CL['layers'][0]); totlayer=B.i32(cd+CL['totlayer'][0])
    uv=None; layers=[]
    if layers_ptr:
        lb=get_ptr_block(B,layers_ptr); LL=B.layout['CustomDataLayer'][1]; ls=B.layout['CustomDataLayer'][0]
        for i in range(totlayer):
            q=lb['off']+i*ls
            ty=B.i32(q+LL['type'][0]); nm=B.cstr(q+LL['name'][0]); dp=B.u64(q+LL['data'][0])
            layers.append((ty,nm))
            if ty==16 and uv is None and dp:
                ub=get_ptr_block(B,dp)
                uv=np.frombuffer(B.d,dtype=np.dtype([('uv','<f4',2),('flag','<i4')]),count=totloop,offset=ub['off'])['uv']
    matp=B.u64(p+L['mat'][0]); mats=[]
    totcol=struct.unpack_from('<h',B.d,p+L['totcol'][0])[0]
    if matp and totcol:
        mb=get_ptr_block(B,matp)
        mats=[B.u64(mb['off']+8*i) for i in range(totcol)]
    return dict(vt=vt['co'].copy(),po=po,lo=lo,uv=uv,layers=layers,mats=mats)
