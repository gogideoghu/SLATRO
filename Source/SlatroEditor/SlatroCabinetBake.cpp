#include "SlatroCabinet.h"
#include "Algo/Reverse.h"
#include "MeshDescriptionBuilder.h"
#include "StaticMeshAttributes.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "StaticMeshCompiler.h"
#include "PhysicsEngine/BodySetup.h"

namespace SlatroBake { void Save(UObject* Obj); }

namespace
{
using namespace SlatroCabinet;
using Loop=TArray<FVector>;
constexpr uint32 Case=0x343644, Rubber=0x171620, Bronze=0x998577, Dark=0x272735;
struct FForm
{
    FMeshDescription Mesh;
    FMeshDescriptionBuilder B;
    FPolygonGroupID Group;
    FForm()
    {
        FStaticMeshAttributes(Mesh).Register();
        B.SetMeshDescription(&Mesh);
        B.SetNumUVLayers(1);
        Group=B.AppendPolygonGroup("Enamel");
    }

    // UE quantizes mesh colours to sRGB bytes at build time. Supply linear
    // pigment so interpolation in the unlit finish uses the authored palette.
    void Face(const Loop& Points, uint32 Color, double Intensity=1, double Falloff=.10)
    {
        const FVector N=((Points[1]-Points[0])^(Points[2]-Points[0])).GetSafeNormal();
        check(!N.IsNearlyZero());
        const FVector U=(Points[1]-Points[0]).GetSafeNormal(), V=N^U;
        double Lo=Points[0].Z, Hi=Lo;
        for(auto P:Points) { Lo=FMath::Min(Lo,P.Z); Hi=FMath::Max(Hi,P.Z); }
        TArray<FVertexInstanceID,TInlineAllocator<32>> Row;
        for(auto P:Points)
        {
            auto Id=B.AppendInstance(B.AppendVertex(P));
            B.SetInstanceTangentSpace(Id,N,U,1.f);
            B.SetInstanceUV(Id,{(P-Points[0])|U,(P-Points[0])|V});
            float F=float(Intensity*(1.f-Falloff*(Hi-P.Z)/FMath::Max(.01,Hi-Lo))/255.);
            auto Linear=[F](int Channel) {return FMath::Pow(FMath::Min(Channel*F,1.f),2.2f);};
            B.SetInstanceColor(Id,FVector4f(Linear(Color>>16),Linear((Color>>8)&255),Linear(Color&255),1));
            Row.Add(Id);
        }
        for(int I=2;I<Row.Num();++I) B.AppendTriangle(Row[0],Row[I],Row[I-1],Group);
    }
    static Loop Rect(double X,double Y,double Z,double W,double H,double C)
    {
        const double L=Y-W/2,R=Y+W/2,T=Z+H/2,D=Z-H/2;
        C=FMath::Min(C,.46*FMath::Min(W,H));
        return {{X,L+C,T},{X,R-C,T},{X,R,T-C},{X,R,D+C},{X,R-C,D},{X,L+C,D},{X,L,D+C},{X,L,T-C}};
    }
    void Band(const Loop& A,const Loop& D,uint32 Paint,double Factor=1,double Relief=0)
    {
        check(A.Num()==D.Num());
        for (int I=0;I<A.Num();I++)
        {
            int J=(I+1)%A.Num();
            auto N=((D[I]-A[I])^(D[J]-A[I])).GetSafeNormal();
            double Light=FMath::Clamp(1.+Relief*(-N.Z+.45*N.Y+N.X*.6),.32,1.65);
            Face({A[I],D[I],D[J],A[J]},Paint,Factor*Light);
        }
    }
    void Block(FVector P,double W,double H,double DepthCm,double Bevel,uint32 Color,double Clip=0)
    {
        const double C=FMath::Max(Clip,Bevel*1.8);
        auto Back=Rect(P.X+DepthCm,P.Y,P.Z,W,H,C);
        auto Edge=Rect(P.X+Bevel,P.Y,P.Z,W,H,C);
        auto Front=Rect(P.X,P.Y,P.Z,W-2*Bevel,H-2*Bevel,C-Bevel*.65);
        Band(Back,Edge,Color,.54,.34);
        Band(Edge,Front,Color,1.04,.64);
        Face(Front,Color,1,.18);
        Algo::Reverse(Back);
        Face(Back,Color,.4);
    }
    void Pad(double U,double V,double W,double H,double X,double D,double Bevel,uint32 C,double Clip=0)
    {
        Block(At(U+W/2,V+H/2,X),W*Unit,H*Unit,D,Bevel,C,Clip);
    }
    // One continuous shell with a real, offset through-opening. Stepped
    // returns give the drum crowns clearance even halfway between detents.
    void Body()
    {
        auto Outside=Rect(Depth,0,44,150,88,3.4);
        auto Front=Rect(1.5,0,44,150,88,3.4);
        auto Bevel=Rect(.14,0,44,147.28,85.28,2.6);
        auto Surface=Rect(0,0,44,146.8,84.8,2.5);
        const FVector Center=At(Reel(2),CentreV);
        auto Opening=[&](double X,double Extra,double Clip){
            return Rect(X,Center.Y,Center.Z,1120*Unit+FMath::Min(Extra,3.),Aperture*Unit+Extra,Clip);
        };
        auto Lip=Opening(0,2.8,1.75), Mouth=Opening(.92,2,.95);
        auto Rear=Opening(Depth,16,.95);
        Band(Outside,Front,Case,.62,.4);
        Band(Front,Bevel,Case,1.25,.85);
        Band(Bevel,Surface,0x676573,1,.57);
        Band(Surface,Lip,Case);
        Band(Lip,Mouth,Dark,.97,.77);
        Band(Mouth,Opening(5,16,.95),Rubber);
        Band(Opening(5,16,.95),Rear,Rubber,.7);
        Band(Rear,Outside,Dark);
        Pad(516,336,1254,595,52,1,.3,Rubber);
        auto Ring=[&](double U,double V,double W,double H,double B,double C,uint32 Paint)
        {
            FVector P=At(U+W/2,V+H/2);
            auto L=[&](double X,double S){return Rect(X,P.Y,P.Z,W*Unit-2*S,H*Unit-2*S,C-S*.56);};
            Band(L(.1,0),L(-.72,.27),Paint,.65,.62);
            Band(L(-.72,.27),L(-1,.51),Paint,1.09,.55);
            Band(L(-1,.51),L(-1,B-.3),Paint);
            Band(L(-1,B-.3),L(-.58,B),Paint,.76,.59);
            Band(L(-.58,B),L(1,B+.08),Rubber,.85,.4);
        };
        // Brushed champagne trim only on the two viewing instruments.
        Ring(567,Top-17,1154,Aperture+34,1.32,1.91,Bronze);
        Ring(52,135,445,884,1.14,1.79,0x88786F);
        Pad(60,143,429,868,-.19,.48,.13,0x191A24,1);
        Pad(51,30,1679,89,-1.3,1.55,.44,0x282734,1.3);
        Pad(508,132,1230,193,-.92,1.36,.61,Dark,1.5);
        Pad(526,922,1214,98,-1,1.35,.62,Case,1.35);
        Pad(1690,139,184,183,.2,9,.83,Case,1.52);
        Pad(1680,926,193,91,.1,9,.71,Case,1);
        Pad(97,1025,135,22,4,12,.5,Dark);
        Pad(1550,1025,135,22,4,12,.5,Dark);
        Pad(1710,574,104,120,1,13,.85,0x635951,1.52);
        Pad(1763,585,94,98,-.23,5,.55,0x514842,2.5);
        Pad(1772,596,76,76,-.75,1,.46,0x24212A,2.3);
    }

