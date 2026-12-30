import * as K from './dots.js'; K.wipe(D);
const a=K.grey(D,'a',0.75), b=K.grey(D,'b',0.10,0.7), r=K.red(D);
K.tube(D,C,'band',t=>{const a=Math.PI*(1.06-1.12*t);return [1.72*Math.cos(a),0,1.95*Math.sin(a)+0.05];},t=>0.13+0.13*Math.pow(Math.sin(Math.PI*t),2),120,24,false,a);
for(const s of [-1,1]){ const l=[[K.lathe(D,C,'c'+s,K.soft(0.95,0.34,3.4),96,a),1.66],[K.tube(D,C,'p'+s,K.ring(0.62),t=>0.30,96,24,true,b),1.30],[K.tube(D,C,'l'+s,K.ring(0.52),t=>0.09,96,16,true,r),2.0]];
 for(const [o,x] of l){o.rotation_euler=[0,Math.PI/2+s*0.10,0];o.location=[s*x,0,-0.35];} }
K.shoot(D,C,Vector,0.2,62);
