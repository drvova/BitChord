import {wipe,mat,area,above,world,mesh} from './above.js';
wipe(D);
// What a lit needle throws on the floor of the window around it: 24 wide and 32 high.
const m=D.materials.new('n'); m.use_nodes=true; const b=m.node_tree.nodes.get('Principled BSDF'); b.inputs.get('Emission Color').default_value=[1,1,1,1]; b.inputs.get('Emission Strength').default_value=3;
const box=(x,y,z,m,n)=>mesh(D,C,n,[[-x,-y,z],[x,-y,z],[x,y,z],[-x,y,z]],[[0,1,2,3]],m);
box(60,60,0,mat(D,'floor',[0.5,0.5,0.5],{'Roughness':0.7})[0],'floor');
// It shines from its foot, seen from above it would hide what is under it.
const v=[],f=[]; const n=24,r=0.7; for(let i=0;i<2;i++)for(let j=0;j<n;j++){const a=2*Math.PI*j/n; v.push([r*Math.cos(a),i?11:-11,2.6+r*Math.sin(a)]);} for(let j=0;j<n;j++)f.push([j,(j+1)%n,n+(j+1)%n,n+j]);
const o=mesh(D,C,'needle',v,f,m); o.visible_camera=false;
world(D,C,[0,0,0],0); above(D,C,Vector,32);
