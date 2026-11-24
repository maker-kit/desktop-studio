# Cavo interface icons

The application uses the same named Lucide icons as the approved HTML prototype.
Source: https://github.com/lucide-icons/lucide, version `1.70.0`, pinned commit
`b826f0c527e1498f5e46f41ca0277ccab144bf31`.

`lucide-manifest.json` records each upstream path, original SHA-256, and local
SHA-256. Only `stroke="currentColor"` becomes `stroke="#000"` for Qt tinting and
stroke width changes from `2` to the prototype's `1.7`; path geometry and the
`24 x 24` view box are unchanged. Rail icons occupy a centered `19 x 19` logical
pixel box, toolbar icons `15 x 15`, and other buttons `17 x 17`. SVG rasterization
uses the screen device pixel ratio.

Lucide is ISC licensed; the complete combined `LICENSE.lucide` also retains the
Feather-derived icons' MIT notice. Keep this whole file in the application
resources and distribution notices. These icons are not original Cavo artwork.
The independent Cavo brand mark in `../cavo-mark.svg` remains project artwork.

The prototype host's injected Lucide version is unspecified. This pin fixes the
product source while matching the prototype's icon names and stroke settings.
The Cloud icon reuses the approved V2 prototype's embedded Lucide SVG; its
manifest source and original-byte hash identify that local reference explicitly.
