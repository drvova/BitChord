import {wipe,mat,area,above,world,mesh} from './above.js';
wipe(D);
// The channel the cap of a slider runs in: 12 high with round ends, 2 of the plate all round. Its floor is round too, 3.4 deep.
const W=60,H=12,R=6,w=64,h=16,nx=641,ny=161,v=[],f=[];
for(let j=0;j<ny;j++)for(let i=0;i<nx;i++){const x=(i/(nx-1)-0.5)*w,y=(j/(ny-1)-0.5)*h; const d=R-Math.hypot(Math.max(Math.abs(x)-(W/2-R),0),y); const e=Math.min(1,Math.max(0,d/3.2)); v.push([x,y,d<=0?0:-3.4*Math.sqrt(1-(1-e)*(1-e))]);}
for(let j=0;j<ny-1;j++)for(let i=0;i<nx-1;i++){const a=j*nx+i; f.push([a,a+1,a+nx+1,a+nx]);}
mesh(D,C,'slot',v,f,mat(D,'slot',[0.3,0.3,0.3],{'Roughness':0.55})[0]);
world(D,C,[1,1,1],0.30); const k=area(D,C,Vector,'key',[0,60,44],[0,0,0],30,110000,[1,1,1]); k.data.shape='RECTANGLE'; k.data.size=160; k.data.size_y=12;
above(D,C,Vector,64);
