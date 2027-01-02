#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SlatroGameSubsystem.h"
#include "SlatroBench.h"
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
    UPROPERTY() TObjectPtr<UTextureRenderTarget2D> Worktop;
    void Present(const SlatroBench::FPlan& Plan);
    void SetClassic(bool bUseClassic);
    bool Assembled() const;
    bool Pressing(int32 R,bool Up) const
    {
        const auto& State=Motion[R];
        return !State.bSpin && State.Length>0 && (State.To<State.From)==Up;
    }
    float WheelAngle(int32 Link) const
    {
        const auto& M=Motion[Link];
        return Game && Game->LinkActive(Link) && !M.bSpin && M.Length>0 ? M.Angle-M.To : 0.f;
    }
    float PresentedPull=0;
    int32 FixtureCount() const { return Shown.Parts.Num(); }
    float ProjectionError() const;
    float LegendProjectionError() const;
    UFUNCTION(BlueprintCallable) void SpinReels(const TArray<int32>& Indices, float SpeedMultiplier);
    UFUNCTION(BlueprintCallable) bool NudgeReel(int32 Index, int32 Direction);
    UFUNCTION(BlueprintCallable) void PulseReelCell(int32 Index, FLinearColor PopColor);
    UFUNCTION() void MoveReel(int32 Index, int32 Direction);
    UFUNCTION() void NewPhase(ESlatroGamePhase Phase);
    UFUNCTION() void SyncFaces();
    UFUNCTION() void OnStep(FScoringStep Step);
private:
    void BuildLever();
    void BuildBench();
    UStaticMeshComponent* Install(UStaticMesh* Asset,USceneComponent* Parent);
    UPROPERTY() TObjectPtr<USceneCaptureComponent2D> LensCamera;
    UPROPERTY() TObjectPtr<USceneComponent> WorkOrigin;
    UPROPERTY() TObjectPtr<USceneComponent> Mechanics;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Plunger;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Knob;
    UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Tooling;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Fixtures;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Coatings;
    UPROPERTY() TArray<TObjectPtr<USceneComponent>> Spools;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Tiles;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> LitFaces;
    SlatroBench::FPlan Shown;
    bool bRefresh=true, bClassic=true;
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

