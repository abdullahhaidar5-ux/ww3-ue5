#pragma once

#include "CoreMinimal.h"

class AWW3GameMode;

/**
 * Wave 2 Lane B (P9) full mid-match v2 Save/Load round-trip verification self-test.
 * Mutates live battle state (funds, momentum, match time, spawned tank with damaged HP/ammo/vet/order),
 * saves to "__P9Verify", wipes live state, loads "__P9Verify", asserts exact restoration,
 * cleans up temp save files, logs WW3_P9_VERIFY=PASS|FAIL, and exits when -WW3VerifyExit is passed.
 */
WW3_API void WW3RunSaveLoadRoundTripSelfTest(AWW3GameMode* GM);
