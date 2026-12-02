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
