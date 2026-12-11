# User guide

This guide describes the editor's features in detail. See the [README](../README.md) for an overview and build instructions.

## First composition

1. Import an image with **File → Import image** or drop files onto the canvas.
2. Choose **Masks → Add stripe stencil**. Adjust its angle, thickness, and gap in
   the selected step in **Layers & painting history**. Gray areas are protected; earlier artwork stays intact.
3. Choose **Paint linear gradient** or **Paint radial gradient**. Clicking creates
   a new layer immediately, captures the active stencil shapes, and enables the
   **Position gradient** tool.
4. Choose the number of colors in the **Gradient / color fill** panel, select each color stop,
   and click its color button. Drag on the canvas to position the gradient.
   Toggle **Position gradient** off to drag the whole layer instead. Layer opacity,
   blending, scale, and rotation are available in the properties panel.
5. Select the stencil's placement in history and choose **Lift this stencil at end** to reveal
   the original artwork between the painted stripes. No gradient layers are
   removed: paint keeps its stenciled shape. Layers remain independently editable,
   reorderable, and removable.
6. Save an editable `.artgui` project or export the canvas as a transparent PNG.
   **View → Layers & painting history…** opens the editable sequence.
   Recipe options are under **File → Painting recipe**.

**Ctrl+wheel** zooms, **F** fits the canvas, **Ctrl+Z** undoes, and **Ctrl+D**
duplicates the selected paint or stencil step. **Delete** removes the selected
history step. Standard Save, Open, and Redo shortcuts also work.
**G** toggles the gradient placement tool.
The toolbar uses icons; hover a button for its action and keyboard shortcut.
Text labels remain available in the menus.

New projects start with a transparent 1200 × 800 canvas. **File → New project**
lets you choose the output size. Imported images retain their original pixels
and initially scale down to fit the canvas. A mask stretches to the layer's local
bounds and follows its transform when imported through **Layer → Apply image
stencil to layer**. To color a photo through a stencil, put a
masked gradient above the photo and try Multiply, Screen, Overlay, or lower
opacity.

## Resize an existing project

Choose **File → Resize canvas / resolution…** to edit the output width and
height in pixels, including in projects opened from earlier versions. **Keep
aspect ratio** links the dimensions. **Scale artwork to fit** scales and centers
the composition while preserving its proportions, including stencil placement
and stripe widths. If you change the aspect ratio, unused space stays transparent.
**Keep artwork size** adds or crops canvas space around the centered artwork.
Imported images retain their source pixels. Both modes preserve the editable
history and support undo/redo. The new dimensions are used by PNG export and
saved with the project.

## Passepartout borders

Choose **Layer → Add passepartout** to add a border above the artwork. Select
its row in **Layers & painting history** to edit its left, top, right, and bottom
margins independently, and choose a border color, including transparency. The
opening reveals the artwork underneath and lets you select it on the canvas.
The editor shows both the outer size and the opening size. Margins must leave
at least a one-pixel opening in each direction.

Choose **Millimeters** and set **Canvas physical width** for measured borders.
This is the same physical width used by the painting recipe. PNG exports include
the corresponding print-resolution metadata. Changing pixel resolution with
**Scale artwork to fit** preserves the physical dimensions of the margins when
the aspect ratio stays the same.
Canvas-aligned passepartouts follow the new canvas bounds; the mode that keeps
artwork size also keeps their pixel margin widths.

Passepartouts are editable layers: reorder, duplicate, hide, or delete them in
the unified history. New borders ignore active stencils so their edges remain
solid. Changes support undo/redo and are saved in the project.

## Postprocess effects: dithering and color dots

**Effects → Add dithering** and **Effects → Add color dots** add editable steps
to the unified history. Each effect processes the visible artwork before its
row. Reorder the effect to change its input; edits to earlier images, paint,
or stencils update the result. Put a passepartout after the effects to retain
an uninterrupted border. Source images remain unchanged.

Dithering offers **Ordered (4 × 4)** and **Floyd–Steinberg** methods, 2–16 levels
per channel, and RGB or monochrome output. In monochrome mode, choose your own
dark and light colors. **Cell size** controls the grain; 1 processes every
output pixel, while larger values group neighboring pixels.

Color dots separate each sample into **RGB (light)** or **CMYK (print)** channels.
RGB starts with Screen blending on black; CMYK starts with Multiply blending on
white. Each channel has its own editable ink color and X/Y offsets. Small
offsets produce misregistered color edges. Circle or square dots can represent
tone through their area or opacity. Adjust **Dot size**, **Ink blend**, and
**Paper / background** to explore other combinations. Changing the RGB/CMYK
preset resets its ink colors, paper color and ink blend; offsets remain editable.

