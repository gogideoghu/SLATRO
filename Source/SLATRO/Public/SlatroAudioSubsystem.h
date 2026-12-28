#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SlatroAudioFXSubsystem.h"
#include "SlatroAudioSubsystem.generated.h"

class USoundClass;
class USoundMix;
class USlatroUserSettings;

UCLASS()
class SLATRO_API USlatroAudioSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    void Apply(const USlatroUserSettings& S);
    void Route(UAudioComponent* Component, ESlatroSfx Effect);
    void Test();
    void AuditMix();
    TSharedPtr<TAtomic<bool>,ESPMode::ThreadSafe> VerifiedMix;
    virtual void Deinitialize() override;
    UPROPERTY() TObjectPtr<USoundClass> MachineClass;
    UPROPERTY() TObjectPtr<USoundClass> ScoreClass;
    UPROPERTY() TObjectPtr<USoundMix> Mix;
    float MachineGain=1, ScoreGain=1;
};
