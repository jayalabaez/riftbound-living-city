#include "VoyagerSpeechWorker.h"
#include "Async/Async.h"
#include <atomic>
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace
{
    FString RuntimeDir()
    {
        return FString(FPlatformProcess::UserSettingsDir()) / TEXT("Riftbound/Voice-en-v1");
    }
    constexpr auto Python = TEXT("runtime/Scripts/python.exe");
    constexpr auto Agent = TEXT("voice.py");
}

bool FVoyagerSpeechWorker::Installed()
{
    const auto Root=RuntimeDir();
    return PLATFORM_WINDOWS && !IsRunningDedicatedServer() &&
        FPaths::FileExists(Root/Python) && FPaths::FileExists(Root/Agent);
}

struct FVoyagerSpeechWorker::FPipe
{
    FProcHandle Process;
    void* Output=nullptr;
    void* Input=nullptr;
    void* Errors=nullptr;
    double Deadline=0.;
    std::atomic<bool> Closing{false};

    ~FPipe()
    {
        // Dropping the write end sends EOF. The model exits even if the game
        // crashes. A process reset never waits for a child on the game thread.
        FPlatformProcess::ClosePipe(Output,Input);
        FPlatformProcess::ClosePipe(Errors,nullptr);
        if(Process.IsValid())FPlatformProcess::CloseProc(Process);
    }

    bool Read(TArray<uint8>& Bytes,int32 Count,bool Prefix=false)
    {
        TArray<uint8> Chunk;
        Bytes.Reserve(Count);
        while(Bytes.Num()<Count)
        {
            if(Closing || IsEngineExitRequested() || FPlatformTime::Seconds()>Deadline)return false;
            // Model diagnostics must never enter the binary stream or game logs.
            FPlatformProcess::ReadPipeToArray(Errors,Chunk);
            if(FPlatformProcess::ReadPipeToArray(Output,Chunk))
            {
                if(Chunk.Num()>(Prefix?19*48000+4:Count)-Bytes.Num())return false;
                Bytes.Append(Chunk);
            }
            else
            {
                if(!FPlatformProcess::IsProcRunning(Process))return false;
                FPlatformProcess::SleepNoStats(.003f);
            }
        }
        return true;
    }

    bool Start()
    {
        void *ChildOut=nullptr,*ChildIn=nullptr,*ChildErr=nullptr;
        ON_SCOPE_EXIT
        {
            FPlatformProcess::ClosePipe(ChildIn,ChildOut);
            FPlatformProcess::ClosePipe(nullptr,ChildErr);
        };
        if(!FPlatformProcess::CreatePipe(Output,ChildOut) ||
           !FPlatformProcess::CreatePipe(ChildIn,Input,true) ||
           !FPlatformProcess::CreatePipe(Errors,ChildErr))return false;
        const auto Root=RuntimeDir();
        Process=FPlatformProcess::CreateProc(*(Root/Python),TEXT("-I -B voice.py"),false,true,true,
            nullptr,-1,*Root,ChildOut,ChildIn,ChildErr);
        TArray<uint8> Ready;
        return Process.IsValid() && Read(Ready,4) && FMemory::Memcmp(Ready.GetData(),"VOY1",4)==0;
    }

    bool Exchange(const FJob& Job,TArray<uint8>& Result)
    {
        Deadline=FPlatformTime::Seconds()+10.;
        if(Closing||(!Process.IsValid()&&!Start()))return false;
        const uint32 Header[]={Job.Operation,Job.Speaker,Job.Rate,uint32(Job.Data.Num())};
        int32 Sent=0;
        if(!FPlatformProcess::WritePipe(Input,reinterpret_cast<const uint8*>(Header),sizeof(Header),&Sent) ||
           Sent!=sizeof(Header) || !FPlatformProcess::WritePipe(Input,Job.Data.GetData(),Job.Data.Num(),&Sent) ||
           Sent!=Job.Data.Num())return false;
        // The prefix can arrive together with the first PCM block.
        if(!Read(Result,4,true))return false;
        uint32 Count;
        FMemory::Memcpy(&Count,Result.GetData(),4);
        if(Job.Operation==1 ? Count>19*48000 || (Count&1) : Count>640)return false;
        Result.RemoveAt(0,4,EAllowShrinking::No);
        return Result.Num()<=int32(Count)&&Read(Result,int32(Count));
    }
};

void FVoyagerSpeechWorker::Speak(const FString& Line,uint32 Speaker,uint32 Rate,FCallback Callback)
{
    FTCHARToUTF8 Text(*Line);
    if(!Text.Length() || Text.Length()>2048){Callback({});return;}
    FJob Job{1,Speaker,Rate,{},MoveTemp(Callback)};
    Job.Data.Append(reinterpret_cast<const uint8*>(Text.Get()),Text.Length());
    Queue(MoveTemp(Job));
}

void FVoyagerSpeechWorker::Recognize(TArray<int16> Samples,FCallback Callback)
{
    if(Samples.Num()<3200||Samples.Num()>128000){Callback({});return;}
    FJob Job{2,0,0,{},MoveTemp(Callback)};
    Job.Data.Append(reinterpret_cast<const uint8*>(Samples.GetData()),Samples.Num()*2);
    Queue(MoveTemp(Job));
}

void FVoyagerSpeechWorker::Queue(FJob Job)
{
    check(IsInGameThread());
    if(Busy){ Next=MoveTemp(Job); return; }
    Busy=true;
    const uint64 Id=++Serial;
    if(!Pipe)Pipe=MakeShared<FPipe, ESPMode::ThreadSafe>();
    Async(EAsyncExecution::ThreadPool,[Weak=AsWeak(),Channel=Pipe,Id,Job=MoveTemp(Job)]() mutable
    {
        TArray<uint8> Result;
        const bool Ok=Channel->Exchange(Job,Result);
        if(Channel->Closing||IsEngineExitRequested())return;
        AsyncTask(ENamedThreads::GameThread,[Weak,Id,Ok,Result=MoveTemp(Result),Callback=MoveTemp(Job.Callback)]() mutable
        {
            auto Self=Weak.Pin();
            if(!Self)return;
            Self->Busy=false;
            if(!Ok)Self->Pipe.Reset();
            if(Self->Next.Callback)
            {
                auto Latest=MoveTemp(Self->Next);
                Self->Next={};
                Self->Queue(MoveTemp(Latest));
            }
            else if(Self->Serial==Id)Callback(Ok?MoveTemp(Result):TArray<uint8>());
        });
    });
}

void FVoyagerSpeechWorker::Cancel()
{
    ++Serial;
    Next={};
}

void FVoyagerSpeechWorker::Shutdown()
{
    Cancel();
    if(Pipe)Pipe->Closing=true;
    Pipe.Reset();
}
