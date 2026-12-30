import {wipe,mat,area,cam,world} from './common.js';
export {wipe};
const add=(a,b,k=1)=>a.map((x,i)=>x+b[i]*k), sub=(a,b)=>a.map((x,i)=>x-b[i]), dot=(a,b)=>a.reduce((s,x,i)=>s+x*b[i],0);
const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]], unit=a=>{const l=Math.hypot(...a)||1;return a.map(x=>x/l);};
export function mesh(D,C,name,v,f,m){ const me=D.meshes.new(name); me.from_pydata(v,[],f); me.update(); for(const p of me.polygons) p.use_smooth=true; me.materials.append(m); const o=D.objects.new(name,me); C.collection.objects.link(o); return o; }
// A tube along at(t), t from 0 to 1, r(t) thick; closed, or with round ends.
export function tube(D,C,name,at,r,n,k,closed,m){ const v=[],f=[]; let up=[0.13,0.21,0.97];
  for(let i=0;i<n;i++){ const t=closed?i/n:i/(n-1), e=1e-4, d=unit(sub(at(t+e),at(t-e))); up=unit(sub(up,d.map(x=>x*dot(up,d)))); v.push([at(t),d,up,r(t)]); }
  let turn=0; if(closed){ const [,d0,u0]=v[0]; let u=unit(sub(up,d0.map(x=>x*dot(up,d0)))); turn=Math.atan2(dot(cross(u,u0),d0),dot(u,u0)); }
  const p=[]; v.forEach(([c,d,u,q],i)=>{ const s=cross(d,u), b=closed?turn*i/n:0; for(let j=0;j<k;j++){ const a=2*Math.PI*j/k+b; p.push(add(add(c,u,q*Math.cos(a)),s,q*Math.sin(a))); } });
  for(let i=0;i<(closed?n:n-1);i++) for(let j=0;j<k;j++){ const a=i*k+j,b=i*k+(j+1)%k,c=((i+1)%n)*k; f.push([a,b,c+(j+1)%k,c+j]); }
  return mesh(D,C,name,p,f,m); }
export const ring=(R,c=[0,0,0])=>t=>{ const a=2*Math.PI*t; return [c[0]+R*Math.cos(a),c[1]+R*Math.sin(a),c[2]]; };
// A body turned round z, its outline from (r, z) pairs.
export function lathe(D,C,name,line,k,m){ const v=[],f=[]; for(const [r,z] of line) for(let j=0;j<k;j++){const a=2*Math.PI*j/k; v.push([r*Math.cos(a),r*Math.sin(a),z]);}
  for(let i=0;i<line.length-1;i++) for(let j=0;j<k;j++) f.push([i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j]); return mesh(D,C,name,v,f,m); }
export const soft=(R,h,p=3.2,n=64)=>Array.from({length:n+1},(_,i)=>{const a=-Math.PI/2+Math.PI*i/n,c=Math.cos(a),s=Math.sin(a);return [R*Math.pow(Math.abs(c),2/p),Math.sign(s)*h*Math.pow(Math.abs(s),2/p)];});
export const FRAMES=36;
export const grey=(D,n,v,r=0.45)=>mat(D,n,[v,v,v],{'Roughness':r})[0];
export const red=(D,n='red')=>{const m=mat(D,n,[1,0,0],{'Roughness':0.5,'Emission Color':[1,0,0,1],'Emission Strength':0.35})[0];return m;};
// A box with round corners r and edges, w by h by d.
export function slab(D,C,name,w,h,d,r,m){ const v=[],f=[],k=48,e=0.06, pts=(s)=>Array.from({length:k},(_,i)=>{const a=2*Math.PI*i/k,q=Math.floor(i/(k/4)),cx=[1,-1,-1,1][q],cy=[1,1,-1,-1][q];return [cx*(w/2-r)+(r-s)*Math.cos(a),cy*(h/2-r)+(r-s)*Math.sin(a)];});
  const L=[[e,-d/2],[0,-d/2+e],[0,d/2-e],[e,d/2]]; for(const [s,z] of L) for(const [x,y] of pts(s)) v.push([x,z,y]);
  for(let l=0;l<3;l++)for(let i=0;i<k;i++){const j=(i+1)%k;f.push([l*k+i,l*k+j,(l+1)*k+j,(l+1)*k+i]);} f.push([...Array(k).keys()].reverse()); f.push([...Array(k).keys()].map(i=>3*k+i));
  const o=mesh(D,C,name,v,f,m); for(const p of o.data.polygons) p.use_smooth=false; return o; }
export const disc=(D,C,n,R,d,m,x,y,z)=>{const o=lathe(D,C,n,[[0,-d],[R,-d],[R,d],[0,d]],64,m);o.rotation_euler=[Math.PI/2,0,0];o.location=[x,y,z];return o;};
export function shoot(D,C,Vector,lean=0.2,lens=64){ C.scene.render.film_transparent=true; world(D,C,[1,1,1],0.05);
  area(D,C,Vector,'key',[-5,-4,6],[0,0,0],2,900,[1,1,1]); area(D,C,Vector,'rim',[5,3,3],[0,0,0],1.5,900,[1,1,1]); area(D,C,Vector,'low',[3,-6,-3],[0,0,0],3,70,[1,1,1]);
  C.scene.view_settings.view_transform='Standard'; cam(D,C,Vector,[0,-11,0],[0,0,0],lens);
  const y=D.objects.new('yaw',null), t=D.objects.new('lean',null); C.collection.objects.link(y); C.collection.objects.link(t); y.parent=t; t.rotation_euler=[lean,0.10,0];
  for(const o of [...D.objects]) if(o.type!='CAMERA'&&o.type!='LIGHT'&&o!==y&&o!==t&&!o.parent) o.parent=y;
  C.scene.frame_start=1; C.scene.frame_end=FRAMES; for(let i=0;i<FRAMES;i++){ y.rotation_euler=[0,0,2*Math.PI*i/FRAMES]; y.keyframe_insert('rotation_euler',{frame:i+1}); } C.scene.frame_set(4); }
