// 64-bit helpers the compiler expects from libgcc (no little-endian PowerPC libgcc at hand).
typedef unsigned long long u64; typedef unsigned int u32; typedef long long s64;
u64 __udivmoddi4(u64 n, u64 d, u64 *r) {
	u64 q = 0, m = 0;
	if (!(n >> 32) && !(d >> 32) && d) { if (r) *r = (u32)n % (u32)d; return (u32)n / (u32)d; }
	for (int i = 63; i >= 0; i--) {
		u32 hi = m >> 63;
		m = (m << 1) | ((i >= 32 ? (u32)(n >> 32) >> (i - 32) : (u32)n >> i) & 1);
		if (hi || m >= d) { m -= d; q |= i >= 32 ? (u64)(1u << (i - 32)) << 32 : 1u << i; }
	}
	if (r) *r = m;
	return q;
}
u64 __udivdi3(u64 a, u64 b) { return __udivmoddi4(a, b, 0); }
u64 __umoddi3(u64 a, u64 b) { u64 r; __udivmoddi4(a, b, &r); return r; }
s64 __divdi3(s64 a, s64 b) { u64 q = __udivmoddi4(a < 0 ? -a : a, b < 0 ? -b : b, 0); return (a < 0) != (b < 0) ? -q : q; }
s64 __moddi3(s64 a, s64 b) { u64 r; __udivmoddi4(a < 0 ? -a : a, b < 0 ? -b : b, &r); return a < 0 ? -r : r; }
union h { u64 v; struct { u32 lo, hi; } w; };
u64 __ashldi3(u64 a, int n) { union h x = { a }; if (n >= 32) { x.w.hi = x.w.lo << (n - 32); x.w.lo = 0; } else if (n) { x.w.hi = x.w.hi << n | x.w.lo >> (32 - n); x.w.lo <<= n; } return x.v; }
u64 __lshrdi3(u64 a, int n) { union h x = { a }; if (n >= 32) { x.w.lo = x.w.hi >> (n - 32); x.w.hi = 0; } else if (n) { x.w.lo = x.w.lo >> n | x.w.hi << (32 - n); x.w.hi >>= n; } return x.v; }
s64 __ashrdi3(s64 a, int n) { union h x = { a }; if (n >= 32) { x.w.lo = (int)x.w.hi >> (n - 32); x.w.hi = (int)x.w.hi >> 31; } else if (n) { x.w.lo = x.w.lo >> n | x.w.hi << (32 - n); x.w.hi = (int)x.w.hi >> n; } return x.v; }
