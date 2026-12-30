import {wipe,mat,area,above,world,mesh} from './above.js';
wipe(D);
// A window let into a plate: 32 high with corners of 9, 2 of the plate all round. Its floor is 4 deep, and the edge is broken by 1.
const W=128,H=32,R=9,nx=661,ny=181,w=132,h=36,v=[],f=[]; const sm=x=>{x=Math.min(1,Math.max(0,x)); return x*x*(3-2*x);};
for(let j=0;j<ny;j++)for(let i=0;i<nx;i++){const x=(i/(nx-1)-0.5)*w,y=(j/(ny-1)-0.5)*h,qx=Math.abs(x)-(W/2-R),qy=Math.abs(y)-(H/2-R); const d=Math.hypot(Math.max(qx,0),Math.max(qy,0))+Math.min(Math.max(qx,qy),0)-R; v.push([x,y,d>0?0:-4*sm(-d/1.4)]);}
for(let j=0;j<ny-1;j++)for(let i=0;i<nx-1;i++){const a=j*nx+i; f.push([a,a+1,a+nx+1,a+nx]);}
mesh(D,C,'pit',v,f,mat(D,'pit',[0.3,0.3,0.3],{'Roughness':0.6})[0]);
world(D,C,[1,1,1],0.30); const k=area(D,C,Vector,'key',[0,95,62],[0,0,0],40,260000,[1,1,1]); k.data.shape='RECTANGLE'; k.data.size=260; k.data.size_y=16;
above(D,C,Vector,132);
