# Aviation Yellow & Aviation White — Chromaticity-to-HSV Conversion Report

Source spec: **MIL-C-25050**, aeronautical light color chromaticity limits (CIE 1931 xy diagram,
2° observer, referenced to **Illuminant C**).

## Method

CIE xy chromaticity coordinates only fix *chromaticity* — they say nothing about luminance
(brightness). To render a value in HSV, each boundary point was carried through:

```
(x, y, Y) → XYZ  →  Bradford chromatic adaptation (Illuminant C → D65)  →  linear sRGB
          →  sRGB gamma encode  →  RGB (0–255)  →  HSV
```

- **White point**: MIL-C-25050 references **Illuminant C**; sRGB is defined against **D65**. A
  Bradford chromatic-adaptation transform was applied between the two before going to sRGB —
  skipping this step would introduce a visible color-cast error.
- **Luminance (V)**: the spec's chromaticity boxes constrain hue/purity only, *not* brightness
  (that's governed separately, e.g. by minimum candela for a lamp). For each point, Y was
  normalized so the resulting color's brightest RGB channel = 255, i.e. **V is reported as 100%
  by convention**, not because the spec defines it. If you have an actual luminance/luminous-intensity
  target, S and V should be recomputed against it (H will not materially change).
- **Gamut**: sRGB cannot reproduce every point in these boxes — several corners (noted below)
  fall outside the sRGB gamut and are reported as the closest reachable (clipped) approximation,
  not an exact match.

---

## Aviation Yellow

**Spec limits used:** z ≤ 0.007 (i.e. x + y ≥ 0.993, x + y ≤ 1), 0.370 ≤ y ≤ 0.425.

This pins x to a narrow band per y (since z ≤ 0.007 is essentially "no blue content," i.e.
near-monochromatic ~587–591 nm light), giving four corner points:

| x | y | z | H | S | V | sRGB approx. |
|---|---|---|---|---|---|---|
| 0.630 | 0.370 | 0.000 | 16.4° | 100% | 100%* | (255, 70, 0) |
| 0.623 | 0.370 | 0.007 | 17.2° | 100% | 100%* | (255, 73, 0) |
| 0.575 | 0.425 | 0.000 | 29.7° | 100% | 100%* | (255, 126, 0) |
| 0.568 | 0.425 | 0.007 | 30.4° | 100% | 100%* | (255, 129, 0) |

**Centroid (representative value): H ≈ 24°, S = 100%, V = 100%\* → RGB ≈ (255, 102, 0)**

\* See luminance caveat above.

### Notes
- **Every corner falls outside the sRGB gamut.** These chromaticities sit right at the spectral
  locus. No standard display can reproduce them exactly; the RGB values above are sRGB's closest
  in-gamut approximation after clipping.
- This is also why the hue lands at **16–30° (amber/orange)** rather than a "lemon yellow"
  (~55–60°): true, highly-saturated aviation/signal yellow at this purity renders as amber-orange
  on ordinary screens. This is a real property of the spec, not a computation error.
- For an accurate physical match (paint, LED, filter), prefer sourcing components already
  certified to MIL-C-25050 / AMS 2404, or target the xy point directly with a spectrophotometer —
  going through HSV/sRGB is inherently an approximation here.

---

## Aviation White

**Spec limits used:**
- x not less than 0.300, not greater than 0.540
- y ≥ min(x − 0.040, y₀(x) − 0.010)
- y ≤ min(x + 0.020, 0.636 − 0.400x)

where y₀(x) is the Planckian (blackbody) locus y-coordinate for that x, computed using the
standard **Kim et al. (2002)** polynomial approximation of the Planckian locus (a well-established
fit; not the verbatim MIL-C-25050 table/graph, which wasn't available for this analysis).

The region is bounded by two curves per edge, with the boundary switching formula partway across:
lower edge follows the blackbody-relative curve until **x ≈ 0.431**, then switches to the straight
line x − 0.040; upper edge follows x + 0.020 until **x = 0.44**, then switches to 0.636 − 0.400x.

| x | y (lower edge) | y (upper edge) | H, S, V (lower) | H, S, V (upper) |
|---|---|---|---|---|
| 0.300 | 0.260 | 0.320 | 284°, 22%, 100% (pale lavender-pink) | 168°, 8%, 100% (pale mint) |
| 0.310 | 0.270 | 0.330 | 299°, 19%, 100% | 119°, 6%, 100% |
| 0.350 | 0.310 | 0.370 | 352°, 23%, 100% (pale pink) | 52°, 24%, 100% (pale straw) |
| 0.400 | 0.360 | 0.420 | 22°, 41%, 100% (peach) | 48°, 51%, 100% (light amber) |
| 0.431† | 0.391 | 0.451 | 30°, 55%, 100% | 48°, 69%, 100% |
| 0.440† | 0.394 | 0.460 | 30°, 58%, 100% | 49°, 77%, 100% |
| 0.500 | 0.405 | 0.436 | 29°, 78%, 100% | 39°, 98%, 100% |
| 0.540 | 0.401 | 0.420 | 28°, 93%, 100% | 33°, 100%, 100% — **outside sRGB gamut** |

† boundary-formula crossover points.

**Reference check — Illuminant C itself** (x=0.31006, y=0.31616, which falls inside this box):
converts to **H: undefined, S ≈ 0%, V = 100%, RGB (255, 255, 255)** — confirms the pipeline
reproduces a true neutral white correctly.

### Notes
- Unlike Yellow, this box is large and wraps around the achromatic point in **two very different
  directions**:
  - **Cool/low-x corner (x ≈ 0.30–0.35):** pale pink through pale green/mint tints, saturation
    only ~5–30%.
  - **Warm/high-x corner (x ≈ 0.44–0.54):** peach → orange tints, saturation climbing from ~55%
    up to 100%.
- The overall hue swing across the box (roughly 2° to 352°) is **not a meaningful "hue range."**
  Near the achromatic point, hue angle is numerically unstable — a tiny chromaticity shift can
  flip it by 100°+ — precisely because saturation is so low there. Treat hue as unreliable
  wherever saturation is in single digits.
- The most extreme corner (x = 0.54, upper y bound) is **outside the sRGB gamut**, and its H/S
  values land in the same territory as the Aviation Yellow box above — meaning this white
  tolerance box's warm corner nearly touches the yellow acceptance region. That's a genuine
  property of the spec (a badly warm-drifted "white" lamp can visually read as yellowish), not an
  artifact of the conversion.

---

## Caveats that apply to both analyses

1. **V (Value) is a free normalization choice**, not part of either chromaticity spec — the spec
   constrains color purity only. If a real luminance/luminous-intensity target exists, S and V
   should be recomputed against it.
2. **sRGB/D65 was the target space**, with Bradford adaptation from the spec's Illuminant C
   reference. A different target space (e.g. the period-appropriate NTSC 1953 RGB, itself defined
   against Illuminant C) would skip the adaptation step and give slightly different numbers.
3. **Several boundary points fall outside the sRGB gamut** and are reported as clipped
   approximations. For a physically accurate reproduction (paint, LED, or filter), work from the
   xy chromaticity target directly (spectrophotometer/colorimeter) rather than through HSV.
