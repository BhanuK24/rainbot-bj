"""Blackjack gesture robot V2: photo-inspired compact arm, THREE MG90S servos.

CAD is generated with CadQuery 2.x. Units: mm.
The three servo axes in home pose are: A=vertical (+Z), B=horizontal (-Y), C=vertical (-Z).
Servo horns supplied with servos are required; no spline, external gears, or powered fourth joint.

Every part is a simple solid imported into Onshape for modification. Reference STEP shows
servos (simplified gray mockups) and printable parts in the HOME pose; reference is NOT print-ready.

Measured dimensions of your particular Miuzei servo, horn, and mounting tabs should override defaults.
"""
from pathlib import Path
import math
import cadquery as cq

ROOT = Path(__file__).resolve().parents[1]
for folder in ('STL','STEP','reference','images'):
    (ROOT/folder).mkdir(parents=True,exist_ok=True)

# DIMENSION VARIABLES - measure your individual servos before the full print.
SERVO_BODY_LENGTH = 23.8    # cutout, typical housing length 22.8 mm + clearance
SERVO_BODY_WIDTH  = 13.2    # cutout, typical width 12.2 mm + clearance
SERVO_TAB_CENTERS = 28.6    # two flange-screw centers along housing length: VERIFY
SERVO_TAB_HOLE_D  = 2.35    # pilot/clearance for small servo ear screws
SHAFT_OFFSET_X    = 5.3     # shaft offset from servo housing center along long axis: VERIFY
M3_CLEAR = 3.3


def box(w,d,h,cx=0,cy=0,z=0):
    return cq.Workplane('XY').box(w,d,h,centered=(True,True,False)).translate((cx,cy,z))

def drill_z(s,x,y,diam,z_start=-2,h=100):
    return s.cut(cq.Workplane('XY').circle(diam/2).extrude(h).translate((x,y,z_start)))

def bolt_y(s,x,y,z,diam=3.3,depth=22):
    return s.cut(cq.Solid.makeCylinder(diam/2,depth,cq.Vector(x,y,z),cq.Vector(0,1,0)))

def servo_window(s,cx=SHAFT_OFFSET_X,cy=0,z0=-2,depth=100):
    """Servo housing long axis X, output shaft at local origin, shaft parallel Z."""
    s=s.cut(box(SERVO_BODY_LENGTH,SERVO_BODY_WIDTH,depth,cx,cy,z0))
    for sign in (-1,1):
        s=drill_z(s,cx+sign*SERVO_TAB_CENTERS/2,cy,SERVO_TAB_HOLE_D,z_start=z0,h=depth)
    return s

def horn_attachment(s,thick=6,center=(0,0)):
    """Wide radial screw slots for a real single-arm / double-arm servo horn.
    Center hole lets you get to the original spline retention screw; not a printed spline.
    """
    cx,cy=center
    s=drill_z(s,cx,cy,6.4,-1,thick+3)
    for x in (-9.3,9.3):
        # slots radial along the single horn, edit to match the supplied horn holes
        cut=(cq.Workplane('XY').center(cx+x,cy)
             .slot2D(6.2,2.3,angle=0).extrude(thick+3).translate((0,0,-1)))
        s=s.cut(cut)
    return s

def pedestal_base():
    p=cq.Workplane('XY').rect(112,90).extrude(6)
    p=p.edges('|Z').fillet(6.0)
    # Hollow cylindrical riser makes room for base servo and wiring; top stays OPEN.
    riser=(cq.Workplane('XY').circle(30).circle(20.2).extrude(38).translate((0,0,6)))
    p=p.union(riser)
    # Cut a cable access window through the near side of the pedestal.
    p=p.cut(box(19,20,20,0,-29,13))
    # Mount cap to the vertical walls with 4 self-tapping M3 screws (pilot holes).
    for x,y in [(25.5,0),(-25.5,0),(0,25.5),(0,-25.5)]:
        p=drill_z(p,x,y,2.55,29,18)
    # base bolt-down holes (optional)
    for x in (-46,46):
        for y in (-34,34):
            p=drill_z(p,x,y,3.4,-1,9)
    return p

