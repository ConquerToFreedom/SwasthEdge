# SwasthEdge v5 bare-board prototype release

Use the [Gerber and drill files](../fabrication/) for bare-board quotation. Board outline centerline is 100 × 100 mm with rounded corners. The Gerber job reports 100.1 × 100.1 mm including stroke. Select 4 copper layers and 1.6 mm thickness. Confirm the fabricator's stackup, copper weight, finish and DFM review before payment. Layout includes 0.20 mm minimum routed trace width, 0.30 mm minimum finished drill callout, and four plated 3.20 mm mounting holes. The NPTH drill file has zero holes.

Verification includes 0 board violations, 0 unconnected items, 0 schematic parity mismatches, nine Gerber layers, closed outline, and 375 plated drill hits. Schematic ERC has two flash IO2/IO3 warnings. The export checks cover file contents and geometry, not vendor DFM acceptance.

## Prototype assembly

- Apply Assembly-BOM-overrides.csv to the previous BOM. Use Panasonic EEU-FR1V471L at C7 and allow clearance for its 20 mm body. Verify polarity against the PCB before assembly.
- BT1 is DNP in PCB and schematic. For a populated DS3231 with no backup battery, connect VBAT to GND per its datasheet. This prototype requires an assembly jumper between BT1 pad 1 and pad 2; permit no battery installation when the jumper is fitted. RTC backup is unavailable in this configuration.
- Use standard single-bit SPI for the Winbond flash with its existing WP/HOLD tie-high wiring. Do not enable Quad SPI with this routing. ERC keeps both bidirectional-pin warnings visible.
- Initial powered bring-up scope is J7 unloaded. The earlier power budget estimates 0.31 A board-only steady-state peak, with additional startup current. Adapter inrush, loaded J7 current and regulator temperature have not been qualified. Do not treat the fuse rating as an approved continuous J7 rating.

[Panasonic C7](https://na.industrial.panasonic.com/products/capacitors/aluminum-electrolytic-capacitors/series/83367/model/83837) · [DS3231 VBAT instructions](https://www.analog.com/media/en/technical-documentation/data-sheets/ds3231.pdf)
