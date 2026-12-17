# Wall enclosure for the HA eInk dashboard

**Building the FeatherS3 Neo version?** Use the [Neo frame, backplate and placement guide](feathers3-neo/README.md). Both versions share the removable battery hatch and wall screw positions.

**172 × 134 × 34 mm** assembled. The Uno R4 WiFi, Modulino Movement, Modulino Thermo and PowerBoost 500C stay on the wall plate when the battery comes out. Four M2.5 heat-set inserts in the plate take the hatch screws. The hatch carries the cell on two adjustable soft straps.

**Upgrading the original case?** Print just the [new backplate](print/back.3mf). The original front frame, battery hatch and M2.5 × 8 mm hatch screws still fit.

## Bottom plate layout

![Inside view of the bottom plate. Cable A joins the right Qwiic sockets on the Uno and Movement. Cable B joins the left sockets on Movement and Thermo. The removable battery is on the right above the charger.](bottom-layout.png)

Print the [one-page placement template](fit-sheet.pdf) on **US Letter (8.5 × 11 inches) at 100% or Actual size**. Disable scaling and measure the 100 mm bar before placing the boards. The view looks into the plate with the wall behind the paper. Put the keyholes at the top and the charger at the bottom. The colored picture above is an orientation guide. Only the PDF is to scale.

**Wall position.** Mark all three screw centers 9 mm down from the top, at **17, 117 and 155 mm** from the left edge in this view. The first two retain their 100 mm spacing. For an existing installation, add the third screw 38 mm to the right of the second at the same height. The outer pair spans 138 mm and is centered on the case.

| 50 mm Qwiic cable | Connection | Route |
| --- | --- | --- |
| A | Uno right → Movement right | Loop down beside the boards, to the left of the hatch screws. |
| B | Movement left → Thermo left | Loop around the left ends. Leave Thermo's right port unused. |

The facing directions are for the view above. The Uno sits 4.5 mm higher than the sensors. The distances between cable exits in 3D are about 28.7 mm for A and 26.7 mm for B. With two 2 mm straight sections and two 6 mm radius quarter turns, the routes use about 39.6 and 37.6 mm of flexible wire. The radius is a layout assumption. Check the flexible length of your leads, since the nominal length may include the plugs. Let excess wire form wider loops without pulling on the sockets.

| Front with the [sample dashboard](../docs/dashboard-plan.md) | Wall side with the battery hatch installed |
| --- | --- |
| ![Display frame with lower vents and charger access](front.png) | ![Rear keyholes and four countersunk battery hatch screws](rear.png) |

These are CAD previews. The colors are illustrative. Screws, straps and wiring are omitted from the exterior views.

## Paper hanging guide

The [laser-cut SVG](hanging-guide.svg) fits both cases. The 172 × 24 mm strip sits at 45° on a 150 × 150 mm page. Import at actual size and center the design on the bed. The cut paths should span **138.59 × 138.59 mm**. Cut the blue openings first, then the red outline.

Hold the guide against the wall with **UP** readable and the arrow pointing up. The straight top and the two ends match the case edges. The V on the bottom marks the center. Level the top edge and mark through the three 2 mm round holes. Check that the two closest marks are on the right.

## Fit checks

| Check on your parts | Allowance in the design |
| --- | --- |
| Panel and image alignment | 138.5 × 100.5 mm PCB, 133.5 × 95.5 mm hole pitch. The 118 × 89 mm window sits 2.25 mm above the PCB center to suit the 114.9 × 85.8 mm image. Flex tail down. |
| Front of PCB to glass face | 3.6 mm available. Leave an air gap. Check that the four Ø5.6 mm lands touch only the exposed board. |
| Display harness | 14.35 mm from the PCB edge to the right inside wall. Check the plug and a gentle wire turn. Keep the bottom flex loop free. |
| Uno | 7.5 mm standoffs. The installed barrel jack clears the display PCB by 2.19 mm in CAD. The left keyhole entry clears the digital header envelope by 2.2 mm in plan view. Keep the leads to the right of this opening and check the lower plugs pass above Movement. |
| Both Modulinos | Each PCB is 41 × 25.36 mm on 3 mm standoffs. Four Ø3.2 holes per board on a 32 × 16 mm pattern. Movement sits immediately below the Uno. Thermo sits at the lower vents. Nominal board gaps are 1.3 mm. |
| Charger | The bottom notch is 16 × 12 mm. The check used a 15 × 9 mm Micro-B plug body. Leave the optional USB-A socket off. |
| Removable pack | Tested in CAD at 50.5 × 62.5 × 8.1 mm, with 0.8 mm underneath. The clear span between strap slots is 51.7 mm. Check the pouch seams, protection board and lead exit as well as the cell. |

