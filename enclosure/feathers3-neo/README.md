# FeatherS3 Neo wall enclosure

**Use the [Neo USB-C frame](print/feathers3-neo-frame-usb-c.3mf) with the Neo backplate.** With the frame face down and the notched edge at the bottom, the notch is on the **right**. [Compare both frames in the slicer](../README.md#check-the-lid-in-the-slicer).

**172 × 134 × 34 mm assembled.** The [battery hatch](../shared/print/battery-hatch.3mf), display mounting pattern and three wall screw positions are shared with the [Uno case](../uno-r4/README.md). USB-C is accessible from below. The [FeatherS3 Neo](https://esp32s3.com/feathers3neo.html) handles battery charging, so there is no PowerBoost in this build.

![CAD preview of the assembled frame with an example dashboard, bottom USB-C opening and vents](feathers3-neo-front.png)

## What to print

1. Print the [Neo front frame / lid](print/feathers3-neo-frame-usb-c.3mf) face down.
2. Print the [Neo backplate](print/feathers3-neo-backplate.3mf) wall side down. If you need the hatch too, use the [backplate and hatch together](print/feathers3-neo-backplate-and-hatch.3mf) for this step. The combined PrusaSlicer project is set up for an Original Prusa i3 MK3, Prusament PETG, 0.20 mm layers, four perimeters and organic supports. Check the printer and material settings before slicing.

The frame and backplate each take 172 × 134 mm before adding a brim. Check the printer and filament settings on standalone projects too. Keep the insert walls solid. Clear the hatch rebates, screw seats, tie slots and ports of support before assembly.

With the combined project's settings, PrusaSlicer estimates 83 g and 5 h 55 min for the frame, plus 68 g and 4 h 53 min for the backplate and hatch.

**Reinforced front frame.** The four M3 corner posts and four M2.5 display posts have [2 mm fillets at their bases](../shared/frame-fillets.png). The corner fillets blend into the sidewalls. The display fillets clear the glass by 0.90 mm in CAD. The hole positions, pilot depths and seating surfaces are unchanged.

**Reinforced backplate.** All 15 posts [flare into the plate](feathers3-neo-backplate-fillets.png). The three Feather posts have 1.6 mm root fillets, and the eight Modulino posts and four hatch insert bosses have 2 mm fillets. The fillets stop flush at the hatch opening. The frame and backplate can be upgraded independently.

**Check the fit on paper first.** Print the [placement template](feathers3-neo-fit-sheet.pdf) on US Letter at actual size. Verify the 100 mm bar. Lay the boards on the outlines with their components up. Check the three Feather holes, connector directions and the reach of your plugs against the shaded strips.

## Inside the backplate

![Inside view with the Neo at lower left, two Modulinos above it and the battery and inline disconnect on the right](feathers3-neo-layout.png)

With USB and the battery disconnected, orient the plate as shown. Left and right below refer to this view. Follow the [Neo wiring table](../../firmware/FeatherS3Neo/README.md#wiring) for the pin connections.

| Part | Fasteners | Placement |
| --- | --- | --- |
| FeatherS3 Neo | 3 × M2 × 6 mm, small heads | USB-C down on the three 6.5 mm posts. Use heads up to Ø3.8 mm. Prefer Ø3.5–3.6 mm without a washer beside the QT socket. Leave the upper right antenna corner clear. |
| Modulino Movement | 4 × M2.5 × 6 mm, low profile | Middle position on the 3 mm posts. Seat all four corners firmly for knock detection. Face J3 down toward the Neo. |
| Modulino Thermo | 4 × M2.5 × 6 mm, low profile | Top position on the 3 mm posts. Keep the upper vents open. |
| Display | 4 × M2.5 × 6 mm | Fit the Waveshare 5.65-inch F module glass down into the face-down frame, flex toward USB-C. Tighten lightly on the PCB lands. Check the glass stays clear. |
| Backplate to frame | 4 × M3 × 10 mm button head | Use the four recessed corner holes. |
| Battery hatch | 4 × M2.5 × 8 mm, 90° flat head | Fit four ruthex RX-M2.5 × 5.7 inserts in the plate before installing any electronics. [Insert seating instructions](../README.md#install-the-inserts-before-the-electronics) |

Dry-fit the empty shell first. Hand-tap the printed pilots using a bottoming tap. The Neo pilots are Ø1.65 × 5.5 mm deep, sensor pilots Ø2.05 × 5.5, display pilots Ø2.05 × 4.8 and frame pilots Ø2.5 × 11. Check screw engagement against your actual board thickness.

## Wiring and access

- **Right-angle headers.** Fit them on the component side with the pins pointing outward. Both rows have 24 mm from the pin centerline for the header and Dupont housing. The eight display leads and Movement interrupt all use the **right 16-pin row**. The left 12-pin strip can stay empty. Keep solder tails under the PCB within 3.5 mm.
- **Qwiic.** Cable A leaves the top of the Neo, bends left and enters Movement's left socket. Cable B loops between the two right sockets, clear of the upper hatch insert. Try 50 mm leads and check the flexible length between plugs. Use a longer lead if the sideways bend on A pulls on either socket.
- **Tap wake.** Run a low-profile wire from Movement J3 INT1 to A1 / GPIO18 around the right ends of the display plugs. A vertical Dupont stack on J3 can hit the display. Use a soldered pigtail or a low-profile right-angle connection.
- **Display.** Bring the cable from the right edge of the screen across the front of the strapped pack toward the Neo. Keep it above the straps and clear of the flex tail, screws and hatch edges. Check for slack before seating the four alignment tabs.
- **Battery lead.** Use a two-pin JST-PH extension so the disconnect stays in the lower hatch opening. Start with about 150 mm and check the reach before tying it down. From the Neo's left socket, loop back over the board and plugs. Drop toward the plate only once past the plugs. The two slots take an optional 2.5 mm cable tie with the head inside and its webbing flat in the wall-side recess. Secure the extension loosely, leaving slack at the disconnect.

The USB-C notch is 18 mm wide and rises 15.5 mm from the backplate seam. Test cable insertion with the shell closed before fitting the battery. A 15 × 9 mm molded plug was checked in CAD.

## Battery and wall mounting

The hatch assumes a **50.5 × 62.5 × 8.1 mm** pack including seams and protection hardware, with a 0.8 mm liner. Check your pack and lead exit. Smooth the slots, fit two 12 mm soft straps and rest the protected pouch on the split shelf with leads down. Keep the strap overlap on the inside and avoid compressing the cell. The straps have 51.7 mm between slots.

Verify pack compatibility, polarity through the extension and the manufacturer's usage limits before connecting. The [Adafruit 2500 mAh reference pack](https://www.adafruit.com/product/328) prohibits unattended use or charging. Its dimensions are a fit reference only.

Use the [laser-cut paper guide](../shared/hanging-guide.svg) with the [cutting and alignment instructions](../README.md#paper-hanging-guide), or mark all three upper crosses on the printed template, 9 mm down and 17, 117 and 155 mm from the left edge. Test the screw heads in the keyholes and leave room to lift the case 9 mm.

To change the pack, unplug USB, lift the case off the wall and undo just the four countersunk hatch screws. Support the hatch and unplug the extension by its housings before releasing the straps.

## CAD and verification

- The [SolidCraft assembly](cad/feathers3-neo-enclosure.sc) links to the [Neo frame](cad/feathers3-neo-frame-usb-c.sc), [Neo backplate](cad/feathers3-neo-backplate.sc) and [shared hatch](../shared/cad/battery-hatch.sc). Keep the folders together. The [assembled STEP](cad/feathers3-neo-enclosure.step) is self-contained. Individual STEP files are available for the [frame](cad/feathers3-neo-frame-usb-c.step), [backplate](cad/feathers3-neo-backplate.step) and [hatch](../shared/cad/battery-hatch.step).
- The [fit model](cad/feathers3-neo-fit.sc) opens with the display, frame and some wire paths hidden. Orange blocks reserve space for the right-angle connectors. Purple marks the Qwiic loops. The case origin is centered on the wall face, with +Z toward the display. The frame rotates 180° about Y for assembly.
- The mounting pattern comes from the [manufacturer's Neo STEP](https://github.com/UnexpectedMaker/esp32s3/blob/main/3d%20models/FeatherS3Neo/FeatherS3Neo.step) and [pin reference](https://github.com/UnexpectedMaker/esp32s3/blob/main/Pinout%20Cards/FeatherS3Neo_Pin_Reference.png). Display, Modulino and hatch dimensions follow the [original enclosure references](../uno-r4/README.md#what-was-checked).
- SolidCraft checked 46 solids including the printed parts, simplified hardware, cable spaces and wall screw paths. No overlaps or skipped pairs were reported. The three STEP solids also passed an independent FreeCAD check. Both print jobs sliced successfully. Physical tolerances, lead bends, screw retention, temperature readings and tap response still need a bench check.
