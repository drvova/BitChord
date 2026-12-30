import {wipe,mat,area,above,world,mesh} from './above.js';
// The cap of a fader, 10 across its slot and 6 along it: hollowed for a finger, with a cut down its middle. `turned` is for a slot that lies.
export function cap(D,C,Vector,turned){ wipe(D);
  const nx=400,ny=240,W=10,H=6,R=1.4,v=[],f=[],sm=x=>{x=Math.min(1,Math.max(0,x)); return x*x*(3-2*x);};
  for(let j=0;j<ny;j++)for(let i=0;i<nx;i++){ const x=(i/(nx-1)-0.5)*W,y=(j/(ny-1)-0.5)*H;
    const qx=Math.abs(x)-(W/2-R),qy=Math.abs(y)-(H/2-R),in_=R-(Math.hypot(Math.max(qx,0),Math.max(qy,0))+Math.min(Math.max(qx,qy),0));
    const e=Math.min(1,Math.max(0,in_/0.55)), round=Math.sqrt(1-(1-e)*(1-e))*0.9;
    const bowl=0.75*Math.pow(1-Math.min(1,Math.abs(y)/2.45),1.0)*sm((W/2-0.5-Math.abs(x))/0.7), ribs=Math.abs(y)>0.75&&Math.abs(y)<2.2&&Math.abs(x)<W/2-1.1?0.10*(0.5+0.5*Math.cos((Math.abs(y)-0.75)*2*Math.PI/0.4833)):0;
    const cut=0.28*sm(1-Math.max(0,Math.abs(y)-0.22)/0.12)*sm((W/2-1.1-Math.abs(x))/0.2);
    const z=round-bowl*0.8-ribs-cut; turned?v.push([y,x,z]):v.push([x,y,z]); }
  const cx=i=>v[i], keep=(i,j)=>{const x=(i/(nx-1)-0.5)*W,y=(j/(ny-1)-0.5)*H; return Math.hypot(Math.max(Math.abs(x)-(W/2-R),0),Math.max(Math.abs(y)-(H/2-R),0))<=R;};
  for(let j=0;j<ny-1;j++)for(let i=0;i<nx-1;i++){ if(!(keep(i,j)&&keep(i+1,j)&&keep(i,j+1)&&keep(i+1,j+1)))continue; const a=j*nx+i; f.push(turned?[a,a+nx,a+nx+1,a+1]:[a,a+1,a+nx+1,a+nx]); }
  mesh(D,C,'cap',v,f,mat(D,'cap',[0.055,0.055,0.06],{'Metallic':0.35,'Roughness':0.42})[0]);
  world(D,C,[1,1,1],0.35); area(D,C,Vector,'key',[-2,20,14],[0,0,0],7,9500,[1,1,1]); area(D,C,Vector,'over',[0,4,24],[0,0,0],9,2600,[1,1,1]);
  above(D,C,Vector,turned?10:10); }
