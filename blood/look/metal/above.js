export function wipe(D){ for(const o of [...D.objects]) D.objects.remove(o,{do_unlink:true}); }
export function mat(D,name,col,o){ const m=D.materials.new(name); m.use_nodes=true; const b=m.node_tree.nodes.get('Principled BSDF');
  b.inputs.get('Base Color').default_value=[...col,1]; for(const k in o) b.inputs.get(k).default_value=o[k]; return [m,b]; }
export function area(D,C,Vector,name,loc,at,size,power,col){ const l=D.lights.new(name,'AREA'); l.energy=power; l.size=size; l.color=col; const o=D.objects.new(name,l); C.collection.objects.link(o); o.location=loc;
  o.rotation_euler=new Vector(at).sub(new Vector(loc)).to_track_quat('-Z','Y').to_euler(); return o; }
export function cam(D,C,Vector,loc,at,lens){ const c=D.cameras.new('cam'); c.lens=lens; const o=D.objects.new('cam',c); C.collection.objects.link(o); o.location=loc;
  o.rotation_euler=new Vector(at).sub(new Vector(loc)).to_track_quat('-Z','Y').to_euler(); C.scene.camera=o; return o; }
export function world(D,C,col,k){ const w=C.scene.world||D.worlds.new('w'); C.scene.world=w; w.use_nodes=true; const b=w.node_tree.nodes.get('Background'); b.inputs.get('Color').default_value=[...col,1]; b.inputs.get('Strength').default_value=k; }
export function mesh(D,C,name,v,f,m){ const me=D.meshes.new(name); me.from_pydata(v,[],f); me.update(); for(const p of me.polygons) p.use_smooth=true; me.materials.append(m); const o=D.objects.new(name,me); C.collection.objects.link(o); return o; }
// A body turned round z, its outline from (r, z) pairs.
export function lathe(D,C,name,line,k,m){ const v=[],f=[]; for(const [r,z] of line) for(let j=0;j<k;j++){const a=2*Math.PI*j/k; v.push([r*Math.cos(a),r*Math.sin(a),z]);}
  for(let i=0;i<line.length-1;i++) for(let j=0;j<k;j++) f.push([i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j]); return mesh(D,C,name,v,f,m); }
// Looked at from straight above, the light from the upper edge as on every key.
export function above(D,C,Vector,wide){ const o=cam(D,C,Vector,[0,0,10],[0,0,0],50); o.rotation_euler=[0,0,0]; o.data.type='ORTHO'; o.data.ortho_scale=wide; C.scene.view_settings.view_transform='Standard'; C.scene.view_settings.look='None'; C.scene.render.film_transparent=true; C.scene.cycles.use_denoising=true; }
