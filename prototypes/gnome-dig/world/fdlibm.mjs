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
