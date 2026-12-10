"""V3 MG90S blackjack gesture robot; three servo joints, stock horns and screws.

Revised from user's V2 design. CadQuery 2.x, dimensions mm. Not physically tested.
Important: these MG90S-family dimensions are approximate. Trial-print the fit coupon.

Assembly coordinate: A shaft +Z; B shaft -Y; C shaft -Z at HOME.
Printable jaw solids are rotated onto their side for the build plate.
"""
from pathlib import Path
import json, math
import cadquery as cq

ROOT = Path(__file__).resolve().parents[1]
for folder in ('STL','STEP','reference','images','source'): (ROOT/folder).mkdir(exist_ok=True,parents=True)

# TUNABLE VALUES; PLEASE TEST BEFORE MAIN PRINT
BODY_L=23.9  # body window along case long direction, approx 22.4-22.8 nominal case
BODY_W=13.2  # body window across case, approx 12.1-12.2 nominal case
EAR_CENTERS=28.0 # assumed mounting-ear screw center distance, 27.7 mm published example
SHAFT_FROM_CASE_CENTER=5.3 # offset toward one end, nominal approximation
SERVO_EAR_PILOT=1.65 # BLIND printed self-tapping pilot, not clearance bolt hole
CENTER_ACCESS=6.0 # hole through printed part lets screwdriver reach ORIGINAL horn center screw
HORN_PILOT=1.55 # blind pilot for servo-pack screw; re-drill using actual horn as template if needed
CAP_PILOT=1.75 # pilot diameter for supplied long screw; test with screw gauge
SCREW_CLEAR=2.55  # through-hole (printed part only) for bundled mounting screw - adjust if needed
BODY_PAD=0.0


def box(x,y,z,cx=0,cy=0,z0=0):
    return cq.Workplane('XY').box(x,y,z,centered=(True,True,False)).translate((cx,cy,z0))
def zhole(s,x,y,d,z0=-2,dep=100):
    return s.cut(cq.Solid.makeCylinder(d/2,dep,cq.Vector(x,y,z0),cq.Vector(0,0,1)))
def yhole(s,x,y,z,d,dep=20):
    return s.cut(cq.Solid.makeCylinder(d/2,dep,cq.Vector(x,y,z),cq.Vector(0,1,0)))
def window(s,z0=-2,dep=100,center=(SHAFT_FROM_CASE_CENTER,0)):
    cx,cy=center
    return s.cut(box(BODY_L,BODY_W,dep,cx,cy,z0))
def servo_ear_pilots_z(s,z_surface,into_negative=True,center=(SHAFT_FROM_CASE_CENTER,0)):
    """Blind pilot in PRINTED mounting plate; servo ears sit against surface."""
    cx,cy=center
    for x in (cx-EAR_CENTERS/2,cx+EAR_CENTERS/2):
        start=z_surface-3.4 if into_negative else z_surface
        s=zhole(s,x,cy,SERVO_EAR_PILOT,start,3.4)
    return s

def horn_landing(s,thickness,up=False):
    """Stock horn screws into 1.55 mm blind pilots; original center shaft screw goes
    through 6 mm clearance. 2 symmetric pilot choices at radius 9.5 mm on X.
    Hole positions are approximate -- compare to a physical supplied horn before use.
    """
    s=zhole(s,0,0,CENTER_ACCESS,-1,thickness+2)
    for x in (-9.5,9.5):
        if up: s=zhole(s,x,0,HORN_PILOT,thickness-3.5,3.5)
        else: s=zhole(s,x,0,HORN_PILOT,0,3.5)
    # A shallow mark helps align the horn without committing to a nonstandard spline shape
    return s

# 01: base plate and hollow cylinder. Cap removable for wiring/servo installation.
def pedestal():
    foot=box(110,90,5.5)
    foot=foot.edges('|Z').fillet(6)
    wall=(cq.Workplane('XY').circle(29.5).circle(19.3).extrude(39.5).translate((0,0,5.5)))
    p=foot.union(wall)
    # wire pass-through in FRONT side wall (negative Y), below top
    p=p.cut(box(18,17,15,0,-26,14))
    # 2 blind screw pilots through annular wall, accessed from cap top
    for x in (-25,25): p=zhole(p,x,0,CAP_PILOT,40.8,4.2)
    return p

