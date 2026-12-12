# Blackjack Robot Arm — V3 (MG90S + YOUR ORIGINAL SERVO ACCESSORIES)

**Designed for your ECE 453 Rainbot / Blackjack robot.** V3 revises the V2 photo-inspired arm: one rotating pedestal, one rigid lifting link, and two downward-facing fingers. Exactly three powered MG90S servos. This is a **parametric, unprinted prototype**: STEP and STL files were generated and checked for valid meshes and neutral-pose printed-part interference, **but no physical MG90S, horn, screw, or 3D-printed part was measured or tested**. **Do not spend money on extra hardware until you complete the three small fit tests.**

## Hardware target (owned hardware only)

You own six MG90S servos and six sets of horns/screws; **install only 3 servos**. Based on your photo, you have approximately 12 short and 18 long bundled screws plus multiple horns. Your tape-measure dimensions (short screw ~3 mm across × 5.5 mm long; long ~4.7 mm across × 9.5 mm long) are NOT accurate thread-diameter specifications and may describe the head diameters. The CAD uses **undersized printed screw pilots, not assumed M3 / M4.7 bolt threads**. Try the screw gauge and never force a screw into a too-small print.

### Planned screw budget — 18 long + 3 short, no nuts or bolts

| Connection | Long screws from six sets | Short servo center screw |
| --- | ---: | ---: |
| A, B, C servo *mounting ears*: 2 each | 6 | 0 |
| Three stock horns to 3D-printed moving pieces: 2 each | 6 | 0 |
| 02 cap to 01 pedestal | 2 | 0 |
| 04 B pedestal to 03 turntable | 2 | 0 |
| 06 wrist to 05 arm (printed locator + screw) | 1 | 0 |
| 07 fixed jaw to 06 wrist (two printed pins + screw) | 1 | 0 |
| Stock horn **to each servo output spline** | 0 | 3 |
| **Total nominal** | **18** | **3** |

**Reality check:** horn mounting holes vary by manufacturing batch; the horn-to-part holes in CAD are *starter pilot positions*, not a guarantee. If your horn hole spacing doesn't match the two pilots, use your real horn as a template and make matching pilots in PLA. Screw insertion direction and length also must be confirmed physically; the pilot size is a test parameter, not a manufacturing-certified fit. **If either horn cannot be attached securely, buy or borrow the correct fastener rather than relying on tape at a powered joint.**

## Mechanism / motions

| MG90S | Location / shaft axis | Blackjack gesture |
| --- | --- | --- |
| **A — base** | Hollow pedestal; shaft vertical ↑ | **STAND:** oscillate the entire upper structure left/right for 5 s, center |
| **B — pitch** | Tall rear upright; shaft horizontal toward the arm | **HIT:** rock rigid arm up/down for 5 s, rest; **DOUBLE:** raise arm high for 5 s, lower |
| **C — claw** | Wrist; output shaft vertical ↓ | **SPLIT:** swing *one* dangling claw finger horizontally away from its stationary partner for 5 s, close |

The small angle near the wrist is an **integral bend in the rigid lifting link**, not a fourth powered joint. This robot is a gesture display, not a gripper for picking up cards or objects. A single moving claw finger is enough to create left/right opening as viewed from above. Keep motion limits conservative to avoid a collision or cable winding.

## Contents

- `STL/` — 13 individual printable meshes; **01–08** are the eight main printed arm parts.
- `STEP/` — matching 13 solid geometry files for importing individual parts into Onshape. Imported STEP is editable solid geometry, **not original Onshape feature history**.
- `reference/00_V3_ASSEMBLY_WITH_SERVO_PLACEHOLDERS_DO_NOT_PRINT.step` — assembled neutral pose with simplified gray servo bodies and yellow stock-horn **stand-ins**. Not for printing and **not mates/animation**.
- `reference/01_V3_PRINTED_PARTS_ASSEMBLY_DO_NOT_PRINT.step` — neutral-position arrangement without electronics, also NOT a single print job.
- `images/` — CAD visualization references; these do not establish hardware fit.
- `source/generate_cad.py` — full parametric CadQuery generator (dimensions, pilot sizes, motor spacing, and CAD exports); `source/validate_and_render.py` checks meshes and produces pictures.
- `reference/VALIDATION_REPORT.txt` — static geometry checks; physical prototype not tested.

### Print list

