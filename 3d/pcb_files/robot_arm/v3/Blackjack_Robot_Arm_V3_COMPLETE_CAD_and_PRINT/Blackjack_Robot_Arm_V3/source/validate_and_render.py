"""V3 sanity checks, STL watertightness, CAD preview."""
from pathlib import Path
import importlib.util, math
import numpy as np
import trimesh
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from mpl_toolkits.mplot3d.art3d import Poly3DCollection

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('cad_v3', root/'source'/'generate_cad.py')
m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m)

names=list(m.ref)
collisions=[]
for i in range(len(names)):
 for j in range(i+1,len(names)):
  try:
   v=m.ref[names[i]].intersect(m.ref[names[j]]).val().Volume()
   if v > 0.08: collisions.append((names[i],names[j],round(v,2)))
  except Exception as ex:collisions.append(('CHECK-ERROR',names[i],names[j],str(ex)))
print('Printed body intersections:',collisions)
meshchecks=[]
for f in sorted((root/'STL').glob('*.stl')):
 t=trimesh.load(f,force='mesh')
 meshchecks.append((f.name,t.is_watertight,t.is_winding_consistent,len(t.faces)))
 print(f.name,'watertight:',t.is_watertight,'faces:',len(t.faces))
(root/'reference'/'VALIDATION_REPORT.txt').write_text('BLACKJACK V3 GEOMETRY ONLY -- NO REAL-WORLD FIT TEST\n\n'+
  'CAD solids validated by generator; 13 individual STEP and STL pieces.\n'+
  'Mesh watertightness:\n'+''.join(f'  {x}: {ok} (faces={faces})\n' for x,ok,w,faces in meshchecks)+
  '\nIntersections in home-position static printed part reference (mm3):\n'+str(collisions)+
  '\nThese are geometric checks, not proof of printable mechanical compatibility.\n')

# cad tessellations to matplotlib; preview only (not a manufacturing drawing)
colors=['#213148','#F77A39','#F77A39','#213148','#F77A39','#213148','#F77A39','#F77A39']
matcolors={'A':'#AFBBCB','B':'#AFBBCB','C':'#AFBBCB'}

def mesh_data(shape,quality=1.3):
 verts, triangles=shape.val().tessellate(quality)
 vs=np.array([v.toTuple() for v in verts]); fs=np.asarray(triangles,dtype=int)
 return vs,fs

meshes=[mesh_data(p,0.9) for p in m.ref.values()]
servos=[mesh_data(s,1.5) for s in (m.A,m.B,m.C)]
horns=[mesh_data(s,1.1) for s in m.horns.values()]


def preview(view=(21,-69),out='v3_assembly_overview.png',exploded=False):
 fig=plt.figure(figsize=(12,7.2),dpi=125)
 fig.patch.set_facecolor('#f7f9fc')
 ax=fig.add_subplot(111,projection='3d',computed_zorder=False)
 ax.set_facecolor('#f7f9fc')
 for i,(v,f) in enumerate(meshes):
  if exploded:
   offset={0:(0,0,0),1:(0,0,6),2:(0,0,12),3:(0,0,18),4:(0,-15,24),5:(18,0,0),6:(20,0,-8),7:(20,0,-13)}[i]
   v=v+np.array(offset)
  poly=Poly3DCollection(v[f],facecolor=colors[i],edgecolor='#3d4550',linewidth=0.04,alpha=0.96,zsort='average')
  ax.add_collection3d(poly)
 if not exploded:
  for v,f in servos:
   ax.add_collection3d(Poly3DCollection(v[f],facecolor='#AAB5C1',edgecolor='#586372',linewidth=.035,alpha=.75))
  for v,f in horns:
   ax.add_collection3d(Poly3DCollection(v[f],facecolor='#EED16A',edgecolor='none',alpha=.85))
 ax.set_xlim(-60,198);ax.set_ylim(-100,100);ax.set_zlim(0,165)
 ax.set_box_aspect((258,170,165),zoom=1.28)
 ax.view_init(elev=view[0],azim=view[1])
 ax.set_axis_off()
 title='V3  •  Blackjack gesture arm' if not exploded else 'V3  •  Exploded positioning overview'
 fig.text(.08,.935,title,fontsize=18,color='#192A42',fontweight='bold')
 fig.text(.08,.89,'3 × MG90S  |  stock horns & screws  |  printed parts in navy + orange',fontsize=10,color='#40516A')
 fig.text(.08,.045,'CAD illustration only  •  approximate motor models  •  fit-test required',fontsize=9,color='#64748B')
 fig.savefig(root/'images'/out,dpi=165,facecolor=fig.get_facecolor(),pad_inches=.15)
 plt.close(fig)

preview()
preview((25,16),'v3_front_side_view.png')
preview((32,-57),'v3_exploded_overview.png',True)
print('Rendered PNG previews.')
