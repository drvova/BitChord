import {wipe,mat,area,above,world} from './above.js';
wipe(D);
// The glass over the scale, 16 wide and 1 high: flat, round at its edges, over nothing at all.
const nx=640,ny=81,v=[],f=[],W=16,H=1,R=0.27;
for(let j=0;j<ny;j++)for(let i=0;i<nx;i++){const x=(i/(nx-1)-0.5)*W,y=(j/(ny-1)-0.5)*H; const qx=Math.max(Math.abs(x)-(W/2-R),0),qy=Math.max(Math.abs(y)-(H/2-R),0),q=Math.min(Math.hypot(qx,qy)/R,1); v.push([x,y,0.20*Math.sqrt(1-Math.pow(q,2.4))+0.05*(1-4*y*y)]);}
for(let j=0;j<ny-1;j++)for(let i=0;i<nx-1;i++){const a=j*nx+i; f.push([a,a+1,a+nx+1,a+nx]);}
const me=D.meshes.new('g'); me.from_pydata(v,[],f); me.update(); for(const p of me.polygons)p.use_smooth=true; const o=D.objects.new('g',me); C.collection.objects.link(o);
me.materials.append(mat(D,'g',[0,0,0],{'Roughness':0.10,'IOR':1.5})[0]);
// One long window of light over its upper edge, brighter to the left.
world(D,C,[1,1,1],0.0); const sky=area(D,C,Vector,'sky',[-3,5.2,5],[-3,0,0],1,5200,[1,1,1]); sky.data.shape='RECTANGLE'; sky.data.size=22; sky.data.size_y=3.2;
above(D,C,Vector,16);
