#pragma once
[[maybe_unused]] static struct {int calX1,calX2,calY1,calY2;} mockPersonalData{1,2,1,2};
#define PersonalData (&mockPersonalData)
struct touchPosition{unsigned rawx,rawy,px,py;};
void touchInit();
bool touchPenDown();
void touchReadXY(touchPosition*);
