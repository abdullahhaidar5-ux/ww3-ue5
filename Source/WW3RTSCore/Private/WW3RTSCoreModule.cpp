#include "WW3RTSCoreModule.h"

DEFINE_LOG_CATEGORY(LogWW3Core);

void FWW3RTSCoreModule::StartupModule()
{
    UE_LOG(LogWW3Core, Log, TEXT("WW3RTSCore module started (UE 5.8 + Tactix)"));
}

void FWW3RTSCoreModule::ShutdownModule()
{
    UE_LOG(LogWW3Core, Log, TEXT("WW3RTSCore module shutdown"));
}

IMPLEMENT_MODULE(FWW3RTSCoreModule, WW3RTSCore)