## Files and printing

**Reinforced front frame.** The four M3 corner posts and four M2.5 display posts have [2 mm fillets at their bases](frame-fillets.png). The corner fillets blend into the sidewalls. The display fillets clear the glass by 0.90 mm in CAD. The hole positions, pilot depths and seating surfaces are unchanged. To add this reinforcement to an existing case, reprint only the frame.

- Print one each of [frame](print/frame.3mf), [back](print/back.3mf) and [hatch](print/hatch.3mf). The [combined PrusaSlicer project](print/back%20and%20hatch.3mf) includes both the back and hatch. The parts have their outside faces down. The frame and back each need 172 × 134 mm plus any brim.
- The combined project retains its MK3 / PETG profile. The standalone hatch retains its MK3 / nGen profile. Check printer and filament settings before slicing. When starting from geometry, try PETG, a 0.4 mm nozzle, 0.2 mm layers and four or more perimeters. Use solid walls around the inserts. Check bridging over the four shallow tab pockets and the 13.6 mm strap channels. Clear the insert seats and holes of any support.
- The [SolidCraft assembly](cad/enclosure.sc) links to [frame.sc](cad/frame.sc), [back.sc](cad/back.sc) and [hatch.sc](cad/hatch.sc). Keep the files together. [enclosure.step](cad/enclosure.step) contains the three assembled parts. Individual STEP files sit beside the native parts.
- [fit.sc](cad/fit.sc) opens with the frame and display hidden. The purple blocks reserve space for the two cable loops. The assembly uses X right, Y up and Z toward the viewer, with the wall at Z = 0. The frame part is face down for printing and turns 180° about Y in the assembly.

## Hardware

Only the hatch uses brass inserts. Clean and hand-tap the other printed pilots before fitting the electronics. Use a bottoming tap for blind holes and avoid drilling through the face.

