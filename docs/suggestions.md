# Suggestions waiting for a decision

Ideas that came up while working, which need the user's yes first: they touch the public API, a
file format, the hardware, or are big. **The user said yes to items 3 to 15 on 2026-12-13**
(the order is in `docs/decisions.md`); each is taken out of here when it is built. Item 2 is for
later.

## 2. A list of devices in the store's website (2026-12-12)

When others make devices, people will look for "what runs Almanac". A page with each device's
picture, parts and folder, made from its `device.cmake`.
**Needs your yes for:** a page on the store's site. **My advice:** later, when there is a second device.

# Agreed 2026-12-16 (user: "let's do them, but leave the store's for later")

Being built in this order; each is taken out of here when done. Item 9 of 2026-12-13 was built
as `pda_choose_find` (revision 39).

- Browser: forms; pictures on request; a reader mode; its speed and memory checked at the
  device's speed (`--speed device`).
- A graphical page layout tried in the simulator only (a separate crate), to measure what a real
  page costs before the final chip is chosen.
- Desktop: Mail and Messages in its sync.
- Bible: the KJV's supplied words in italic (USFM `\add`); Feeds checked with italic and centring.
- Later, with a site to host it: the store's address, hosting and key.
