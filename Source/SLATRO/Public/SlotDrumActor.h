#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SlatroGameSubsystem.h"
#include "SlotDrumActor.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

UCLASS(Blueprintable)
class SLATRO_API ASlotDrumActor : public AActor
{
    GENERATED_BODY()
public:
    ASlotDrumActor();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<UTextureRenderTarget2D> Panel;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneCaptureComponent2D> Capture;
    UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<USceneComponent>> Pivots;
    UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Plates;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Faces;
    UPROPERTY() TObjectPtr<USlatroGameSubsystem> Game;
    UPROPERTY() TObjectPtr<UTextureRenderTarget2D> LeverPanel;
    void SetLever(float Pull);
    float ProjectionError() const;
    UFUNCTION(BlueprintCallable) void SpinReels(const TArray<int32>& Indices, float SpeedMultiplier);
    UFUNCTION(BlueprintCallable) bool NudgeReel(int32 Index, int32 Direction);
    UFUNCTION(BlueprintCallable) void PulseReelCell(int32 Index, FLinearColor PopColor);
    UFUNCTION() void MoveReel(int32 Index, int32 Direction);
    UFUNCTION() void NewPhase(ESlatroGamePhase Phase);
    UFUNCTION() void SyncFaces();
    UFUNCTION() void OnStep(FScoringStep Step);
private:
    void BuildLever();
    UPROPERTY() TObjectPtr<USceneCaptureComponent2D> Track;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Shaft;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Handle;
    float LastPull=-1.f;
    struct FMotion
    {
        float From=0, To=0, Angle=0, Elapsed=0, Length=0, Pulse=0;
        int32 PulsePlate=0;
        bool bSpin=false;
    };
    FMotion Motion[5];
    int32 CenterPlate[5]={};
    bool bDirty=true;
    float WarmupSeconds=0;
};

