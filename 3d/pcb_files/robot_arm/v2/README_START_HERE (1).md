# BLACKJACK ROBOT ARM V2 — 3× MG90S, PHOTO-INSPIRED REDESIGN

**Status:** New parametric CAD prototype and motion previews. CAD-geometry checks passed; **NOT physically printed or tested**. Print the servo fit coupon before the main robot.

## 1. What is different from V1?

V2 replaces the tall four-post stand and flat gripper with a **compact cylindrical pedestal, rotating circular platform, one rigid lifting arm, and two downward-hanging claw fingers** like the reference photo. It still uses **exactly three MG90S servos**:

| Motor | Where the motor is | Shaft orientation at home | What it does |
|---|---|---|---|
| **A — base** | In the hollow pedestal, under the round cap | Vertical, up | STAND — swing upper structure left/right |
| **B — raising arm** | In the upright vertical support | Horizontal, toward the visible side | HIT — bounce arm; DOUBLE — raise arm high |
| **C — claw** | At the front in a horizontal mounting plate | Vertical, down | SPLIT — swing one hanging claw finger SIDEWAYS |

**IMPORTANT:** There is only **one powered raising hinge**. The short angled bend near the gripper is part of the *rigid* lifting arm, not a separately powered elbow. The reference photo visually contains more joints than three servos can independently actuate. **One claw finger is fixed; the other is servo-driven**, rather than two mechanically synchronized fingers. They hang down and separate in the left/right (horizontal) direction in home position. No external gears are needed: each MG90S already contains a gearbox, and its *supplied plastic horn* bolts to the rotating part.

## 2. Files in this package

- `STL/` — **11** individual printable STL models (8 assembly parts + small fit coupon + 2 optional shims). Do not print every file automatically; read list below.
- `STEP/` — matching **11** editable STEP solid models. Import these as individual Onshape tabs.
- `reference/00_V2_ASSEMBLY_WITH_3_SERVO_MOCKUPS_DO_NOT_PRINT.step` — the V2 assembled HOME pose, with **3 simplified gray servos** and 3 yellowish horn stand-ins. Import into Onshape *after* the individual STEP parts. **This is a static pose, not mates, and MUST NOT BE PRINTED.**
- `reference/01_V2_ASSEMBLY_PRINTED_PARTS_ONLY.step` — another static home reference without the gray motor mockups; also DO NOT PRINT.
- `images/v2_assembly_3quarter.png`, `images/v2_front_detail.png`, `images/v2_top_view.png` — CAD preview screenshots.
- `images/v2_motion_split.gif`, `...stand.gif`, `...hit.gif`, `...double.gif` — **kinematic animation illustrations**. The motion is shown by transforming CAD components; STEP import into Onshape does *not* preserve these animations.
- `source/generate_cad.py` — the **editable parametric CadQuery 2.x CAD source**, including all 3 mounting dimensions and geometry.
- `source/render_previews.py`, `source/render_motion_gifs.py` — optional scripts for CAD renders.
- `firmware/blackjack_gestures_arduino.ino` — Arduino Servo.h demo using three servos, four motions, and five-second actions. Adapt pin assignments/control API to your microcontroller.
- `BOM_and_print_plan.csv` — inventory / quantities / notes.

## 3. Print these FIRST, and print these ONLY after fit is verified

