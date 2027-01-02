# flagvec

`flagvec` converts the countries' SVG flags to one compact file of filled outlines, which a program
draws at any size without an SVG library:

```bat
flagvec [-t <tolerance>] <output file> <SVG files or folders>...
```

- The files are named by the country's two-letter code (`de.svg`); the others are skipped. A later
  file replaces the same country's earlier one.
- The flags are fitted to a 256x192 field. The strokes become filled shapes, a gradient its average
  color; the images are skipped with a warning.
- The outlines are simplified by the tolerance, in the field's pixels: 1.2 by default. A shape
  smaller than 3 tolerances is dropped.
- `zz.svg` is the flag of an unknown country, drawn for Fort Firewall.

The format is described in Fort Firewall's `docs/agents/flags.md`; its reader is
`src/ui/util/flagutil.cpp`.

## Build

Needs Qt 6 with Qt SVG and a C++20 compiler, in the compiler's environment:

```bat
mkdir build && cd build
qmake ..\flagvec.pro && nmake
```

## Update Fort Firewall's flags

1. Take the `flags/4x3` folder of a [flag-icons](https://github.com/lipis/flag-icons) release
   (`npm pack flag-icons`; 7.6.0 now), without the files of not countries (`eu.svg`, `un.svg`…):
   `flags.bin` has the ISO 3166-1 ones only.
2. `flagvec <fort>\src\assets\flags\flags.bin <flags\4x3> zz.svg`
3. Update `src/assets/flags/LICENSE` if it's changed, the count of flags in `tst_flagutil.h`, and
   run `UtilTest`.
