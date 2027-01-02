#include <cstddef>
#include <cassert>
#include <iostream>
#include "Application/GbaScalingGeometry.h"
#include "Application/BottomMenuModel.h"
#include "Application/AdvancedMenuModel.h"
#include "BottomMenuShared.h"

void checkGeometry(GbaScalingMode mode, int w, int h, int left, int top)
{
    auto g = gba_getScalingGeometry(mode);
    assert(g.width == w && g.height == h && g.left == left && g.top == top);
    bool seenX[240]{}, seenY[160]{};
    for (int y = top; y < top + h; ++y) {
        const int sy = (g.ReferenceY() + y * g.stepY) >> 8;
        assert(sy >= 0 && sy < 160);
        seenY[sy] = true;
        for (int x = left; x < left + w; ++x) {
            const int sx = (g.ReferenceX() + x * g.stepX) >> 8;
            assert(sx >= 0 && sx < 240);
            seenX[sx] = true;
        }
    }
    for (bool seen : seenX) assert(seen);
    for (bool seen : seenY) assert(seen);
}
int main()
{
    checkGeometry(GbaScalingMode::Fit, 256, 171, 0, 10);
    checkGeometry(GbaScalingMode::Stretch, 256, 192, 0, 0);
    checkGeometry(GbaScalingMode::Native, 240, 160, 8, 16);
    assert(menuHit(8,24,true,false) == MenuAction::None);
    assert(menuHit(248,47,true,false) == MenuAction::None);
    // Brightness, color, clock and Advanced navigation are the only main rows.
    assert(menuHit(72,24,true,false) == MenuAction::Darker);
    assert(menuHit(103,47,true,false) == MenuAction::Darker);
    assert(menuHit(104,47,true,false) == MenuAction::None);
    assert(menuHit(207,47,true,false) == MenuAction::None);
    assert(menuHit(208,24,true,false) == MenuAction::Brighter);
    assert(menuHit(247,47,true,false) == MenuAction::Brighter);
    assert(menuHit(72,48,true,false) == MenuAction::ColorPrevious);
    assert(menuHit(103,71,true,false) == MenuAction::ColorPrevious);
    assert(menuHit(104,71,true,false) == MenuAction::None);
    assert(menuHit(207,71,true,false) == MenuAction::None);
    assert(menuHit(208,48,true,false) == MenuAction::ColorNext);
    assert(menuHit(247,71,true,false) == MenuAction::ColorNext);
    assert(menuHit(8,72,true,false) == MenuAction::Clock);
    assert(menuHit(247,95,true,false) == MenuAction::Clock);
    assert(menuHit(8,96,true,false) == MenuAction::Advanced);
    assert(menuHit(247,119,true,false) == MenuAction::Advanced);
    assert(menuHit(120,120,true,false) == MenuAction::None);
    assert(menuHit(120,132,true,false) == MenuAction::None); // credits inert
    assert(menuHit(120,144,true,false) == MenuAction::None);
    assert(menuHit(120,96,false,false) == MenuAction::None);
    // Exact equal-width buttons, inert center gutter and footer spacer.
    assert(menuHit(8,152,true,false) == MenuAction::Exit);
    assert(menuHit(119,175,true,false) == MenuAction::Exit);
    assert(menuHit(136,152,true,false) == MenuAction::Resume);
    assert(menuHit(247,175,true,false) == MenuAction::Resume);
    assert(menuHit(120,152,true,false) == MenuAction::None);
    assert(menuHit(135,175,true,false) == MenuAction::None);
    assert(menuHit(120,175,false,false) == MenuAction::Resume);
    assert(menuHit(120,176,false,false) == MenuAction::None);
    assert(menuHit(60,179,true,false) == MenuAction::None);
    assert(menuHit(200,184,true,false) == MenuAction::None);
    assert(menuHit(60,151,true,true) == MenuAction::None);
    assert(menuHit(8,152,true,true) == MenuAction::Cancel);
    assert(menuHit(119,175,true,true) == MenuAction::Cancel);
    assert(menuHit(136,152,true,true) == MenuAction::Confirm);
    assert(menuHit(247,175,true,true) == MenuAction::Confirm);
    assert(menuHit(128,160,true,true) == MenuAction::None);
    assert(menuHit(200,176,true,true) == MenuAction::None);
    assert(menuHit(200,184,true,true) == MenuAction::None);
    MenuAction focus = MenuAction::Resume;
    for (auto expected : {MenuAction::Darker, MenuAction::Brighter, MenuAction::ColorPrevious,
            MenuAction::ColorNext, MenuAction::Clock, MenuAction::Advanced,
            MenuAction::Exit, MenuAction::Resume}) {
        focus = nextMenuFocus(focus,true,false);
        assert(focus==expected);
    }
    assert(nextMenuFocus(MenuAction::ColorNext,false,false)==MenuAction::Resume);
    assert(nextMenuFocus(MenuAction::Cancel,true,true)==MenuAction::Confirm);
    assert(nextMenuFocus(MenuAction::Confirm,true,true)==MenuAction::Cancel);
    assert(menuBrightness(1, MenuAction::Darker) == 1);
    assert(menuBrightness(16, MenuAction::Brighter) == 16);
    assert(menuBrightness(8, MenuAction::Brighter) == 9);
    assert(menuBrightness(8, MenuAction::Darker) == 7);
    assert(nextMenuScale(GbaScalingMode::Native) == GbaScalingMode::Fit);
    assert(nextMenuScale(GbaScalingMode::Fit) == GbaScalingMode::Stretch);
    assert(nextMenuScale(GbaScalingMode::Stretch) == GbaScalingMode::Native);
    GbaColorCorrection profile = GbaColorCorrection::None;
    for (unsigned i=0;i<=static_cast<unsigned>(GbaColorCorrection::Agb001Vivid);++i)
    {
        assert(static_cast<unsigned>(profile)==i);
        assert(*menuColorName(profile));
        const auto next=nextMenuColorProfile(profile, MenuAction::ColorNext);
        assert(nextMenuColorProfile(next, MenuAction::ColorPrevious)==profile);
        profile=next;
    }
    assert(profile==GbaColorCorrection::None);
    static_assert((MENU_INPUT_TOUCH_STATUS & (MENU_INPUT_X|MENU_INPUT_Y|MENU_INPUT_PEN|MENU_INPUT_COORDS)) == 0);
    static_assert((MENU_INPUT_TOUCH_STATUS & 0xFFFFFF00u) == 0);
    static_assert(alignof(BottomMenuShared) == 32);
    static_assert(offsetof(BottomMenuShared,input) == 32);
    assert(advancedHit(0,8,40)==0 && advancedHit(0,247,119)==4);
    assert(advancedHit(0,8,88)==3 && advancedHit(0,8,104)==4 && advancedHit(0,8,120)==5 && advancedHit(0,8,135)==5 && advancedHit(0,8,136)==kAdvNone && advancedHit(2,8,119)==4 && advancedHit(2,8,120)==kAdvNone);
    assert(advancedHit(1,8,152)==kAdvBack && advancedHit(1,88,152)==kAdvReset &&
           advancedHit(1,168,152)==kAdvNext && advancedHit(1,248,152)==kAdvNone);
    assert(nextAdvancedFocus(0,kAdvNext)==0 && nextAdvancedFocus(2,kAdvNext)==0);
    AdvancedPreferences advanced;
    advanced.Toggle(AdvTouchWake,1u<<AdvTouchWake);
    assert(advanced.IsValid() && !(advanced.Effective(1u<<AdvTouchWake) & (1u<<AdvTouchWake)));
    advanced.Toggle(AdvTouchWake,1u<<AdvTouchWake);
    assert(advanced.mask==(1u<<AdvTouchWake) && advanced.enabled==(1u<<AdvTouchWake));
    std::cout << "PASS: compact-menu hitboxes/navigation, scaling geometry, phase lock and brightness bounds, clock/exit confirmation, shared cache layout\n";
}
