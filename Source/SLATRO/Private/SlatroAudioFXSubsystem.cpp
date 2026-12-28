#include "SlatroAudioFXSubsystem.h"
#include "SlatroAudioSubsystem.h"
#include "SlatroRunSaveGame.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundConcurrency.h"
#include "AudioDevice.h"
#include "AudioThread.h"
#include "ActiveSound.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"
#include "Engine/World.h"

using Sfx=ESlatroSfx;

FString USlatroAudioFXSubsystem::EffectName(Sfx Effect)
{
    return TEXT("SFX_")+StaticEnum<Sfx>()->GetNameStringByValue(int64(Effect));
}

USoundWave* USlatroAudioFXSubsystem::LoadEffect(Sfx Effect)
{
    const FString Name=EffectName(Effect);
    const FString Package=TEXT("/Game/SLATRO/Audio/SFX/")+Name;
    return FPackageName::DoesPackageExist(Package) ? LoadObject<USoundWave>(nullptr,*(Package+TEXT(".")+Name)) : nullptr;
}

void USlatroAudioFXSubsystem::LimitVoices(UAudioComponent* Audio,Sfx Effect)
{
    if(Effect!=Sfx::SpinTick && !(Effect>=Sfx::ChipPop_01 && Effect<=Sfx::JokerPop_04)) return;
    if(!RapidVoices)
    {
        RapidVoices=NewObject<USoundConcurrency>(this,TEXT("SLATRO_RapidFX"));
        auto& Rules=RapidVoices->Concurrency;
        Rules.MaxCount=3;
        Rules.ResolutionRule=EMaxConcurrentResolutionRule::StopOldest;
        Rules.VoiceStealReleaseTime=.005f;
    }
    Audio->ConcurrencySet.Add(RapidVoices);
}

bool USlatroAudioFXSubsystem::AuditTestCues()
{
    // Called immediately after a test-button click in the isolated audio session.
    auto Device=GetWorld()->GetAudioDevice();
    if (!Device.IsValid() || Playing.Num()<3) return false;
    const auto* Mix=GetGameInstance()->GetSubsystem<USlatroAudioSubsystem>();
    TArray<uint64> Ids;
    for (Sfx Effect:{Sfx::LeverPull,Sfx::ChipPop_02,Sfx::WinBlind})
    {
        const auto* Component=Playing[Playing.Num()-3+Ids.Num()].Get();
        if (!Component || Component->Sound!=Effects[int32(Effect)]) return false;
        Ids.Add(Component->GetAudioComponentID());
    }
    CueMask=MakeShared<TAtomic<int32>,ESPMode::ThreadSafe>(0);
    FAudioThread::RunCommandOnAudioThread([Device,Ids,Machine=Mix->MachineClass.Get(),
        Score=Mix->ScoreClass.Get(),Result=CueMask]() mutable
    {
        int32 Mask=0;
        for (FActiveSound* Sound:Device->GetActiveSounds())
        {
            const int32 I=Ids.IndexOfByKey(Sound->GetAudioComponentID());
            if (I>=0 && !Device->IsPendingStop(Sound) && Sound->GetSoundClass()==(I==0?Machine:Score))
                Mask|=1<<I;
        }
        Result->Store(Mask);
        UE_LOG(LogTemp,Display,TEXT("SLATRO lever / chip / fanfare active class mask %d"),Mask);
    });
    return true;
}

bool USlatroAudioFXSubsystem::AuditVoices(bool bFirst)
{
    // Validate the actual components used by the mixer, including different WAV variants.
    auto Device=GetWorld()->GetAudioDevice();
    if(!Device.IsValid()) return false;
    auto ActiveMask=[](FAudioDevice* Audio,const TArray<uint64>& Ids)
    {
        int32 Mask=0;
        for(FActiveSound* Sound:Audio->GetActiveSounds())
        {
            const int32 Index=Ids.IndexOfByKey(Sound->GetAudioComponentID());
            if(Index>=0 && !Audio->IsPendingStop(Sound) && !Sound->ConcurrencyGroupData.IsEmpty()) Mask|=1<<Index;
        }
        return Mask;
    };
    if(bFirst) AuditIds.Reset();
    else
    {
        AuditMask=MakeShared<TAtomic<int32>,ESPMode::ThreadSafe>(-1);
        FAudioThread::RunCommandOnAudioThread([Device,Ids=AuditIds,Result=AuditMask,ActiveMask]() mutable
        {
            Result->Store(ActiveMask(Device.GetAudioDevice(),Ids));
        });
    }
    for(Sfx Effect:{Sfx::ChipPop_01,Sfx::ChipPop_06,Sfx::JokerPop_01,Sfx::JokerPop_04,Sfx::SpinTick})
    {
        if((Effect==Sfx::ChipPop_01 || Effect==Sfx::ChipPop_06)!=bFirst) continue;
        Play(Effect,.12f);
        if(Playing.IsEmpty() || !Playing.Last().IsValid() || !RapidVoices ||
           !Playing.Last()->ConcurrencySet.Contains(RapidVoices)) return false;
        // Stretch only the QA stimuli so they are still playing when the next batch arrives.
        if(bFirst) Playing.Last()->SetPitchMultiplier(.25f);
        AuditIds.Add(Playing.Last()->GetAudioComponentID());
    }
    if(bFirst) return AuditIds.Num()==2;
    const auto Ids=AuditIds;
    if(Ids.Num()!=5) return false;
    FAudioThread::RunCommandOnAudioThread([Device,Ids,Result=AuditMask,ActiveMask]() mutable
    {
        const int32 Before=Result->Load();
        const int32 After=ActiveMask(Device.GetAudioDevice(),Ids);
        Result->Store(Before==3?After:-1);
        UE_LOG(LogTemp,Display,TEXT("SLATRO VOICES 5 requests, before=%d expected=3, after=%d expected=28 (newest three)"),Before,After);
    });
    return RapidVoices->Concurrency.MaxCount==3 &&
        RapidVoices->Concurrency.ResolutionRule==EMaxConcurrentResolutionRule::StopOldest;
}

