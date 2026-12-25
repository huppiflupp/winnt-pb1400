#!/usr/bin/env python3
"""pe.py exports FILE | def FILE NAME : list exports of a PE file / write a .def for an import library"""
import struct,sys
def exports(p):
    d=open(p,'rb').read(); pe=struct.unpack_from('<I',d,0x3c)[0]; n=struct.unpack_from('<H',d,pe+6)[0]; os_=struct.unpack_from('<H',d,pe+20)[0]
    ex=struct.unpack_from('<I',d,pe+24+96)[0]; s=pe+24+os_
    secs=[struct.unpack_from('<IIII',d,s+40*i+8) for i in range(n)]
    def off(r):
        for vs,va,rs,ro in secs:
            if va<=r<va+max(vs,rs): return r-va+ro
        raise ValueError(hex(r))
    def st(r): o=off(r); return d[o:d.index(b'\0',o)].decode()
    e=off(ex); base,nf,nn,af,an,ao=struct.unpack_from('<IIIIII',d,e+16)
    return st(struct.unpack_from('<I',d,e+12)[0]),[(st(struct.unpack_from('<I',d,off(an)+4*i)[0]),struct.unpack_from('<I',d,off(af)+4*struct.unpack_from('<H',d,off(ao)+2*i)[0])[0]) for i in range(nn)]
if __name__=='__main__':
    dll,x=exports(sys.argv[2])
    if sys.argv[1]=='exports':
        for n,a in x: print('%08x %s'%(a,n))
    else:
        print('LIBRARY %s\nEXPORTS'%dll); [print('  '+n) for n,a in x]