| File number | Main purpose | Quantity | Important notes |
| --- | --- | --- | --- |
| 01 | Stable base / hollow wiring pedestal | 1 | Flat bottom on bed; needs no purchased bearing |
| 02 | Servo A cap | 1 | Flat; screw to pedestal with two long screws |
| 03 | Rotating turntable | 1 | Stock **double-arm / cross** horn attaches to underside |
| 04 | Servo B tall upright | 1 | Flat foot on bed; bracket bolts to turntable with two bundled screws |
| 05 | Single rigid arm | 1 | Flat; horn at round end, integrated locator nub at wrist end |
| 06 | Servo C wrist bracket | 1 | Flat plate on bed; vertical attachment ear may need local supports |
| 07 | Fixed finger | 1 | Pre-oriented on side to print; one screw + two pins |
| 08 | Moving finger | 1 | Pre-oriented on side; *check supports* for round horn seat / horizontal shank |
| **09** | **PRINT FIRST: body clearance coupon** | 1 | Check your real Miuzei housing and ear-hole alignment |
| **10** | **PRINT FIRST: screw size gauge** | 1 | 1.5/1.7/1.9/2.1/2.3/2.5/2.7 mm holes; labels embossed |
| **11** | **PRINT FIRST: horn attachment test** | 1 | Check the supplied plastic horn against the approximate ±9.5 mm pilots |
| 12 / 13 | Optional 1 / 2 mm shims | as needed | Only if servo horn-to-part vertical/axial gaps need adjustment |

**Important orientation warning:** For each mesh use Bambu Studio “Place on face” / auto-orient and inspect the layers before printing. 07 and 08 are already side-oriented but 08's circular seat may still need supports. The servo body's screw-ear location, wire exit, horn radius, and hub height are only approximated. Supports may be needed under some lips/bridges. Do not scale the prints nonuniformly.

Recommended trial PLA settings for the Makerspace X1C/X1E: 0.4 mm nozzle, 0.20 mm layer height (0.16 mm optional for the horn areas), 3–4 walls, 20–25% gyroid infill, 5 top/bottom layers, 100% size, supports as previewed by slicer. Actual print cost is the **Bambu Studio filament estimate × Makerspace current price/gram**, not the volume of a solid CAD model.

## No-caliper testing workflow — *do this before printing 01–08*

1. Print `10_PRINT_FIRST_screw_size_gauge.stl`. Compare **threaded shaft** (not head) with the holes; test a **long screw**, turning gently by hand into a hole. A hole should hold without splitting PLA. Do not power drive. Change `CAP_PILOT` and `SERVO_EAR_PILOT` in source if needed and re-export before printing full parts.
2. Print `09_PRINT_FIRST_servo_fit_coupon.stl`. Insert the **actual** servo housing gently: slide-in fit, no significant wobble, no forcing. Check ear-hole centers. If it is tight, widen BODY_L / BODY_W by 0.2–0.4 mm, then regenerate. If the case fits but ears don't line up, change EAR_CENTERS. A small hand file can improve a mild mismatch.
3. Print `11_stock_horn_alignment_test.stl`. Place the **actual** stock horn over the central access hole. Compare the holes. If the two pilots at ±9.5 mm do not line up with one of your stock horn pairs, mark two hole positions using the horn as a template and drill pilot holes in the test piece. Decide what works **before printing 03, 05 and 08**. Use the double-arm horns for A/B and single-arm or double-arm horn for C, whichever matches the link.
4. Mount the horn to the printed piece using **bundled long screws** at its outward arm holes; use the original **short screw only at the motor's output shaft center**. Never use the short shaft screw as a structural self-tapper into PLA. Verify the center screw remains accessible through the printed link's 6 mm clearance hole.

No precision caliper is required for these trials, but physical test prints and hole correction **are required** for a reliable result. Typical MG90S family external dimensions vary by source and clone; see manufacturer/vendor data rather than treating the tape-measure dimensions as exact.

## Mechanical assembly — general instructions

**Before attaching horns: center all three servos electronically to neutral** and select the desired horn angular orientation. Do not force any servo horn past its powered travel.