To reconstruct the original from individual color pixels, set **Cell size** to
1, **Dot shape** to Square, **Tone through** to Dot opacity, **Dot size** to 100%,
and all offsets to zero. The standard RGB/Screen or CMYK/Multiply presets then
combine their base colors to reproduce the image, subject to 8-bit rounding.
Use circles, larger cells or offsets to make the individual points visible.

**Strength** mixes the processed image with the original. **Blend** controls
how the processed result combines with it; **Ink blend** controls how the dot
channels combine with each other. Original transparency is preserved. Hide or
delete an effect to reveal the earlier artwork; duplication, undo/redo, saving
and PNG export all include the settings. Resizing artwork scales cell sizes
and offsets; choose a cell size of 1 again for one sample per new output pixel.

## Gradients with multiple colors

Linear and radial gradients have 2–32 color stops. Their controls appear above
the selected layer's transform properties. Click **Add color…** and choose a
color (including alpha) to insert it between existing stops without moving them.
Canceling the picker leaves the gradient unchanged. The numbered list shows the
blend order: **Color 1 → Color 2 → Color 3 → …**. Double-click a color to edit
it, or select it and click **Change Color…**. Adjust **Blend position** to change
where an intermediate color appears. For example, use red at 0%, green at 50%,
and blue at 100% to blend red into green, then green into blue.

Set **Colors** to sample the current ramp at a new, evenly spaced set of
positions. Intermediate colors can be removed; the endpoint colors remain at
0% and 100%. Color edits, additions, and removals support undo/redo and are saved
with the project.

With **Position gradient** enabled, drag anywhere on the selected gradient layer
to set a linear start/end or a radial center/radius. Drag an existing endpoint
to adjust it. Moving a radial center carries its radius along. Drag the smaller
colored markers along the guide to adjust their blend positions. Each completed
drag is one undoable edit; **Esc** cancels a drag, and controls do not appear in
exported images. Positioning edits the existing layer; it does not create another
paint pass or capture newly placed stencils. **Reset placement** restores the
default horizontal linear or centered radial gradient.

Adding a gradient while a photo is selected initially matches the photo's
position, scale, rotation, alpha, and stencil settings. The new effect starts at
65% opacity with Overlay blending; choose another blend mode or opacity in the
layer properties. The photo and effect remain independently editable layers.
For a radial effect that fades away, choose the outer color and set its alpha to
zero in the color dialog.

**Paint color fill…** creates a solid color paint pass, including alpha. Its color
and paint type remain editable in **Gradient / color fill**. Solid fills respect
the same stencil sequence as gradients and imported images.

## Temporary stencils and painted effects

**Masks → Add stripe stencil** places a stencil over the canvas without changing
existing artwork. Every new gradient or imported image captures the enabled
stencil shapes at the moment it is added. Those shapes clip that paint layer,
leaving the earlier artwork visible between the stripes.

Choose **Lift this stencil at end** on a stencil's history step to append its
lift. Effects already painted
through it keep their striped shapes. Editing a placement's angle, gap, or
enabled state recalculates the paint between that placement and its lift.
Changing the sequence changes the resulting painting. The unified history
provides the gray overlay toggle and checkboxes to enable stencils or show/hide
paint layers. **Delete** removes the selected operation. All edits are undoable.

**Thickness** and **Gap** are independent: changing one preserves the other.
The gap is the protected space between stripes; a zero gap allows paint
everywhere. **Angle** rotates the stripe direction (0° is vertical, 90° is horizontal).
The pattern repeats across the full canvas, including the corners at diagonal
angles. The temporary stencil stays anchored to output pixels. Once paint is
applied, its captured stripe shape follows that paint layer when it moves,
scales, or rotates. Editing a placement's offsets updates the paint passes it protects.

Duplicate stencils and vary their angles or gaps to explore moiré effects. Enabled
stencils intersect, so new paint lands only in areas allowed by every stencil. The pattern
selector also offers **Rings** and **Waves**, with wave height and wavelength
controls when applicable. **Swap stripes and gaps** inverts the stencil.

