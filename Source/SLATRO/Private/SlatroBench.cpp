#include "SlatroBench.h"
#include "SlotDrumActor.h"
#include "SlatroCabinet.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
UStaticMesh* FixtureAsset(const FString& Name)
{
    return LoadObject<UStaticMesh>(nullptr,*(TEXT("/Game/SLATRO/Cabinet/SM_")+Name+TEXT(".SM_")+Name));
}
}

UStaticMeshComponent* ASlotDrumActor::Install(UStaticMesh* Asset,USceneComponent* Parent)
{
    auto* Part=NewObject<UStaticMeshComponent>(this);
    Part->SetupAttachment(Parent);
    Part->SetStaticMesh(Asset);
    Part->SetCastShadow(false);
    Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Part->SetGenerateOverlapEvents(false);
    Part->RegisterComponent();
    LensCamera->ShowOnlyComponent(Part);
    return Part;
}

void ASlotDrumActor::BuildBench()
{
    using namespace SlatroBench;
    using namespace SlatroCabinet;
    auto* Shop=FixtureAsset("Workshop");
    auto* Press=FixtureAsset("Press");
    auto* Ball=FixtureAsset("Knob");
    auto* Rod=FixtureAsset("LeverShaft");
    auto* Lit=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/SLATRO/Materials/M_Backlight.M_Backlight"));
    if (!Shop || !Press || !Ball || !Rod || !Lit || !Plates[0]->GetStaticMesh()) return;
    for (const TCHAR* Name:{TEXT("Plinth"),TEXT("Scope"),TEXT("Switch"),TEXT("Receiver"),TEXT("Pack"),TEXT("DriveWheel"),TEXT("Needle"),TEXT("Monitor"),
        TEXT("Switchboard"),TEXT("Dial"),TEXT("Paddle"),TEXT("Socket"),TEXT("Relay"),TEXT("Roll")})
    {
        auto* Mesh=FixtureAsset(Name);
        if (!Mesh) return;
        Tooling.Add(Mesh);
    }
    check(Tooling.Num()==int32(EPart::Count));

    auto Joint=[this](USceneComponent* Parent)
    {
        auto* J=NewObject<USceneComponent>(this);
        J->SetupAttachment(Parent);
        J->RegisterComponent();
        return J;
    };
    WorkOrigin=Joint(RootComponent);
    WorkOrigin->SetRelativeLocation(FVector(0,720,0));
    LensCamera=NewObject<USceneCaptureComponent2D>(this);
    LensCamera->SetupAttachment(WorkOrigin);
    LensCamera->SetRelativeLocationAndRotation(SlatroBench::Eye,View);
    LensCamera->ProjectionType=ECameraProjectionMode::Perspective;
    LensCamera->FOVAngle=FMath::RadiansToDegrees(2.*FMath::Atan(.5*SlatroBench::Width*Cm/Distance));
    LensCamera->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    LensCamera->CaptureSource=ESceneCaptureSource::SCS_SceneColorHDR;
    LensCamera->bCaptureEveryFrame=false;
    LensCamera->bCaptureOnMovement=false;
    LensCamera->ShowFlags.SetFog(false);
    LensCamera->ShowFlags.SetPostProcessing(false);
    LensCamera->ShowFlags.SetAtmosphere(false);
    Worktop=NewObject<UTextureRenderTarget2D>(this);
    Worktop->ClearColor=FLinearColor(.004f,.005f,.006f,1);
    Worktop->InitCustomFormat(int32(SlatroBench::Width),int32(SlatroBench::Height),PF_FloatRGBA,true);
    LensCamera->TextureTarget=Worktop;
    LensCamera->RegisterComponent();
    auto* Surround=Install(Shop,WorkOrigin);
    // Keep the recesses legible. The cabinet and its switches catch the key
    // light, while the distribution wall remains outside the lamp's pool.
    auto* Background=Surround->CreateDynamicMaterialInstance(0);
    Background->SetVectorParameterValue("Tint",FLinearColor(.52f,.52f,.57f));
    Mechanics=Joint(WorkOrigin);
    Install(Press,Mechanics);
    Plunger=Install(Rod,Mechanics);
    Plunger->SetRelativeLocation(SlatroBench::At(Hub,CentreV,-5));
    Knob=Install(Ball,Mechanics);
    // The carriers face the inspection lens inside the offset hood. Changing
    // the logical strip length never changes a cell's angular pitch.
    for(int R=0;R<5;++R)
    {
        auto* Axis=Joint(Mechanics);
        Spools.Add(Axis);
        const auto Pivot=SlatroBench::At(Reel(R),CentreV,DrumX);
        Axis->SetRelativeLocation(Pivot);
        Axis->SetRelativeScale3D(FVector(ScaleAt(Pivot)*Distance/(Distance+Apothem)));
        for(int I=0;I<12;++I)
        {
            auto* Tile=Install(Plates[0]->GetStaticMesh(),Axis);
            Tiles.Add(Tile);
            const FRotator Turn(30.*I,0,0);
            Tile->SetRelativeLocationAndRotation(Turn.RotateVector({0,0,Apothem}),Turn);
            Tile->SetRelativeScale3D(PlateScale());
            LitFaces.Add(Tile->CreateDynamicMaterialInstance(0,Lit));
        }
    }
    Mechanics->SetVisibility(false,true);
}

