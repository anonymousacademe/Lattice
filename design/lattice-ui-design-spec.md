# Lattice editor redesign: design spec (style-transfer mode)

Mode: **style transfer** (less proven in the kit): tokens and component patterns come from three references, applied to Lattice's own controls.
The pixel loop does not apply; the result is compared with the references by eye (reference-vs-result.png).

## References and what each contributes
| Reference | Size | Contributes |
| --- | --- | --- |
| Anukari (images.jpg) | 450x388 | Layout idea: 3D instrument fills the middle, property panels at the side, an item palette along the bottom. Violet slider fills. |
| Modus (Screenshot ...133511.png) | 1597x992 (2x) | Neutral charcoal surfaces, round knobs with a thin cyan value arc, outlined pill tabs with a cyan outline when selected, grey section bands, preset pager in the top bar. |
| Gravity (Screenshot ...133627.png) | 1940x1027 | Tiny caps labels with a dot-and-rule section header, segmented tile rows with a blue selected state, a bottom strip for sequencing/keys. |

## Frame
1200 x 800 (the plugin's default editor size; resizable 1000x700 to 2200x1400). Layout: top bar 48 | left panel 300 | centre fill | right panel 300 | keyboard strip 78 at the bottom.

## Tokens (sampled with imgtool, rounded to a small set)
| Token | Hex | Source / use |
| --- | --- | --- |
| color/bg | #121212 | Modus window (#151515-#181818) |
| color/panel | #1B1B1B | Modus side panels (#181818-#1E1E1E) |
| color/panelRaised | #262626 | Modus pill/band fill (#252525, #202020) |
| color/edge | #333333 | hairlines and idle pill outlines (#333333) |
| color/canvas | #0E0E0F | instrument well |
| color/text | #E6E6E8 | primary text |
| color/textDim | #8C8C8F | labels (sampled #8C8C8F) |
| color/accent | #3FA7B8 | selection outline and knob arc (Modus #247C8E to #77B2BA arc, brightened for contrast) |
| color/accentFill | #1F4F58 | selected tile fill (Gravity selected cell #2E69AA, re-hued to the cyan accent) |
| color/warm | #FFB35C | Lattice signature: positive displacement, mallet (kept from v1) |
| color/cool | #5CC8FF | negative displacement (kept from v1) |
| color/knobBody | #141414 | knob cap |
| color/arcTrack | #333333 | unfilled knob arc |
Spacing: 4 / 8 / 12 / 16. Radii: pill 14, tile 6, panel 0 (edge-to-edge), knob = circle.

## Type (Inter; the JUCE build uses the platform's default sans because no font is bundled)
| Style | Size / weight | Use |
| --- | --- | --- |
| Wordmark | 20 Bold, 12% tracking | LATTICE |
| Preset | 14 Regular | preset pager |
| Section | 10 Semi Bold caps, 10% tracking | dot-rule section headers |
| Knob label | 10 Semi Bold caps, 6% tracking, dim | under knobs |
| Value | 10 Regular, text colour | knob value readout |
| Pill | 11 Semi Bold | pills and tiles |

## Components
- **Knob** (88 wide): 52 px dial (arc track + cyan value arc + dark cap) over label and value. 14 instances.
- **Pill/Idle, Pill/Active**: 28 px high, radius 14; idle = raised fill + edge outline, active = cyan outline + accent fill.
- **Tile/Idle, Tile/Active**: body-shape tiles, radius 6, 5 per row.
- **Combo**: label above a raised box with a chevron.
- **Section**: dot, caps text, hairline that fills the rest of the row.
- **Keys/Octave**: one octave of keys, repeated across the strip.

## Layout rules (for the JUCE port)
- Left panel: EXCITER (type pills + 6 knobs), BODY (6 knobs), RATTLE (2 knobs). Right panel: MODULATION (LFO 1/2 pills, 2 combos, 2 knobs), OUTPUT (3 knobs, 2 combos, 2 knobs).
- Knob grid is 3 per row at a 92 px pitch.
- Centre: two rows of body-shape tiles above the instrument well; hint text pinned to the bottom of the well.
- The four macro knobs of v1 are dropped: every parameter is now on screen as a knob.

## Assets and rights
The mesh illustration in the well is a stand-in (gradient plate), the real one is drawn live by `MeshCanvas`. No third-party imagery is reused: only measured colours and layout ideas.
