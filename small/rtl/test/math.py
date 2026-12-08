"""Compare enabled-clock pipeline outputs with an independent NumPy reference."""
from pathlib import Path
import subprocess
import sys
import numpy as np

test_dir = Path(__file__).resolve().parent
out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
rng = np.random.default_rng(1760)
n = 4096
# Exercise cancellation, tie cases, exponent extremes and ordinary model values.
def samples(dtype):
    exponent = 127 if dtype == np.float32 else 1023
    a = np.ldexp(rng.uniform(-1, 1, n), rng.integers(-exponent+2, exponent, n)).astype(dtype)
    a[:16] = [0., -0., 1., -1., 2., -2., .5, -.5, 127, -127, 32, 65504, np.inf, -np.inf, np.nan, 1e-6]
    return a

def bits(a):
    return a.view({2: np.uint16, 4: np.uint32, 8: np.uint64}[a.itemsize])

def flush(a):
    return np.where(np.abs(a) < np.finfo(a.dtype).tiny, np.copysign(a.dtype.type(0), a), a)

a = samples(np.float32)
b = np.roll(a, 1)
b[16::7] = -a[16::7]
a[17::8] = rng.uniform(-90, 89, len(a[17::8]))
d = samples(np.float64)
e = np.roll(d, 1)
d[16::7] = -e[16::7]
integer = rng.integers(0, 2**32, n, dtype=np.uint32)
half = rng.integers(0, 65536, n, dtype=np.uint16)
op = np.resize(np.array([1, 2, 3, 4, 5, 6, 8], dtype=np.uint8), n)
raw_a, raw_b, raw_d, raw_e = a, b, d, e
a, b, d, e = map(flush, (a, b, d, e))
ordered = ~(np.isnan(a) | np.isnan(b))
cmp = np.select([op==i for i in (1,2,3,4,5,6,8)],
                [a==b, a>b, a>=b, a<b, a<=b, (a!=b)&ordered, ~ordered])
with np.errstate(all='ignore'):
    outputs = [
        (7, flush(a+b)), (7, flush(a-b)), (4, flush(a*b)), (15, flush(a/b)),
        (15, flush(np.sqrt(a))), (12, flush(np.exp(a.astype(np.float64)).astype(np.float32))),
        (8, flush(d+e)), (9, flush(d*e)), (1, flush(d.astype(np.float32))),
        (1,a.astype(np.float64)), (1,flush(a.astype(np.float16))),
        (1,flush(half.view(np.float16)).astype(np.float32)),
        (5,integer.view(np.int32).astype(np.float32)), (5,integer.astype(np.float32)),
    ]
with (out/'math.hex').open('w') as f:
    for i in range(n):
        row=[bits(raw_a)[i],bits(raw_b)[i],bits(raw_d)[i],bits(raw_e)[i],integer[i],half[i],op[i]]
        row.extend(bits(v)[i] for _,v in outputs)
        row.append(int(cmp[i]))
        print(' '.join(format(int(x),'x') for x in row),file=f)

sources=sorted((test_dir.parent/'math').glob('*.sv'))
subprocess.run(['iverilog','-g2012','-s','test_math','-o',str(out/'math.vvp'),*sources,test_dir/'math_tb.sv'],check=True)
subprocess.run(['vvp','math.vvp'],cwd=out,check=True)
