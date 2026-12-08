Calligraphy: A minimalist calligraphic analog watchface for Pebble

Design & Implementation: Thomas Winkler
Acknowledgment: Lell ("Minimal" watchface)
Assisted by: Claude Code (Anthropic)

This watchface represents the hour and minute hands as a single
continuous calligraphic stroke. Radial sections at both ends are
joined by a dynamically shaped minimum-bending spline, with the
stroke width varying along its arc length.

The visual concept was inspired by "Minimal", a watchface for
earlier-generation Pebble watches by Lell. This implementation,
including its spline geometry, pivot shaping, width profile, and
polygonal stroke construction, was developed independently.

This is an independent application for the Pebble platform.
