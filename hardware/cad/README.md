# CAD

Every part the team made, as drawn for the print shop and the laser cutter (revision v10).

| Folder | What is in it |
| --- | --- |
| [`3d-print/STEP/`](3d-print/STEP/) | The 15 printed parts as STEP, for CAD |
| [`3d-print/STL/`](3d-print/STL/) | The same parts as STL, for the slicer |
| [`laser/`](laser/) | The two cutting sheets as DXF, with a preview of each |
| [`laser/single_parts/`](laser/single_parts/) | Each laser-cut part on its own, as DXF and STEP |

`pickmate-v6-render.png` is a render of the whole machine from an earlier revision (v6).

## Printed parts

| Part | Print | STEP | STL |
| --- | --- | --- | --- |
| Dropper A, body | 1 | [STEP](3d-print/STEP/dropper_A_body_M4x10.step) | [STL](3d-print/STL/dropper_A_body_M4x10.stl) |
| Dropper A, drum | 1 | [STEP](3d-print/STEP/dropper_A_drum_M4x10.step) | [STL](3d-print/STL/dropper_A_drum_M4x10.stl) |
| Dropper B, body (longer tray, drum and exit) | 1 | [STEP](3d-print/STEP/dropper_B_body_M4x25.step) | [STL](3d-print/STL/dropper_B_body_M4x25.stl) |
| Dropper B, drum | 1 | [STEP](3d-print/STEP/dropper_B_drum_M4x25.step) | [STL](3d-print/STL/dropper_B_drum_M4x25.stl) |
| Flanged roller that drives the cardboard belt | 1 | [STEP](3d-print/STEP/drive_roller.step) | [STL](3d-print/STL/drive_roller.stl) |
| Flanged roller at the other end of the belt | 1 | [STEP](3d-print/STEP/idler_roller.step) | [STL](3d-print/STL/idler_roller.stl) |
| Axle for the idler roller | 1 | [STEP](3d-print/STEP/idler_axle.step) | [STL](3d-print/STL/idler_axle.stl) |
| Belt tension clamps | 2 | [STEP](3d-print/STEP/tension_clamp_x2.step) | [STL](3d-print/STL/tension_clamp_x2.stl) |
| Ties between the two side plates | 4 | [STEP](3d-print/STEP/cross_tie_x4.step) | [STL](3d-print/STL/cross_tie_x4.stl) |
| Supports the belt between the rollers | 1 | [STEP](3d-print/STEP/belt_slide.step) | [STL](3d-print/STL/belt_slide.stl) |
| FC-51 sensor mounts, one glued to each acrylic cover | 2 | [STEP](3d-print/STEP/ir_bracket_x2.step) | [STL](3d-print/STL/ir_bracket_x2.stl) |
| Guides screws off the end of the belt into the box | 1 | [STEP](3d-print/STEP/discharge_chute.step) | [STL](3d-print/STL/discharge_chute.stl) |
| The sorting box with 4 sections; screws onto the servo horn | 1 | [STEP](3d-print/STEP/sorting_box_4_bays.step) | [STL](3d-print/STL/sorting_box_4_bays.stl) |
| Holds the MG90S servo that turns the sorting box | 1 | [STEP](3d-print/STEP/servo_cradle.step) | [STL](3d-print/STL/servo_cradle.stl) |
| Spacers for the 3 driver boards, 4 each | 12 | [STEP](3d-print/STEP/uln2003_spacer_x12.step) | [STL](3d-print/STL/uln2003_spacer_x12.stl) |

About 181 g of filament in all, about ₹2,085 at ₹11.5 per gram with 3 walls and 20% infill. The
cost of each part is in [`3d-print/PickMate_v10_print_cost.xlsx`](3d-print/PickMate_v10_print_cost.xlsx).
The dropper file names carry the screw each dropper was drawn for: M4 × 10 mm for A, M4 × 25 mm for B.

## Laser-cut parts

All 3 mm thick. The DXF files are in millimetres at 1:1, and every line is a through cut.

| Part | Material | Cut | DXF | STEP |
| --- | --- | --- | --- | --- |
| Side plate, left | 3 mm MDF, 246 × 82 mm | 1 | [DXF](laser/single_parts/side_plate_L.dxf) | [STEP](laser/single_parts/side_plate_L.step) |
| Side plate, right (motor side) | 3 mm MDF, 246 × 82 mm | 1 | [DXF](laser/single_parts/side_plate_R_motor_side.dxf) | [STEP](laser/single_parts/side_plate_R_motor_side.step) |
| Dropper cover | 3 mm clear acrylic, 56.6 × 81.4 mm | 2 | [DXF](laser/single_parts/dropper_cover.dxf) | [STEP](laser/single_parts/dropper_cover.step) |

| Sheet to cut | Sheet size | Cut length | Pierces |
| --- | --- | --- | --- |
| [`laser/MDF_3mm_sheet.dxf`](laser/MDF_3mm_sheet.dxf): both side plates | 256 × 179 mm | about 2,846 mm | 32 |
| [`laser/clear_acrylic_3mm_sheet.dxf`](laser/clear_acrylic_3mm_sheet.dxf): both covers | 128 × 91 mm | about 703 mm | 4 |

| MDF sheet | Acrylic sheet |
| --- | --- |
| ![MDF sheet](laser/MDF_3mm_sheet_preview.png) | ![Acrylic sheet](laser/clear_acrylic_3mm_sheet_preview.png) |
