// fdlibm's sin and cos (as world/gnome/sine and cosine), for the comparisons: JavaScript's Math.sin is not specified (V8 uses glibc's)
const dv = new DataView(new ArrayBuffer(8));
const hi = x => { dv.setFloat64(0, x); return dv.getInt32(0); };
const mk = (h, l) => { dv.setInt32(0, h); dv.setInt32(4, l); return dv.getFloat64(0); };
const S1=-1.66666666666666324348e-01,S2=8.33333333332248946124e-03,S3=-1.98412698298579493134e-04,S4=2.75573137070700676789e-06,S5=-2.50507602534068634195e-08,S6=1.58969099521155010221e-10;
const C1=4.16666666666666019037e-02,C2=-1.38888888888741095749e-03,C3=2.48015872894767294178e-05,C4=-2.75573143513906633035e-07,C5=2.08757232129817482790e-09,C6=-1.13596475577881948265e-11;
const ksin=(x,y,iy)=>{const ix=hi(x)&0x7fffffff; if(ix<0x3e400000&&Math.trunc(x)===0)return x; const z=x*x,v=z*x,r=S2+z*(S3+z*(S4+z*(S5+z*S6))); return iy===0?x+v*(S1+z*r):x-((z*(0.5*y-v*r)-y)-v*S1);};
const kcos=(x,y)=>{const ix=hi(x)&0x7fffffff; if(ix<0x3e400000&&Math.trunc(x)===0)return 1; const z=x*x,r=z*(C1+z*(C2+z*(C3+z*(C4+z*(C5+z*C6)))));
  if(ix<0x3FD33333)return 1-(0.5*z-(z*r-x*y)); const qx=ix>0x3fe90000?0.28125:mk(ix-0x00200000,0); const hz=0.5*z-qx,a=1-qx; return a-(hz-(z*r-x*y));};
const invpio2=6.36619772367581382433e-01,p1=1.57079632673412561417e+00,p1t=6.07710050650619224932e-11,p2=6.07710050630396597660e-11,p2t=2.02226624879595063154e-21,p3=2.02226624871116645580e-21,p3t=8.47842766036889956997e-32;
const rem=x=>{const hx=hi(x),ix=hx&0x7fffffff;
  if(ix<0x4002d97c){ if(hx>0){let z=x-p1; if(ix!==0x3ff921fb){const y0=z-p1t;return[1,y0,(z-y0)-p1t];} z-=p2; const y0=z-p2t; return[1,y0,(z-y0)-p2t];}
    let z=x+p1; if(ix!==0x3ff921fb){const y0=z+p1t;return[-1,y0,(z-y0)+p1t];} z+=p2; const y0=z+p2t; return[-1,y0,(z-y0)+p2t]; }
  const t0=Math.abs(x), n=Math.trunc(t0*invpio2+0.5), fn=n; let r=t0-fn*p1, w=fn*p1t; const j=ix>>20; let y0=r-w; let i=j-((hi(y0)>>20)&0x7ff);
  if(i>16){let t=r; w=fn*p2; r=t-w; w=fn*p2t-((t-r)-w); y0=r-w; i=j-((hi(y0)>>20)&0x7ff); if(i>49){t=r; w=fn*p3; r=t-w; w=fn*p3t-((t-r)-w); y0=r-w;}}
  const y1=(r-y0)-w; return hx<0?[-n,-y0,-y1]:[n,y0,y1];};
export const sin=x=>{const ix=hi(x)&0x7fffffff; if(ix<=0x3fe921fb)return ksin(x,0,0); const [n,a,b]=rem(x); switch(n&3){case 0:return ksin(a,b,1);case 1:return kcos(a,b);case 2:return -ksin(a,b,1);default:return -kcos(a,b);}};
export const cos=x=>{const ix=hi(x)&0x7fffffff; if(ix<=0x3fe921fb)return kcos(x,0); const [n,a,b]=rem(x); switch(n&3){case 0:return kcos(a,b);case 1:return -ksin(a,b,1);case 2:return -kcos(a,b);default:return ksin(a,b,1);}};
const atanhi = [4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01, 1.57079632679489655800e+00];
const atanlo = [2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17, 6.12323399573676603587e-17];
const aT = [3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01, -1.11111104054623557880e-01, 9.09088713343650656196e-02,
  -7.69187620504482999495e-02, 6.66107313738753120669e-02, -5.83357013379057348645e-02, 4.97687799461593236017e-02, -3.65315727442169155270e-02, 1.62858201153657823623e-02];
