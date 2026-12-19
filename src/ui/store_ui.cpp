// Store screen (docs/mechanics/store.md), laid out like the original's store window, adapted to the
// pad: BUY page 1 / BUY page 2 / SELL tabs switched with L / R, the D-pad moves a yellow selection
// between the boxes spatially, X buys / sells / closes, O closes.
// Art: img/storeUI (converted at 0.5, drawn 1:1, so original-art coordinates are halved here).
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <string>

#include "ui/run_ui.h"
#include "data/text_db.h"

namespace {
// The item card's "Cost %d" line (item_info), in the player's language: the store shows the price itself.
bool isCostLine(const std::string& l) {
    const char* f = tl("Cost %d");
    const char* pc = strchr(f, '%');
    const size_t n = pc ? size_t(pc - f) : strlen(f);
    return n > 0 && l.compare(0, n, f, n) == 0;
}
}  // namespace

namespace ui {

namespace {

using col::rgba;
using SI = game::StoreItem;

// Window position (store_buy_main / store_sell_main, 601x471 art -> 300x235).
constexpr int kWx = 2, kWy = 30;
constexpr int ox(int o) { return kWx + o / 2; }  // original-art x -> screen
constexpr int oy(int o) { return kWy + o / 2; }
// Info card and tip box right of the window; CLOSE below them.
constexpr int kInfoX = 306, kInfoY = 30, kInfoW = 172, kInfoH = 150;
constexpr int kTipY = kInfoY + kInfoH + 4, kTipH = 54;
constexpr int kHintY = 244;  // key hints / toast below the tip box (no CLOSE button: O leaves)

enum class SB : uint8_t { Res, Item, SellWeapon, SellDrone, SellCargo, SellAug, Close };
struct Box {
    int x, y, w, h;
    SB kind;
    int idx;  // store index / weapon / drone / cargo / augment index
};
constexpr int kMaxBoxes = 32;

// Card art (109x110 at 0.5) stretched 54x55 -> 64x80: picture box taller (art rows 44..54).
// Picture box grows by kCardGrow (art rows 44..54), the name strip by kStripGrow (rows 60..72).
constexpr float kDroneScale = 2.0f;  // drone art is small: all drones 2x (crisp: stored art is half size), weapons 1x
constexpr int kCardH = 80, kStripGrow = 5, kCardGrow = kCardH - 55 - kStripGrow;
bool cardKind(SI::Kind k) { return k == SI::Weapon || k == SI::Drone || k == SI::Crew; }

// Panels of the BUY art: section A (top right) and B (bottom right).
struct Panel {
    int x, y, w, h;
};
constexpr Panel kSlotPanel[2] = {{ox(198), oy(66), 196, 91}, {ox(198), oy(276), 196, 93}};

// Store items of section `slot`, in stock order (at most 3 shown).
int slotItems(const game::Run& run, int slot, int* out) {
    int n = 0;
    const auto& st = run.store();
    for (int i = 0; i < int(st.size()) && n < 3; ++i)
        if (st[size_t(i)].slot == slot) out[n++] = i;
    return n;
}

int findKind(const game::Run& run, SI::Kind k) {
    const auto& st = run.store();
    for (int i = 0; i < int(st.size()); ++i)
        if (st[size_t(i)].kind == k && st[size_t(i)].slot < 0) return i;
    return -1;
}

// Every selectable box of a tab, in default-selection order.
int storeBoxes(const game::Run& run, const game::Ship& ship, int tab, Box* out) {
    int n = 0;
    auto add = [&](int x, int y, int w, int h, SB k, int idx) {
        if (n < kMaxBoxes) out[n++] = Box{x, y, w, h, k, idx};
    };
    if (tab < 2) {
        for (int p = 0; p < 2; ++p) {
            const int slot = tab * 2 + p;
            int items[3];
            const int ni = slotItems(run, slot, items);
            const Panel& pa = kSlotPanel[p];
            for (int k = 0; k < ni; ++k) {
                if (cardKind(run.store()[size_t(items[k])].kind))
                    add(pa.x + 1 + k * 65, pa.y + (pa.h - kCardH) / 2, 64, kCardH, SB::Item, items[k]);  // art stretched 54 -> 64
                else
                    add(pa.x + 1, pa.y + 7 + k * 27, 194, 20, SB::Item, items[k]);  // art stretched 190 -> 194
            }
        }
        const SI::Kind res[3] = {SI::Fuel, SI::Missiles, SI::DroneParts};
        for (int k = 0; k < 3; ++k) {
            const int i = findKind(run, res[k]);
            if (i >= 0) add(ox(16), oy(66) + 8 + k * 27, 84, 20, SB::Res, i);
        }
        const int r1 = findKind(run, SI::Repair), ra = findKind(run, SI::RepairAll);
        if (r1 >= 0) add(ox(16), oy(276) + 6, 84, 22, SB::Res, r1);
        if (ra >= 0) add(ox(16), oy(276) + 33, 84, 22, SB::Res, ra);
    } else {
        const int ws = ship.weaponSlots() > 4 ? 4 : ship.weaponSlots();
        for (int k = 0; k < int(ship.weapons().size()) && k < ws; ++k) add(ox(10) + 3 + k * 72, oy(66) + 4, 68, 34, SB::SellWeapon, k);
        if (ship.system(data::SYS_DRONES) || !ship.drones().empty()) {  // drones held without the system stay sellable
            const int ds = ship.droneSlots() > 4 ? 4 : ship.droneSlots();
            for (int k = 0; k < int(ship.drones().size()) && k < ds; ++k)
                add(ox(10) + 3 + k * 72, oy(176) + 4, 68, 34, SB::SellDrone, k);
        }
        for (int k = 0; k < int(run.cargo.size()) && k < 4; ++k)
            add(ox(10) + 4 + (k % 2) * 70, oy(286) + 6 + (k / 2) * 42, 66, 38, SB::SellCargo, k);
        for (int k = 0; k < int(run.augments().size()) && k < 3; ++k)
            add(ox(300) + 4, oy(286) + 6 + k * 28, 137, 24, SB::SellAug, k);
    }
    return n;
}

int tabCount(const game::Run& run) { return run.storeSlots() > 2 ? 3 : 2; }

const char* sectionTitle(SI::Kind k) {
    switch (k) {
        case SI::Weapon: return "store_title_weapons";
        case SI::Drone: return "store_title_drones";
        case SI::Augment: return "store_title_augments";
        case SI::Crew: return "store_title_crew";
        case SI::System: return "store_title_systems";
        default: return "";
    }
}
const char* sectionFallback(SI::Kind k) {
    switch (k) {
        case SI::Weapon: return "WEAPONS";
        case SI::Drone: return "DRONES";
        case SI::Augment: return "AUGMENTATIONS";
        case SI::Crew: return "HIRE CREW";
        case SI::System: return "SYSTEMS";
        default: return "";
    }
}

bool subsystem(data::SystemId id) {
    return id == data::SYS_PILOT || id == data::SYS_SENSORS || id == data::SYS_DOORS || id == data::SYS_BATTERY;
}

}  // namespace

void RunUi::updateStore(game::Run& run, const plat::InputState& in) {
    using namespace plat;
    const game::Ship& ship = *run.player();
    const int tabs = tabCount(run);
    // Tab order: BUY 1, (BUY 2), SELL; storeTab_ 2 is always SELL.
    int t = storeTab_ == 2 ? tabs - 1 : storeTab_ < tabs - 1 ? storeTab_ : 0;
    if (in.pressed & (BTN_L | BTN_R)) {
        t = (t + (in.pressed & BTN_R ? 1 : tabs - 1)) % tabs;
        storeTab_ = t == tabs - 1 ? 2 : t;
        sel_ = 0;
        run.toast.clear();
        if (audio) audio->play("select_light1");
    }
    Box boxes[kMaxBoxes];
    const int n = storeBoxes(run, ship, storeTab_, boxes);
    if (sel_ >= n) sel_ = n - 1;
    if (sel_ < 0) sel_ = 0;
    const int dx = (in.pressed & BTN_RIGHT ? 1 : 0) - (in.pressed & BTN_LEFT ? 1 : 0);
    const int dy = (in.pressed & BTN_DOWN ? 1 : 0) - (in.pressed & BTN_UP ? 1 : 0);
    if (dx || dy) {  // nearest box in that direction (centre to centre, off-axis distance counts double)
        const Box& s = boxes[sel_];
        const float sx = float(s.x) + float(s.w) / 2, sy = float(s.y) + float(s.h) / 2;
        int best = -1;
        float bestScore = 1e9f;
        for (int i = 0; i < n; ++i) {
            if (i == sel_) continue;
            const float vx = float(boxes[i].x) + float(boxes[i].w) / 2 - sx, vy = float(boxes[i].y) + float(boxes[i].h) / 2 - sy;
            const float along = vx * float(dx) + vy * float(dy), perp = fabsf(vx * float(dy) - vy * float(dx));
            if (along <= 2 || perp > 2 * along) continue;  // within ~63 degrees of the pressed direction
            const float score = along + 2 * perp;
            if (score < bestScore) {
                bestScore = score;
                best = i;
            }
        }
        if (best >= 0) sel_ = best;
        run.toast.clear();
    }
    if (in.pressed & BTN_CIRCLE) {
        run.leaveStore();
        return;
    }
    if (!(in.pressed & BTN_CROSS)) return;
    run.toast.clear();
    const Box& b = boxes[sel_];
    bool ok = false;
    const char* sound = "sell";
    switch (b.kind) {
        case SB::Close: run.leaveStore(); return;
        case SB::Res:
        case SB::Item: {
            const SI::Kind k = run.store()[size_t(b.idx)].kind;
            sound = k == SI::Repair || k == SI::RepairAll ? "repairShip" : "buy";
            ok = run.buy(b.idx);
            break;
        }
        case SB::SellWeapon: ok = run.sellWeapon(b.idx); break;
        case SB::SellDrone: ok = run.sellDrone(b.idx); break;
        case SB::SellCargo: ok = run.sellCargo(b.idx); break;
        case SB::SellAug: ok = run.sellAugment(b.idx); break;
    }
    if (audio) audio->play(ok ? sound : "powerUpFail");
    const int n2 = storeBoxes(run, ship, storeTab_, boxes);
    if (sel_ >= n2) sel_ = n2 - 1;
}

void RunUi::drawStore(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const {
    Skin sk = skin;
    sk.qb = &qb;
    const gfx::Font& sm = *small;
    const gfx::Font& bd = *body;
    const ItemInfoSources& is = info;
    const auto& st = run.store();
    const bool sell = storeTab_ == 2;
    const int page = sell ? 0 : storeTab_;
    Box boxes[kMaxBoxes];
    const int nb = storeBoxes(run, ship, storeTab_, boxes);
    const int sel = sel_ < nb ? sel_ : nb - 1;
    const Box* selBox = sel >= 0 ? &boxes[sel] : nullptr;
    auto isSel = [&](SB k, int idx) { return selBox && selBox->kind == k && selBox->idx == idx; };
    auto txt = [&](const char* id, const char* fb) { return run.uiText(id, fb); };
    const uint32_t dark = rgba(40, 44, 48), num = rgba(245, 245, 245), red = rgba(255, 110, 100);

    // Dim the view; main redraws the hull + resource row on top (dimsHud).
    qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, 200));
    qb.flush();
    const char* mainArt = sell ? "img/storeUI/store_sell_main.png" : "img/storeUI/store_buy_main.png";
    if (!sk.art(mainArt, float(kWx), float(kWy))) {
        sk.window(kWx, kWy + 20, 300, 215);
        sk.panel(ox(10), oy(66), 92, 91);
    }
    // Folder tabs: the art holds the active one; the other is the other art's tab, greyed.
    const uint32_t greyTab = rgba(150, 158, 154);
    if (sell) sk.artPart("img/storeUI/store_buy_main.png", 8, 4, 178, 41, float(ox(8)), float(oy(4)), 85, 18, greyTab);
    else sk.artPart("img/storeUI/store_sell_main.png", 148, 4, 342, 41, float(ox(148)), float(oy(4)), 97, 18, greyTab);
    // Labels centred on each tab's flat top (art: BUY tab x 8..178, SELL tab x 148..342 incl. slopes).
    const gfx::Font& hf = *sk.head;
    const gfx::Font& tf = sk.wide ? *sk.wide : *sk.head;
    const std::string buyT = txt("store_tab_buy", "BUY"), sellT = txt("store_tab_sell", "SELL");
    auto tabLabel = [&](const std::string& t, int cx, bool active) {  // letter-spaced like the LOADING art
        constexpr int kTrack = 2;
        char one[8];
        auto nextChar = [&](const char*& p) {  // one UTF-8 character into `one`
            const char* q = p;
            gfx::utf8Next(q);
            const size_t n = size_t(q - p) < sizeof one ? size_t(q - p) : sizeof one - 1;
            memcpy(one, p, n);
            one[n] = 0;
            p = q;
        };
        int w = 0;
        for (const char* p = t.c_str(); *p;) {
            nextChar(p);
            w += tf.measure(one) + kTrack;
        }
        w -= kTrack;
        float x = float(cx - w / 2);
        const float y = tf.inkCenterY(t.c_str(), float(oy(23)));
        for (const char* p = t.c_str(); *p;) {
            nextChar(p);
            tf.draw(x, y, one, active ? col::kHeadText : rgba(80, 88, 88));
            x += float(tf.measure(one) + kTrack);
        }
    };
    tabLabel(buyT, ox(88), !sell);
    tabLabel(sellT, ox(248), sell);
    // PAGE 1 / PAGE 2 tabs (top right) when the store has more than 2 sections.
    if (!sell && tabCount(run) == 3) {
        for (int p = 0; p < 2; ++p) {  // trapezoid tabs (tab_page art look) standing on the window's top edge
            const int tw = 48, th = 13, tx = ox(601) - 4 - (2 - p) * (tw - 4), ty = oy(42) - th;
            const uint32_t f = p == page ? col::kPale : rgba(150, 158, 154);
            for (int r = 0; r < th; ++r) {
                const int in = (th - 1 - r) * 5 / th;
                qb.rect(tx + in, ty + r, tw - 2 * in, 1, f);
            }
            qb.flush();
            const std::string lb = txt(p ? "store_tab_page2" : "store_tab_page1", p ? "PAGE 2" : "PAGE 1");
            sm.draw(float(tx + (tw - sm.measure(lb.c_str())) / 2), sm.inkCenterY(lb.c_str(), float(ty) + 7), lb.c_str(),
                    p == page ? col::kHeadText : rgba(80, 88, 88));
        }
    }

