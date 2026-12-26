#include "WW3RTSAudioModule.h"

DEFINE_LOG_CATEGORY(LogWW3Audio);

void FWW3RTSAudioModule::StartupModule()
{
    UE_LOG(LogWW3Audio, Log, TEXT("WW3RTSAudio module started"));
}

void FWW3RTSAudioModule::ShutdownModule()
{
    UE_LOG(LogWW3Audio, Log, TEXT("WW3RTSAudio module shutdown"));
}

IMPLEMENT_MODULE(FWW3RTSAudioModule, WW3RTSAudio)
