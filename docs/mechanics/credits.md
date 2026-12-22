# End credits

Source: video of the original's victory sequence (observed behaviour, user-supplied) + the game's own
data: credit strings in `data/text_misc.xml` (`thank_ship`, `thank_crew`, `credit_victory`, `game_from` ...
`third_party`) and the backer list `data/credits.txt` (one name per line). No credit text is hardcoded.

## Sequence (confidence: layout high, music UNVERIFIED)

1. Flagship destroyed, its wreck faded out (no dialog) -> credits over the dark nebula backdrop
   (`img/stars/bg_darknebula.png`), then the victory panel (`VICTORY` + run summary).
2. Victory only: first a still page (layout from a user-supplied screenshot of the original): "Thanks to the valiant
   effort of:" + the ship's name (as given in the hangar, else the blueprint's), "And her successful crew:" + names,
   and the `credit_victory` line at the bottom. It fades in and out and stays 11 s (UNVERIFIED), about as long as the
   victory track, then the roll starts. The main-menu CREDITS button plays the roll alone.
3. Then, centred, caption (small, grey) over name (bright): subset games, Matthew Davis and Justin Ma, Andrew
   Church, Ben Prunty, Tom Jubert, Chris Avellone, Bryan Ma, Alison Waller, testing/support, Riotloc
   localization (FR IT DE ES PL PT-BR RU), 8-4 Ltd. (JA), Kickstarter thank-you + backers in 3 columns
   (row by row), third-party library notices (RapidXML, FreeType, Half-Life fonts, DotGothic; BASS left out,
   not used here).
4. Scroll ~57 px/s at 1280x720 in the original; here 15 px/s at 480x272 (whole roll ~6 min, as in the video).
   X held = fast forward (x6), O / Start = skip.

## Differences / assumptions

- Music: the `victory` jingle from `sounds.xml` (16 s, Sound volume) starts when the last stage's hull reaches 0 (user
  decision) and plays on into the credits with the music off; then the title track, also under the victory panel. The jingle is the
  game's own; what follows it is UNVERIFIED. Leaving to the menu or a new run cuts it.
- Crew list: living non-drone player crew at the moment the flagship's last stage starts (user decision), so crew lost
  during it are still named.
- No credits for dev-skipped wins.
- Dev hook: `FTLPSP_CREDITS=1|2` (menu / victory, fake crew) `FTLPSP_CREDITS_AT=<px>` to skip ahead.
