import {wipe,mat,area,above,world,lathe} from './above.js';
wipe(D);
// The cap on a point of the equalizer: a round edge, and a shallow place for the finger.
const line=[]; for(let i=0;i<=24;i++){const a=i/24*Math.PI/2; line.push([0.86+0.14*Math.cos(a),0.22+0.14*Math.sin(a)]);}
const sm=x=>x*x*(3-2*x); for(let i=1;i<=60;i++){const r=0.86*(1-i/60)+0.0005; const k=Math.min(1,(0.86-r)/0.16); line.push([r,0.36-0.17*sm(k)*(1-(r/0.86)*(r/0.86)*0.75)]);}
lathe(D,C,'bead',[[1.0,0],...line],256,mat(D,'bead',[0.42,0.42,0.42],{'Roughness':0.45,'Specular IOR Level':0.4})[0]);
world(D,C,[1,1,1],0.45); area(D,C,Vector,'key',[-0.5,5,3.4],[0,0,0],2.4,330,[1,1,1]);
above(D,C,Vector,2.04);
