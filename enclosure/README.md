# Wall enclosure for the HA eInk dashboard

**172 × 134 × 34 mm** assembled. The display mounts to the front frame. The Uno R4 WiFi and PowerBoost 500C stay on the wall plate when the battery comes out. The separate hatch carries the cell on two adjustable soft straps.

| Front with the [sample dashboard](../docs/dashboard-plan.md) | Wall side with the battery hatch installed |
| --- | --- |
| ![Display frame with lower vents and charger access](front.png) | ![Rear keyholes and four countersunk battery hatch screws](rear.png) |

These are CAD previews. The colors are illustrative. Screws, straps and wiring are omitted from the exterior views.

## Start with the fit sheet

Print the [two-page template](fit-sheet.pdf) on US Letter at **actual size**. Check the 100 mm bar with a ruler. Place the module on page 1 and the boards on page 2. Page 2 looks into the wall plate from the room, so the hatch appears on the right. It appears on the left when you turn the unit over.

| Check on your parts | Allowance in the design |
| --- | --- |
| Panel and image alignment | 138.5 × 100.5 mm PCB, 133.5 × 95.5 mm hole pitch. The 118 × 89 mm window sits 2.25 mm above the PCB center to suit the 114.9 × 85.8 mm image. Flex tail down. |
| Front of PCB to glass face | 3.6 mm available. Leave an air gap. Check that the four Ø5.6 mm lands touch only the exposed board. |
| Display harness | 14.35 mm from the PCB edge to the right inside wall. Check the plug and a gentle wire turn. Keep the bottom flex loop free. |
| Uno | 4 mm below the board. The jack stays fitted. Its modeled top clears the display PCB by 5.69 mm. Both long header rows face outward, with room for the leads to turn. |
| Charger | The bottom notch is 16 × 12 mm. The check used a 15 × 9 mm Micro-B plug body. Leave the optional USB-A socket off. |
| Removable pack | Tested in CAD at 50.5 × 62.5 × 8.1 mm, with 0.8 mm underneath. The clear span between strap slots is 51.7 mm. Check the pouch seams, protection board and lead exit as well as the cell. |

## Files and printing

- Print one each of [frame](print/frame.3mf), [back](print/back.3mf) and [hatch](print/hatch.3mf). The three 3MFs are in millimeters with their outside faces on the bed. Center each part in the slicer. The frame and back each need 172 × 134 mm plus any brim.
- Start with PETG, a 0.4 mm nozzle, 0.2 mm layers and four perimeters. Keep support out of the tapped holes. Check bridging over the four shallow tab pockets in the back and the 13.6 mm strap channels in the hatch. Use local support if needed. Clean edges and remove burrs before trial fitting.
- The [SolidCraft assembly](cad/enclosure.sc) links to [frame.sc](cad/frame.sc), [back.sc](cad/back.sc) and [hatch.sc](cad/hatch.sc). Keep the files together. [enclosure.step](cad/enclosure.step) contains the three assembled parts. Individual STEP files sit beside the native parts.
- [fit.sc](cad/fit.sc) includes simplified hardware and clearance shapes for inspection. The external plug is hidden. The assembly uses X right, Y up and Z toward the viewer, with the wall at Z = 0. The frame part is face down for printing and turns 180° about Y in the assembly.

## Hardware

The dimensions below assume tapped printed plastic. Test the fit of a spare screw first. Clean the pilot holes and tap by hand before fitting the electronics. Use a bottoming tap for blind holes and avoid drilling through the face.

| Location | Quantity and hardware | Detail |
| --- | --- | --- |
| Display | 4 × M2.5 × 6 mm | Ø2.05 pilots, 4.8 mm deep. Check actual board thickness and shorten screws or add insulating washers if needed. |
| Uno | 2 × M2.5 × 6 mm and 1 × M2 × 6 mm | M2.5 at the two right holes. Use an M2 head no larger than Ø3.8 mm beside the barrel jack. A printed pin locates the hole beside the digital header. |
| PowerBoost | 2 × M2 × 6 mm | Ø1.65 pilots. The other end sits on two ledges. |
| Back to frame | 4 × M3 × 10 mm button head | Ø2.5 pilots, 11 mm deep. Keep heads within Ø7 × 2.2 mm recesses. |
| Battery hatch | 4 × M2.5 × 8 mm, 90° flat head | Ø2.05 through pilots. Keep heads flush and avoid overtightening the tabs. |
| Cell | 2 × 12 mm soft hook-and-loop straps, thin insulating liner | Start with about 160 mm per strap. Single webbing layer up to 1.2 mm thick in each 1.4 mm rear recess. Close the overlap on the inside. |
| Wall | 2 pan-head screws and anchors suited to the wall | Aim for 3.5–4 mm shanks and 7–8.5 mm heads. Test them in the printed slots. |

