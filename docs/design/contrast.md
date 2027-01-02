# Contrast

Text needs 4.5:1 against what is behind it, at every size. An icon that
carries meaning needs 3:1. These are the WCAG ratios on linearized sRGB.

## Rules for panels

- `theme::kInk` is the default. `kInkSoft` is for plain paper only.
- White text needs `kRedDark`, `kBlueDark` or `kGreenDark` behind it.
  `kRed`, `kBlue` and `kGreen` are too light.
- Fill a gag track row with `theme::shopTrackFill`. The raw Sound colour
  is too dark under ink.
- Give text over art an opaque outline with `drawOutlinedText`, or put it
  on a paper badge. A translucent outline or a shadow on one side leaves
  glyph edges on the art.
- Keep a value beside its bar, never on it.

## The test

`tools/contrast_test/run.sh [picture directory]` builds the real panel
sources for the host and draws them with the textures and fonts from
`romfs/`. `host_draw.cpp` replaces citro2d with a canvas that follows its
depth test, blending, gradients and tint modes. It needs the libctru and
citro headers from devkitPro and no ARM compiler.

Each label is compared with the pixels inside its ink box just before it
is drawn. Nine tenths of them must reach the limit. An opaque outline on
all four sides counts as the background instead. A label hidden by the
depth test fails, and so does a scene that lacks an expected label. The
reward bars are also read back to check that each fill shows to its end.

With a picture directory every scene is saved as a PPM for review.

`tools/contrast_test/revert_check.py` undoes each fix in a copy of
`source/` and expects the test to fail. Add an entry with each new fix.

The canvas is not the PICA200. It does not show dithering, the panel's
gamma or glare, so readability on the console still needs a look there.
