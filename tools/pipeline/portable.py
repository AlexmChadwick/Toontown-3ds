"""Small vector maths for baked bytes, without BLAS or LAPACK.

np.dot, @, np.linalg.inv / solve / det and np.linalg.norm of a plain vector call
OpenBLAS, which picks a kernel for the CPU at run time: the last bit can differ between
processors, and with it an atlas tile size or a texel. np.linalg.norm with an axis does not.
"""
import math


def dot(a, b):
    total = float(a[0]) * float(b[0])
    for x, y in zip(a[1:], b[1:]):
        total += float(x) * float(y)
    return total


def length(v):
    return math.sqrt(dot(v, v))


def solve2(a, b, c, d, x, y):
    """(u, v) with [[a, b], [c, d]] (u, v) = (x, y); the caller checks the determinant."""
    det = a * d - b * c
    return (x * d - b * y) / det, (a * y - x * c) / det


def world_per_uv(tri):
    """World units per UV unit along u and v of a triangle (rows x, y, z, u, v, ...),
    or None when its UVs are flat."""
    a, b, c = ([float(k) for k in row[:5]] for row in tri)
    e = [(b[k] - a[k], c[k] - a[k]) for k in range(5)]
    (d00, d01), (d10, d11) = e[3], e[4]
    det = d00 * d11 - d01 * d10
    if abs(det) < 1e-9:
        return None
    return (length([(p * d11 - q * d10) / det for p, q in e[:3]]),
            length([(q * d00 - p * d01) / det for p, q in e[:3]]))