    auto heading = [&](int x, int y, const std::string& s) {
        hf.draw(float(x), hf.inkCenterY(s.c_str(), float(y)), s.c_str(), col::kHeadText);
    };
    // Number with its ink centred on cy.
    auto numAt = [&](const gfx::Font& f, int x, int cy, const char* s, uint32_t c) { f.draw(float(x), f.inkCenterY(s, float(cy)), s, c); };
    auto cut = [](const gfx::Font& f, std::string s, int maxW) {  // ends in "." when shortened
        if (f.measure(s.c_str()) <= maxW) return s;
        if (s.size() > 1 && s.back() == '.' && f.measure(s.substr(0, s.size() - 1).c_str()) <= maxW)
            return s.substr(0, s.size() - 1);  // ru "МАКС." -> "МАКС"
        while (s.size() > 1 && f.measure((s + ".").c_str()) > maxW) gfx::utf8PopBack(s);
        return s + ".";
    };
    char b[96];

    // Selected item's info, filled while drawing the boxes.
    ItemCard card;
    std::string tip;
    bool tipWarn = false;
    int sellValue = -1;

    if (!sell) {
        // ---- Left column: ITEMS, REPAIR, CURRENT HULL ----
        heading(ox(22), oy(54), txt("store_title_items", "ITEMS"));
        heading(ox(22), oy(263), txt("store_title_repair", "REPAIR"));
        static const char* const kResArt[3] = {"fuel", "missiles", "drones"};
        for (int k = 0; k < nb; ++k) {
            const Box& bx = boxes[k];
            if (bx.kind != SB::Res) continue;
            const SI& it = st[size_t(bx.idx)];
            const bool s = isSel(SB::Res, bx.idx);
            const bool repair = it.kind == SI::Repair || it.kind == SI::RepairAll;
            const int missing = ship.hullMax() - ship.hull();
            const int price = it.kind == SI::RepairAll ? run.repairAllPrice() : it.price;
            const bool off = it.soldOut || (repair && missing <= 0) || run.scrap < it.price;
            const char* state = s ? "select2" : off ? "off" : "on";
            if (repair) {
                snprintf(b, sizeof b, "img/storeUI/store_repair_%s.png", state);
                if (!sk.art(b, float(bx.x), float(bx.y))) sk.box(bx.x, bx.y, bx.w, bx.h, s);
                const std::string lb = it.kind == SI::Repair ? txt("repair_one_button", "FIX 1") : txt("repair_all_button", "FIX ALL");
                // Label left of the art's price cell (x 55..80): body font, else small, else cut.
                const gfx::Font& lf = bd.measure(lb.c_str()) > 48 ? sm : bd;
                numAt(lf, bx.x + 4, bx.y + 11, cut(lf, lb, 48).c_str(), s ? rgba(60, 40, 0) : off ? col::kDim : num);
                const uint32_t pc = s ? rgba(60, 40, 0) : off ? col::kDim : num;
                if (missing <= 0) {
                    // Centred in the price cell (x 55..83). ru "МАКС." / pl "MAKS." are wider: without the
                    // period and 1 px tighter per letter, then cut.
                    std::string mx = txt("repair_max", "MAX");
                    int track = 0;
                    if (sm.measure(mx.c_str()) > 26) {
                        if (mx.size() > 1 && mx.back() == '.') mx.pop_back();
                        if (sm.measure(mx.c_str()) > 26) track = -1;
                    }
                    int n = 0;
                    for (const char* p = mx.c_str(); *p; gfx::utf8Next(p)) ++n;
                    if (sm.measure(mx.c_str()) + track * (n - 1) > 29) mx = cut(sm, mx, 26), track = 0, n = 0;
                    const int mw = sm.measure(mx.c_str()) + track * (n > 0 ? n - 1 : 0);
                    float px = float(bx.x + 69 - mw / 2);
                    const float py = sm.inkCenterY(mx.c_str(), float(bx.y + 11));
                    if (!track) sm.draw(px, py, mx.c_str(), pc);
                    else
                        for (const char* p = mx.c_str(); *p;) {  // letter by letter
                            const char* q = p;
                            gfx::utf8Next(q);
                            const std::string ch(p, size_t(q - p));
                            sm.draw(px, py, ch.c_str(), pc);
                            px += float(sm.measure(ch.c_str()) + track);
                            p = q;
                        }
                } else {
                    snprintf(b, sizeof b, "%d", price);
                    numAt(bd, bx.x + 64, bx.y + 11, b, pc);
                }
            } else {
                const int r = it.kind == SI::Fuel ? 0 : it.kind == SI::Missiles ? 1 : 2;
                snprintf(b, sizeof b, "img/storeUI/store_items_%s_%s.png", kResArt[r], state);
                if (!sk.art(b, float(bx.x), float(bx.y))) sk.box(bx.x, bx.y, bx.w, bx.h, s);
                snprintf(b, sizeof b, "%d", it.count);
                numAt(bd, bx.x + 38, bx.y + 10, b, s ? rgba(60, 40, 0) : it.soldOut ? col::kDim : num);
                snprintf(b, sizeof b, "%d", it.price);
                numAt(bd, bx.x + 64, bx.y + 10, b, s ? rgba(60, 40, 0) : off ? col::kDim : num);
            }
            if (!s) continue;
            switch (it.kind) {
                case SI::Fuel:
                    card.title = "Fuel";
                    card.desc = "Each jump to another beacon uses 1 fuel.";
                    break;
                case SI::Missiles:
                    card.title = "Missiles";
                    card.desc = "Ammunition for missile and bomb weapons; one is used per launch.";
                    break;
                case SI::DroneParts:
                    card.title = "Drone parts";
                    card.desc = "One part is spent each time a drone is deployed.";
                    break;
                case SI::Repair:
                    card.title = txt("repair_one_title", "Repair Partial Hull");
                    card.desc = txt("repair_one_desc", "Restores one point of hull.");
                    break;
                default:
                    card.title = txt("repair_all_title", "Repair Entire Hull");
                    card.desc = txt("repair_all_desc", "Restores the hull to full.");
                    break;
            }
            if (repair) {
                snprintf(b, sizeof b, tl("Cost %d per hull point"), it.price);
                card.stats.push_back(b);
                if (it.kind == SI::RepairAll && missing > 0) {
                    snprintf(b, sizeof b, tl("Missing hull %d: %d scrap"), missing, price);
                    card.stats.push_back(b);
                    if (run.scrap < price) tip = "Not enough scrap for all of it: repairs as much as you can pay for.";
                }
            } else {
                snprintf(b, sizeof b, tl("In stock: %d"), it.count);
                card.stats.push_back(b);
            }
        }
        // CURRENT HULL box (brown, bottom left of the art).
        {
            const int hx = ox(12), hy = oy(412), hw = 90, hh = 24;
            std::string ch = txt("store_current_hull", "CURRENT\nHULL");
            for (size_t q; (q = ch.find("\\n")) != std::string::npos;) ch.replace(q, 2, "\n");
            const size_t nl = ch.find('\n');
            const std::string l1 = ch.substr(0, nl), l2 = nl == std::string::npos ? "" : ch.substr(nl + 1);
            snprintf(b, sizeof b, "%d", ship.hull());
            // Long labels (ru "СОСТОЯНИЕ / КОРПУСА") get the hull in the body font instead of the title one.
            const int lw = std::max(sm.measure(l1.c_str()), sm.measure(l2.c_str()));
            const gfx::Font& tf = 5 + lw + 3 + title->measure(b) <= hw - 8 ? *title : bd;
            const int room = hw - 8 - tf.measure(b) - 3 - 5;
            numAt(sm, hx + 5, hy + 7, cut(sm, l1, room).c_str(), num);
            if (!l2.empty()) numAt(sm, hx + 5, hy + 17, cut(sm, l2, room).c_str(), num);
            numAt(tf, hx + hw - 8 - tf.measure(b), hy + hh / 2, b, ship.hull() * 4 <= ship.hullMax() ? red : num);
        }
        // ---- Sections of this page ----
        for (int p = 0; p < 2; ++p) {
            const int slot = page * 2 + p;
            int items[3];
            const int ni = slotItems(run, slot, items);
            const Panel& pa = kSlotPanel[p];
            if (!ni) continue;
            const SI::Kind cat = st[size_t(items[0])].kind;
            heading(pa.x + 6, pa.y - 6, txt(sectionTitle(cat), sectionFallback(cat)));
            for (int k = 0; k < ni; ++k) {
                const SI& it = st[size_t(items[k])];
                const bool s = isSel(SB::Item, items[k]);
                Box bx{};
                for (int q = 0; q < nb; ++q)
                    if (boxes[q].kind == SB::Item && boxes[q].idx == items[k]) bx = boxes[q];
                // What blocks the purchase (shown dimmed, the reason in the tip box).
                std::string why;
                if (it.kind == SI::Augment) {
                    if (run.ownsUnique(it.name)) why = txt("have_augment", "You already have this augmentation.");
                    else if (run.augments().size() >= 3) why = txt("max_augments", "Your ship can only hold 3 augmentations.");
                } else if (it.kind == SI::System) {
                    why = run.systemBlocked(it);
                    if (why == "System limit") why = txt("sys_full", "You've reached the System Limit");
                    else if (why == "No room") why = "Your ship has no room for this system.";
                } else if (it.kind == SI::Crew && ship.crewCount() >= 8) {
                    why = txt("max_crew", "Your ship is full and cannot hold any more crewmembers!");
                }
                const bool off = it.soldOut || !why.empty() || run.scrap < it.price;
                const char* state = s ? "select2" : off ? "off" : "on";
                const bool sys = it.kind == SI::System;
                const data::SystemId id = sys ? data::systemFromName(it.name.c_str()) : data::SYS_NONE;
                const uint32_t tcol = s ? rgba(60, 40, 0) : off ? col::kDim : num;
                ItemCard c;
                if (it.kind == SI::Weapon) {
                    if (const data::WeaponBlueprint* w = is.bps ? is.bps->weapon(it.name.c_str()) : nullptr) c = weaponCard(is, *w);
                } else if (it.kind == SI::Drone) {
                    if (const data::DroneBlueprint* d = is.bps ? is.bps->drone(it.name.c_str()) : nullptr) c = droneCard(is, *d);
                } else if (it.kind == SI::Crew) {
                    c = crewCard(is, it.name);
                } else if (it.kind == SI::System) {
                    const data::SystemId id = data::systemFromName(it.name.c_str());
                    const data::ItemInfo* si = is.bps ? is.bps->systemInfo(it.name.c_str()) : nullptr;
                    c = systemCard(is, id, 1, si && si->maxPower ? si->maxPower : 1, -1);
                    c.stats.insert(c.stats.begin(), "Installs at level 1");
                } else {
                    c = cardByName(is, it.name);
                }
                if (cardKind(it.kind)) {
                    const char* kn = it.kind == SI::Weapon ? "weapons" : it.kind == SI::Drone ? "drones" : "crew";
                    snprintf(b, sizeof b, "img/storeUI/store_buy_%s_%s.png", kn, state);
                    {  // caps keep the badge and gear
                        static const float kRows[6] = {0, 44, 54, 60, 72, 110};
                        const float hs[5] = {22, 5 + kCardGrow, 3, 6 + kStripGrow, 19};
                        sk.artBands(b, 30, float(bx.x), float(bx.y), float(bx.w), kRows, hs, 5);
                    }
                    // Picture in the top part (y 0..27), name on the dark strip (28..36), price beside the gear.
                    if (!it.soldOut) {
                        if (it.kind == SI::Crew) {
                            // Trained skills: icons at 1.5x down the right edge (inside the frame); the crewman
                            // centred in the rest of the picture box.
                            constexpr float kSkS = 1.5f;
                            constexpr int kSk = 19;  // 13 px art * 1.5
                            int nsk = 0;
                            for (int q = 0; q < game::SK_COUNT && nsk < 2; ++q)
                                if (it.hire.skill[q] > 0)
                                    sk.skillIcon(q, it.hire.skill[q], float(bx.x + bx.w - 4 - kSk), float(bx.y + 4 + (kSk + 1) * nsk++), kSkS);
                            sk.crewIn(it.name.c_str(), it.hire.female, float(bx.x + 2), float(bx.y + 6), float(bx.w - 4), float(22 + kCardGrow), 2.0f);
                        } else if (!c.crewRace.empty()) {
                            sk.crewIn(c.crewRace.c_str(), false, float(bx.x + 2), float(bx.y + 6), float(bx.w - 4),
                                      float(22 + kCardGrow), kDroneScale);  // same scale as the other drone icons
                        } else if (!c.icon.empty()) {  // picture area: art y 4..54 of the card (screen 2..27)
                            sk.itemIcon(c.icon.c_str(), c.srcX, c.srcY, c.srcW, c.srcH, float(bx.x + 3), float(bx.y + 10),
                                        float(bx.w - 6), float(16 + kCardGrow), it.kind == SI::Weapon,
                                        it.kind == SI::Weapon ? 1.0f : kDroneScale);  // one scale per kind
                        }
                    }
                    std::string nm;
                    if (it.soldOut) nm = tl("SOLD");
                    else if (it.kind == SI::Crew) nm = !it.hire.name.empty() ? it.hire.name : c.title;
                    else if (it.kind == SI::Weapon) {
                        const data::WeaponBlueprint* w = is.bps ? is.bps->weapon(it.name.c_str()) : nullptr;
                        nm = w && !w->shortId.empty() && is.text ? is.text->get(w->shortId.c_str()) : w && !w->shortText.empty() ? w->shortText : c.title;
                    } else {
                        const data::DroneBlueprint* d = is.bps ? is.bps->drone(it.name.c_str()) : nullptr;
                        nm = d && !d->shortId.empty() && is.text ? is.text->get(d->shortId.c_str()) : d && !d->shortText.empty() ? d->shortText : c.title;
                    }
                    if (sm.measure(nm.c_str()) > bx.w - 10) {  // cut with a dot; the info card has the full name
                        while (nm.size() > 2 && sm.measure((nm + ".").c_str()) > bx.w - 10) gfx::utf8PopBack(nm);
                        while (nm.size() > 1 && nm.back() == ' ') nm.pop_back();
                        nm += ".";
                    }
                    sm.draw(float(bx.x + 1 + (bx.w - sm.measure(nm.c_str())) / 2), sm.inkCenterY("Ag", float(bx.y + 33 + kCardGrow) + kStripGrow / 2.0f), nm.c_str(),
                            it.soldOut ? col::kDim : num);
                    snprintf(b, sizeof b, "%d", it.price);
                    if (!it.soldOut) numAt(bd, bx.x + 19, bx.y + 46 + kCardGrow + kStripGrow, b, tcol);
                } else {
                    // Rows: systems (icon circle) / subsystems (octagon) / augments (pale square).
                    const char* kn = !sys ? "weapons" : subsystem(id) ? "subsystems" : "systems";
                    snprintf(b, sizeof b, "img/storeUI/store_%s_%s.png", kn, state);
                    sk.art3(b, 70, float(bx.x), float(bx.y), float(bx.w));  // right cap keeps the price box
                    // Gear: art x 317..334 of 380 (right cap). The "off" art has none: draw it dimmed.
                    const int gearEnd = bx.x + bx.w - (380 - 334) / 2;
                    if (off && !s && !it.soldOut)
                        if (const gfx::Texture* g = tc ? tc->get("img/upgradeUI/details_scrap.png") : nullptr) {
                            qb.flush();
                            // Native size, like the gear in the "on" art (x 317..334, y 10..27 -> centre on screen).
                            const float gcx = float(bx.x + bx.w) - (380.0f - 325.5f) / 2, gcy = float(bx.y) + 18.5f / 2;
                            plat::Sprite sp{floorf(gcx - float(g->w) / 2 + 0.5f), floorf(gcy - float(g->h) / 2 + 0.5f), float(g->w),
                                            float(g->h), 0, 0, float(g->w), float(g->h), col::kDim};
                            plat::drawSprites(g->handle, &sp, 1, false);
                        }
                    if (sys && !it.soldOut) {
                        if (const gfx::Texture* t = tc ? tc->get(c.icon.c_str()) : nullptr) {
                            qb.flush();
                            // Battle-HUD size (64 px art at 0.5, unscaled), centred on the row's circle
                            // (art: circle x 2..35, y 3..36 of the 380x40 row -> centre 9.25, 9.75 on screen).
                            plat::Sprite sp{float(bx.x + 9) - float(t->w) / 2, float(bx.y + 10) - float(t->h) / 2, float(t->w),
                                            float(t->h), 0, 0, float(t->w), float(t->h), off && !s ? rgba(170, 170, 170) : 0xFFFFFFFF};
                            plat::drawSprites(t->handle, &sp, 1, false);
                        }
                    }
                    std::string nm = it.soldOut ? std::string(tl("SOLD OUT")) : sys ? systemTitle(is, id) : c.title;
                    while (nm.size() > 2 && bd.measure(nm.c_str()) > 128) gfx::utf8PopBack(nm);
                    numAt(bd, bx.x + 24, bx.y + 10, nm.c_str(), tcol);
                    snprintf(b, sizeof b, "%d", it.price);
                    if (!it.soldOut) {  // body font if it fits right of the gear, else the small one
                        const int room = bx.x + bx.w - 3 - (gearEnd + 2);
                        numAt(bd.measure(b) <= room ? bd : sm, gearEnd + 2, bx.y + 10, b, tcol);
                    }
                }
                if (!s) continue;
                card = c;
                card.stats.erase(std::remove_if(card.stats.begin(), card.stats.end(),
                                                [](const std::string& l) { return isCostLine(l); }),
                                 card.stats.end());
                if (it.kind == SI::Crew) {
                    if (!it.hire.name.empty()) card.title = it.hire.name + " (" + c.title + ")";
                    static const char* const kSkillName[game::SK_COUNT] = {"Piloting", "Engines", "Shields", "Weapons", "Repair", "Combat"};
                    static const char* const kSkillArt[game::SK_COUNT] = {"pilot", "engines", "shields", "weapons", "repair", "combat"};
                    for (int q = 0; q < game::SK_COUNT; ++q) {
                        ItemCard::SkillRow r;
                        r.icon = std::string("img/people/skill_") + kSkillArt[q] + "_white.png";
                        r.name = kSkillName[q];
                        r.level = it.hire.skill[q];
                        r.step = game::skillStep(it.name, q);
                        r.xp = r.step * r.level;
                        card.skills.push_back(r);
                    }
                }
                if (sys && !it.bonus.empty()) {
                    std::string fd = txt("free_drone", "Purchase comes with free \\1");
                    const size_t at = fd.find("\\1");
                    const std::string dn = run.itemTitle(it.bonus);
                    if (at != std::string::npos) fd.replace(at, 2, dn);
                    else fd += " " + dn;
                    card.stats.push_back(fd);
                }
                if (sys) {
                    const data::SystemId old = id == data::SYS_MEDBAY ? data::SYS_CLONEBAY : id == data::SYS_CLONEBAY ? data::SYS_MEDBAY : data::SYS_NONE;
                    if (old != data::SYS_NONE && ship.system(old)) card.stats.push_back(tl("Replaces your ") + systemTitle(is, old));
                }
                if (it.soldOut) {
                    tip = "Sold out.";
                } else if (!why.empty()) {
                    tip = why;
                    tipWarn = true;
                } else if (it.kind == SI::Drone && !ship.system(data::SYS_DRONES)) {
                    tip = txt("tip_drone_warning", "Warning: You do not have a Drone System. You can purchase one from a store.");
                    tipWarn = true;
                } else if (it.kind == SI::Weapon || it.kind == SI::Drone) {
                    const data::WeaponBlueprint* w = it.kind == SI::Weapon && is.bps ? is.bps->weapon(it.name.c_str()) : nullptr;
                    const data::DroneBlueprint* d = it.kind == SI::Drone && is.bps ? is.bps->drone(it.name.c_str()) : nullptr;
                    const std::string& id2 = w ? w->tipId : d ? d->tipId : std::string();
                    if (!id2.empty()) tip = txt(id2.c_str(), "");
                    if (it.kind == SI::Drone && tip.empty()) tip = txt("tip_drone_generic", "");
                } else if (it.kind == SI::Crew && ship.crewCount() >= 8) {
                    tip = txt("max_crew", "Your ship is full!");
                    tipWarn = true;
                }
                if (!it.soldOut && why.empty() && run.scrap < it.price && tip.empty()) {
                    tip = "Not enough scrap.";
                    tipWarn = true;
                }
            }
        }
    } else {
        // ---- SELL: weapons, drones, cargo, augmentations ----
        heading(ox(22), oy(54), txt("store_title_weapons", "WEAPONS"));
        heading(ox(22), oy(164), txt("store_title_drones", "DRONES"));
        heading(ox(22), oy(274), "CARGO");
        heading(ox(312), oy(274), txt("store_title_augments", "AUGMENTATIONS"));
        auto slotBox = [&](int x, int y, int w, int h, bool s, const ItemCard* c, const std::string& name) {
            sk.box(x, y, w, h, s, c == nullptr);
            if (!c) return;
            if (!c->crewRace.empty()) {
                sk.crewIn(c->crewRace.c_str(), false, float(x + 3), float(y + 2), float(w - 6), float(h - 18), kDroneScale);
            } else if (!c->icon.empty()) {
                const bool weapon = c->srcW > 0 && c->srcH > c->srcW;  // weapon sheet frames are upright
                sk.itemIcon(c->icon.c_str(), c->srcX, c->srcY, c->srcW, c->srcH, float(x + 3), float(y + 2), float(w - 6),
                            float(h - 18), weapon, weapon ? 1.0f : kDroneScale);  // 4 px clear above the name
            }
            std::string nm = name;
            if (sm.measure(nm.c_str()) > w - 6) {  // cut with a dot (full name on the info card)
                while (nm.size() > 2 && sm.measure((nm + ".").c_str()) > w - 6) gfx::utf8PopBack(nm);
                while (nm.size() > 1 && nm.back() == ' ') nm.pop_back();
                nm += ".";
            }
            sm.draw(float(x + (w - sm.measure(nm.c_str())) / 2), float(y + h - sm.lineHeight() - 2), nm.c_str(),
                    s ? col::kSel : num);
        };
        auto shortWeapon = [&](const data::WeaponBlueprint& w) {
            if (!w.shortId.empty() && is.text) return std::string(is.text->get(w.shortId.c_str()));
            return !w.shortText.empty() ? w.shortText : run.itemTitle(w.name);
        };
        auto shortDrone = [&](const data::DroneBlueprint& d) {
            if (!d.shortId.empty() && is.text) return std::string(is.text->get(d.shortId.c_str()));
            return !d.shortText.empty() ? d.shortText : run.itemTitle(d.name);
        };
        const int ws = ship.weaponSlots() > 4 ? 4 : ship.weaponSlots();
        for (int k = 0; k < ws; ++k) {
            const int x = ox(10) + 3 + k * 72, y = oy(66) + 4;
            if (k < int(ship.weapons().size())) {
                const data::WeaponBlueprint& w = *ship.weapons()[size_t(k)].bp;
                const ItemCard c = weaponCard(is, w);
                const bool s = isSel(SB::SellWeapon, k);
                slotBox(x, y, 68, 34, s, &c, shortWeapon(w));
                if (s) {
                    card = c;
                    sellValue = w.cost / 2;
                }
            } else {
                slotBox(x, y, 68, 34, false, nullptr, "");
            }
        }
        if (!ship.system(data::SYS_DRONES) && ship.drones().empty()) {
            const char* ni = "SYSTEM NOT INSTALLED";
            hf.draw(float(ox(10) + (290 - hf.measure(ni)) / 2), hf.inkCenterY(ni, float(oy(176) + 21)), ni, rgba(120, 125, 125));
        } else {
            const int ds = ship.droneSlots() > 4 ? 4 : ship.droneSlots();
            for (int k = 0; k < ds; ++k) {
                const int x = ox(10) + 3 + k * 72, y = oy(176) + 4;
                if (k < int(ship.drones().size())) {
                    const data::DroneBlueprint& d = *ship.drones()[size_t(k)].bp;
                    const ItemCard c = droneCard(is, d);
                    const bool s = isSel(SB::SellDrone, k);
                    slotBox(x, y, 68, 34, s, &c, shortDrone(d));
                    if (s) {
                        card = c;
                        sellValue = d.cost / 2;
                    }
                } else {
                    slotBox(x, y, 68, 34, false, nullptr, "");
                }
            }
        }
        for (int k = 0; k < game::Run::kCargoMax; ++k) {
            const int x = ox(10) + 4 + (k % 2) * 70, y = oy(286) + 6 + (k / 2) * 42;
            if (k < int(run.cargo.size())) {
                const std::string& n = run.cargo[size_t(k)];
                const ItemCard c = cardByName(is, n);
                const bool s = isSel(SB::SellCargo, k);
                const data::WeaponBlueprint* w = is.bps ? is.bps->weapon(n.c_str()) : nullptr;
                const data::DroneBlueprint* d = is.bps ? is.bps->drone(n.c_str()) : nullptr;
                slotBox(x, y, 66, 38, s, &c, w ? shortWeapon(*w) : d ? shortDrone(*d) : c.title);
                if (s) {
                    card = c;
                    sellValue = run.sellPrice(n);
                }
            } else {
                slotBox(x, y, 66, 38, false, nullptr, "");
            }
        }
        for (int k = 0; k < 3; ++k) {
            const int x = ox(300) + 4, y = oy(286) + 6 + k * 28;
            if (k < int(run.augments().size())) {
                const std::string& n = run.augments()[size_t(k)];
                const bool s = isSel(SB::SellAug, k);
                sk.box(x, y, 137, 24, s);
                std::string nm = run.itemTitle(n);
                while (nm.size() > 2 && bd.measure(nm.c_str()) > 129) gfx::utf8PopBack(nm);
                numAt(bd, x + 5, y + 12, nm.c_str(), s ? col::kSel : num);
                if (s) {
                    card = cardByName(is, n);
                    sellValue = run.sellPrice(n);
                }
            } else {
                sk.box(x, y, 137, 24, false, true);
            }
        }
        if (selBox && selBox->kind != SB::Close) {
            card.stats.erase(std::remove_if(card.stats.begin(), card.stats.end(),
                                            [](const std::string& l) { return isCostLine(l); }),
                             card.stats.end());
        }
        if (selBox && selBox->kind == SB::SellCargo) {
            const std::string& n = run.cargo[size_t(selBox->idx)];
            if (is.bps && is.bps->weapon(n.c_str())) tip = txt("tip_weapon_drag", "");
            else if (is.bps && is.bps->drone(n.c_str())) tip = txt("tip_drone_drag", "");
            tip = tip.empty() ? std::string() : "In cargo: equip it from the ship screen.";
        }
    }


