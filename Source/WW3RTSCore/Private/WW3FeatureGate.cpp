#include "WW3FeatureGate.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeLock.h"

DEFINE_LOG_CATEGORY_STATIC(LogWW3FeatureGate, Log, All);

namespace
{
#if WW3_CHANNEL < 2
    TAutoConsoleVariable<int32> CVarWW3ShowHidden(
        TEXT("ww3.ShowHidden"),
        0,
        TEXT("Dev channel only: 1 = show every registered feature/map, including Hidden ones. Ignored when -WW3Channel= simulates a stricter channel."),
        ECVF_Default);
#endif

    FCriticalSection GUnknownIdLock;
    TSet<FName> GWarnedUnknownIds;

    void WarnUnknownOnce(FName Id, const TCHAR* Kind)
    {
        bool bFirst = false;
        {
            FScopeLock Lock(&GUnknownIdLock);
            if (!GWarnedUnknownIds.Contains(Id))
            {
                GWarnedUnknownIds.Add(Id);
                bFirst = true;
            }
        }
        if (bFirst)
        {
            UE_LOG(LogWW3FeatureGate, Warning, TEXT("WW3_FEATURE_GATE: unknown %s id '%s' -> hidden (fail closed). Add it to [/Script/WW3RTSCore.WW3FeatureSettings] in DefaultGame.ini."),
                Kind, *Id.ToString());
        }
    }
}

EWW3BuildChannel UWW3FeatureGate::GetCompiledChannel()
{
#if WW3_CHANNEL >= 2
    return EWW3BuildChannel::Release;
#elif WW3_CHANNEL == 1
    return EWW3BuildChannel::Playtest;
#else
    return EWW3BuildChannel::Dev;
#endif
}

EWW3BuildChannel UWW3FeatureGate::GetEffectiveChannel()
{
#if WW3_CHANNEL < 2
    static EWW3BuildChannel Cached = []()
    {
        EWW3BuildChannel Result = GetCompiledChannel();
        FString Requested;
        if (FParse::Value(FCommandLine::Get(), TEXT("WW3Channel="), Requested))
        {
            EWW3BuildChannel Sim = Result;
            if (Requested.Equals(TEXT("Release"), ESearchCase::IgnoreCase) || Requested.Equals(TEXT("Shipping"), ESearchCase::IgnoreCase))
            {
                Sim = EWW3BuildChannel::Release;
            }
            else if (Requested.Equals(TEXT("Playtest"), ESearchCase::IgnoreCase))
            {
                Sim = EWW3BuildChannel::Playtest;
            }
            else if (Requested.Equals(TEXT("Dev"), ESearchCase::IgnoreCase))
            {
                Sim = EWW3BuildChannel::Dev;
            }
            else
            {
                UE_LOG(LogWW3FeatureGate, Warning, TEXT("WW3_FEATURE_GATE: ignoring unknown -WW3Channel=%s"), *Requested);
            }
            // Simulation may only make the channel stricter, never looser.
            if (static_cast<uint8>(Sim) > static_cast<uint8>(Result))
            {
                Result = Sim;
            }
        }
        UE_LOG(LogWW3FeatureGate, Display, TEXT("WW3_FEATURE_GATE: compiled channel=%s effective channel=%s"),
            *ChannelToString(GetCompiledChannel()), *ChannelToString(Result));
        return Result;
    }();
    return Cached;
#else
    return EWW3BuildChannel::Release;
#endif
}

EWW3FeatureMaturity UWW3FeatureGate::GetThreshold(EWW3BuildChannel Channel)
{
    switch (Channel)
    {
    case EWW3BuildChannel::Release:  return EWW3FeatureMaturity::Released;
    case EWW3BuildChannel::Playtest: return EWW3FeatureMaturity::Playtest;
    default:                         return EWW3FeatureMaturity::Dev;
    }
}

bool UWW3FeatureGate::IsShowHiddenActive()
{
#if WW3_CHANNEL < 2
    return GetEffectiveChannel() == EWW3BuildChannel::Dev && CVarWW3ShowHidden.GetValueOnAnyThread() != 0;
#else
    return false;
#endif
}

static const FWW3FeatureEntry* FindEntry(const TArray<FWW3FeatureEntry>& Entries, FName Id)
{
    for (const FWW3FeatureEntry& E : Entries)
    {
        if (E.Id == Id)
        {
            return &E;
        }
    }
    return nullptr;
}

bool UWW3FeatureGate::EvaluateEntry(const TArray<FWW3FeatureEntry>& Entries, FName Id, const TCHAR* Kind)
{
    if (Id.IsNone())
    {
        return false;
    }
    const FWW3FeatureEntry* Entry = FindEntry(Entries, Id);
    if (!Entry)
    {
        WarnUnknownOnce(Id, Kind);
        return false;
    }
    if (IsShowHiddenActive())
    {
        return true;
    }
    if (Entry->Maturity == EWW3FeatureMaturity::Hidden)
    {
        return false;
    }
    return static_cast<uint8>(Entry->Maturity) >= static_cast<uint8>(GetThreshold(GetEffectiveChannel()));
}

bool UWW3FeatureGate::IsVisible(FName FeatureId)
{
    const UWW3FeatureSettings* S = GetDefault<UWW3FeatureSettings>();
    return S ? EvaluateEntry(S->Features, FeatureId, TEXT("feature")) : false;
}

bool UWW3FeatureGate::IsMapVisible(FName MapId)
{
    const UWW3FeatureSettings* S = GetDefault<UWW3FeatureSettings>();
    return S ? EvaluateEntry(S->Maps, MapId, TEXT("map")) : false;
}

bool UWW3FeatureGate::FindFeatureMaturity(FName FeatureId, EWW3FeatureMaturity& OutMaturity)
{
    const UWW3FeatureSettings* S = GetDefault<UWW3FeatureSettings>();
    const FWW3FeatureEntry* E = S ? FindEntry(S->Features, FeatureId) : nullptr;
    if (E) { OutMaturity = E->Maturity; }
    return E != nullptr;
}

bool UWW3FeatureGate::FindMapMaturity(FName MapId, EWW3FeatureMaturity& OutMaturity)
{
    const UWW3FeatureSettings* S = GetDefault<UWW3FeatureSettings>();
    const FWW3FeatureEntry* E = S ? FindEntry(S->Maps, MapId) : nullptr;
    if (E) { OutMaturity = E->Maturity; }
    return E != nullptr;
}

FString UWW3FeatureGate::ChannelToString(EWW3BuildChannel Channel)
{
    switch (Channel)
    {
    case EWW3BuildChannel::Release:  return TEXT("Release");
    case EWW3BuildChannel::Playtest: return TEXT("Playtest");
    default:                         return TEXT("Dev");
    }
}

FString UWW3FeatureGate::MaturityToString(EWW3FeatureMaturity Maturity)
{
    switch (Maturity)
    {
    case EWW3FeatureMaturity::Released: return TEXT("Released");
    case EWW3FeatureMaturity::Playtest: return TEXT("Playtest");
    case EWW3FeatureMaturity::Dev:      return TEXT("Dev");
    default:                            return TEXT("Hidden");
    }
}