    // Axis through the base, along local Z. The grip and spindle rotate together.
    void Turned(std::initializer_list<FVector2D> Profile,uint32 C,FRotator Axis=FRotator::ZeroRotator,FVector Center=FVector::ZeroVector)
    {
        Loop Last;
        for (FVector2D R:Profile)
        {
            Loop Next;
            for (int I=0;I<16;I++)
            {
                const float A=I*PI/8;
                Next.Add(Center+Axis.RotateVector({-R.X*FMath::Cos(A),R.X*FMath::Sin(A),R.Y}));
            }
            if (Last.IsEmpty()) Face(Next,C,.51);
            else
            {
                for(int I=0;I<Next.Num();I++)
                {
                    const int J=(I+1)%Next.Num();
                    double A=(I+.5)*PI/8;
                    double Glint=FMath::Pow(FMath::Max(0.,FMath::Cos(A+.5)),28.);
                    double F=.78-.18*FMath::Sin(A)+.32*Glint+.075*FMath::Cos(A);
                    Face({Last[I],Next[I],Next[J],Last[J]},C,F,.21);
                }
            }
            Last=MoveTemp(Next);
        }
        Algo::Reverse(Last);
        Face(Last,C,1.12);
    }
    void Cog()
    {
        auto Teeth=[](double X){
            Loop Profile;
            for(int I=0;I<40;I++)
            {
                double A=I*PI/20, R=(I%4<2)?2.42:1.94;
                Profile.Add({X,R*FMath::Sin(A),R*FMath::Cos(A)});
            }
            return Profile;
        };
        auto Front=Teeth(-.52),Back=Teeth(.27);
        Band(Back,Front,Bronze,.8,.43);
        for(int I=0;I<40;I++)
        {
            int J=(I+1)%40;
            Face({{-.52,0,0},Front[I],Front[J]},Bronze,I%4==0?1.2:.97);
            Face({{.27,0,0},Back[J],Back[I]},Rubber);
        }
        Block({-.74,0,0},2.3,2.3,.4,.16,Dark,.65);
    }
    // Separate cyclorama, outside the assembled case's dimensional bounds.
    // Fade into the HUD surround at the image edges. The sill casts one soft
    // contact shadow, without a dynamic light or an extra post-process.
    void Cove()
    {
        const double Columns[]={0,34,85,235,740,1230,1610,1750,1810,1890,1920};
        const double Rows[]={0,45,120,270,420,630,870,966,1016,1030,1044,1058,1080};
        FVertexID Grid[UE_ARRAY_COUNT(Rows)][UE_ARRAY_COUNT(Columns)];
        for(int Y=0;Y<UE_ARRAY_COUNT(Rows);Y++)
        {
            for(int X=0;X<UE_ARRAY_COUNT(Columns);X++)
            {
                double U=Columns[X],V=Rows[Y];
                Grid[Y][X]=B.AppendVertex(At(U,V,58));
                if (!X || !Y) continue;
                auto Vertex=[&](int I,int J){
                    auto Id=B.AppendInstance(Grid[J][I]);
                    float S=float(Columns[I]/1920.),T=float(Rows[J]/1080.);
                    float Spill=FMath::Sin(PI*S)*FMath::Sin(PI*T);
                    float Foot=FMath::SmoothStep(.01f,.1f,S)*(1-FMath::SmoothStep(.82f,.97f,S));
                    float Contact=Foot*FMath::Exp(-FMath::Square((T-.965f)/.016f));
                    FVector3f Color=FVector3f(.071f,.063f,.098f)+Spill*FVector3f(.12f,.094f,.058f);
                    Color*=1-.86f*Contact;
                    B.SetInstanceColor(Id,FVector4f(FMath::Pow(Color.X,2.2f),FMath::Pow(Color.Y,2.2f),FMath::Pow(Color.Z,2.2f),1));
                    B.SetInstanceTangentSpace(Id,{-1,0,0},{0,1,0},1);
                    B.SetInstanceUV(Id,{S*Lens,T*1080*Unit});
                    return Id;
                };
                auto A=Vertex(X-1,Y-1),D=Vertex(X-1,Y),E=Vertex(X,Y),F=Vertex(X,Y-1);
                B.AppendTriangle(A,D,E,Group);
                B.AppendTriangle(A,E,F,Group);
            }
        }
    }
    void Bake(FString Id,UMaterial* Finish)
    {
        FString Name=TEXT("SM_")+Id;
        auto* Package=CreatePackage(*(TEXT("/Game/SLATRO/Cabinet/")+Name));
        Package->FullyLoad();
        auto* Model=NewObject<UStaticMesh>(Package,*Name,RF_Public|RF_Standalone);
        Model->GetStaticMaterials().Add(FStaticMaterial(Finish,"Enamel","Enamel"));
        Model->SetLightingGuid();
        auto& Settings=Model->AddSourceModel().BuildSettings;
        Settings.bRecomputeNormals=false;
        Settings.bRecomputeTangents=false;
        Settings.bGenerateLightmapUVs=false;
        Settings.bUseFullPrecisionUVs=true;
        Model->CreateMeshDescription(0,MoveTemp(Mesh));
        Model->CommitMeshDescription(0);
        Model->Build(false);
        FStaticMeshCompilingManager::Get().FinishCompilation({Model});
        Model->CreateBodySetup();
        Model->GetBodySetup()->DefaultInstance.SetCollisionProfileName(TEXT("NoCollision"));
        check(Model->GetNumLODs()==1 && Model->GetNumUVChannels(0)>0 && Model->GetStaticMaterials().Num()==1);
        UE_LOG(LogTemp,Display,TEXT("Cabinet %s %d triangles, size (cm) %s"),*Id,Model->GetNumTriangles(0),*Model->GetBoundingBox().GetSize().ToString());
        SlatroBake::Save(Model);
    }
};
}