void ASlotDrumActor::SetClassic(bool bUseClassic)
{
    if (bClassic==bUseClassic) return;
    bClassic=bUseClassic;
    bRefresh=true;
    if (bClassic)
    {
        bDirty=true;
        if (LeverPanel) Track->CaptureScene();
    }
}

bool ASlotDrumActor::Assembled() const
{
    return Worktop && !bClassic && Shown.Station==SlatroBench::EStation::Play &&
        Mechanics->IsVisible() && Tiles.Num()==60 && Plunger && Knob;
}

// Submit a complete layout at once, after hit testing has used the same
// rectangles. Only changed tools are repositioned. Retain the high-water pool.
void ASlotDrumActor::Present(const SlatroBench::FPlan& Plan)
{
    using namespace SlatroBench;
    if (!Worktop || bClassic) return;
    const bool Play=Plan.Station==EStation::Play;
    const bool Change=Plan.Station!=Shown.Station;
    if (!Change && !bRefresh && Shown.Parts==Plan.Parts) return;
    if (Change) Mechanics->SetVisibility(Play,true);
    if (Play && (Change || bRefresh))
    {
        PresentedPull=LastPull;
        // A constant-length crank. Intersect the visible plunger's ray with
        // the sphere swept by the arm, using only the near intersection.
        const FVector HubPoint=Plunger->GetRelativeLocation();
        const FVector Sight=Ray(SlatroCabinet::Hub,SlatroCabinet::CentreV+
            (2*LastPull-1)*SlatroCabinet::Travel).GetSafeNormal();
        const FVector ToHub=HubPoint-Eye;
        const FVector Across=Sight*(Sight|ToHub)-ToHub;
        const double Radius=SlatroCabinet::Arm;
        const FVector Rod=Across-Sight*FMath::Sqrt(FMath::Max(0.,Radius*Radius-Across.SizeSquared()));
        const auto Swing=FRotationMatrix::MakeFromZ(Rod).Rotator();
        Plunger->SetRelativeRotation(Swing);
        Knob->SetRelativeLocationAndRotation(HubPoint+Rod,Swing);
        for(int R=0;R<5;++R)
        {
            const auto DrumSight=Ray(SlatroCabinet::Reel(R),SlatroCabinet::CentreV).GetSafeNormal();
            const auto Axis=FQuat::FindBetweenNormals(SlatroBench::Forward,DrumSight)*View.Quaternion();
            Spools[R]->SetRelativeRotation(Axis*FRotator(90.+Motion[R].Angle,0,0).Quaternion());
            for(int I=0;I<12;++I)
            {
                const int Index=R*12+I;
                const float Pop=Motion[R].PulsePlate==I?FMath::Sin(PI*Motion[R].Pulse):0.f;
                Tiles[Index]->SetRelativeLocation(FRotator(30.*I,0,0).RotateVector({0,0,SlatroCabinet::Apothem+Pop*1.1}));
                Tiles[Index]->SetRelativeScale3D(SlatroCabinet::PlateScale()*(1+.065*Pop));
            }
        }
    }
    for(int I=0;I<Plan.Parts.Num();++I)
    {
        const auto& P=Plan.Parts[I];
        if (Shown.Parts.IsValidIndex(I) && P==Shown.Parts[I]) continue;
        auto* Mesh=Tooling[int32(P.Type)].Get();
        if (I==Fixtures.Num())
        {
            auto* Part=Install(Mesh,WorkOrigin);
            Fixtures.Add(Part);
            Coatings.Add(Part->CreateDynamicMaterialInstance(0,Tooling[0]->GetMaterial(0)));
        }
        auto* C=Fixtures[I].Get();
        C->SetStaticMesh(Mesh);
        C->SetVisibility(true);
        C->SetMaterial(0,Coatings[I].Get());
        const uint32 Ink=P.Color;
        Coatings[I]->SetVectorParameterValue("Tint",FLinearColor(float(Ink>>16)/255,
            float((Ink>>8)&255)/255,float(Ink&255)/255,1));

        const double U=P.X+P.W*.5, V=P.Y+P.H*.5;
        const bool Raised=P.Type==EPart::Key || P.Type==EPart::Paddle || P.Type==EPart::Node;
        const bool Pack=P.Type==EPart::Cartridge;
        const bool Cog=P.Type==EPart::Gear;
        const bool Deck=Play && V>830.;
        // For the cabinet the keys sit on the same inclined deck as the
        // shell. The service station has a less inclined instrument bed.
        auto Seat=[&](double X,double Y)
        {
            if (Play)
            {
                double Depth=Deck?Ramp(Y)-2.9:V<330.?-5.:-2.5;
                if (V<120.) Depth=-6.;
                if (U<512. && !Deck) Depth=-3.7;
                Depth+=(P.Setback+46.)*.33;
                return SlatroBench::At(X,Y,Depth);
            }
            return Eye+Ray(X,Y)*(Distance+P.Setback);
        };
        const auto Pos=Seat(U,V);
        const FVector Span=Seat(U+P.W*.5,V)-Seat(U-P.W*.5,V);
        const FVector Rise=Seat(U,V-P.H*.5)-Seat(U,V+P.H*.5);
        auto Base=FRotationMatrix::MakeFromYZ(Span,Rise).ToQuat();
        if (Deck)
        {
            // The legend strip and meters stand up from the inclined shelf.
            // Keep the short key slopes, ease the skew across wide readouts.
            Base=FQuat::Slerp(View.Quaternion(),Base,P.H>100?.79:.96);
        }
        if (!Play && (Raised || Pack)) Base=Base*FRotator(Pack?17.:9.,10.,0).Quaternion();
        const auto Tilt=FRotator(Pack && Play?7.:0.,0.,P.Roll).Quaternion();
        C->SetRelativeLocationAndRotation(Pos,Base*Tilt);
        C->SetRelativeScale3D({1.,Span.Size()/(Cog?4.84:12.),(Deck && P.H>100?.95:1.)*Rise.Size()/(Cog?4.84:10.)});
    }
    for(int I=Plan.Parts.Num();I<Shown.Parts.Num();++I) Fixtures[I]->SetVisibility(false);
    Shown=Plan;
    bRefresh=false;
    LensCamera->CaptureScene();
}
