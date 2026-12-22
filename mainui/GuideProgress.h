#pragma once

void GuideProgress_RegisterCvars();
bool GuideProgress_IsUnlocked( bool weapon, int index );
bool GuideProgress_IsNew( bool weapon, int index );
void GuideProgress_MarkCardSeen( bool weapon, int index );

