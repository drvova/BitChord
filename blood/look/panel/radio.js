import * as K from './dots.js'; K.wipe(D);
const a=K.grey(D,'a',0.62), b=K.grey(D,'b',0.015,0.6), w=K.grey(D,'w',0.95), r=K.red(D);
const p=[K.slab(D,C,'body',4.1,2.5,1.0,0.32,a)]; K.disc(D,C,'cone',0.92,0.03,b,-0.9,-0.51,0); 
for(const R of [0.75,0.45,0.15]) { const o=K.tube(D,C,'g'+R,K.ring(R),t=>0.065,64,10,true,w); o.rotation_euler=[Math.PI/2,0,0]; o.location=[-0.9,-0.55,0]; }
K.slab(D,C,'dial',1.5,0.62,0.04,0.1,b).location=[1.05,-0.51,0.62]; K.slab(D,C,'needle',0.10,0.5,0.04,0.03,r).location=[1.3,-0.56,0.62];
for(const x of [0.65,1.45]) K.disc(D,C,'k'+x,0.30,0.14,w,x,-0.6,-0.45);
K.slab(D,C,'back',3.4,1.8,0.04,0.2,b).location=[0,0.51,0]; for(const z of [-0.5,-0.17,0.17,0.5]) K.slab(D,C,'v'+z,2.8,0.12,0.04,0.05,w).location=[0,0.54,z];
K.tube(D,C,'mast',t=>[1.6-2.3*t,0.2,1.2+1.35*t],t=>0.055,24,12,false,w); K.lathe(D,C,'tip',K.soft(0.16,0.16,2),24,r).location=[-0.7,0.2,2.55];
for(const o of D.objects) o.location=[o.location[0],o.location[1],o.location[2]-0.5];
K.shoot(D,C,Vector,0.2,62);