1. **A:** Insert base servo through cap 02 with shaft UP and case hanging into pedestal 01. A case window is present; flange-ear screw pilots are *blind*. Use two bundled long screws in the ears if they fit, or a snug tape/zip-tie retainer for temporary prototyping. Pass wires down into hollow base and out front port. Fix cap 02 on base 01 using 2 bundled long screws; optional tape around seam, not on rotating joint.
2. **A horn and 03 turntable:** Use two long screws to secure a supplied double-arm/cross horn flat to the underside of disc 03 via pilot holes, adjusting pilot locations if the real horn differs. Important: the hole through the disc center is *only* screwdriver access for the stock center shaft screw. The top of 02 and underside of 03 should not scrape; use 12/13 optional spacing only if it does not compromise spline engagement / center screw reach.
3. **B pedestal / disc:** Attach 04 to top of 03 using 2 long screws inserted **from underside of 03** into the two **blind pilots in 04 foot**. Do this BEFORE fitting the turntable to servo A. The upright foot has a center access hole to reach A's output shaft center screw. Finally push stock A horn onto the centered metal servo shaft and install original center screw down through the upright/turntable access holes.
4. **B:** Mount motor B into the tall upright 04 so the output shaft points toward the front (toward the arm). Use two long screws in servo ears / blind plate pilots. Attach a second supplied double-arm horn to round root of 05 using two long screws in horn pilots. Center and connect horn to servo B metal shaft with one original short center screw through round arm opening. **Check axial gap and use a 1–2 mm shim only as needed**, keeping the horn mechanically supported. Arm must clear the tower when raised and lowered.
5. **Wrist:** Place the small printed locator on 05 into the 06 upright ear socket (the servo-horn side and attachment ear are on **opposite faces** of the arm). Insert one long screw **through the wrist ear** into the corresponding blind pilot on arm 05. Don't overtighten: a long screw is not a machine bolt and it should not bottom out or strip the PLA. If insecure, secure with additional tape/adhesive or revise print; do NOT operate it in the air with a loose wrist.
6. **C:** Install servo C with shaft facing DOWN through wrist 06. Use two long servo-ear screws in the blind plate pilots. Attach your third stock horn to moving finger 08 using two long screws, then the original short center screw from beneath the printed access opening onto servo C shaft. Confirm servo motion rotates the claw tip *sideways in the XY plane*. Never glue or screw the rotating piece to stationary wrist.
7. **Fixed finger:** Fit the two small printed studs of finger 07 into sockets on underside of 06. Insert one long screw **from top of wrist 06** into its blind pilot in the fixed finger. Ensure clearance at HOME and throughout SPLIT. The two orange fingers should not touch during operation.
8. **Hand-test first:** disconnect power and verify each joint can move through expected range without cables binding or parts catching. Start powered servo commands at small angles and slow rates. Provide separate 5V current-capable power, shared MCU ground, and strain relief; **don't power three MG90S directly from the microcontroller GPIO or USB regulator**.

## Onshape and Bambu Studio

- **Onshape:** Open your existing `453_Rainbot_arm` document. Import **individual** `STEP/01…08` to get separate part tabs. Import `reference/00_V3_ASSEMBLY_WITH_SERVO_PLACEHOLDERS_DO_NOT_PRINT.step` as a *separate reference tab*. You can use this as positioning guidance for an Assembly with Revolute mates: A yaw about vertical Z, B pitch about horizontal Y, C finger swing about wrist's local vertical. Static STEP doesn't carry mates or a motion program.
- **Bambu Studio:** Import `STL/09`, `10`, `11` first; select PLA and slice. After passing fit checks print 01–08. Do not print `reference/*.step`. Only print 12/13 if your actual servo shaft/horn heights require one.
- **CAD changes:** Change the first constants in `source/generate_cad.py` and re-run using Python with `cadquery` installed. Running `source/validate_and_render.py` checks watertight exported meshes and interference in the reference home pose.

## Known limitations / warnings

- **NOT validated on your specific servos.** No physical measurements, zero prototype prints or load tests. The screw gauge does not substitute for verifying the actual horn holes and center shaft screw.
- Servo reference bodies are intentionally simplified and may render partially inside/near the printed parts. They are not mechanically certified motor models.
- A, B and C shaft stack-up height needs practical adjustment. The 1/2 mm optional spacers are experimental; don't reduce output-spline engagement.
- The elbow is cantilevered from a micro-servo output shaft; keep the whole arm lightweight. Avoid high-speed reversals, high angles, and grasping objects.
- Tapping bundled screws repeatedly into PLA can strip blind pilots; do not overtighten. If a joint fails the fit test, the honest fallback is a correctly sized screw or redesign, rather than claiming tape alone can hold a rotating joint.
- Check the printer's support preview carefully for 07/08 and the upright frame; revise orientation if necessary.
- Electrical and firmware programming are **not included** in this CAD package; it defines only the moving mechanism and prototype hardware connections.

