#!/usr/bin/env python3
"""Writes src/fx/hs_eq2_filters.h: the HS Para EQ pass-filter section tables.

Every number comes from textbook analog low-pass prototypes, nothing else:

  0 CUSTOM Q     Butterworth; hs_eq2.c scales the last (highest-Q) stage by the band's Q
  1 CRITICAL     n coincident real poles (critically damped, every stage Q 0.5)
  2 BESSEL       roots of the reverse Bessel polynomial
  3 GAUSSIAN     Taylor-series Gaussian: |H(jw)|^-2 = sum_k (w^2 ln 2)^k / k!, k <= n
  4 BUTTERWORTH  poles evenly spaced on the unit circle
  5 CHEBYSHEV    type I, 0.1 dB passband ripple

Each prototype has unity DC gain and is rescaled so it is exactly 3 dB down at w = 1.
hs_eq2.c applies it in the bilinear-prewarped domain (w = tan(pi f / rate)), so the
digital filter is 3 dB down at the band frequency. The high-pass uses the standard
s -> 1/s transform: the same Q, the reciprocal frequency (hs_eq2.c divides by it).

Tables, as before:
  eq_single[mode][family][n]        frequency scale of the real pole (odd n), else 1
  eq_pair[mode][family][n][j]       {frequency scale, Q} of second-order stage j,
                                    ordered by rising Q; unused slots are 0
  mode 0 = high-pass, 1 = low-pass (identical: the transform happens in hs_eq2.c)
  n = 0..8 is the slope setting, 6 dB/oct per order.

Regenerate: python3 src/fx/tools/gen_eq_curves.py > src/fx/hs_eq2_filters.h
Standard library only.
"""
import cmath
import math

FAMILIES = 6
ORDERS = 9          # slope setting 0..8
PAIRS = 4
CHEBYSHEV_RIPPLE_DB = 0.1


def poly_roots(c):
    """Roots of sum c[k] s^k (c[-1] != 0) by Durand-Kerner, then Newton polish."""
    n = len(c) - 1
    lead = c[-1]
    a = [x / lead for x in c]

    def p(s):
        v = 0j
        for x in reversed(a):
            v = v * s + x
        return v

    def dp(s):
        v = 0j
        for k in range(n, 0, -1):
            v = v * s + k * a[k]
        return v

    r = [(0.4 + 0.9j) ** k for k in range(n)]
    for _ in range(2000):
        moved = 0.0
        for i in range(n):
            d = 1 + 0j
            for j in range(n):
                if i != j:
                    d *= r[i] - r[j]
            step = p(r[i]) / d
            r[i] -= step
            moved = max(moved, abs(step))
        if moved < 1e-15:
            break
    for i in range(n):
        for _ in range(5):
            d = dp(r[i])
            if d != 0:
                r[i] -= p(r[i]) / d
    return r


def lhp(roots):
    return [z for z in roots if z.real < 0]


def butterworth(n):
    return [cmath.exp(1j * math.pi * (2 * k + n + 1) / (2 * n)) for k in range(n)]


def bessel(n):
    c = [math.factorial(2 * n - k) / (2 ** (n - k) * math.factorial(k) * math.factorial(n - k))
         for k in range(n + 1)]
    return poly_roots(c)


def gaussian(n):
    # D(s)D(-s) = sum_k (-s^2 ln2)^k / k!, a polynomial in s of degree 2n
    c = [0.0] * (2 * n + 1)
    for k in range(n + 1):
        c[2 * k] = (-math.log(2)) ** k / math.factorial(k)
    return lhp(poly_roots(c))


def chebyshev(n):
    eps = math.sqrt(10 ** (CHEBYSHEV_RIPPLE_DB / 10) - 1)
    v = math.asinh(1 / eps) / n
    out = []
    for k in range(1, n + 1):
        t = (2 * k - 1) * math.pi / (2 * n)
        out.append(complex(-math.sinh(v) * math.sin(t), math.cosh(v) * math.cos(t)))
    return out