void USlatroAudioFXSubsystem::LoadEffects()
{
    if (!Effects.IsEmpty()) return;
    int32 Loaded=0;
    for (int32 i=0;i<int32(Sfx::Count);++i)
    {
        USoundWave* Wave=LoadEffect(Sfx(i));
        Effects.Add(Wave);
        if (Wave) ++Loaded;
        else UE_LOG(LogTemp,Warning,TEXT("SLATRO missing %s"),*EffectName(Sfx(i)));
    }
    UE_LOG(LogTemp,Display,TEXT("SLATRO loaded %d/%d sound effects"),Loaded,Effects.Num());
}

void USlatroAudioFXSubsystem::Play(Sfx Effect,float Volume)
{
    if (bMuted || !GetWorld() || !GetWorld()->GetAudioDevice().IsValid()) return;
    LoadEffects();
    if (!Effects.IsValidIndex(int32(Effect))) return;
    Playing.RemoveAll([](const auto& P){return !P.IsValid() || !P->IsPlaying();});
    if (USoundWave* Wave=Effects[int32(Effect)])
    {
        if (auto* Component=UGameplayStatics::CreateSound2D(this,Wave,Volume))
        {
            GetGameInstance()->GetSubsystem<USlatroAudioSubsystem>()->Route(Component,Effect);
            LimitVoices(Component,Effect);
            Playing.Add(Component);
            Component->Play();
#if !UE_BUILD_SHIPPING
            if(Effect==Sfx::Nudge && FParse::Param(FCommandLine::Get(),TEXT("SlatroBayProof")))
                UE_LOG(LogTemp,Display,TEXT("SLATRO bay click %s playing=%d"),*Wave->GetName(),int(Component->IsPlaying()));
#endif
        }
        return;
    }
    // Older installations may only have the six original MetaSounds.
    if (Effect>=Sfx::ChipPop_01 && Effect<=Sfx::ChipPop_06)
        PlayFallback(ESlatroCue::Chip,Effect,FMath::Pow(2.f,(int32(Effect)-int32(Sfx::ChipPop_01))/12.f));
    else if (Effect>=Sfx::JokerPop_01 && Effect<=Sfx::JokerPop_04) PlayFallback(ESlatroCue::Mult,Effect);
    else if (Effect==Sfx::WinBlind) PlayFallback(ESlatroCue::Clear,Effect);
    else if (Effect==Sfx::Nudge) PlayFallback(ESlatroCue::Nudge,Effect);
    else if (Effect==Sfx::FusionForge || Effect==Sfx::DuplicateMerge) PlayFallback(ESlatroCue::Fusion,Effect);
    else PlayFallback(ESlatroCue::Tick,Effect);
}