## Assembly and battery changes

1. **Dry-fit the empty case.** Seat the four alignment tabs inside the frame. Check that the hatch drops into the opening with about 0.35 mm clearance per side. Test all screws before installing the glass or cell.
2. **Fit the display.** Remove the module's shipping or mounting hardware if it interferes. Lay the frame face down on a clean soft surface. Set the module glass down with its flex at the end with the charger notch. Secure the four PCB corners lightly. Stop if the board bows or the glass touches the bezel.
3. **Fit the boards.** Viewed from inside the back, the Uno sits on the left with the barrel jack and USB-C facing left. The PowerBoost sits below the battery with Micro-B down and JST to the right. Check that the far supports clear solder joints. The Uno's ports stay inside. Only the charger's input is accessible from outside.
4. **Route the leads and close the case.** Keep leads clear of the keyholes, mounting columns, hatch and display flex. Leave slack for service. Check the charge cable fits before tightening the four outer rear screws. The enclosure assumes an internal power connection and does not specify or validate an electrical feed to the Uno.
5. **Load the hatch.** Smooth the strap slots and shelf edges. Thread each strap flat across the outside recess and back through the two slots. Use a smooth insulating liner, then rest the pack on the split shelf with leads down. Use soft nonconductive spacers for smaller packs. Secure the straps loosely enough to avoid compressing the pouch. Leave the center gap clear for wires.
6. **Connect and check.** With charging disconnected, mate the battery connector through the lower extension of the opening. Leave enough slack to lift the hatch without pulling the connector. Tuck the lead loop away from the seam and screws. Fasten the four flat heads. Check that the hatch sits flat without pressure.
7. **Hang it.** Level page 2 and mark the two upper crosses, 100 mm apart. Leave just over 4 mm beneath each head to start. Pass the heads through the large holes and lower the unit 9 mm into the narrow slots. Adjust the screws for a close fit. Leave room to lift the case off again.

**To change the pack**, disconnect the charger, switch the device off if equipped, lift the frame 9 mm and take it off the wall. Remove only the four countersunk hatch screws. Support the hatch as it lifts. Unplug by the connector housing before releasing the straps. The four outer case screws stay in place.

## What was checked

The three print meshes each have one closed shell with consistent winding. The assembled printed parts had no overlapping volume. A second SolidCraft interference check covered 22 solids including simplified board, jack, harness, plug and cell envelopes. No pairs were skipped or reported as overlapping. This is a digital fit check. The print, installed wiring, screw retention, temperatures and real hardware still need testing.

The [PowerBoost 500C](https://www.adafruit.com/product/1944) requires a battery and can drain it while charging under sustained load. Verify the current budget and the actual pack's operating instructions before wall use. The [2500 mAh reference pack](https://www.adafruit.com/product/328) explicitly prohibits unattended use or charging. The adjustable holder allows a different compatible pack within the checked envelope.

Dimensions come from the [Waveshare module drawing](https://www.waveshare.com/img/devkit/LCD/5.65inch-e-Paper-Module-F/5.65inch-e-Paper-Module-F-details-size.jpg), [panel drawing](https://files.waveshare.com/upload/7/7a/5.65inch_e-Paper_%28F%29_Sepecification.pdf#page=5), [Arduino drawing](https://docs.arduino.cc/resources/datasheets/ABX00087-datasheet.pdf#page=19) and [STEP model](https://docs.arduino.cc/resources/models/ABX00087-step.zip), [PowerBoost board layout](https://github.com/adafruit/Adafruit-PowerBoost-500-Charger-PCB/blob/master/Adafruit%20PowerBoost%20500C.brd) and [maximum pack dimensions](https://cdn-shop.adafruit.com/product-files/328/328-diagram.png).