# 02: servo A cap has a real body aperture and two BLIND ear pilots
# cap atop column z45-50 in assembly
def cap_A():
    p=cq.Workplane('XY').circle(29.5).extrude(5)
    p=window(p,z0=-1,dep=7)
    p=servo_ear_pilots_z(p,5)
    for x in (-25,25):p=zhole(p,x,0,SCREW_CLEAR,-1,7)
    return p

# 03: turntable under B foot. Horn screwed to UNDERSIDE; B foot screwed
# into disc from underneath before A horn engagement.
def turntable():
    p=cq.Workplane('XY').circle(28).extrude(5.5)
    p=horn_landing(p,5.5,up=False)
    for x in (-19,19):p=zhole(p,x,0,SCREW_CLEAR,-1,7.5)
    return p

# 04: upright B servo frame; support plate contains body window and two
# blind motor-ear pilots FROM THE FRONT. Short embedded locating pegs mate disc.
def B_pedestal():
    foot=box(53,42,5.5)
    foot=foot.edges('|Z').fillet(2.0)
    # pilot holes FROM UNDERFOOT? Screw comes up from underside of disc into foot bottom.
    for x in (-19,19):foot=zhole(foot,x,0,CAP_PILOT,-0.01,4.4)
    foot=zhole(foot,0,0,8,-1,8)  # A shaft screw screwdriver access
    # upright, print as side-standing on base: 54 wide, 66 high, 5 thick
    plane=cq.Workplane('XY').rect(53,66).extrude(5)
    plane=plane.translate((0,33,0))
    # shaft B pivot local (0,46), housing center (5.3,46), body long in X
    plane=window(plane,z0=-1,dep=7,center=(SHAFT_FROM_CASE_CENTER,46))
    # BLIND pilots drilled from front surface local z=0, into local +z
    for x in (SHAFT_FROM_CASE_CENTER-EAR_CENTERS/2,SHAFT_FROM_CASE_CENTER+EAR_CENTERS/2):
        plane=zhole(plane,x,46,SERVO_EAR_PILOT,-0.02,3.5)
    plane=plane.rotate((0,0,0),(1,0,0),90).translate((0,6.5,5.5))
    # plane vertical world Y 1.5..6.5, world Z 5.5..71.5
    p=foot.union(plane)
    # rear triangulated braces, avoiding the servo body window
    for x in (-25.3,22):
        brace=(cq.Workplane('YZ').polyline([(5,5.5),(18,5.5),(5,25)]).close().extrude(3).translate((x,0,0)))
        p=p.union(brace)
    return p

# 05: rigid pitch link from servo B; stock 2-arm horn bolted to the rear.
def lifting_arm():
    p=cq.Workplane('XY').circle(15.5).extrude(6.5)
    outline=[(0,-10),(17,-12),(58,-11),(76,-21),(106,-24),
             (106,-5),(77,-4),(59,6),(17,10)]
    p=p.union(cq.Workplane('XY').polyline(outline).close().extrude(6.5))
    p=horn_landing(p,6.5,up=False)
    # wrist screw bites into BLIND pilot on FRONT side of arm; supplied long screw
    # passes through wrist ear first. A printed locator protrudes from same arm side.
    p=zhole(p,98,-17,CAP_PILOT,2.6,3.9)
    p=p.union(cq.Workplane('XY').center(89,-17).circle(1.65).extrude(1.6).translate((0,0,6.5)))
    return p

# 06 wrist C base, mounting ear in XZ at west edge; sideward-jaw frame
# C shaft points DOWN; servo above plate (top side).
def wrist_C():
    p=box(74,43,4.8,9,0,0)  # x from -28 to 46
    p=window(p,z0=-1,dep=7)
    p=servo_ear_pilots_z(p,4.8)
    # tall printed ear to join arm; motor body stays clear at x>-7
    ear=box(18,5,23,-26,-6.0,4.3)
    p=p.union(ear)
    # hole travels across Y through ear; installed screw from arm side
    p=yhole(p,-26,-11,15.5,SCREW_CLEAR,8)
    # Nub socket, same axis as arm nub, align after print
    p=yhole(p,-35,-11,15.5,3.55,8.0)
    # fixed finger locator sockets on bottom of plate
    for y in (-5.0,5.0):p=zhole(p,36,y,3.35,-0.02,2.6)
    # fixed finger fastener enters from top through plate, screw bites into finger foot
    p=zhole(p,42,0,SCREW_CLEAR,-1,7)
    return p

