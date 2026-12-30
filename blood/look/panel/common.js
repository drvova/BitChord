export function wipe(D){ for(const o of [...D.objects]) D.objects.remove(o,{do_unlink:true}); }
export function mat(D,name,col,o){ const m=D.materials.new(name); m.use_nodes=true; const b=m.node_tree.nodes.get('Principled BSDF');
  b.inputs.get('Base Color').default_value=[...col,1]; for(const k in o) b.inputs.get(k).default_value=o[k]; return [m,b]; }
export function area(D,C,Vector,name,loc,at,size,power,col){ const l=D.lights.new(name,'AREA'); l.energy=power; l.size=size; l.color=col; const o=D.objects.new(name,l); C.collection.objects.link(o); o.location=loc;
  o.rotation_euler=new Vector(at).sub(new Vector(loc)).to_track_quat('-Z','Y').to_euler(); return o; }
export function cam(D,C,Vector,loc,at,lens){ const c=D.cameras.new('cam'); c.lens=lens; const o=D.objects.new('cam',c); C.collection.objects.link(o); o.location=loc;
  o.rotation_euler=new Vector(at).sub(new Vector(loc)).to_track_quat('-Z','Y').to_euler(); C.scene.camera=o; return o; }
export function lin(h){ return [1,3,5].map(i=>Math.pow(parseInt(h.slice(i,i+2),16)/255,2.2)); }
export function world(D,C,col,k){ const w=C.scene.world||D.worlds.new('w'); C.scene.world=w; w.use_nodes=true; const b=w.node_tree.nodes.get('Background'); b.inputs.get('Color').default_value=[...col,1]; b.inputs.get('Strength').default_value=k; }
