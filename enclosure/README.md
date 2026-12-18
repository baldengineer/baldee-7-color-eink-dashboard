# Choose the enclosure for your board

**Print the frame and backplate from the same row.** Both cases measure 172 × 134 × 34 mm, but the USB openings, vents and board mounts differ.

| Board and assembly guide | Front frame / lid | Backplate with hatch | Backplate only |
| --- | --- | --- | --- |
| [FeatherS3 Neo](feathers3-neo/README.md) | [Neo USB-C frame](feathers3-neo/print/feathers3-neo-frame-usb-c.3mf) | [Neo set](feathers3-neo/print/feathers3-neo-backplate-and-hatch.3mf) | [Neo backplate](feathers3-neo/print/feathers3-neo-backplate.3mf) |
| [Uno R4 WiFi + PowerBoost](uno-r4/README.md) | [Uno Micro-B frame](uno-r4/print/uno-r4-frame-micro-b.3mf) | [Uno set](uno-r4/print/uno-r4-backplate-and-hatch.3mf) | [Uno backplate](uno-r4/print/uno-r4-backplate.3mf) |

For a complete case, print the frame and the backplate with hatch. If you already have a [battery hatch](shared/print/battery-hatch.3mf), reuse it with either backplate. Check the printer and filament settings when opening a saved PrusaSlicer project.

## Check the lid in the slicer

Look straight down into the **face-down** frame with the notched edge at the bottom. The Neo opening is on the **right**. The Uno opening is on the **left** and lines up with the PowerBoost charger.

![Face-down slicer view. The FeatherS3 Neo USB-C notch is centered 40 mm from the right edge. The Uno Micro-B notch is centered 58 mm from the left edge.](shared/usb-port-guide.svg)

With the screen facing you upright, the sides reverse. Measured from the left edge, the notch centers are **40 mm for the Neo** and **114 mm for the Uno**.

## Placement and CAD

Print the [Neo placement sheet](feathers3-neo/feathers3-neo-fit-sheet.pdf) or [Uno placement sheet](uno-r4/uno-r4-fit-sheet.pdf) at actual size. Check the 100 mm scale bar before using the sheet.

Each board folder contains its own `print/` and `cad/` files. Keep the folder structure intact for SolidCraft. Both assemblies link to the [shared hatch](shared/cad/battery-hatch.sc). For a single, self-contained CAD file, use the [Neo STEP assembly](feathers3-neo/cad/feathers3-neo-enclosure.step) or [Uno STEP assembly](uno-r4/cad/uno-r4-enclosure.step).

## Install the inserts before the electronics

Place the backplate with its flat **wall side up** and the hatch removed. Support the bosses from below. Each insert starts in the floor of one rectangular tab pocket, 2.2 mm below the outside surface. Confirm a 4.0 mm finished bore. Using an insert tip that fits inside the pocket, press each insert squarely, lead end first, **flush with the pocket floor**. Let the plastic cool, clear any raised material and trial-fit the hatch. A proud insert prevents the hatch from seating. The hatch itself gets no inserts.

## Paper hanging guide

The [laser-cut SVG](shared/hanging-guide.svg) fits both cases. The 172 × 24 mm strip sits at 45° on a 150 × 150 mm page. Import at actual size and center the design on the bed. The cut paths should span **138.59 × 138.59 mm**. Cut the blue openings first, then the red outline.

Hold the guide against the wall with **UP** readable and the arrow pointing up. The straight top and the two ends match the case edges. The V on the bottom marks the center. Level the top edge and mark through the three 2 mm round holes. Check that the two closest marks are on the right.
