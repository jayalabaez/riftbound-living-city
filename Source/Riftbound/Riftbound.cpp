#include "Modules/ModuleManager.h"

#if PLATFORM_WINDOWS && !WITH_EDITOR
#include "Performance/MaxTickRateHandlerModule.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Stats/ThreadIdleStats.h"
#include "Windows/WindowsHWrapper.h"

namespace
{
    // A coarse OS sleep can consume two refresh periods even on an empty
    // frame. Use a private one-shot wait, leaving the engine's cap and clock
    // unchanged. No busy spin or system-wide change to the timer resolution.
    class FRiftFrameWait final : public IMaxTickRateHandlerModule
    {
        HANDLE Timer = nullptr;
        bool Enabled = true;
        uint32 Flags = 0;
    public:
        void Initialize() override
        {
            if (!Timer)
                Timer = ::CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                TIMER_MODIFY_STATE | SYNCHRONIZE);
        }
        ~FRiftFrameWait()
        {
            if (Timer) ::CloseHandle(Timer);
        }
        bool GetAvailable() override { return Timer != nullptr; }
        void SetEnabled(bool Value) override { Enabled = Value; }
        bool GetEnabled() override { return Enabled && GetAvailable(); }
        void SetFlags(uint32 Value) override { Flags = Value; }
        uint32 GetFlags() override { return Flags; }

        bool HandleMaxTickRate(float Rate) override
        {
            if (!GetEnabled() || Rate < 30.f || Rate > 240.f) return false;
            const double Left = FApp::GetLastTime() + 1.0 / Rate - FPlatformTime::Seconds();
            if (!(Left > 0.0 && Left <= 1.0 / Rate)) return false;
            LARGE_INTEGER Due;
            Due.QuadPart = -FMath::Max<int64>(1, FMath::CeilToInt64(Left * 10000000.));
            UE::Stats::FThreadIdleStats::FScopeIdle Idle;
            if (!::SetWaitableTimer(Timer, &Due, 0, nullptr, nullptr, false)) return false;
            return ::WaitForSingleObject(Timer, 50) == WAIT_OBJECT_0;
        }
    };

    class FRiftGameModule final : public FDefaultGameModuleImpl
    {
        FRiftFrameWait Wait;
        bool Registered = false;
    public:
        void StartupModule() override
        {
            FDefaultGameModuleImpl::StartupModule();
            if (IsRunningDedicatedServer() || IsRunningCommandlet() ||
                FParse::Param(FCommandLine::Get(), TEXT("NullRHI")) ||
                FParse::Param(FCommandLine::Get(), TEXT("RiftDefaultWait"))) return;
            auto& Features = IModularFeatures::Get();
            const FName Name = IMaxTickRateHandlerModule::GetModularFeatureName();
            if (Features.IsModularFeatureAvailable(Name)) return;
            Wait.Initialize();
            if (!Wait.GetAvailable()) return;
            Features.RegisterModularFeature(Name, &Wait);
            Registered = true;
            UE_LOG(LogTemp, Display, TEXT("RIFTBOUND frame pacing using a high-resolution waitable timer"));
        }
        void ShutdownModule() override
        {
            if (Registered)
                IModularFeatures::Get().UnregisterModularFeature(IMaxTickRateHandlerModule::GetModularFeatureName(), &Wait);
            FDefaultGameModuleImpl::ShutdownModule();
        }
    };
}
IMPLEMENT_PRIMARY_GAME_MODULE(FRiftGameModule, Riftbound, "Riftbound");
#else
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, Riftbound, "Riftbound");
#endif
