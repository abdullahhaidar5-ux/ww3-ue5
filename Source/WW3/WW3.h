#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogWW3, Log, All);

/**
 * Game log that also works in Shipping (where UE_LOG is compiled out on installed engines).
 * In Shipping it appends to <ProjectLogDir>/WW3.log; in other configs it forwards to UE_LOG (which already writes WW3.log).
 */
struct WW3_API FWW3Log
{
    static void Write(const FString& Line, bool bError = false);
    static int32 NumErrors();
};

#define WW3_LOG(Fmt, ...) FWW3Log::Write(FString::Printf(Fmt, ##__VA_ARGS__), false)
#define WW3_ERR(Fmt, ...) FWW3Log::Write(FString::Printf(Fmt, ##__VA_ARGS__), true)
