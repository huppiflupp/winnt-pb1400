"""filter for gcc output: let the function table entry name the end of the prologue, so that NT can unwind the stack"""
import sys,re
L=sys.stdin.read().split('\n'); cur=None; body={}
for i,l in enumerate(L):
    m=re.match(r'^(\.\.[\w$]+):$',l)
    if m: cur=m[1]; continue
    if cur and cur not in body and re.match(r'^\s*stwu 1,-\d+\(1\)$',l): body[cur]=i
    if cur and l.strip()=='blr' : pass
ins={i:n for n,i in body.items()}; o=[]; f=None; k=0
for i,l in enumerate(L):
    m=re.match(r'^\s*\.long (\.\.[\w$]+)$',l)
    if m and m[1] in body and k: 
        k-=1
        if k==0: l=' .long %s.body'%m[1]
    if l.strip()=='.pdata': k=2
    o.append(l)
    if i in ins: o.append(ins[i]+'.body:')
print('\n'.join(o))
