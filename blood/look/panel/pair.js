import * as K from './dots.js'; K.wipe(D);
const r=K.red(D); r.node_tree.nodes.get('Principled BSDF').inputs.get('Specular IOR Level').default_value=0; r.node_tree.nodes.get('Principled BSDF').inputs.get('Emission Strength').default_value=0.10;
const a=K.tube(D,C,'a',K.ring(1.35),t=>0.25,200,32,true,K.grey(D,'a',0.8)), b=K.tube(D,C,'b',K.ring(1.35),t=>0.25,200,32,true,r);
a.location=[-0.80,0,0.25]; a.rotation_euler=[Math.PI/2,0.5,0]; b.location=[0.80,0,-0.25]; b.rotation_euler=[Math.PI/2-1.05,0.5,0];
K.shoot(D,C,Vector,0.25,62);
