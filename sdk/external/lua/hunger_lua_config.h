// Included by lua.h (LUA_USER_H). The sources in src/ are unchanged.
#pragma once

// The same script has to run the same way twice, see dlls/script.cpp: no random seed for table orders
#define luai_makeseed(L) 0x4833u
