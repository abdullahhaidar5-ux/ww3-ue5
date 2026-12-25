#include "WW3RTSUnitsModule.h"

DEFINE_LOG_CATEGORY(LogWW3Units);

void FWW3RTSUnitsModule::StartupModule()
{
    UE_LOG(LogWW3Units, Log, TEXT("WW3RTSUnits module started"));
}

void FWW3RTSUnitsModule::ShutdownModule()
{
    UE_LOG(LogWW3Units, Log, TEXT("WW3RTSUnits module shutdown"));
}

IMPLEMENT_MODULE(FWW3RTSUnitsModule, WW3RTSUnits)
