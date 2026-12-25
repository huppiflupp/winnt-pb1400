"""rsrc.py OUT.res: RCDATA 1 of a display driver. user32 reads window metrics from it (csrss crashes without it)"""
import struct,sys
d=struct.pack('<9H',17,17,2,2,1,1,0,1,1)	# scroll thumb height, width, icon and cursor compression x/y, kanji window height, border width x/y
def r(t,n,b): h=struct.pack('<HHHH',0xffff,t,0xffff,n)+struct.pack('<IHHII',0,0x30 if t else 0,0x409 if t else 0,0,0); return struct.pack('<II',len(b),8+len(h))+h+b+b'\0'*(-len(b)%4)
open(sys.argv[1],'wb').write(r(0,0,b'')+r(10,1,d))