export const atan = x0 => {
  const hx = hi(x0), ix = hx & 0x7fffffff; let x = x0, id;
  if (ix >= 0x44100000) return x !== x ? x : hx > 0 ? atanhi[3] + atanlo[3] : -atanhi[3] - atanlo[3];
  if (ix < 0x3fdc0000) { if (ix < 0x3e400000) return x; id = -1; }
  else { x = Math.abs(x);
    if (ix < 0x3ff30000) { if (ix < 0x3fe60000) { id = 0; x = (2.0 * x - 1.0) / (2.0 + x); } else { id = 1; x = (x - 1.0) / (x + 1.0); } }
    else if (ix < 0x40038000) { id = 2; x = (x - 1.5) / (1.0 + 1.5 * x); } else { id = 3; x = -1.0 / x; } }
  const z = x * x, w = z * z;
  const s1 = z * (aT[0] + w * (aT[2] + w * (aT[4] + w * (aT[6] + w * (aT[8] + w * aT[10])))));
  const s2 = w * (aT[1] + w * (aT[3] + w * (aT[5] + w * (aT[7] + w * aT[9]))));
  if (id < 0) return x - x * (s1 + s2);
  const r = atanhi[id] - ((x * (s1 + s2) - atanlo[id]) - x);
  return hx < 0 ? -r : r;
};
// fdlibm's pow (e_pow.c; equal to Java's StrictMath.pow on 1.2 million cases, and JavaScript's answers for 1 and -1 to an infinite or NaN
// power, NaN. V8's Math.pow is the platform's own pow, on macOS not fdlibm's: they differ in the last bit about one time in eleven): x^y, the log of |x| to base 2 in two pieces, times y in two pieces,
// then 2 to that. Words as fdlibm reads and writes them (hi, lo, mk)
const lo = x => { dv.setFloat64(0, x); return dv.getInt32(4); };
const withLo0 = x => mk(hi(x), 0);
const bp = [1.0, 1.5], dp_h = [0.0, 5.84962487220764160156e-01], dp_l = [0.0, 1.35003920212974897128e-08];
const two53 = 9007199254740992.0, huge = 1.0e300, tiny = 1.0e-300;
const L1 = 5.99999999999994648725e-01, L2 = 4.28571428578550184252e-01, L3 = 3.33333329818377432918e-01, L4 = 2.72728123808534006489e-01, L5 = 2.30660745775561754067e-01, L6 = 2.06975017800338417784e-01;
const P1 = 1.66666666666666019037e-01, P2 = -2.77777777770155933842e-03, P3 = 6.61375632143793436117e-05, P4 = -1.65339022054652515390e-06, P5 = 4.13813679705723846039e-08;
const lg2 = 6.93147180559945286227e-01, lg2_h = 6.93147182464599609375e-01, lg2_l = -1.90465429995776804525e-09, ovt = 8.0085662595372944372e-17;
const cp = 9.61796693925975554329e-01, cp_h = 9.61796700954437255859e-01, cp_l = -7.02846165095275826516e-09;
const ivln2 = 1.44269504088896338700e+00, ivln2_h = 1.44269502162933349609e+00, ivln2_l = 1.92596299112661746887e-08;
const scalbn = (x, n) => n < -1000 ? (x * 2 ** (n + 54)) * 2 ** -54 : x * 2 ** n;   // (a subnormal result: scaled to a normal exactly, then once more, rounding once, as fdlibm's scalbn)
export const pow = (x, y) => {
  const hx = hi(x), lx = lo(x) >>> 0, hy = hi(y), ly = lo(y) >>> 0, ix0 = hx & 0x7fffffff, iy = hy & 0x7fffffff;
  let ix = ix0;
  if ((iy | ly) === 0) return 1;
  if (ix > 0x7ff00000 || (ix === 0x7ff00000 && lx !== 0) || iy > 0x7ff00000 || (iy === 0x7ff00000 && ly !== 0)) return x + y;
  let yisint = 0, k, j;
  if (hx < 0) {
    if (iy >= 0x43400000) yisint = 2;
    else if (iy >= 0x3ff00000) { k = (iy >> 20) - 0x3ff;
      if (k > 20) { j = ly >>> (52 - k); if (((j << (52 - k)) >>> 0) === ly) yisint = 2 - (j & 1); }
      else if (ly === 0) { j = iy >> (20 - k); if ((j << (20 - k)) === iy) yisint = 2 - (j & 1); } }
  }
  if (ly === 0) {
    if (iy === 0x7ff00000) { if (((ix - 0x3ff00000) | lx) === 0) return y - y; else if (ix >= 0x3ff00000) return hy >= 0 ? y : 0; else return hy < 0 ? -y : 0; }
    if (iy === 0x3ff00000) return hy < 0 ? 1 / x : x;
    if (hy === 0x40000000) return x * x;
    if (hy === 0x3fe00000 && hx >= 0) return Math.sqrt(x);
  }
  let ax = Math.abs(x), z;
  if (lx === 0 && (ix === 0x7ff00000 || ix === 0 || ix === 0x3ff00000)) {
    z = ax; if (hy < 0) z = 1 / z;
    if (hx < 0) { if (((ix - 0x3ff00000) | yisint) === 0) z = (z - z) / (z - z); else if (yisint === 1) z = -z; }
    return z;
  }
  let n = (hx >> 31) + 1;
  if ((n | yisint) === 0) return (x - x) / (x - x);
  let s = 1; if ((n | (yisint - 1)) === 0) s = -1;
  let t1, t2;
  if (iy > 0x41e00000) {
    if (iy > 0x43f00000) { if (ix <= 0x3fefffff) return hy < 0 ? huge * huge : tiny * tiny; if (ix >= 0x3ff00000) return hy > 0 ? huge * huge : tiny * tiny; }
    if (ix < 0x3fefffff) return hy < 0 ? s * huge * huge : s * tiny * tiny;
    if (ix > 0x3ff00000) return hy > 0 ? s * huge * huge : s * tiny * tiny;
    const t = ax - 1, w = (t * t) * (0.5 - t * (0.3333333333333333333333 - t * 0.25)), u = ivln2_h * t, v = t * ivln2_l - w * ivln2;
    t1 = withLo0(u + v); t2 = v - (t1 - u);
  } else {
    n = 0;
    if (ix < 0x00100000) { ax *= two53; n -= 53; ix = hi(ax); }
    n += (ix >> 20) - 0x3ff; j = ix & 0x000fffff; ix = j | 0x3ff00000;
    if (j <= 0x3988E) k = 0; else if (j < 0xBB67A) k = 1; else { k = 0; n += 1; ix -= 0x00100000; }
    ax = mk(ix, lo(ax));
    const u = ax - bp[k], v = 1 / (ax + bp[k]), ss = u * v, s_h = withLo0(ss);
    let t_h = mk(((ix >> 1) | 0x20000000) + 0x00080000 + (k << 18), 0);
    let t_l = ax - (t_h - bp[k]);
    const s_l = v * ((u - s_h * t_h) - s_h * t_l);
    let s2 = ss * ss, r = s2 * s2 * (L1 + s2 * (L2 + s2 * (L3 + s2 * (L4 + s2 * (L5 + s2 * L6)))));
    r += s_l * (s_h + ss); s2 = s_h * s_h; t_h = withLo0(3.0 + s2 + r); t_l = r - ((t_h - 3.0) - s2);
    const u2 = s_h * t_h, v2 = s_l * t_h + t_l * ss, p_h = withLo0(u2 + v2), p_l = v2 - (p_h - u2);
    const z_h = cp_h * p_h, z_l = cp_l * p_h + p_l * cp + dp_l[k], t = n;
    t1 = withLo0(((z_h + z_l) + dp_h[k]) + t); t2 = z_l - (((t1 - t) - dp_h[k]) - z_h);
  }
  const y1 = withLo0(y); let p_l = (y - y1) * t1 + y * t2, p_h = y1 * t1; z = p_l + p_h;
  j = hi(z); let i = lo(z) >>> 0;
  if (j >= 0x40900000) { if (((j - 0x40900000) | i) !== 0) return s * huge * huge; else if (p_l + ovt > z - p_h) return s * huge * huge; }
  else if ((j & 0x7fffffff) >= 0x4090cc00) { if (((j - 0xc090cc00) | i) !== 0) return s * tiny * tiny; else if (p_l <= z - p_h) return s * tiny * tiny; }
  i = j & 0x7fffffff; k = (i >> 20) - 0x3ff; n = 0;
  if (i > 0x3fe00000) { n = j + (0x00100000 >> (k + 1)); k = ((n & 0x7fffffff) >> 20) - 0x3ff;
    const t = mk(n & ~(0x000fffff >> k), 0); n = ((n & 0x000fffff) | 0x00100000) >> (20 - k); if (j < 0) n = -n; p_h -= t; }
  let t = withLo0(p_l + p_h); const u = t * lg2_h, v = (p_l - (t - p_h)) * lg2 + t * lg2_l;
  z = u + v; const w = v - (z - u); t = z * z;
  const tt1 = z - t * (P1 + t * (P2 + t * (P3 + t * (P4 + t * P5)))), r = (z * tt1) / (tt1 - 2) - (w + z * w);
  z = 1 - (r - z); j = hi(z); j += (n << 20);
  if ((j >> 20) <= 0) z = scalbn(z, n); else z = mk(hi(z) + (n << 20), lo(z));
  return s * z;
};
// fdlibm's atan2 (e_atan2.c, as FreeBSD's msun and V8's base::ieee754::atan2 have it): the angle of (x, y), by atan of |y/x| and the quadrant
const pi_o_4 = 7.8539816339744827900E-01, pi_o_2 = 1.5707963267948965580E+00, PI = 3.1415926535897931160E+00, pi_lo = 1.2246467991473531772E-16, tiny2 = 1.0e-300;
export const atan2 = (y, x) => {
  const hx = hi(x), ix = hx & 0x7fffffff, lx = lo(x) >>> 0, hy = hi(y), iy = hy & 0x7fffffff, ly = lo(y) >>> 0;
  if (x !== x || y !== y) return x + y;
  if (hx === 0x3ff00000 && lx === 0) return atan(y);
  let m = ((hy >>> 31) & 1) | ((hx >>> 30) & 2);
  if ((iy | ly) === 0) { switch (m) { case 0: case 1: return y; case 2: return PI + tiny2; default: return -PI - tiny2; } }
  if ((ix | lx) === 0) return hy < 0 ? -pi_o_2 - tiny2 : pi_o_2 + tiny2;
  if (ix === 0x7ff00000) {
    if (iy === 0x7ff00000) { switch (m) { case 0: return pi_o_4 + tiny2; case 1: return -pi_o_4 - tiny2; case 2: return 3.0 * pi_o_4 + tiny2; default: return -3.0 * pi_o_4 - tiny2; } }
    else { switch (m) { case 0: return 0; case 1: return -0; case 2: return PI + tiny2; default: return -PI - tiny2; } }
  }
  if (iy === 0x7ff00000) return hy < 0 ? -pi_o_2 - tiny2 : pi_o_2 + tiny2;
  const k = (iy - ix) >> 20; let z;
  if (k > 60) { z = pi_o_2 + 0.5 * pi_lo; m &= 1; }
  else if (hx < 0 && k < -60) z = 0.0;
  else z = atan(Math.abs(y / x));
  switch (m) { case 0: return z; case 1: return -z; case 2: return PI - (z - pi_lo); default: return (z - pi_lo) - PI; }
};
