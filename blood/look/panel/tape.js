import * as K from './dots.js'; K.wipe(D);
const a=K.grey(D,'a',0.60), b=K.grey(D,'b',0.015,0.6), w=K.grey(D,'w',0.95), r=K.red(D);
K.slab(D,C,'body',4.5,2.9,0.5,0.25,a);
for(const s of [-1,1]){ const f=s*0.27; K.slab(D,C,'label'+s,3.8,1.75,0.04,0.16,w).location=[0,f,0.28]; K.slab(D,C,'win'+s,2.9,0.95,0.04,0.42,b).location=[0,s*0.30,0.22];
 for(const x of [-1,1]){ const o=K.tube(D,C,`reel${s}${x}`,K.ring(0.28),t=>0.10,48,12,true,x*s<0?r:w); o.rotation_euler=[Math.PI/2,0,0]; o.location=[x*0.92,s*0.34,0.22]; }
 K.slab(D,C,'foot'+s,2.7,0.55,0.12,0.08,a).location=[0,s*0.28,-1.10]; for(const x of [-0.8,0.8]) K.disc(D,C,`h${s}${x}`,0.12,0.03,b,x,s*0.35,-1.12); }
K.shoot(D,C,Vector,0.2,66);
