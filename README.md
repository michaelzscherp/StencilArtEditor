# Stencil Art Editor

A desktop editor in C++17 and Qt 6 for planning op-art paintings made with tape
stencils. Stripe, ring and wave stencils are placed over the canvas, gradients are
painted through them, and the stencils are lifted again. Several stencils laid on
top of each other produce moiré patterns. The editor records this as an editable
painting sequence and exports it as a step-by-step recipe with real-world
measurements for painting it on canvas.

![Painting made with two stencils and three paint passes](media/first-try.jpg)

## Features

- **Procedural stencils.** Stripes, rings and waves with angle, thickness, gap,
  offset and inversion. Stencils can be stacked, and paint only lands where every
  placed stencil leaves the canvas open.
- **Perspective distortion.** The four corners of a stencil can be dragged on the
  canvas. Like real tape, each strip keeps its width; only the gaps change.
- **Paint passes.** Linear and radial gradients with up to 32 color stops, solid
  fills, imported images (PNG, SVG), passepartout borders, blend modes and opacity.
- **Editable painting history.** Stencil placements, paint passes and stencil lifts
  form one sequence that can be reordered, edited and deleted afterwards. The
  painting is recomputed from the sequence, and every change can be undone.
- **Painting recipe.** Exports the sequence as a Markdown guide with stencil
  widths, angles, offsets and gradient positions in pixels and millimeters.
- **Postprocess effects.** Ordered and Floyd–Steinberg dithering, and RGB/CMYK
  color separation into offset dots.
- **Projects.** Versioned JSON files with embedded images, with migration from
  older format versions. PNG export with print resolution metadata.

<p>
  <img src="media/interference.jpg" width="49%" alt="Two ring stencils painted with warm and cool radial gradients">
  <img src="media/fold.jpg" width="49%" alt="Two perspective-distorted stripe stencils forming a bent grid">
</p>

*Left: two ring stencils with slightly different spacing, painted with a warm and a
cool radial gradient. Right: two perspective-distorted stripe stencils placed at the
same time, so paint only lands where both are open. Both projects are in `examples/`.*

<p>
  <img src="media/interference-dithering-crop.png" width="49%" alt="Ordered dithering of the ring painting, crop at full resolution">
  <img src="media/interference-color-dots-crop.png" width="49%" alt="RGB color dot separation of the ring painting, crop at full resolution">
</p>

*The same painting with a postprocess step, shown as 500 × 500 px crops at full
resolution. Left: ordered dithering with two levels per RGB channel on 4 px cells.
Right: RGB separation into round color dots with slightly offset channels.*

![The editor with the painting history and stencil settings](media/editor.png)

## Techniques

- **Analytic coverage sampling.** Stencils are not stored as images. For every
  pixel the sampler computes the distance to the nearest band center and box-filters
  the band edges over the pixel footprint, using the integral of the periodic band
  function. Edges stay smooth at any zoom level, and very dense regions average to
  the correct coverage instead of aliasing.
- **Corner pin.** A distorted stencil is a homography from the canvas rectangle to
  the dragged quad (square-to-quad construction). Each pixel is mapped back through
  the inverse; the Jacobian of the mapping converts pattern distances into canvas
  pixels, which keeps the tape width constant under perspective. Invalid (folded)
  quads are rejected while dragging.
- **Replayable history.** The document state is rebuilt from the painting sequence:
  each paint pass captures the stencils that are placed at that point, together with
  the paint layer's transform at capture time, so later moves keep the painted shape.
- **Responsive preview.** Pattern sampling runs on all hardware threads. While a
  stencil corner is dragged, the overlay is rendered at screen resolution and mouse
  events are coalesced, so only the latest position is rendered.
- **Separation of model and UI.** Rendering, history and file I/O live in a core
  library; the stencil sampler is header-only and has no Qt dependency.

## Build and run

Requirements: CMake 3.21+, a C++17 compiler and Qt 6 (Widgets, SVG). On
Debian/Ubuntu:

```sh
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev
cmake --preset dev
cmake --build --preset dev
./build/dev/artgui
```

Use `--preset release` for an optimized build. The paintings above can be opened
with **File → Open project** from `examples/` (`first-try.artgui`,
`interference.artgui`, `fold.artgui`, and the two postprocess variants
`interference-dithering.artgui` and `interference-color-dots.artgui`). The
[user guide](docs/user-guide.md) describes all features and the workflow in detail.

## Limitations

- Rendering is done on the CPU. The preview composites at document resolution, so
  very large canvases with many layers slow down editing.
- The constant tape width under perspective uses a first-order approximation (the
  local scale is evaluated per pixel); under strong distortion the width can deviate
  by a fraction of a pixel.