| Number | File prefix | Qty | Function | Basic orientation |
|---|---|---|---|---|
| **09** | `09_servo_fit_coupon_PRINT_FIRST` | 1 | Test real Miuzei body clearance and mounting holes | Flat as provided |
| 01 | `01_base_with_hollow_pedestal` | 1 | 112×90 mm base with hollow, 60 mm dia pedestal | Big flat base on bed; hollow shell extends upward |
| 02 | `02_MG90S_A_servo_mount_cap` | 1 | Body cutout + flange screw holes for A | Flat |
| 03 | `03_yaw_rotating_disc` | 1 | Connect A stock horn to upper structure | Flat |
| 04 | `04_servo_B_elbow_pedestal` | 1 | Upright B housing window + lower attachment foot | Flat rectangular foot on bed; support servo window bridge if slicer calls for it |
| 05 | `05_rigid_lifting_arm` | 1 | Rigid arm; elbow horn root; wrist bolt holes | Flat as exported |
| 06 | `06_servo_C_vertical_wrist_mount` | 1 | C servo body window + lateral hanging claw mount | Flat wrist plate on bed, mounting ear points up |
| 07 | `07_fixed_downward_claw_finger` | 1 | Stationary claw finger | Supplied STL is ALREADY laid on its side for printing |
| 08 | `08_moving_downward_claw_finger` | 1 | Jaw attached to C stock horn | Supplied STL is ALREADY laid on its side for printing |
| 10/11 | `10_horn_height_shim_1mm_optional` / `11_horn_height_shim_2mm_optional` | As needed | Adjust spacing between horn and printed link/disc | Flat; **only if needed** |

**Bambu Studio / PLA starting settings:** X1 Carbon/X1E, 0.4 mm nozzle, 0.20 mm layers (0.16 mm for the two jaws), 3–4 wall loops, 20–25% gyroid infill, 5 top/bottom layers, supports only where slicing indicates, and 100% scale. Don't print assembly-reference STEP files. Slicer-estimated grams (including supports/brim) are the final accurate material estimate. If the quoted makerspace price remains $0.02/gram, material expense is `grams × $0.02`; no price is guaranteed by this CAD.

## 4. MG90S servo fit assumptions and *must-measure* values

Nominal examples online for MG90S body: **22.8 × 12.2 × 28.5 mm**; actual Miuzei samples, tabs, horn hubs, screws, and body outlines can vary. This CAD uses:

| Parametric variable in `generate_cad.py` | V2 default | Meaning |
|---|---:|---|
| `SERVO_BODY_LENGTH` | 23.8 mm | rectangular long-axis CUTOUT (clearance added) |
| `SERVO_BODY_WIDTH` | 13.2 mm | rectangular short-axis CUTOUT |
| `SERVO_TAB_CENTERS` | 28.6 mm | screw center-to-center on long-axis tabs — **VERIFY** |
| `SERVO_TAB_HOLE_D` | 2.35 mm | through-hole diameter for small mounting screws — **VERIFY** |
| `SHAFT_OFFSET_X` | 5.3 mm | estimated shaft offset from body center — **VERIFY** |

**Test:** Slide one real MG90S into `09_servo_fit_coupon_PRINT_FIRST.stl`, check the housing slides in with a little clearance without forcing it, and see whether both flange holes align. Also physically check your supplied horn against the two slot patterns on `03`, `05`, and `08`; these are adjustable through slots but may need repositioning. There is *no 21T or 25T spline model*: do not attempt to press-fit a printed spline onto the MG90S motor shaft.

## 5. Additional hardware (not 3D-printed)

- **3× MG90S** servos already owned, with **3× matching plastic servo horns** and their **original center shaft-retaining screws**. Horn sizes differ across packs.
- **6× M2-size bolts (~8–12 mm), nuts and washers**, or your stock servo-ear screws where appropriate (2 per servo); verify actual ear holes and local room first.
- **4× M3×10–12 mm** self-tapping/pilot screws to hold the top cap onto the hollow pedestal; pilot holes are **2.55 mm**. Don't over-tighten PLA. M3 inserts are an alternative after redrilling.
- **4× M3×16 mm + nuts** to bolt the upright tower foot onto the rotating disc. The combined printed thickness is roughly 11 mm; check screw grip and access.
- **2× M3×16 mm + nuts** to join lifting arm and wrist vertical mounting flange.
- **2× M3×16 mm + nuts** to fasten fixed finger under the wrist plate.
- Small screws for *each actual plastic horn's* two arm holes (may be bundled with servo pack). Use appropriately sized screws/bolts in the provided slots; the center shaft-retaining screw goes into the metal shaft only, **never into a printed hole**.
- Optional small nylon washers or spacers for friction and height. Optional adhesive rubber feet or a weight/wooden base to keep the robot from tipping when the raised arm swings.
- Regulated **5 V supply ~3 A or appropriately rated for simultaneous stall/current surges**, three servo signal wires, a microcontroller PWM/servo control interface, common ground. **Do not draw all servo current from a microcontroller USB/5V pin.**