# 07 fixed downward finger; printed ON ITS SIDE. Assembly local z=0..4.6,
# finger hangs downward beyond foot. Pegs join wrist plate, 1 screw from above.
def fixed_finger_assembled():
    foot=box(15,15,4.5,41,0,-4.5)
    # two alignment keys protrude into underside wrist
    for y in (-5.0,5.0):
        foot=foot.union(cq.Workplane('XY').center(36,y).circle(1.55).extrude(2.2))
    foot=zhole(foot,42,0,CAP_PILOT,-4.5,3.6) # pilot from TOP wrist into finger
    shank=box(7,7,38,43,0,-39)
    foot=foot.union(shank)
    foot=foot.union(box(10,7,5.5,42,0,-39))
    return foot

# 08 moving finger, horn attaches to flat center pad; horizontally sweeps to SPLIT
# C axis world -Z (print coordinates are local XY; finger hangs -Z)
def moving_finger_assembled():
    p=cq.Workplane('XY').circle(12.5).extrude(4.8).translate((0,0,-4.8))
    p=p.union(box(31,7.5,4.8,17,0,-4.8))
    p=p.union(box(7,6.5,36,30,0,-39))
    p=p.union(box(9,7,5,31,0,-39))
    # center hole and two BLIND horn pilots from top face (z=0 -> z negative)
    p=zhole(p,0,0,CENTER_ACCESS,-5.4,6.4)
    for x in (-9.5,9.5):p=zhole(p,x,0,HORN_PILOT,-3.5,3.5)
    return p

# Fit coupons: avoids requiring calipers
# 09 servo body aperture and screw pilots with nominal and alternative ear spacing
def coupon_body():
    p=box(49,32,5.2)
    p=window(p,z0=-1,dep=8)
    p=servo_ear_pilots_z(p,5.2)
    return p

def coupon_screws():
    p=box(68,19,5)
    ds=[1.5,1.7,1.9,2.1,2.3,2.5,2.7]
    for i,d in enumerate(ds):
        x=-28+i*9.3
        p=zhole(p,x,1.5,d,-1,8)
        # SMALL embossed raised label visible in slicer; starts at z=5
        try:
            label=cq.Workplane('XY').text(f'{d:.1f}',3.6,0.5,kind='bold',halign='center',valign='center').translate((x,-5.8,5))
            p=p.union(label)
        except Exception: pass
    return p

def coupon_horn():
    p=cq.Workplane('XY').circle(18).extrude(5)
    p=horn_landing(p,5,up=False)
    return p

def shim(thick):
    return cq.Workplane('XY').circle(12).circle(3.2).extrude(thick)


def lay_on_side(part):
    p=part.rotate((0,0,0),(1,0,0),90)
    bb=p.val().BoundingBox()
    return p.translate((0,0,-bb.zmin))

printable={
    '01_stable_base_and_hollow_pedestal':pedestal(),
    '02_A_servo_mount_cap':cap_A(),
    '03_yaw_turntable_for_stock_horn':turntable(),
    '04_B_servo_upright_screw_mount':B_pedestal(),
    '05_rigid_rising_arm_for_stock_horn':lifting_arm(),
    '06_C_servo_wrist_mount':wrist_C(),
    '07_fixed_claw_finger':lay_on_side(fixed_finger_assembled()),
    '08_moving_claw_finger_for_stock_horn':lay_on_side(moving_finger_assembled()),
    '09_PRINT_FIRST_servo_fit_coupon':coupon_body(),
    '10_PRINT_FIRST_screw_size_gauge':coupon_screws(),
    '11_stock_horn_alignment_test':coupon_horn(),
    '12_optional_horn_spacer_1mm':shim(1),
    '13_optional_horn_spacer_2mm':shim(2),
}

