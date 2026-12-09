# End credits

Source: video of the original's victory sequence (observed behaviour, user-supplied) + the game's own
data: credit strings in `data/text_misc.xml` (`thank_ship`, `thank_crew`, `credit_victory`, `game_from` ...
`third_party`) and the backer list `data/credits.txt` (one name per line). No credit text is hardcoded.

## Sequence (confidence: layout high, music UNVERIFIED)

1. Flagship destroyed (after its last dialog) -> credits roll over the dark nebula backdrop
   (`img/stars/bg_darknebula.png`), then the victory panel (`VICTORY` + run summary).
2. Victory credits start with "Thanks to the valiant effort of: <ship>", "And her successful crew: A, B and C"
   and the `credit_victory` line. The main-menu CREDITS button plays the same roll without that part.
3. Then, centred, caption (small, grey) over name (bright): subset games, Matthew Davis and Justin Ma, Andrew
   Church, Ben Prunty, Tom Jubert, Chris Avellone, Bryan Ma, Alison Waller, testing/support, Riotloc
   localization (FR IT DE ES PL PT-BR RU), 8-4 Ltd. (JA), Kickstarter thank-you + backers in 3 columns
   (row by row), third-party library notices (RapidXML, FreeType, Half-Life fonts, DotGothic; BASS left out,
   not used here).
4. Scroll ~57 px/s at 1280x720 in the original; here 15 px/s at 480x272 (whole roll ~6 min, as in the video).
   X held = fast forward (x6), O / Start = skip.

## Differences / assumptions

- The ship line shows the ship class name (the original shows the name the player gave the ship; we have no
  ship rename).
- Music: the title track (the original's credits track is unknown, UNVERIFIED).
- Crew list: living non-drone player crew.
- No credits for dev-skipped wins.
- Dev hook: `FTLPSP_CREDITS=1|2` (menu / victory, fake crew) `FTLPSP_CREDITS_AT=<px>` to skip ahead.
