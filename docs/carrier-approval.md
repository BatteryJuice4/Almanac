# Carrier approval for the phone (United States)

Notes for later (user, 2026-12-21): what the flip phone (`docs/phone.md`) needs before AT&T, Verizon and
T-Mobile let it on their networks with calls, and before it may be sold. Nothing here is needed to build or
test it; it is needed **before the first sale**, and some choices made while designing make it cheaper.
The modem candidates and the bands are in `docs/phone-parts.md` "For the United States".

**Not legal or certification advice.** Everything marked *check* comes from vendor pages, forum reports or
general knowledge, not from the carriers' own requirement documents (those are given to device makers who
apply). A certification lab's quote settles it.

## The two levels

1. **The modem module.** Bought already certified: FCC (as a modular transmitter), PTCRB (which AT&T and
   T-Mobile ask for), Verizon's own Open Development (ODI) approval, and each carrier's listing. Many modules
   are certified **for data only**: we need one with **VoLTE approved on all three** (`docs/phone-parts.md`).
2. **The finished phone.** Even with a certified module, the phone itself is certified as a device, because the
   antenna, the case, the battery and the software are new.

## What the finished phone needs (*check each with a lab*)

**Government (FCC), needed to sell at all:**
- [ ] **The module's FCC grant reused**: only if its antenna and integration follow the module's guide exactly;
      a different antenna may need a "permissive change" filed by the module's maker or a new grant.
- [ ] **FCC Part 15B** (unintentional emissions) for the whole device, with the Wi-Fi, NFC and Qi rows of
      `docs/licensing.md` §2.
- [ ] **SAR** (radio energy absorbed by the body): a phone held to the head is tested at the head and the body.
      Module approvals don't cover this; it depends on our antenna and case.
- [ ] **Hearing-aid compatibility (HAC)** and volume control: US rules for handsets that make calls.
- [ ] **Emergency calls (911)**: calls without a SIM, location for 911, text-to-911 and RTT (real-time text,
      which replaced TTY on VoLTE phones) *check which apply to a small maker*.
- [ ] The label: "Contains FCC ID: ..." for each module, plus the phone's own FCC ID if it gets one.

**The carriers, needed for calls on their networks:**
- [ ] **PTCRB device certification** (AT&T, T-Mobile): tests of the phone's radio, protocol and SIM handling,
      plus antenna performance in a chamber (**OTA: TRP/TIS**, the CTIA test plan). A good antenna matters here.
- [ ] **AT&T's own approval**, on top of PTCRB. AT&T is reported to allow VoLTE only on devices it has
      approved (by the phone's IMEI type code); an unapproved phone gets data and texts but no calls.
- [ ] **Verizon ODI device certification**: Verizon's own lab tests (radio, LTE and IMS/VoLTE, data retry
      rules, OTA). Verizon is reported to be the strictest about VoLTE.
- [ ] **T-Mobile's approval**: PTCRB plus T-Mobile's own requirements; reported to be more lenient about VoLTE,
      *check*.
- [ ] **Wireless Emergency Alerts (WEA)**: the carriers expect phones to show them (Presidential, imminent
      threat, AMBER). The OS has no WEA screen yet: add it before certification (cell broadcast through the
      modem's AT commands).
- [ ] **An IMEI range (TAC)** for the phone, from the GSMA, so each phone has its own IMEI; the carriers'
      approval lists are by TAC. Using the module's own IMEI may not be accepted for a handset, *check*.

## Design choices that make it cheaper (when the phone's board is drawn)

- Choose the modem whose maker has **VoLTE approved on all three** for a handset; ask in writing
  (`docs/phone-parts.md` "What to do next"). Ask the maker what the phone's certification will involve: some
  makers help with carrier approval or know labs that do.
- Follow the modem's **antenna and layout guide** exactly, so its FCC grant still applies; leave room to tune
  the antenna (a matching network footprint) for the OTA tests.
- Keep the modem's firmware as the maker ships it; carriers approve a specific firmware version.
- Plan software updates of the modem's firmware (carriers may require a newer one later).

## Ways to start smaller (to decide later)

- **One network first.** T-Mobile alone (and the carriers on its network) may be the cheapest start, then AT&T
  and Verizon. *Check costs with a lab.*
- **Sell the cellular part as a module** first (`docs/cellular.md`: data and texts), and the phone later.
- **A test lab's quote** before any money is spent: ask two labs (PTCRB-authorised, CTIA OTA-capable) for
  the full list and the cost; these programs are commonly reported to cost thousands to tens of thousands of
  US dollars, *check*.

## When

1. **Now:** nothing; these notes only.
2. **Before the phone's board:** ask the modem makers; buy the evaluation modules (`docs/phone-parts.md`).
3. **With the phone's board:** the antenna and layout rules above; WEA and RTT in the OS.
4. **Before selling:** lab quotes, FCC, PTCRB, each carrier, the TAC.

Related: `docs/licensing.md` §2 (the "Voice calls and emergency calls" and cellular rows), `docs/phone.md`,
`docs/cellular.md`. Sources for the carrier facts are listed in `docs/phone-parts.md`.
