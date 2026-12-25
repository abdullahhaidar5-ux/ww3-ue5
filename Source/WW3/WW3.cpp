#include "WW3.h"
#include "Modules/ModuleManager.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"
#include "Misc/App.h"
#include "CoreGlobals.h"
#include "UObject/UObjectGlobals.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY(LogWW3);

namespace
{
    FCriticalSection GWW3LogLock;
    int32 GWW3LogErrors = 0;
#if UE_BUILD_SHIPPING
    bool GWW3LogOpened = false;
#endif
}

void FWW3Log::Write(const FString& Line, bool bError)
{
    FScopeLock Lock(&GWW3LogLock);
    if (bError) { ++GWW3LogErrors; }
#if UE_BUILD_SHIPPING
    const FString WW3LogFilePath = FPaths::Combine(FPaths::ProjectLogDir(), TEXT("WW3.log"));
    if (!GWW3LogOpened)
    {
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(WW3LogFilePath), true);
    }
    const uint32 Flags = GWW3LogOpened ? FILEWRITE_Append : 0;
    if (FArchive* Ar = IFileManager::Get().CreateFileWriter(*WW3LogFilePath, Flags | FILEWRITE_AllowRead))
    {
        if (!GWW3LogOpened)
        {
            GWW3LogOpened = true;
            const FString Header = FString::Printf(TEXT("Log file open, %s\r\nLogWW3: WW3 Shipping log sink (Win64 Shipping)\r\n"), *FDateTime::Now().ToString());
            FTCHARToUTF8 H(*Header);
            Ar->Serialize((void*)H.Get(), H.Length());
        }
        const FString Full = FString::Printf(TEXT("[%s][%8.3f]LogWW3: %s%s\r\n"), *FDateTime::Now().ToString(TEXT("%Y.%m.%d-%H.%M.%S")),
            FPlatformTime::Seconds() - GStartTime, bError ? TEXT("Error: ") : TEXT(""), *Line);
        FTCHARToUTF8 U(*Full);
        Ar->Serialize((void*)U.Get(), U.Length());
        Ar->Close();
        delete Ar;
    }
#else
    if (bError) { UE_LOG(LogWW3, Error, TEXT("%s"), *Line); }
    else { UE_LOG(LogWW3, Log, TEXT("%s"), *Line); }
#endif
}

int32 FWW3Log::NumErrors()
{
    return GWW3LogErrors;
}

class FWW3GameModule : public FDefaultGameModuleImpl
{
public:
    virtual void StartupModule() override
    {
        WW3_LOG(TEXT("WW3 module startup (%s)"), LexToString(FApp::GetBuildConfiguration()));
        PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddLambda([](UWorld* World)
        {
            if (World)
            {
                const FString Pkg = World->GetOutermost() ? World->GetOutermost()->GetName() : World->GetName();
                WW3_LOG(TEXT("LoadMap: %s loaded (world %s)"), *UWorld::RemovePIEPrefix(Pkg), *World->GetName());
            }
        });
    }

    virtual void ShutdownModule() override
    {
        FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
        WW3_LOG(TEXT("WW3 module shutdown. Errors logged: %d"), FWW3Log::NumErrors());
    }

private:
    FDelegateHandle PostLoadHandle;
};

IMPLEMENT_PRIMARY_GAME_MODULE(FWW3GameModule, WW3, "WW3");
