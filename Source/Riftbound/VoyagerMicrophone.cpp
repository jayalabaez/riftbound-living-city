#include "VoyagerMicrophone.h"

#include "Async/Async.h"
#include "HAL/Event.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include <atomic>

#if PLATFORM_WINDOWS && !UE_SERVER
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <mmeapi.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace VoyagerMicrophone
{
    struct FSession
    {
        FEventRef Stop{EEventMode::ManualReset};
        std::atomic<bool> Cancelled{false};
    };

    namespace
    {
#if PLATFORM_WINDOWS && !UE_SERVER
        // At most one capture per process, including during cancellation.
        std::atomic<bool> Busy{false};
        constexpr int32 SampleRate = 16000;
        constexpr int32 MaxSeconds = 8;
        constexpr WAVEFORMATEX Format{WAVE_FORMAT_PCM, 1, SampleRate, SampleRate * 2, 2, 16, 0};
        constexpr auto NoSpeech = TEXT("Didn't catch that. Try again or type your question.");
        constexpr auto NoInput = TEXT("Check the default microphone and Windows microphone access.");

        // A single buffer has a hard duration limit even if the game stalls.
        // The worker owns all driver calls. Neither the game nor the audio
        // render thread waits for a device to open, stop or close.
        const TCHAR* Record(const FSession& Session, TArray<int16>& Samples)
        {
            if (Session.Stop->Wait(0)) return NoSpeech;
            Samples.SetNumUninitialized(SampleRate * MaxSeconds);
            WAVEHDR Header{};
            Header.lpData = reinterpret_cast<LPSTR>(Samples.GetData());
            Header.dwBufferLength = uint32(Samples.Num() * sizeof(int16));
            {
                HWAVEIN Input = nullptr;
                if (waveInOpen(&Input, WAVE_MAPPER, &Format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return NoInput;
                ON_SCOPE_EXIT { waveInClose(Input); };
                if (waveInPrepareHeader(Input, &Header, sizeof(Header)) != MMSYSERR_NOERROR) return NoInput;
                ON_SCOPE_EXIT { waveInUnprepareHeader(Input, &Header, sizeof(Header)); };
                if (waveInAddBuffer(Input, &Header, sizeof(Header)) != MMSYSERR_NOERROR) return NoInput;
                ON_SCOPE_EXIT { waveInReset(Input); };
                if (Session.Stop->Wait(0)) return NoSpeech;
                if (waveInStart(Input) != MMSYSERR_NOERROR) return NoInput;
                Session.Stop->Wait(MaxSeconds * 1000);
                if (waveInStop(Input) != MMSYSERR_NOERROR) return NoInput;
            }
            if (Header.dwBytesRecorded > Header.dwBufferLength) return NoInput;
            Samples.SetNum(int32(Header.dwBytesRecorded / sizeof(int16)), EAllowShrinking::No);
            if (Samples.Num() < SampleRate / 5 || Session.Cancelled) return NoSpeech;
            // Suppress taps, digital silence and short noise spikes before
            // enqueuing a costly speech request.
            int32 Voiced = 0;
            for (int16 Sample : Samples)
                if (FMath::Abs(int32(Sample)) > 96 && ++Voiced >= SampleRate / 100) return nullptr;
            return NoSpeech;
        }
#endif
    }

    FHandle Begin(TFunction<void(TArray<int16>, FString)> Callback)
    {
        check(IsInGameThread());
        auto Session = MakeShared<FSession, ESPMode::ThreadSafe>();
        auto Deliver = [Session, Callback = MoveTemp(Callback)](TArray<int16> Samples, FString Error) mutable
        {
            AsyncTask(ENamedThreads::GameThread, [Session, Callback = MoveTemp(Callback),
                Samples = MoveTemp(Samples), Error = MoveTemp(Error)]() mutable
            {
                if (!Session->Cancelled && Callback) Callback(MoveTemp(Samples), MoveTemp(Error));
            });
        };
#if PLATFORM_WINDOWS && !UE_SERVER
        if (IsRunningDedicatedServer() || FApp::IsUnattended() ||
            !FPlatformProcess::SupportsMultithreading() || Busy.exchange(true))
        {
            Deliver({}, TEXT("Voice input unavailable. Try again or type your question."));
            return Session;
        }
        Async(EAsyncExecution::ThreadPool, [Session, Deliver = MoveTemp(Deliver)]() mutable
        {
            TArray<int16> Samples;
            const TCHAR* Error = Record(*Session, Samples);
            Busy = false;
            if (Session->Cancelled || IsEngineExitRequested()) return;
            if (Error) Deliver({}, Error);
            else Deliver(MoveTemp(Samples), {});
        });
#else
        Deliver({}, TEXT("Voice input requires Windows. Try typing instead."));
#endif
        return Session;
    }

    void Release(FHandle Session)
    {
        if (Session) Session->Stop->Trigger();
    }

    void Cancel(FHandle Session)
    {
        if (!Session) return;
        Session->Cancelled = true;
        Session->Stop->Trigger();
    }
}
