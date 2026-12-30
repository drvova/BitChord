import {wipe,mat,area,above,world,lathe} from './above.js';
wipe(D);
// Turned from one piece: a skirt with fine cuts in it, a bright cut round the top, and a top brushed in rings.
const [skirt]=mat(D,'skirt',[0.035,0.035,0.038],{'Metallic':0.9,'Roughness':0.38});
const [cut]=mat(D,'cut',[0.9,0.9,0.92],{'Metallic':1,'Roughness':0.16});
const [top,b]=mat(D,'top',[0.040,0.040,0.043],{'Metallic':1,'Roughness':0.27,'Anisotropic':0.93});
const t=top.node_tree.nodes.new('ShaderNodeTangent'); t.direction_type='RADIAL'; t.axis='Z'; top.node_tree.links.new(t.outputs[0],b.inputs.get('Tangent'));
const k=288,vv=[],ff=[]; const pr=[[1.0,0.0],[1.0,0.55],[0.955,0.62],[0.90,0.64]];
for(const [r,z] of pr) for(let j=0;j<k;j++){const a=2*Math.PI*j/k, g=r>0.95?((j%4)<2?0:-0.028):0; vv.push([(r+g)*Math.cos(a),(r+g)*Math.sin(a),z]);}
for(let i=0;i<pr.length-1;i++)for(let j=0;j<k;j++)ff.push([i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j]);
const me=D.meshes.new('s'); me.from_pydata(vv,[],ff); me.update(); me.materials.append(skirt); const o=D.objects.new('s',me); C.collection.objects.link(o);
lathe(D,C,'cut',[[0.90,0.64],[0.90,0.74],[0.845,0.80]],256,cut);
lathe(D,C,'top',[[0.845,0.80],[0.80,0.795],[0.6,0.775],[0.4,0.76],[0.2,0.752],[0.001,0.75]],256,top);
world(D,C,[1,1,1],0.22); area(D,C,Vector,'key',[-1.0,5,4.6],[0,0,0.5],1.4,620,[1,1,1]); area(D,C,Vector,'low',[0.6,-4.2,5.4],[0,0,0.5],1.0,260,[1,1,1]); area(D,C,Vector,'over',[0,3.4,7],[0,0,0.5],1.0,260,[1,1,1]);
above(D,C,Vector,2.12);