def servo_A_cap():
    p=cq.Workplane('XY').circle(30.0).extrude(5)
    p=servo_window(p,depth=9)
    for x,y in [(25.5,0),(-25.5,0),(0,25.5),(0,-25.5)]:
        p=drill_z(p,x,y,M3_CLEAR,-1,8)
    return p

def rotating_turntable():
    p=cq.Workplane('XY').circle(29).extrude(5)
    p=horn_attachment(p,5)
    # Bracket bolts; through-holes leave enough access for M3 and nuts.
    for x in (-18,18):
        for y in (-14,14):
            p=drill_z(p,x,y,M3_CLEAR,-1,8)
    return p

def elbow_pedestal():
    foot=box(54,45,5.5)
    for x in (-18,18):
        for y in (-14,14):
            foot=drill_z(foot,x,y,M3_CLEAR,-1,9)
    foot=drill_z(foot,0,0,7.4,-1,9)  # access to base horn center screw
    plate=cq.Workplane('XY').center(0,34.5).rect(53,69).extrude(5)
    plate=servo_window(plate,cx=SHAFT_OFFSET_X,cy=42,depth=9)
    # XY (print sketch) is rotated into the XZ plane, with the servo shaft horizontal.
    plate=plate.rotate((0,0,0),(1,0,0),90).translate((0,2,0))
    p=foot.union(plate)
    # rear gussets, not placed over the central motor or horn
    for x in (-25,22):
        g=(cq.Workplane('YZ').polyline([(2,5.5),(21,5.5),(2,29)]).close()
            .extrude(3).translate((x,0,0)))
        p=p.union(g)
    return p

def lifting_arm():
    # Printed flat: local XY becomes world XZ at assembly. Link is ONE rigid piece.
    p=cq.Workplane('XY').circle(16.5).extrude(6)
    outline=[(0,-10),(18,-10),(63,-11),(78,-20),(100,-20),
             (100,-3),(78,-2),(62,7),(18,9)]
    p=p.union(cq.Workplane('XY').polyline(outline).close().extrude(6))
    # Original plastic horn from servo B drives center of disc.
    p=horn_attachment(p,6)
    # Two through holes in the terminal web for a bolted-on wrist bracket.
    for x in (82,94):
        p=drill_z(p,x,-12,3.3,-1,8)
    return p

def wrist_servo_C_bracket():
    # Horizontal plate with C mounted shaft DOWN. Physically attached to arm by vertical ear.
    p=box(60,47,5)
    p=servo_window(p,depth=9)
    # Attachment ear, on the back edge, in XZ; M3 screws run horizontally along Y.
    ear=box(27,4,29,-23,-3,4)
    p=p.union(ear)
    for x in (-28,-16):
        p=bolt_y(p,x,-10,21,3.3,18)
    # Holes to bolt the fixed gripper finger to UNDERSIDE of this plate.
    for x in (18,28):
        p=drill_z(p,x,-16.5,3.25,-1,8)
    return p

def fixed_jaw_assembled():
    # Local assembled jaw flange is Z 0..5, finger extends -Z. Rotate to print on side.
    p=box(27,12,5,21,-16.5,0)
    # the stationary downward hanging jaw (left finger when viewed from front)
    p=p.union(box(10,6,42,39,-14.5,-38))
    p=p.union(box(17,6,5,33,-14.5,0))
    # short inward-facing toe; 1 mm gap to second jaw when closed
    p=p.union(box(7,5.0,7,43.0,-9.5,-38))
    for x in (18,28):
        p=drill_z(p,x,-16.5,3.25,-1,8)
    return p

