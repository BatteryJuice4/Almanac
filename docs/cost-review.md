# Cost review (2026-12-21)

A review of `docs/Almanac_Parts_List.xlsx` toward the **$100 per unit** target (CLAUDE.md §2), for the overnight plan
(item 6). The workbook's new sheet **Cost review 2026-12-21** has the steps as formulas; this page says what they mean.
Prices are distributor listings found on 2026-12-21; confirm them at the quantity ordered.

## Where the money goes
Base device, Rev 0, batch of 10: **$145.74**. Display block $66.28 (45 %), the Pico Plus 2 W $20, board and assembly
$10.50, NFC $8.41, power $6.60, touch $5.92, Qi $5.90, mechanical $5, RTC $4.49, IrDA $3.55; everything else under $3
a block. The display and the module are 59 % of it, as the workbook said.

## Steps, each on top of the one before

| Step | Change | After |
|---|---|---|
| Today (Rev 0, batch of 10) | | $145.74 |
| The 4.4" panel from LCSC (about $58.22, ~122 in stock) instead of DigiKey ($64.38) | −$6.16 | $139.58 |
| Rev 1: bare RP2350B, flash, PSRAM; buttons on GPIO (the Savings sheet) | −$6.50 | $133.08 |
| Rev 1's sound: TLV320DAC3100, speaker, jack (user, 2026-12-16; not on the Parts sheet yet) | +$4.00 | $137.08 |
| A batch of 50-100 (assembly setup and extended-part fees spread) | −$6.00 | $131.08 |
| NFC, Qi and IrDA as build options, not in the base | −$17.84 | $113.24 |
| The 3.16" Sharp LS032B7DD02 (336 × 536; DigiKey $31.96 at 10) instead of the 4.4" | −$26.26 | $86.98 |

## What it means
- **With the 4.4" screen and every part kept, $100 is out of reach** at batches up to 100: about $131. Even with NFC,
  Qi and IrDA made options it is about $113.
- **The 3.16" panel** halves the display's price, and the firmware already runs on it (`--panel ls032`). But its
  pixels are 0.127 mm, so today's fonts would be smaller than on the 2.7" panel the user turned down for small text
  (0.147 mm; the 4.4" is 0.28 mm). It would need a font set drawn about 1.4× larger for that density, with forms
  keeping their 240-pixel layout (336 / 1.4 = 240). Keeping every part: about $105; with NFC/Qi/IrDA as options:
  about $87.
- Smaller savings not counted above: a cheaper touch panel once a 4.4" size is quoted ($5 is a guess), the enclosure
  in a bigger run, and unofficial sellers' prices for the panels (one lists the LS032 at $15). Those sellers are not
  authorised distributors, so authenticity and supply are risks.
- **Lead times:** both Sharp panels show 28 weeks at the authorised distributors.

## Choices for the user (morning list)
1. Keep the 4.4" and move the target (about $115-130), or
2. make NFC, Qi and IrDA build options (each about $3.50-8.50), and/or
3. try the 3.16" panel with a larger font set (a firmware job: fonts drawn for 0.127 mm pixels), and/or
4. plan for batches of 100 or more.

## Sources
- LS044Q7DH01 at LCSC: https://www.lcsc.com/product-detail/C17362093.html ; price comparisons:
  https://www.findchips.com/search/ls044q7dh01 and https://octopart.com/part/sharp/LS044Q7DH01
- LS032B7DD02 at DigiKey: https://www.digikey.com/en/products/detail/sharp-microelectronics/LS032B7DD02/23349498 ;
  Octopart: https://octopart.com/part/sharp/LS032B7DD02 ; an unofficial seller:
  https://www.zylcdshop.com/ls032b7dd02-32-display-lcd-for-sharp-70724.html
