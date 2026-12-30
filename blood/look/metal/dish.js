import {wipe,mat,area,above,world} from './above.js';
wipe(D);
// A key's face with the place for a finger in it, 1 wide.
const n=361,h=2.4,v=[],f=[]; const sm=x=>x*x*(3-2*x);
for(let j=0;j<n;j++)for(let i=0;i<n;i++){const x=(i/(n-1)-0.5)*h,y=(j/(n-1)-0.5)*h,r=Math.hypot(x,y); let z=0; if(r<1){ const bowl=0.46*(1-r*r); const lip=sm(Math.min(1,(1-r)/0.16)); z=-bowl*lip-0.012*lip; } v.push([x,y,z]);}
for(let j=0;j<n-1;j++)for(let i=0;i<n-1;i++){const a=j*n+i; f.push([a,a+1,a+n+1,a+n]);}
const me=D.meshes.new('k'); me.from_pydata(v,[],f); me.update(); for(const p of me.polygons)p.use_smooth=true; const o=D.objects.new('k',me); C.collection.objects.link(o);
me.materials.append(mat(D,'k',[0.3,0.3,0.3],{'Roughness':0.62,'Specular IOR Level':0.35})[0]);
world(D,C,[1,1,1],0.35); area(D,C,Vector,'key',[-0.5,5,3.0],[0,0,0],2.6,330,[1,1,1]);
above(D,C,Vector,2.4);