def moving_jaw_assembled():
    # Circular servo-horn saddle + arm + hanging right claw finger.
    p=cq.Workplane('XY').circle(12).extrude(4.5)
    p=p.union(box(39,7.5,4.5,22,0,0))
    p=p.union(box(9,5.5,40,43,0,-36))
    # inward-facing toe approaches the fixed jaw with ~1 mm visible gap at home
    p=p.union(box(6,3.5,7,45,-3.9,-36))
    p=horn_attachment(p,4.5)
    return p

def fit_test():
    p=box(43,30,4.5)
    return servo_window(p,depth=9)

def shim(h):
    return cq.Workplane('XY').circle(10).circle(3.3).extrude(h)

# Printed pieces may be in different orientations than their reference assembly positions.
PRINT_PARTS = {
    '01_base_with_hollow_pedestal':pedestal_base(),
    '02_MG90S_A_servo_mount_cap':servo_A_cap(),
    '03_yaw_rotating_disc':rotating_turntable(),
    '04_servo_B_elbow_pedestal':elbow_pedestal(),
    '05_rigid_lifting_arm':lifting_arm(),
    '06_servo_C_vertical_wrist_mount':wrist_servo_C_bracket(),
    '07_fixed_downward_claw_finger':fixed_jaw_assembled(),
    '08_moving_downward_claw_finger':moving_jaw_assembled(),
    '09_servo_fit_coupon_PRINT_FIRST':fit_test(),
    '10_horn_height_shim_1mm_optional':shim(1),
    '11_horn_height_shim_2mm_optional':shim(2),
}

# The jaw geometries are in home assembly coordinates (negative Z) but are laid on
# their side to print; STEP files and STL files share the exact printable orientation.
def lay_flat(s):
    s=s.rotate((0,0,0),(1,0,0),90)
    bb=s.val().BoundingBox()
    return s.translate((0,0,-bb.zmin))

# NOTE: fixed jaw and moving jaw each print on their side. They assemble in a different orientation.
PRINT_PARTS['07_fixed_downward_claw_finger']=lay_flat(PRINT_PARTS['07_fixed_downward_claw_finger'])
PRINT_PARTS['08_moving_downward_claw_finger']=lay_flat(PRINT_PARTS['08_moving_downward_claw_finger'])

# Assemble models from original geometry; yaw/tower/arm positions correspond to HOME.
ASSEMBLY_PARTS = {
    'base_pedestal': pedestal_base(),
    'A_servo_mount_cap': servo_A_cap().translate((0,0,44)),
    'yaw_disc': rotating_turntable().translate((0,0,60)),
    'elbow_pedestal': elbow_pedestal().translate((0,0,65)),
    'rigid_lifting_arm':lifting_arm().rotate((0,0,0),(1,0,0),90).translate((0,-10,107)),
    'wrist_servo_C_mount':wrist_servo_C_bracket().translate((110,-5,74)),
    'fixed_claw_jaw':fixed_jaw_assembled().translate((110,-5,69)),
    'moving_claw_jaw':moving_jaw_assembled().translate((110,-5,65)),
}

# Simplified THREE gray motor bodies and horns to make assembly comprehensible.
# These are visual reference components only, never printable parts.
def servo_dummy_vertical_A():
    p=box(22.8,12.2,27,5.3,0,27)
    p=p.union(box(34,12.8,2.3,5.3,0,42.5))
    for x in (-9,19.6):
        p=drill_z(p,x,0,2.2,41,5)
    p=p.union(cq.Workplane('XY').circle(2.7).extrude(7).translate((0,0,53)))
    return p

def servo_dummy_horizontal_B():
    p=box(22.8,25,12.2,5.3,12,101)
    p=p.union(box(34,2,13.2,5.3,-1,100.5))
    p=p.union(cq.Workplane('XY').circle(3).extrude(6).rotate((0,0,0),(1,0,0),90).translate((0,-5,107)))
    return p