void BakeSlatroCabinet(UMaterial* Finish)
{
    FForm Wall;
    Wall.Cove();
    Wall.Bake("Cove",Finish);
    FForm Shell;
    Shell.Body();
    Shell.Bake("Chassis",Finish);
    FForm Handle;
    Handle.Turned({{2,-1},{2.22,1},{1.08,2},{1.08,17},{1.45,17.45},{1.45,19}},0xCBAC88);
    Handle.Turned({{2.25,17.25},{3.22,18.6},{3.47,26.9},{3.1,28.9},{2.43,29.5}},0xEC3834);
    Handle.Bake("Handle",Finish);
    FForm Rack;
    Rack.Block({0,0,0},12,12.8,1.25,.51,0x736257,1.15);
    Rack.Block({-.07,0,0},11.25,12.04,.35,.27,0x100F16,.76);
    Rack.Block({-.32,0,-5},6.7,1.47,.36,.18,0x423A39);
    for(int I=0;I<6;I++) Rack.Block({-.36,.79*(I-2.5),-4.97},.36,1.16,.13,.047,Bronze);
    Rack.Bake("Dock",Finish);
    FForm Tape;
    Tape.Block({0,0,0},11.35,11.8,2.12,.53,0x515360,1);
    Tape.Block({-.22,0,1.2},10.26,6.84,.4,.16,0xCBB899,.36);
    Tape.Block({-.45,0,-5.24},9.28,.52,.52,.13,Bronze);
    Tape.Bake("Cassette",Finish);
    FForm Wheel;
    Wheel.Cog();
    Wheel.Bake("Coupler",Finish);
    for(bool Live:{false,true})
    {
        FForm Button;
        Button.Block({0,0,0},14.9,4.78,1.1,.37,Rubber,.63);
        Button.Block({-.72,0,.23},14.18,4.02,.89,.33,Live?0xB99E81:0x40414E,.6);
        Button.Bake(Live?"Nudge":"Parked",Finish);
        FForm Settle;
        Settle.Block({0,0,0},62.5,6.55,1.25,.42,Rubber,.91);
        Settle.Block({-1,0,.2},61.66,5.86,1.28,.49,Live?0xFFBA53:0x242431,.76);
        Settle.Bake(Live?"Payout":"Standby",Finish);
    }
}