    // ---- Info card + tip box ----
    // Tight line pitch (the fonts' own line height leaves a lot of air at 480x272).
    auto wrap = [&](const gfx::Font& f, int pitch, int x, int y, int w, const std::string& s, uint32_t c, int maxLines,
                    bool measure) {
        const int n = f.drawWrapped(0, 0, w, s.c_str(), 0, 0, 1 << 20, true);
        const int shown = n < maxLines ? n : maxLines;
        if (!measure) {  // text that does not fit pages through (autoPageSkip)
            const int skip = autoPageSkip(s, n, shown);
            for (int k = 0; k < shown && skip + k < n; ++k)
                f.drawWrapped(float(x), float(y + k * pitch), w, s.c_str(), c, skip + k, 1);
        }
        return shown;
    };
    const int pS = 10, pB = 12;
    sk.window(kInfoX, kInfoY, kInfoW, kInfoH, rgba(96, 82, 82, 248));
    if (card.valid()) {
        const int pad = 6, iw = kInfoW - 2 * pad, lh = pS;
        int y = kInfoY + pad;
        y += wrap(bd, pB, kInfoX + pad, y, iw, card.title, num, 2, false) * pB + 3;
        qb.rect(kInfoX + pad, y, iw, 1, rgba(200, 190, 185));
        qb.flush();
        y += 4;
        const int skillH = card.skills.empty() ? 0 : 3 * 14 + 2;
        const int bottom = kInfoY + kInfoH - pad - skillH - (skillH ? 3 : 0);  // a gap above the skill rows
        // Stats: short ones share a line; they get room first, the description takes the rest.
        std::vector<std::string> lines;
        for (const std::string& st2 : card.stats) {
            if (!lines.empty() && sm.measure((lines.back() + "   " + st2).c_str()) <= iw) lines.back() += "   " + st2;
            else lines.push_back(st2);
        }
        int statsH = 0;
        for (const std::string& l : lines) statsH += wrap(sm, lh, 0, 0, iw, l, 0, 3, true) * lh;
        int descLines = (bottom - y - statsH - 4) / lh;
        if (descLines < 0) descLines = 0;
        if (!card.desc.empty() && descLines > 0) y += wrap(sm, lh, kInfoX + pad, y, iw, card.desc, rgba(225, 218, 210), descLines, false) * lh + 4;
        for (const std::string& l : lines) {
            if (y + lh > bottom + 1) break;
            y += wrap(sm, lh, kInfoX + pad, y, iw, l, rgba(255, 240, 200), (bottom + 1 - y) / lh, false) * lh;
        }
        if (!card.skills.empty()) {  // 2 columns x 3 rows: icon tinted by level + name
            const int sy0 = kInfoY + kInfoH - pad - skillH + 2;
            for (int k = 0; k < int(card.skills.size()) && k < 6; ++k) {
                const ItemCard::SkillRow& r = card.skills[size_t(k)];
                const int sx = kInfoX + pad + (k / 3) * (iw / 2), sy = sy0 + (k % 3) * 14;
                const int w = sk.skillIcon(k, r.level, float(sx), float(sy));
                const std::string nm = cut(sm, tl(r.name.c_str()), iw / 2 - (w ? w : 13) - 6);  // it "Combattimento"
                sm.draw(float(sx + (w ? w : 13) + 3), sm.inkCenterY(nm.c_str(), float(sy) + 6.5f), nm.c_str(),
                        r.level >= 2 ? rgba(255, 220, 60) : r.level == 1 ? rgba(140, 245, 110) : rgba(190, 185, 180));
            }
        }
    }
    sk.window(kInfoX, kTipY, kInfoW, kTipH, rgba(40, 36, 38, 248));
    {
        const int pad = 5, iw = kInfoW - 2 * pad;
        int y = kTipY + 4;
        if (sellValue >= 0) {
            const std::string sv = txt("sell_value", "SELL VALUE");
            numAt(bd, kInfoX + pad, y + 6, sv.c_str(), num);
            sk.price(kInfoX + pad + bd.measure(sv.c_str()) + 6, y, sellValue, col::kGreen);
            y += 15;
        }
        if (!tip.empty()) {
            const int maxL = (kTipY + kTipH - 2 - y) / pS;
            wrap(sm, pS, kInfoX + pad, y, iw, tip, tipWarn ? red : rgba(210, 210, 200), maxL > 0 ? maxL : 0, false);
        }
    }
    // Key hints + toast.
    {  // right edge of the screen at most (translations run longer): start further left if needed
        // Too long for the column (de / es / ru): two lines, the tab hint on the second, when no toast
        // needs that line; else the line starts further left.
        const char* h = sell ? "{L}{R} Tab  {X} Sell  {O} Close" : "{L}{R} Tab  {X} Buy  {O} Close";
        const std::string th = tl(h);
        const size_t cutAt = th.find("  ");
        const int room = plat::kScreenW - 2 - kInfoX;
        if (icons->measureRich(sm, th.c_str()) > room && run.toast.empty() && cutAt != std::string::npos) {
            icons->drawRich(sm, float(kInfoX), float(kHintY + 1), th.substr(cutAt + 2).c_str(), rgba(200, 205, 215));
            icons->drawRich(sm, float(kInfoX), float(kHintY + 14), th.substr(0, cutAt).c_str(), rgba(200, 205, 215));
        } else {
            const int hw = icons->measureRich(sm, th.c_str()), hx = std::min(kInfoX, plat::kScreenW - 2 - hw);
            icons->drawRich(sm, float(hx), float(kHintY + 1), th.c_str(), rgba(200, 205, 215));
        }
    }
    if (!run.toast.empty())
        sm.drawWrapped(float(kInfoX), float(kHintY + 14), kInfoW, run.toast.c_str(), rgba(255, 220, 120), 0, 1);
    (void)dark;
}

}  // namespace ui
