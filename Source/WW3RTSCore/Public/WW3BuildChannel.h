#pragma once

#include "CoreMinimal.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

/**
 * Compile-time build channel. Set per target via TargetRules.ProjectDefinitions:
 *   WW3Editor.Target.cs        -> 0 (Dev)
 *   WW3.Target.cs              -> 2 (Release) for Shipping, 0 (Dev) otherwise
 *   WW3Playtest.Target.cs      -> 1 (Playtest)
 * Fallback below keeps any other compile (e.g. a stray tool target) on the Dev channel.
 */
#ifndef WW3_CHANNEL
#define WW3_CHANNEL 0
#endif

#define WW3_CHANNEL_DEV      0
#define WW3_CHANNEL_PLAYTEST 1
#define WW3_CHANNEL_RELEASE  2

/** 1 when debug / verification command-line switches (-WW3Dev, -WW3VerifyWave*, -WW3Mode=, ...) are honoured. */
#define WW3_ALLOW_DEBUG_CLI (WW3_CHANNEL < 2)

/**
 * Debug / verification command-line helpers. In a Release (WW3_CHANNEL == 2) build every lookup is compiled out
 * and returns false, so a shipped exe can never be unlocked or redirected from the command line.
 */
namespace WW3DebugCli
{
    FORCEINLINE bool Param(const TCHAR* Name)
    {
#if WW3_CHANNEL < 2
        return FParse::Param(FCommandLine::Get(), Name);
#else
        (void)Name;
        return false;
#endif
    }

    FORCEINLINE bool Value(const TCHAR* Key, FString& Out)
    {
#if WW3_CHANNEL < 2
        return FParse::Value(FCommandLine::Get(), Key, Out);
#else
        (void)Key; (void)Out;
        return false;
#endif
    }

    FORCEINLINE bool Value(const TCHAR* Key, int32& Out)
    {
#if WW3_CHANNEL < 2
        return FParse::Value(FCommandLine::Get(), Key, Out);
#else
        (void)Key; (void)Out;
        return false;
#endif
    }

    /** Case-insensitive substring search on the command line (e.g. "WW3VerifyWave"). */
    FORCEINLINE bool Contains(const TCHAR* Needle)
    {
#if WW3_CHANNEL < 2
        return FCString::Stristr(FCommandLine::Get(), Needle) != nullptr;
#else
        (void)Needle;
        return false;
#endif
    }
}