void BakeSlatroLever(UMaterial* Finish)
{
    using namespace SlatroCabinet;
    FForm Mount;
    Mount.Block({3,0,0},8,38,.55,.08,0x101F2B);
    Mount.Block({2.65,0,0},3.12,34.45,.5,.24,0x425464,.9);
    Mount.Block({2.49,0,0},2.5,33.8,.2,.1,0x080F17,.78);
    for (int S:{-1,1})
    {
        Mount.Block({2.03,0,S*16.65},4.08,.75,.7,.16,0x738C99);
        for (int J=-4;J<=4;++J)
            Mount.Block({2.62,S*2.72,J*3.06},J%2?.56:.89,.28,.5,.055,J?0x526674:0xFFCF64);
    }
    const FRotator Out(90,0,0);
    Mount.Turned({{2.44,-2.5},{2.44,-1},{2.28,-.8}},0x263949,Out);
    Mount.Turned({{2.06,-.84},{1.94,-.6},{1.65,-.44}},0xDEAB56,Out);
    Mount.Turned({{1.57,-.49},{1.44,-.2},{1.24,.29}},0x496575,Out);
    Mount.Bake("LeverMount",Finish);

    FForm Rod;
    Rod.Turned({{1.17,-.5},{1.32,.53},{1.11,1.85},{.86,2.3},{.86,20.8},{1.21,21.1},{1.21,Arm}},0xCCDCE3);
    Rod.Turned({{1.18,1.46},{1.25,1.7},{1.12,2.12}},0xFFC453);
    Rod.Bake("LeverShaft",Finish);

    FForm Roller;
    const FRotator Across(0,0,90);
    Roller.Turned({{1.18,-3.39},{1.46,-3.2},{1.46,3.2},{1.18,3.39}},0xABBBC6,Across);
    Roller.Turned({{1.59,-2.86},{1.96,-2.55},{1.96,2.55},{1.59,2.86}},0xFF4945,Across);
    for (int J=-2;J<=2;++J)
    {
        Roller.Block({-1.97,J*.86,-.29},.22,1.68,.33,.06,0x9F242B);
        Roller.Block({-1.98,J*.86-.18,-.29},.13,1.54,.35,.02,0xFF7761);
    }
    Roller.Block({-1.81,0,1.03},4.64,.26,.41,.08,0xFFB489);
    Roller.Bake("LeverGrip",Finish);
}