**Masks → Distort stencil** (D) pins the selected stencil step's corners: drag
any of the four handles on the canvas to lay the pattern out in perspective.
Stripes stand for tape, so every strip keeps its thickness and only the gaps
stretch or shrink; where strips converge closer than their width the tape
overlaps and covers the canvas. The pattern continues beyond the corners. The sheet must stay
convex; a handle stops rather than fold it. Each drag is one undoable change to
that step, and paint captured through it keeps the distorted shape. **Reset
distortion** in the stencil editor restores the flat sheet. The recipe lists
the flat measurements together with the corner positions.
**Show stencil overlay** displays protected areas in gray; switch it off to
inspect the painting without lifting the stencil. The overlay is never exported.
PNG export includes the captured paint and the earlier artwork showing through
its gaps, with transparency only where no artwork exists.

To clip a layer that already exists, select its history row and choose **Apply
placed stencils to this layer**. This creates a retained clip independent of the sequence and is
undoable. Moving the paint pass into the desired stencil interval in history is
the normal sequence-based workflow. **Layer → Remove layer
stencils** clears a paint layer's captured clips without changing its original
image or gradient colors.

Image stencils and per-layer patterns in older projects remain attached to their
layers. Their controls appear under **Layer stencil (older projects)**; **Layer →
Remove layer stencils** clears them without changing the source pixels. Imported
image stencils use alpha, not RGB brightness. Existing artwork is preserved when opening a project.

New projects use format version 10, saving stencil corner pins, postprocess settings, passepartouts,
the editable sequence, paint sources,
up to 64 simultaneously placed stencils, and up to 128 captured shapes per paint
layer. Versions 1–9 still open. Version 6 snapshots are folded into editable paint
passes while preserving stencil placement/change/lift operations. Earlier or
unreconstructable paint retains its saved clips so its appearance is preserved;
the history identifies recovered data. Older ArtGui builds cannot open version 10.

## Editable painting history and a physical painting recipe

**Layers & painting history** is the single list for stencil placements,
gradients, color fills, imported images, and stencil lifts. It runs from top to
bottom; later paint layers appear above earlier layers on the canvas. New
operations append at the end. Drag rows or use **Earlier / Later** to move them.
Moving paint before a stencil's placement or after its lift removes that
stencil's protection from the paint. Moving a lift later extends protection to
more paint passes. A lift must follow its placement; invalid moves leave the
sequence intact and explain why the move could not be made.

Select a paint step to edit its colors, gradient handles, name, opacity, blend,
and transform below the history list. Select a stencil step to edit its settings
in the same panel, even after it has been lifted. The list stays visible while
scrolling through settings; drag the divider between **History** and **Editor**
to resize the two sections. With no selection, the editor shows only a selection
prompt. Click blank space in the history or press **Esc** there to clear the
selection.
Edits update that step and
replay the sequence; they do not append extra color/handle editing events.
The canvas always shows the complete sequence. **Delete** removes a paint
pass or lift. Deleting a stencil placement also removes its linked lift/change
steps and recalculates the remaining paint passes. **Duplicate** copies a paint
layer next to its original, or places an independent copy of a stencil at the
end. Lift steps can be moved or deleted. The same selection is used by the
canvas, the history list, and the Delete / Ctrl+D shortcuts.

History rows show each layer or stencil's step number. **Paint step** identifies
the selected layer's position, and
**Stencils used** lists each captured stencil's placement step, the step when it
was applied, and whether its guide is still placed or has been lifted. Hover the
summary for the captured angle, thickness, and gap. Selecting a stencil lists the
paint layers that used it and explicitly states that lifting preserves them.
**Next gradient uses** previews the active stencils before you paint. Retained
clips are labeled separately from protection supplied by the sequence.

The complete sequence and its paint/image sources are saved independently of
the undo stack. Undo/redo restores edits, deletions, and reordering together with
the artwork. Clearing the undo stack leaves the sequence intact. Reopening a
project preserves the ability to edit and reorder its steps.

Choose **File → Painting recipe → View recipe…** to preview the complete recipe.
Set **Canvas physical width** in that dialog to your actual canvas width in
millimeters. Height follows the document aspect ratio, and details show both
pixels and millimeters. For example, on a 1200 px canvas planned at 600 mm wide,
a 9 px paint opening is 4.5 mm and its 15 px protected gap is 7.5 mm. The recipe
explicitly lists paint openings and protected/tape widths, including inversion.

Choose **File → Painting recipe → Export recipe…** to save a Markdown guide,
or use **Copy recipe** in the same menu. Both options are also available in the
recipe dialog. The guide lists the editable
painting sequence first, followed by the final paint shapes and colors as a
reference. Stencil widths,
angles, and offsets in the final painting account for later layer scaling,
rotation, and movement. Gradient start/end points or radial center/radius are
listed from the canvas top-left; stencil offsets are from its center, with +X
right and +Y down. Positive stripe angles turn clockwise from vertical.
