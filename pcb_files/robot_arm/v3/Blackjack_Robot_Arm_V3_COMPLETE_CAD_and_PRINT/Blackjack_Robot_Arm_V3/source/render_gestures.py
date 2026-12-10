"""Static motion illustrations from true V3 CAD geometry, not servo physics."""
from pathlib import Path
import importlib.util, math
import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from mpl_toolkits.mplot3d.art3d import Poly3DCollection
root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('cad3',root/'source'/'generate_cad.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)

def tess(q):
 v,f=q.val().tessellate(1.4)
 return np.asarray([x.toTuple() for x in v]),np.asarray(f,dtype=int)
prints=[tess(q) for q in m.ref.values()]
servos=[tess(q) for q in (m.A,m.B,m.C)]
horns=[tess(q) for q in m.horns.values()]
cs=['#26364F','#F47B42','#F47B42','#26364F','#F47B42','#26364F','#F47B42','#F47B42']

def rotate(v,deg,axis,center):
 t=math.radians(deg);c,s=math.cos(t),math.sin(t)
 M=np.array([[c,-s,0],[s,c,0],[0,0,1]]) if axis=='z' else np.array([[c,0,s],[0,1,0],[-s,0,c]])
 return (v-np.array(center))@M.T+np.array(center)

fig=plt.figure(figsize=(14,10),dpi=120,facecolor='#f9fafc')
poses=[('STAND','Base yaw +25° (swings ±)', 'stand'),('HIT','Arm rises and returns', 'hit'),('DOUBLE','High arm raise + 5 s hold', 'double'),('SPLIT','Claw finger swings sideways', 'split')]
for k,(name,desc,kind) in enumerate(poses):
 ax=fig.add_subplot(2,2,k+1,projection='3d',computed_zorder=False)
 ax.set_facecolor('#f9fafc')
 for i,(vs,fs) in enumerate(prints):
  v=vs
  if kind=='stand' and i>=2: v=rotate(v,25,'z',(0,0,0))
  if kind in ('hit','double') and i>=4: v=rotate(v,-24 if kind=='hit' else -42,'y',(0,0,m.pitchz))
  if kind=='split' and i==7: v=rotate(v,55,'z',(124,-5.5,79))
  ax.add_collection3d(Poly3DCollection(v[fs],facecolor=cs[i],linewidth=0,alpha=.96))
 for i,(vs,fs) in enumerate(servos):
  v=vs
  if kind=='stand' and i in (1,2): v=rotate(v,25,'z',(0,0,0))
  if kind in ('hit','double') and i==2: v=rotate(v,-24 if kind=='hit' else -42,'y',(0,0,m.pitchz))
  ax.add_collection3d(Poly3DCollection(v[fs],facecolor='#ADB8C8',linewidth=0,alpha=.6))
 # yellow horn stand-ins
 for i,(vs,fs) in enumerate(horns):
  v=vs
  if kind=='stand': v=rotate(v,25,'z',(0,0,0))
  if kind in ('hit','double') and i in (1,2):v=rotate(v,-24 if kind=='hit' else -42,'y',(0,0,m.pitchz))
  if kind=='split' and i==2:v=rotate(v,55,'z',(124,-5.5,79))
  ax.add_collection3d(Poly3DCollection(v[fs],facecolor='#F8D36E',linewidth=0,alpha=.75))
 ax.set_xlim(-65,195);ax.set_ylim(-115,125);ax.set_zlim(0,205)
 ax.set_box_aspect((260,190,205),zoom=1.33)
 ax.view_init(elev=24,azim=-66)
 ax.set_axis_off()
 ax.set_title(name,fontsize=15,color='#1D2D45',fontweight='bold',pad=-12)
 ax.text2D(.5,0.01,desc,transform=ax.transAxes,ha='center',fontsize=9,color='#4D5D73')
fig.suptitle('BLACKJACK ARM V3  ·  FOUR GESTURES',fontsize=22,fontweight='bold',color='#1D2D45',y=.985)
fig.text(.5,.015,'Approximate poses for illustration. Actual angles and clearances must be tested on your servos.',ha='center',fontsize=10,color='#5D6E80')
fig.tight_layout(rect=[.01,.025,.99,.945],pad=1.0)
fig.savefig(root/'images'/'v3_four_gesture_preview.png',dpi=160,facecolor=fig.get_facecolor())
plt.close(fig)
print('Saved gesture preview.')