**WARNING:** Servo mounting parts in this prototype are flat plates with slots and holes; assembly depends on the specific plastic horns/screws. Some small screws/horn holes may need to be enlarged, shifted, or drilled. The gray servo models and beige horn bars are *schematic*, not manufacturing-accurate 3D scans of the exact Miuzei hardware.

## 6. Detailed assembly sequence

1. **Measure, test-fit, and dry fit the three horns.** Print `09` only. If dimensions differ, change numbers in `source/generate_cad.py`, regenerate STEP/STL, and re-import the modified pieces into your Onshape project.
2. **Mount servo A in cap `02`.** With the shaft pointing **UP**, slide A through the 23.8 × 13.2 mm opening so its flange sits against the *underside* of the cap. Secure its two tab holes with appropriate screws/bolts. Route wire down the hollow cylinder.
3. **Attach cap to pedestal `01`.** Feed A's wire into the hollow cavity and out the rectangular side port. Bolt the round cap to the pedestal with four M3 screws at the cardinal positions. Keep the center servo horn area clear.
4. **Center servo A electronically**, then attach its stock plastic horn on the shaft and install the supplied center retaining screw. Hold `03` over the motor so its underside is against the horn. Use the two radial slots in `03` and suitable small screws to fasten the actual horn to the underside of `03`. The plastic disc must **NOT** rub against the fixed cap. **The reference uses nominal ~11 mm cap-to-disc height, which depends on the actual motor/horn stack.** Trim/space or revise if needed.
5. **Bolt upright tower `04` on top of yaw disc `03`** with four M3 bolts through the matching 36×28 mm hole pattern. Inspect access to servo A's center retention screw through the tower foot; tighten that screw *before* covering it.
6. **Mount servo B in upright bracket `04`.** Its metal output shaft faces toward the front (the side carrying arm `05`). Pass motor body through the vertical 23.8×13.2 mm cutout and fasten the mounting ear holes. Use stock B horn. Center servo B before horn installation.
7. **Attach lifting arm `05` to servo B horn.** Use the center access hole and two radial screw slots at the big circular end of arm `05`. Check that horn sits flush and the arm can swing **up** with a gentle hand check while POWERED OFF (do not force servo gearbox stops). Arm + wrist should not touch the upright support through its intended range.
8. **Attach wrist mount `06` to end of arm `05`.** The two holes near the *end of the lifting arm* align with the two through holes in the *vertical wrist bracket ear*. Fasten with two M3 bolts and nuts. The wrist plate should be **horizontal when the arm is in its low/home position**.
9. **Insert servo C into wrist `06`** with its output shaft pointing **DOWN**, with the mounting ears snug under the plate. Secure it with two servo-mount screws/bolts. Center it before attaching the horn.
10. **Bolt fixed claw finger `07` under wrist plate `06`.** Match the two holes at the far-side edge of the wrist plate. The finger hangs vertically down.
11. **Attach moving claw finger `08` to servo C's supplied plastic horn.** The small circular hub goes beneath C horn and attaches via its own central access hole and radial slots. The second prong hangs down alongside the fixed one and opens **left/right** when the shaft turns. Check collision throughout its entire planned movement and adjust horn angle. The jaw can be set about 1–4 mm apart in a nominal *closed* pose, but real clearance depends on servo and horn tolerances.
12. **Route wires with slack** for base yaw and elbow raising. Use clips or small zip ties; there must be slack for a +/-30° base turn. Do NOT twist wire tightly at the joint. Use three separate signal pins and a common ground.
13. **Calibrate one motion at a time**, starting with +/-10 degrees (Servo A stand, Servo B hit/double, Servo C split). Increase range gradually until distinct but safe. Never drive a servo against a hard mechanical stop.

