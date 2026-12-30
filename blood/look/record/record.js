// The cover of a song without one: a record of coloured vinyl, close up. record.sh fills in the two colours.
import {wipe,mat,area,cam,lin,world} from './common.js';
wipe(D);
const A=lin('#VINYL'),B=lin('#LABEL');
function disc(name,r0,r1,z,h,seg,rings,groove){ const v=[],f=[];
  for(let j=0;j<=rings;j++){const r=r0+(r1-r0)*j/rings; for(let i=0;i<seg;i++){const a=2*Math.PI*i/seg; v.push([r*Math.cos(a),r*Math.sin(a),z+groove(r)]);}}
  for(let j=0;j<rings;j++)for(let i=0;i<seg;i++){const a=j*seg+i,b=j*seg+(i+1)%seg;f.push([a,a+seg,b+seg,b]);}
  const me=D.meshes.new(name);me.from_pydata(v,[],f);me.update();for(const p of me.polygons)p.use_smooth=true;const o=D.objects.new(name,me);C.collection.objects.link(o);const s=o.modifiers.new('t','SOLIDIFY');s.thickness=h;return [o,me];}
const gap=r=>[1.55,2.05,2.42].some(q=>Math.abs(r-q)<0.022);
const [,d]=disc('disc',1.02,2.95,0,0.07,512,900,r=>(r>1.12&&r<2.86&&!gap(r))?0.0016*Math.sin(r*250):-0.002);
const [m,b]=mat(D,'vinyl',A,{'Roughness':0.2,'Transmission Weight':0.55,'IOR':1.46,'Specular IOR Level':0.42}); d.materials.append(m);
const [,l]=disc('label',0.09,1.0,0.012,0.09,256,8,r=>0); for(const p of l.polygons)p.use_smooth=false; l.materials.append(mat(D,'label',B,{'Roughness':0.7,'Specular IOR Level':0.2})[0]);
const [,l2]=disc('ring',0.62,0.66,0.02,0.09,256,2,r=>0); l2.materials.append(mat(D,'ring',A,{'Roughness':0.5})[0]);
const fl=D.meshes.new('floor');fl.from_pydata([[-30,-30,-0.5],[30,-30,-0.5],[30,30,-0.5],[-30,30,-0.5]],[],[[0,1,2,3]]);const fo=D.objects.new('floor',fl);C.collection.objects.link(fo);fl.materials.append(mat(D,'floor',A.map(x=>x*0.16),{'Roughness':0.6})[0]);
world(D,C,A.map(x=>0.35+0.65*x),0.10);
area(D,C,Vector,'key',[-3.4,4.6,3.0],[0,0,0],1.1,205,[1,0.97,0.93]); area(D,C,Vector,'fill',[4.6,-1.0,4.6],[0,0,0],3.2,170,A.map(x=>0.5+0.5*x)); area(D,C,Vector,'under',[1.2,0.6,-0.45],[1.2,0.6,1],3.2,150,A);
const c=cam(D,C,Vector,[2.6,-4.6,3.7],[0.75,0.05,0],62); c.data.dof.use_dof=true; c.data.dof.focus_distance=6.1; c.data.dof.aperture_fstop=0.5;

C.scene.view_settings.view_transform='AgX'; C.scene.view_settings.look='AgX - Medium High Contrast'; C.scene.view_settings.exposure=0.15;
