"""sif.py IN OUT: add the PowerBook 1400 to TXTSETUP.SIF"""
import sys
L=open(sys.argv[1],encoding='latin1').read().replace('\r','').split('\n')
add={'[Map.Computer]':['pb1400_up = "PowerBook 1400"'],'[hal]':['pb1400_up = hal1400.dll, ,hal.dll'],'[Hal.Load]':['pb1400_up = hal1400.dll'],
 '[Computer]':['pb1400_up = "Apple PowerBook 1400",files.none'],'[SourceDisksFiles.ppc]':['hal1400.dll = 1,,,,,,_x,1,3'],
 '[Map.Display]':['psidisp = FRAME_BUF'],'[Map.SCSI]':['atapi = MIO_IDE']}
o=[]
for l in L:
    if l.startswith('psidisp  = "FirePower'): l='psidisp  = "Apple PowerBook 1400 (ECSC)",files.video'
    o.append(l)
    if l.strip() in add: o+=add.pop(l.strip())
assert not add, add
open(sys.argv[2],'w',encoding='latin1',newline='').write('\r\n'.join(o))
