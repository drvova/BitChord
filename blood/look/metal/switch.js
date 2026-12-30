import {wipe,mat,area,above,world,mesh} from './above.js';
// The cap of a switch, square and hollowed for a finger as a key is.
wipe(D);
const n=401,W=10,R=2.7,v=[],f=[],sm=x=>{x=Math.min(1,Math.max(0,x)); return x*x*(3-2*x);};
const at=i=>(i/(n-1)-0.5)*W, out=(x,y,r)=>{const a=Math.abs(x)-(W/2-r),b=Math.abs(y)-(W/2-r); return Math.hypot(Math.max(a,0),Math.max(b,0))+Math.min(Math.max(a,b),0)-r;};
for(let j=0;j<n;j++)for(let i=0;i<n;i++){ const x=at(i),y=at(j);
  const e=Math.min(1,Math.max(0,-out(x,y,R)/0.8)), round=Math.sqrt(1-(1-e)*(1-e))*0.9;
  const r=Math.hypot(x,y)/3.7, bowl=r<1?0.75*(1-r*r)*sm((1-r)/0.2):0;
  v.push([x,y,round-bowl]); }
for(let j=0;j<n-1;j++)for(let i=0;i<n-1;i++){ if(Math.max(out(at(i),at(j),R),out(at(i+1),at(j),R),out(at(i),at(j+1),R),out(at(i+1),at(j+1),R))>0)continue; const a=j*n+i; f.push([a,a+1,a+n+1,a+n]); }
mesh(D,C,'cap',v,f,mat(D,'cap',[0.3,0.3,0.31],{'Metallic':0.15,'Roughness':0.5})[0]);
world(D,C,[1,1,1],0.35); area(D,C,Vector,'key',[-2,20,14],[0,0,0],7,5200,[1,1,1]); area(D,C,Vector,'over',[0,4,24],[0,0,0],9,1500,[1,1,1]);
above(D,C,Vector,10);
