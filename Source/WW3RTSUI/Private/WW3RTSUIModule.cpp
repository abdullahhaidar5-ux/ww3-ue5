#include "WW3RTSUIModule.h"

DEFINE_LOG_CATEGORY(LogWW3UI);

void FWW3RTSUIModule::StartupModule()
{
    UE_LOG(LogWW3UI, Log, TEXT("WW3RTSUI module started"));
}

void FWW3RTSUIModule::ShutdownModule()
{
    UE_LOG(LogWW3UI, Log, TEXT("WW3RTSUI module shutdown"));
}

IMPLEMENT_MODULE(FWW3RTSUIModule, WW3RTSUI)
