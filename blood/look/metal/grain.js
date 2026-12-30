import {wipe,mat,area,above,world,mesh} from './above.js';
wipe(D);
// Powder coat: a flat plate with a fine roughness in it, 64 wide and 48 high.
const [m,b]=mat(D,'coat',[0.3,0.3,0.3],{'Roughness':0.55}); const t=m.node_tree,n=t.nodes.new('ShaderNodeTexNoise'),p=t.nodes.new('ShaderNodeBump'),g=t.nodes.new('ShaderNodeNewGeometry');
n.inputs.get('Scale').default_value=1.1; n.inputs.get('Detail').default_value=3; n.inputs.get('Roughness').default_value=0.6; p.inputs.get('Strength').default_value=0.8; p.inputs.get('Distance').default_value=0.6;
t.links.new(g.outputs.get('Position'),n.inputs.get('Vector')); t.links.new(n.outputs[0],p.inputs.get('Height')); t.links.new(p.outputs[0],b.inputs.get('Normal'));
mesh(D,C,'plate',[[-60,-60,0],[60,-60,0],[60,60,0],[-60,60,0]],[[0,1,2,3]],m);
world(D,C,[1,1,1],0.3); C.scene.world; const k=area(D,C,Vector,'key',[0,140,70],[0,0,0],30,300000,[1,1,1]);
above(D,C,Vector,80);