# HOME pose; native orientations for reference assembly, not print meshes.
basez=45.0
pitchz=63.5+5.5+46 # 115.0 B pitch pivot height 
# World joint B at (0, 6.5 .. 1.5), z=116.5.
# Arm face y -10.5 to -17, horn near shaft y -7..-10.
ref={
    '01_base_pedestal':pedestal(),
    '02_A_mount_cap':cap_A().translate((0,0,45)),
    '03_turntable':turntable().translate((0,0,58)),
    '04_B_servo_frame':B_pedestal().translate((0,0,63.5)),
    '05_pitch_arm':lifting_arm().rotate((0,0,0),(1,0,0),90).translate((0,-2.5,pitchz)),
    '06_C_wrist':wrist_C().translate((124,-5.5,82.5)),
    '07_fixed_claw':fixed_finger_assembled().translate((124,-5.5,82.5)),
    '08_moving_claw':moving_finger_assembled().translate((124,-5.5,79)),
}
# wrist ear fastener and arm blind pilot align at world x98,z98; printed key and ear socket mate at x89,z98.

# Simplified servo shapes to make assembly orientations unambiguous
# Motor body is approximate; exact physical profile / shaft / ears vary.
def servo_dummy(local_axis='A'):
    q=box(22.4,12.1,27.8,SHAFT_FROM_CASE_CENTER,0,0)
    q=q.union(box(32.0,12.7,2.1,SHAFT_FROM_CASE_CENTER,0,25.7))
    q=q.union(cq.Workplane('XY').circle(2.8).extrude(6.2).translate((0,0,27.7)))
    return q
A=servo_dummy().translate((0,0,21.5))
B=servo_dummy().rotate((0,0,0),(1,0,0),90).translate((0,5.5, pitchz))
# B rotation maps motor axis +Z into -Y; body goes from Y -22..+5.5,
# need point it into +Y, so flip X rotation -90 instead
B=servo_dummy().rotate((0,0,0),(1,0,0),90).translate((0,35.0,pitchz))
# C down: rotate around X 180, case extends upward so output shaft points -Z
C=servo_dummy().rotate((0,0,0),(1,0,0),180).translate((124,-5.5,115.1))
# Horn stand-ins positioned to visualize connections; NOT models of actual supplied horns
horns={
    'A_stock_horn_REFERENCE':box(26,5,2,0,0,56),
    'B_stock_horn_REFERENCE':box(26,2.4,5.3,0,-1.0,pitchz-2.65),
    'C_stock_horn_REFERENCE':box(26,5,2,124,-5.5,79),
}

volumes={}
for name,p in printable.items():
    solids=p.solids().vals()
    if len(solids)!=1 or not p.val().isValid():
        raise RuntimeError(f'{name}: invalid or disconnected solid: {len(solids)}')
    cq.exporters.export(p,str(ROOT/'STEP'/f'{name}.step'))
    cq.exporters.export(p,str(ROOT/'STL'/f'{name}.stl'),tolerance=0.085,angularTolerance=0.16)
    bb=p.val().BoundingBox(); volumes[name]=round(p.val().Volume(),1)
    print(f'{name:43s} vol={volumes[name]:8.0f} mm3  bbox={bb.xlen:.1f} x {bb.ylen:.1f} x {bb.zlen:.1f}')

colorA=cq.Color(0.12,0.18,0.27)
colorB=cq.Color(0.98,0.40,0.15)
refassembly=cq.Assembly(name='Blackjack_Arm_V3__HOME__Reference_ONLY')
for idx,(name,p) in enumerate(ref.items()):refassembly.add(p,name=name,color=colorA if idx in (0,3,5) else colorB)
for name,p in [('A_BASE_servo_mockup',A),('B_PITCH_servo_mockup',B),('C_CLAW_servo_mockup',C)]:refassembly.add(p,name=name,color=cq.Color(.70,.74,.80))
for name,p in horns.items():refassembly.add(p,name=name,color=cq.Color(.96,.89,.49))
refassembly.save(str(ROOT/'reference'/'00_V3_ASSEMBLY_WITH_SERVO_PLACEHOLDERS_DO_NOT_PRINT.step'))
printassy=cq.Assembly(name='Blackjack_Arm_V3__HOME__Printed_Parts_Reference')
for idx,(name,p) in enumerate(ref.items()):printassy.add(p,name=name,color=colorA if idx in (0,3,5) else colorB)
printassy.save(str(ROOT/'reference'/'01_V3_PRINTED_PARTS_ASSEMBLY_DO_NOT_PRINT.step'))
(ROOT/'reference'/'part_volumes_mm3.json').write_text(json.dumps(volumes,indent=2))
print('COMPLETE: 13 STEP files, 13 STL files, 2 assemblies.')