| Location | Quantity and hardware | Detail |
| --- | --- | --- |
| Display | 4 × M2.5 × 6 mm | Ø2.05 pilots, 4.8 mm deep. Check actual board thickness and shorten screws or add insulating washers if needed. |
| Uno | 2 × M2.5 × 6 mm and 1 × M2 × 6 mm | M2.5 at the two right holes. Use an M2 head no larger than Ø3.8 mm beside the barrel jack. A printed pin locates the hole beside the digital header. |
| Movement and Thermo | 8 × M2.5 × 6 mm | Four low-profile screws per board. Ø2.05 pilots, 5.5 mm deep. |
| PowerBoost | 2 × M2 × 6 mm | Ø1.65 pilots. The other end sits on two ledges. |
| Back to frame | 4 × M3 × 10 mm button head | Ø2.5 pilots, 11 mm deep. Keep heads within Ø7 × 2.2 mm recesses. |
| Fixed hatch mounts | 4 × [ruthex RX-M2.5 × 5.7](https://www.ruthex.de/en/products/ruthex-gewindeeinsatz-m2-5-70-stuck-rx-m2-5x5-7-messing-gewindebuchsen) brass inserts | Ø4.0 mm finished through bores, 8 mm long in Ø7.8 bosses. Insert length 5.7 mm, outside knurl Ø4.6 mm. Check the [insert drawing](https://www.ruthex.de/cdn/shop/files/1Tabelle.PT05_eb2a30fa-5c34-46f8-b557-a6c432354560_800x.jpg?v=1748341911) before substituting. |
| Battery hatch | 4 × M2.5 × 8 mm, 90° flat head | The screws pass through the original 2.2 mm tabs into the inserts. Keep heads flush and avoid overtightening. |
| Cell | 2 × 12 mm soft hook-and-loop straps, thin insulating liner | Start with about 160 mm per strap. Single webbing layer up to 1.2 mm thick in each 1.4 mm rear recess. Close the overlap on the inside. |
| Wall | 3 pan-head screws and anchors suited to the wall | Aim for 3.5–4 mm shanks and 7–8.5 mm heads. Test them in the printed slots. |

## Install the inserts before the electronics

Place the backplate with its flat **wall side up** and the hatch removed. Support the bosses from below. Each insert starts in the floor of one rectangular tab pocket, 2.2 mm below the outside surface. Confirm a 4.0 mm finished bore. Using an insert tip that fits inside the pocket, press each insert squarely, lead end first, **flush with the pocket floor**. Let the plastic cool, clear any raised material and trial-fit the hatch. A proud insert prevents the hatch from seating. The hatch itself gets no inserts.

## Assembly and battery changes

1. **Dry-fit the empty case.** Seat the four alignment tabs inside the frame. Check that the hatch drops into the opening with about 0.35 mm clearance per side. Test all screws before installing the glass or cell.
2. **Fit the display.** Remove the module's shipping or mounting hardware if it interferes. Lay the frame face down on a clean soft surface. Set the module glass down with its flex at the end with the charger notch. Secure the four PCB corners lightly. Stop if the board bows or the glass touches the bezel.
3. **Fit the boards.** With power disconnected, install Thermo and Movement first, components up. Keep the vent path clear and screw Movement firmly to its four posts for knock sensing. Connect the Qwiic cables as shown above. Seat the Uno on the tall posts, barrel jack and USB-C facing left. The PowerBoost sits below the battery with Micro-B down and JST to the right. Check that the far supports clear solder joints. The Uno's ports stay inside. Only the charger's input is accessible from outside.
4. **Route the leads and close the case.** Keep leads clear of the keyholes, mounting columns, hatch and display flex. Leave slack for service. Check the charge cable fits before tightening the four outer rear screws. The enclosure assumes an internal power connection and does not specify or validate an electrical feed to the Uno.
5. **Load the hatch.** Smooth the strap slots and shelf edges. Thread each strap flat across the outside recess and back through the two slots. Use a smooth insulating liner, then rest the pack on the split shelf with leads down. Use soft nonconductive spacers for smaller packs. Secure the straps loosely enough to avoid compressing the pouch. Leave the center gap clear for wires.
6. **Connect and check.** With charging disconnected, mate the battery connector through the lower extension of the opening. Leave enough slack to lift the hatch without pulling the connector. Tuck the lead loop away from the seam and screws. Fasten the four flat heads. Check that the hatch sits flat without pressure.
7. **Hang it.** Use the [paper hanging guide](#paper-hanging-guide) or level the printed template and mark the three upper crosses. Leave just over 4 mm beneath each head to start. Pass all three heads through the large holes and lower the unit 9 mm into the narrow slots. Adjust the screws for a close fit. Leave room to lift the case off again.

**To change the pack**, disconnect the charger, switch the device off if equipped, lift the frame 9 mm and take it off the wall. Remove only the four countersunk hatch screws. Support the hatch as it lifts. Unplug by the connector housing before releasing the straps. The four outer case screws stay in place.

## What was checked

The individual print meshes each have one closed shell with consistent winding. The combined project has two. The assembled printed parts had no overlapping volume. A second SolidCraft interference check covered 37 solids including simplified boards, connectors, cable spaces, the cell and all three wall screw paths. No pairs were skipped or reported as overlapping. The printed fit, real cable bends, screw retention, temperature readings and charging behavior still need testing.

The sensor layout uses Arduino's [Movement](https://docs.arduino.cc/resources/models/ABX00101-step.zip) and [Thermo](https://docs.arduino.cc/resources/models/ABX00103-step.zip) STEP models and the [JST SH mating drawing](https://www.jst-mfg.com/product/pdf/eng/eSH.pdf).

The [PowerBoost 500C](https://www.adafruit.com/product/1944) requires a battery and can drain it while charging under sustained load. Verify the current budget and the actual pack's operating instructions before wall use. The [2500 mAh reference pack](https://www.adafruit.com/product/328) explicitly prohibits unattended use or charging. The adjustable holder allows a different compatible pack within the checked envelope.

Dimensions come from the [Waveshare module drawing](https://www.waveshare.com/img/devkit/LCD/5.65inch-e-Paper-Module-F/5.65inch-e-Paper-Module-F-details-size.jpg), [panel drawing](https://files.waveshare.com/upload/7/7a/5.65inch_e-Paper_%28F%29_Sepecification.pdf#page=5), [Arduino drawing](https://docs.arduino.cc/resources/datasheets/ABX00087-datasheet.pdf#page=19) and [STEP model](https://docs.arduino.cc/resources/models/ABX00087-step.zip), [PowerBoost board layout](https://github.com/adafruit/Adafruit-PowerBoost-500-Charger-PCB/blob/master/Adafruit%20PowerBoost%20500C.brd) and [maximum pack dimensions](https://cdn-shop.adafruit.com/product-files/328/328-diagram.png).