## 7. Motion plan and 5-second timing

**HOME:** centered base, lowered arm, claw closed. The Arduino demo labels neutral servo positions `BASE_HOME=90`, `ARM_HOME=45`, `CLAW_HOME=60`. These are arbitrary electrical command angles; **physical arm angle depends on horn indexing and may be reversed**.

| Command | Mechanism | Movement example during 5 seconds | Return |
|---|---|---|---|
| `P` / SPLIT | C | Open claw toward one side, hold | Close |
| `S` / STAND | A | Sweep base left/right repeatedly | Center |
| `H` / HIT | B | Bounce arm between low and intermediate height | Low |
| `D` / DOUBLE | B | Raise arm higher, hold | Low |

Five-second **gesture interval** followed by a smooth return to HOME; return time may extend slightly beyond the 5 seconds. Start with small motion limits. The GIF animation previews show *intended rotations* only, not a powered performance test.

## 8. Onshape instructions

**Option A — inspect assembled model:** In `453_Rainbot_arm`, click bottom-left `+` → `Import`, choose ONLY `reference/00_V2_ASSEMBLY_WITH_3_SERVO_MOCKUPS_DO_NOT_PRINT.step` → **Import to this document** → no composite part → Import. Open the new tab and press `F`. Gray simplified mock bodies show the three motor locations. This STEP will not animate on its own.

**Option B — customize:** Select all individual `.step` models in `STEP/` (without reference files), import as distinct tabs to the same Onshape document. Edit imported solids with `Transform`, `Extrude`, `Boolean`, `Hole`, or remodeling sketches; STEP parts generally have no original Onshape feature history. The editable source of the actual parametric geometry is `source/generate_cad.py`. The `00_...` assembled reference is not printable as one object.

**Option C — demonstrate movement in Onshape:** Make a dedicated Onshape assembly from `01`–`08` and add revolute mates at servo A shaft (vertical), B shaft (horizontal), and C shaft (vertical). Rigidly mate the fixed parts to their proper driver groups. Right-click an individual revolute mate -> Animate. You will need to insert mechanical components separately; a STEP reference imported as a Part Studio does not have mates.

## 9. Printing cost and prototype policy

At a **hypothetical price of $0.02/g**, a slicer report of 150 g for each completed set would mean **$3.00/arm**. Actual cost depends on slicer-generated mass (including support and waste). The Bambu Studio estimated *filament grams* is authoritative for the selected settings. Print ONE test coupon, then ONE complete arm, not three full arms at once.

## 10. Inspection checklist before full print

- [ ] Confirm real servo flange hole center spacing and horn hole pattern against coupon/STEP.
- [ ] Confirm cap-to-turntable axial spacing: actual servo A horn must sit flush and leave clearance.
- [ ] Confirm servo B horn coupling arm `05` and bracket without rubbing.
- [ ] Confirm moving jaw C horn-to-plate clearance and sideways opening direction.
- [ ] Confirm wiring cannot snag during +/-30 degree base sweep and raising arm.
- [ ] Verify power supply and that 3 motors can share an appropriately rated ground.
- [ ] Print second iteration only after mechanical test.

## 11. Limitations (read before treating as production ready)

This is a **geometry-tested, editable first prototype**, not a commercially validated robot. The script generated one watertight body per STL; main parts were checked for static and several moving-pose geometric intersections and no collisions were found among the *printed parts* in those poses. The servos and horns are simplified conceptual models; their precise actual size, tabs, horn pitch circle, torque under dynamic load, wire routing, fastener access, and friction must be physically checked. Minor slot enlargement, shims, or moving the wrist ear may be needed. Joint loads are carried mainly by the MG90S horn/output shaft, so use lightweight PLA, modest speed and gesture angles, and support/shim if wobble appears. Do NOT print the assembly reference as one piece.
