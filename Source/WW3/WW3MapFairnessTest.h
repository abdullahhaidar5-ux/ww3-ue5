#pragma once

#include "CoreMinimal.h"

class AWW3GameMode;

/**
 * Automated map fairness & playability verification gate.
 * Enables AI on both teams, advances deterministic simulation steps, verifies HQ ground validity,
 * pathfinding/naval connectivity, territorial town symmetry, and active economy/unit production,
 * then logs a machine-parseable WW3_MAP_FAIRNESS= summary and writes Saved/Logs/WW3_Fairness_<MapId>.json.
 */
void WW3RunMapFairnessSelfTest(class AWW3GameMode* GM, const FString& RequestedMapId, int32 SimTicks = 600);
