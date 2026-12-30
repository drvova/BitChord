import {wipe,mat,area,cam,lin,world} from './common.js';
export {wipe,mat,area,cam,lin,world};
export function mesh(D,C,name,v,f,m){ const me=D.meshes.new(name); me.from_pydata(v,[],f); me.update(); for(const p of me.polygons) p.use_smooth=true; me.materials.append(m); const o=D.objects.new(name,me); C.collection.objects.link(o); return o; }
// A body turned round z, its outline from (r, z) pairs.
export function lathe(D,C,name,line,k,m){ const v=[],f=[]; for(const [r,z] of line) for(let j=0;j<k;j++){const a=2*Math.PI*j/k; v.push([r*Math.cos(a),r*Math.sin(a),z]);}
  for(let i=0;i<line.length-1;i++) for(let j=0;j<k;j++) f.push([i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j]); return mesh(D,C,name,v,f,m); }
// Looked at from straight above, the light from the upper edge as on every key.
export function above(D,C,Vector,wide){ const o=cam(D,C,Vector,[0,0,10],[0,0,0],50); o.rotation_euler=[0,0,0]; o.data.type='ORTHO'; o.data.ortho_scale=wide; C.scene.view_settings.view_transform='Standard'; C.scene.view_settings.look='None'; C.scene.render.film_transparent=true; C.scene.cycles.use_denoising=true; }