def critical(n):
    # n equal real poles at -1: (1/(1+w^2))^(n/2) = 1/2 is then fixed by the rescale below
    return [complex(-1, 0)] * n


def power(poles, w):
    """|H(jw)|^2 of the unity-DC all-pole prototype."""
    h = 1 + 0j
    for p in poles:
        h *= -p / (1j * w - p)
    return abs(h) ** 2


def three_db(poles):
    """The w > passband where |H|^2 falls through 1/2 (past any ripple)."""
    lo, hi = 1e-3, 1e3
    if power(poles, lo) < 0.5:
        raise ValueError("prototype is already 3 dB down at DC")
    # walk down from hi so Chebyshev ripple below w = 1 cannot catch the bisection
    while power(poles, hi) > 0.5:
        hi *= 2
    lo = hi
    while power(poles, lo) < 0.5:
        lo /= 1.25
    for _ in range(200):
        mid = math.sqrt(lo * hi)
        if power(poles, mid) > 0.5:
            lo = mid
        else:
            hi = mid
    return math.sqrt(lo * hi)


DESIGNS = [butterworth, critical, bessel, gaussian, butterworth, chebyshev]


def sections(family, n):
    poles = DESIGNS[family](n)
    assert len(poles) == n and all(p.real < 0 for p in poles), (family, n)
    w3 = three_db(poles)
    poles = [p / w3 for p in poles]
    single = 1.0
    pairs = []
    real = [p for p in poles if abs(p.imag) < 1e-9 * abs(p)]
    upper = [p for p in poles if p.imag >= 1e-9 * abs(p)]
    if family == 1:                 # coincident real poles: pair them as Q 0.5 stages
        real, upper = real[:n % 2], [complex(p.real, 0) for p in real[n % 2::2]]
    assert len(real) == n % 2 and len(real) + 2 * len(upper) == n, (family, n)
    if real:
        single = -real[0].real
    for p in upper:
        w0 = abs(p)
        pairs.append((w0, w0 / (-2 * p.real)))
    pairs.sort(key=lambda s: s[1])
    return single, pairs


def check(family, n, single, pairs):
    """The cascade as hs_eq2.c builds it must be 3 dB down at w = 1."""
    h = 1 + 0j
    s = 1j
    if n % 2:
        h *= single / (s + single)
    for w0, q in pairs:
        h *= w0 * w0 / (s * s + s * w0 / q + w0 * w0)
    assert abs(20 * math.log10(abs(h)) + 3.0103) < 1e-6, (family, n)


def fmt(x):
    return f"{x:.7f}f"


def main():
    single = [[[0.0] * ORDERS for _ in range(FAMILIES)] for _ in range(2)]
    pair = [[[[(0.0, 0.0)] * PAIRS for _ in range(ORDERS)] for _ in range(FAMILIES)] for _ in range(2)]
    for family in range(FAMILIES):
        for n in range(1, ORDERS):
            s, ps = sections(family, n)
            check(family, n, s, ps)
            for mode in range(2):
                single[mode][family][n] = s
                for j, sec in enumerate(ps):
                    pair[mode][family][n][j] = sec
    print("/* Generated by src/fx/tools/gen_eq_curves.py from textbook analog prototypes")
    print("   (Butterworth, critical, Bessel, Gaussian, Chebyshev I 0.1 dB), -3 dB at the band")
    print("   frequency. Do not edit: change the script and regenerate. */")
    rows = ",".join("{" + ",".join("{" + ",".join(fmt(x) for x in fam) + "}" for fam in m) + "}"
                    for m in single)
    print(f"static const float eq_single[2][{FAMILIES}][{ORDERS}] = {{{rows}}};")
    rows = ",".join(
        "{" + ",".join(
            "{" + ",".join(
                "{" + ",".join("{" + fmt(a) + "," + fmt(b) + "}" for a, b in order) + "}"
                for order in fam) + "}"
            for fam in m) + "}"
        for m in pair)
    print(f"static const float eq_pair[2][{FAMILIES}][{ORDERS}][{PAIRS}][2] = {{{rows}}};")


if __name__ == "__main__":
    main()