def servo_dummy_vertical_C():
    p=box(22.8,12.2,27,115.3,-5,74)
    p=p.union(box(34,12.8,2.3,115.3,-5,73))
    p=p.union(cq.Workplane('XY').circle(3).extrude(7).translate((110,-5,67)))
    return p

REFERENCE_MOTORS = {'MG90S_A_BASE_REFERENCE':servo_dummy_vertical_A(),
                    'MG90S_B_ELBOW_REFERENCE':servo_dummy_horizontal_B(),
                    'MG90S_C_CLAW_REFERENCE':servo_dummy_vertical_C()}
# Stock plastic servo horn silhouettes at the driven joints (REFERENCE ONLY).
# In hardware use YOUR servo's actual horn and supplied center retention screw.
REFERENCE_HORNS = {
    'HORN_A_REFERENCE_NOT_PRINT':box(25,5,2,0,0,58),
    'HORN_B_REFERENCE_NOT_PRINT':box(25,2,5,0,-9,104.5),
    'HORN_C_REFERENCE_NOT_PRINT':box(24,5,2,110,-5,69),
}


# Save all geometry.
volumes={}
for name,s in PRINT_PARTS.items():
    shape=s.val()
    if not shape.isValid(): raise RuntimeError(f'INVALID SOLID: {name}')
    if len(s.solids().vals()) != 1: raise RuntimeError(f'NOT ONE BODY: {name}, n={len(s.solids().vals())}')
    cq.exporters.export(s,str(ROOT/'STEP'/f'{name}.step'))
    cq.exporters.export(s,str(ROOT/'STL'/f'{name}.stl'),tolerance=0.085,angularTolerance=0.18)
    bb=shape.BoundingBox()
    vol=shape.Volume(); volumes[name]=vol
    print(f'{name:<44} {vol:9.1f} mm³  {bb.xlen:.1f} x {bb.ylen:.1f} x {bb.zlen:.1f} mm')

assy=cq.Assembly(name='Blackjack_Arm_V2_HOME_reference')
colors={
 'base_pedestal':cq.Color(0.13,0.17,0.24),
 'A_servo_mount_cap':cq.Color(0.95,0.38,0.13),
 'yaw_disc':cq.Color(0.95,0.38,0.13),
 'elbow_pedestal':cq.Color(0.13,0.17,0.24),
 'rigid_lifting_arm':cq.Color(0.95,0.38,0.13),
 'wrist_servo_C_mount':cq.Color(0.13,0.17,0.24),
 'fixed_claw_jaw':cq.Color(0.95,0.38,0.13),
 'moving_claw_jaw':cq.Color(0.95,0.38,0.13),
}
for name,s in ASSEMBLY_PARTS.items():
    assy.add(s,name=name,color=colors[name])
for name,s in REFERENCE_MOTORS.items():
    assy.add(s,name=name,color=cq.Color(0.65,0.69,0.73))
for name,s in REFERENCE_HORNS.items():
    assy.add(s,name=name,color=cq.Color(0.88,0.87,0.79))
assy.save(str(ROOT/'reference'/'00_V2_ASSEMBLY_WITH_3_SERVO_MOCKUPS_DO_NOT_PRINT.step'))

# Re-export stand-alone assembly of PRINTABLE SOLIDS ONLY (also NOT a print job).
printassy=cq.Assembly(name='Blackjack_Arm_V2_Home_Printable_Parts')
for name,s in ASSEMBLY_PARTS.items():printassy.add(s,name=name,color=colors[name])
printassy.save(str(ROOT/'reference'/'01_V2_ASSEMBLY_PRINTED_PARTS_ONLY.step'))

import json
(ROOT/'reference'/'part_volumes_mm3.json').write_text(json.dumps(volumes,indent=2))
print('DONE: exported',len(PRINT_PARTS),'individual watertight CAD part candidates, and two STEP assembly references')
