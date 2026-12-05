"""Require identical geometry/alpha and at most two RGB levels of cache error."""
from array import array
from pathlib import Path
import sys

a,b=(Path(name).read_bytes() for name in sys.argv[1:])
assert len(a)==len(b)==960*720*4
left,right=array('I'),array('I');left.frombytes(a);right.frombytes(b)
if sys.byteorder!='little':left.byteswap();right.byteswap()
changed=0
for i,(x,y) in enumerate(zip(left,right)):
    assert x>>24==y>>24,('alpha',i)
    assert all(abs((x>>shift&255)-(y>>shift&255))<=2 for shift in (0,8,16)),('RGB bound/geometry',i,hex(x),hex(y))
    changed+=x!=y
print(f'Frame geometry and alpha preserved; {changed} pixels differ within the background RGB bound.')