void USlatroAudioFXSubsystem::PlayReelStop(int32 Reel)
{
    Play(Sfx(int32(Sfx::ReelStop_01)+FMath::Clamp(Reel,0,4)),.29f);
}
void USlatroAudioFXSubsystem::PlayChipPop(int32 StepIndex)
{
    Play(Sfx(int32(Sfx::ChipPop_01)+FMath::Clamp(StepIndex,0,5)),.29f);
}
void USlatroAudioFXSubsystem::PlayJokerPop(int32 Index)
{
    Play(Sfx(int32(Sfx::JokerPop_01)+FMath::Clamp(Index,0,3)),.32f);
}
void USlatroAudioFXSubsystem::PlayMultHit(float MultValue)
{
    PlayJokerPop(MultValue>=40?3:MultValue>=20?2:MultValue>=10?1:0);
}
void USlatroAudioFXSubsystem::TriggerCameraShake(float Intensity)
{
    ShakeAmount=FMath::Clamp(Intensity,0.f,12.f);
    ShakeStart=FPlatformTime::Seconds();
}
void USlatroAudioFXSubsystem::ToggleMute()
{
    auto* G=GetGameInstance()->GetSubsystem<USlatroGameSubsystem>();
    G->Settings->bMuted=!bMuted;
    GetGameInstance()->GetSubsystem<USlatroAudioSubsystem>()->Apply(*G->Settings);
    G->SaveSettings();
    if (bMuted)
    {
        for (auto C:Playing) if (C.IsValid()) C->Stop();
        Playing.Reset();
    }
    else Play(Sfx::UIClick,.22f);
}
void USlatroAudioFXSubsystem::PlayFallback(ESlatroCue Cue, Sfx Effect, float Pitch)
{
    const auto Group=Cue==ESlatroCue::Tick || Cue==ESlatroCue::Nudge?Sfx::Nudge:Sfx::ChipPop_01;
    auto* AudioBus=GetGameInstance()->GetSubsystem<USlatroAudioSubsystem>();
    if (Sounds.IsEmpty())
    {
        for (const auto& Id : Names())
        {
            const FString Path=TEXT("/Game/SLATRO/Audio/")+Id;
            Sounds.Add(FPackageName::DoesPackageExist(Path)?LoadObject<USoundBase>(nullptr,*(Path+TEXT(".")+Id)):nullptr);
        }
    }
    if (USoundBase* MS=Sounds[int(Cue)])
    {
        if (auto* Component=UGameplayStatics::CreateSound2D(this,MS,.7f))
        {
            AudioBus->Route(Component,Group);
            Component->SetFloatParameter(TEXT("Pitch"),12.f*FMath::Log2(Pitch));
            LimitVoices(Component,Effect);
            Playing.Add(Component);
            Component->Play();
            return;
        }
    }
    constexpr int Rate=32000;
    const float Duration[]={.08f,.11f,.16f,.23f,.63f,.74f};
    float Length=Duration[int(Cue)];
    auto* Sound=NewObject<USoundWaveProcedural>();
    Sound->SetSampleRate(Rate);
    Sound->NumChannels=1;
    Sound->Duration=Length;
    Sound->bLooping=false;
    Sound->SoundGroup=SOUNDGROUP_UI;
    TArray<int16> Frames=Synthesize(Cue,Rate);
    Sound->QueueAudio(reinterpret_cast<const uint8*>(Frames.GetData()),Frames.Num()*sizeof(int16));

    if (auto* Audio=UGameplayStatics::CreateSound2D(this,Sound,.68f,Pitch))
    {
        AudioBus->Route(Audio,Group);
        LimitVoices(Audio,Effect);
        Audio->Play();
        Playing.Add(Audio);
        FTimerHandle StopHandle;
        GetWorld()->GetTimerManager().SetTimer(StopHandle,FTimerDelegate::CreateWeakLambda(Audio,[Audio]{Audio->Stop();}),Length/Pitch+.04f,false);
    }
}

TArray<FString> USlatroAudioFXSubsystem::Names()
{
    return {"MS_ReelSpinTick","MS_NudgeClick","MS_ChipPop","MS_MultHit","MS_FusionForge","MS_BlindClear"};
}

TArray<int16> USlatroAudioFXSubsystem::Synthesize(ESlatroCue Cue,int32 Rate)
{
    const float Duration[]={.08f,.11f,.16f,.23f,.63f,.74f};
    float Length=Duration[int(Cue)];
    TArray<int16> Frames;
    Frames.SetNumUninitialized(int(Length*Rate));
    FRandomStream Noise(318);
    for (int i=0;i<Frames.Num();i++)
    {
        float t=i/float(Rate);
        auto Note=[&](float Hz,float Decay,float Delay=0.f)
        {
            float x=t-Delay;
            if (x<0) return 0.f;
            return FMath::Sin(x*2.f*PI*Hz)*FMath::Exp(-x*Decay)*FMath::Min(1.f,x*700.f);
        };
        float Hit=Noise.FRandRange(-1.f,1.f)*FMath::Exp(-100*t);
        float S=0;
        switch (Cue)
        {
        case ESlatroCue::Tick: S=Note(1310,66)+Hit*.65f; break;
        case ESlatroCue::Nudge: S=Note(309,40)+Note(560,80,.024f)+Hit; break;
        case ESlatroCue::Chip: S=Note(590,29)+.35f*Note(1180,38); break;
        case ESlatroCue::Mult: S=Note(132,18)+.5f*Note(264,27)+.2f*Note(396,30)+.3f*Hit; break;
        case ESlatroCue::Fusion: S=Hit+Note(183,30)+Note(1320,12)+.5f*Note(2100,9,.1f)+Note(1760,9,.18f); break;
        case ESlatroCue::Clear: S=Note(523.25f,8)+Note(659.25f,8,.1f)+Note(784,8,.2f)+Note(1046.5f,9,.3f); break;
        }
        Frames[i]=int16(10000*S*FMath::Min(1.f,(Length-t)*150.f));
    }
    return Frames;
}
