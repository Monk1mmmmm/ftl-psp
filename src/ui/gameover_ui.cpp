// Game over / victory dialog (RunUi): the original's img/scoreUI/gameover_main panel (481x323
// original px, stored at 0.5) drawn at 0.75 of the original size, centred. Texts are the game's
// (text_misc.xml gameover_*). Buttons: STATS (raised, centre), RESTART, HANGAR, MAIN MENU, QUIT
// (no QUIT after a victory). docs/mechanics/score.md.
#include <stdio.h>

#include "ui/run_ui.h"

namespace ui {

namespace {

constexpr float kS = 0.75f;  // original px -> screen
constexpr int kW = 360, kH = 242;
constexpr int kX0 = (plat::kScreenW - kW) / 2, kY0 = 8;
// Button slots in original px: STATS, then the bottom row.
struct Slot {
    int x0, y0, x1, y1;
};
constexpr Slot kSlots[5] = {{203, 248, 277, 270}, {16, 283, 117, 307}, {139, 283, 232, 307}, {254, 283, 382, 307}, {404, 283, 465, 307}};
int sx(float ox) { return kX0 + int(ox * kS + 0.5f); }
int sy(float oy) { return kY0 + int(oy * kS + 0.5f); }

int buttonCount(const game::Run& run) { return run.won() ? 4 : 5; }

}  // namespace

void RunUi::updateGameOver(game::Run& run, const plat::InputState& in) {
    using namespace plat;
    const int n = buttonCount(run);
    if (endSel_ < 0 || endSel_ >= n) endSel_ = 1;
    int s = endSel_;
    if (in.pressed & BTN_UP) s = 0;
    if ((in.pressed & BTN_DOWN) && s == 0) s = 2;  // below STATS: the button under it
    if (in.pressed & BTN_RIGHT) s = s == 0 ? 3 : s + 1 < n ? s + 1 : 1;
    if (in.pressed & BTN_LEFT) s = s == 0 ? 2 : s > 1 ? s - 1 : n - 1;
    if (s != endSel_ && audio) audio->play("hoverBeep");
    endSel_ = s;
    if (!(in.pressed & BTN_CROSS)) return;
    if (audio) audio->play("buttonClick");
    switch (endSel_) {
        case 0: endAction = kEndStats; break;
        case 1: wantNewRun = true; break;
        case 2: endAction = kEndHangar; break;
        case 3: endAction = kEndMainMenu; break;
        case 4: endAction = kEndQuit; break;
        default: break;
    }
}

void RunUi::drawGameOver(const game::Run& run, gfx::QuadBatch& qb) const {
    const bool won = run.won();
    Skin sk = skin;
    sk.qb = &qb;
    qb.rect(0, 0, plat::kScreenW, plat::kScreenH, col::rgba(0, 0, 0, 200));
    qb.flush();
    if (!sk.art("img/scoreUI/gameover_main.png", float(kX0), float(kY0), 1.5f)) {
        // No art: the same layout drawn with the skin widgets.
        sk.window(kX0, kY0 + sy(8) - kY0, kW, kH - (sy(8) - kY0));
        qb.rect(sx(14), sy(45), sx(467) - sx(14), sy(268) - sy(45), col::kBrown);
        for (const Slot& sl : kSlots) qb.rect(sx(float(sl.x0)), sy(float(sl.y0)), sx(float(sl.x1)) - sx(float(sl.x0)),
                                              sy(float(sl.y1)) - sy(float(sl.y0)), col::rgba(24, 20, 20));
        qb.flush();
    }
    if (won) {  // no QUIT after a victory: the slot is covered with the frame colour
        qb.rect(sx(396), sy(273), sx(471) - sx(396), sy(314) - sy(273), col::rgba(235, 245, 229));
        qb.flush();
    }
    // Title in the tab.
    const std::string ttl = won ? run.uiText("gameover_title_victory", "VICTORY!") : run.uiText("gameover_title_gameover", "GAME OVER");
    const gfx::Font& hf = *sk.head;
    title->draw(float(sx(240) - title->measure(ttl.c_str()) / 2), title->inkCenterY(ttl.c_str(), float(sy(30))), ttl.c_str(),
                col::kHeadText);
    // Text: the run's end text (game text by cause), wrapped in the brown area.
    const int tx = sx(34), tw = sx(447) - tx;
    const int total = body->drawWrapped(0, 0, tw, run.eventText().c_str(), 0, 0, 1 << 20, true);
    const int lines = total > 5 ? 5 : total;
    int y = sy(78);
    body->drawWrapped(float(tx), float(y), tw, run.eventText().c_str(), col::rgba(240, 240, 240),
                      autoPageSkip(run.eventText(), total, lines), lines);
    y += lines * body->lineHeight();
    char buf[64];
    const std::string fmt = run.uiText("gameover_score", "SCORE: \\1");
    std::string sc = fmt;
    const size_t at = sc.find("\\1");
    snprintf(buf, sizeof buf, "%d", run.score());
    if (at != std::string::npos) sc.replace(at, 2, buf);
    else sc += buf;
    int scoreY = y + 8;
    if (scoreY < sy(170)) scoreY = sy(170);
    sk.centred(*title, tx, scoreY, tw, sc.c_str(), col::kText);
    if (newHighScore) {
        const std::string nh = run.uiText("new_high", "New High Score!");
        sk.centred(*body, tx, scoreY + title->lineHeight() + 1, tw, nh.c_str(), col::rgba(255, 216, 70));
    }
    // Buttons.
    static const char* const kIds[5] = {"gameover_button_stats", "gameover_button_restart", "gameover_button_hangar",
                                        "gameover_button_mainmenu", "gameover_button_quit"};
    static const char* const kDef[5] = {"STATS", "RESTART", "HANGAR", "MAIN MENU", "QUIT"};
    for (int i = 0; i < buttonCount(run); ++i) {
        const Slot& sl = kSlots[i];
        const int x0 = sx(float(sl.x0)), y0 = sy(float(sl.y0)), x1 = sx(float(sl.x1)), y1 = sy(float(sl.y1));
        const bool on = i == endSel_;
        if (on) {  // yellow outline around the dark slot
            const uint32_t c = col::kSel;
            qb.rect(x0 - 1, y0 - 1, x1 - x0 + 2, 1, c);
            qb.rect(x0 - 1, y1, x1 - x0 + 2, 1, c);
            qb.rect(x0 - 1, y0, 1, y1 - y0, c);
            qb.rect(x1, y0, 1, y1 - y0, c);
            qb.rect(x0 + 1, y0 + 1, x1 - x0 - 2, y1 - y0 - 2, col::rgba(70, 58, 20));
            qb.flush();
        }
        const std::string l = run.uiText(kIds[i], kDef[i]);
        const gfx::Font& f = hf.measure(l.c_str()) <= x1 - x0 - 4 ? hf : *small;
        if (const int lw = f.measure(l.c_str()); lw > x1 - x0 - 4) {
            // Longer than the art's slot (es "ESTADÍSTICA" in the small raised STATS slot): a dark plate
            // as wide as the label, edged like the frame, so it doesn't run onto the pale frame.
            const int cx = (x0 + x1) / 2, px0 = cx - lw / 2 - 4, pw = lw + 8;
            qb.rect(px0, y0, pw, y1 - y0, col::rgba(150, 215, 222));
            qb.rect(px0 + 1, y0 + 1, pw - 2, y1 - y0 - 2, on ? col::rgba(70, 58, 20) : col::rgba(24, 30, 32));
            qb.flush();
        }
        f.draw(float(x0 + (x1 - x0 - f.measure(l.c_str())) / 2), f.inkCenterY(l.c_str(), float(y0 + y1) / 2), l.c_str(),
               on ? col::rgba(255, 230, 90) : col::rgba(235, 240, 235));
    }
    if (icons) {
        const char* h = "{DPAD} Choose  {X} Select";
        const int w = icons->measureRich(*small, h);
        qb.rect(plat::kScreenW / 2 - w / 2 - 4, plat::kScreenH - 15, w + 8, 14, col::rgba(0, 0, 0, 170));
        qb.flush();
        icons->drawRich(*small, float(plat::kScreenW / 2 - w / 2), float(plat::kScreenH - 16), h, col::rgba(225, 225, 230));
    }
}

}  // namespace ui
