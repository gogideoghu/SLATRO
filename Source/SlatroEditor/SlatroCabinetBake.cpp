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

#include "SlatroBench.h"

namespace
{
// Keep the real room axes and the long rear returns. Faceplates are cut on
// the same optical datum as the moving switches fitted to them at runtime.
struct FFoundry : FForm
{
    using FPoint=FVector;
    bool bFascia=false;
    FPoint P(double U,double V,double X) const
    {
        return bFascia ? SlatroBench::Fascia(U,V,X) : SlatroBench::At(U,V,X);
    }
    void Brick(double U,double V,double W,double H,double X,double D,double Bevel,uint32 Paint,double Cut=0.)
    {
        const double Step=SlatroBench::Cm;
        const double C=FMath::Max(Cut,Bevel*1.8);
        auto Section=[&](double Z,double Shrink)
        {
            Loop Points=Rect(0,0,0,W*Step-2*Shrink,H*Step-2*Shrink,C-Shrink*.65);
            const FVector Offset=bFascia ? SlatroBench::Forward*Z : FVector(Z,0,0);
            for (auto& L:Points) L=P(U+L.Y/Step,V-L.Z/Step,X)+Offset;
            return Points;
        };
        auto Back=Section(D,0),Edge=Section(Bevel,0),Front=Section(0,Bevel);
        Band(Back,Edge,Paint,.63,.48);
        Band(Edge,Front,Paint,1.04,.82);
        Face(Front,Paint,1,.32);
        Algo::Reverse(Back);
        Face(Back,Paint,.37);
    }
    void Tube(FVector A,FVector D,double Radius,uint32 Paint)
    {
        const double Length=(D-A).Size();
        Turned({{Radius,0},{Radius,Length}},Paint,FRotationMatrix::MakeFromZ(D-A).Rotator(),A);
    }
    void Wire(FVector A,FVector D,double Sag,double R,uint32 Paint)
    {
        auto Prev=A;
        for (int I=1;I<=12;++I)
        {
            const double T=I/12.;
            const auto Next=FMath::Lerp(A,D,T)-FVector(0,0,Sag*4*T*(1-T));
            Tube(Prev,Next,R,Paint);
            Prev=Next;
        }
    }
    // Service terminal backbox. Its upper and return faces are visible past
    // the screen. Scale the lens aperture, not the type printed on it.
    void Monitor()
    {
        const auto Faceplate=Rect(0,0,0,11.94,9.98,.24);
        const auto Shoulder=Rect(.61,.04,.05,12.12,10.14,.30);
        const auto Rear=Rect(11,.76,.85,11.91,9.91,.23);
        Band(Rear,Shoulder,0x475252,1.05,.44);
        Band(Shoulder,Faceplate,0x877A68,1.07,.59);
        Face(Faceplate,0x152527,1,.28);
        for (int J=0;J<11;++J)
        {
            const double T=J*.17-4.96;
            Face({{3,T,5.22},{3,T+.083,5.22},{9,T+.49,5.71},{9,T+.41,5.71}},0x111C1D);
        }
        for (int J=0;J<9;++J)
        {
            const double Z=J*.21+1.90;
            Face({{2,6.18,Z},{10,6.68,Z+.59},{10,6.68,Z+.69},{2,6.18,Z+.10}},0x192020);
        }
    }
    void Room()
    {
        // Switch-house bench. Restricted lighting at the perimeter keeps
        // the mechanisms, rather than the workshop props, in silhouette.
        Brick(960,490,3690,2110,120,8,1,0x1E2629);
        for(int J=-2;J<=7;++J)
        {
            const double X=J*330.;
            Brick(X,385,322,1460,113,7.1,.73,J%2?0x2D3332:0x27302F);
            for(int K=0;K<7;++K)
                Brick(X+89,307+K*20,86,11,112.5,1,.12,0x121A1D);
        }
        for(int J=0;J<3;++J)
        {
            double Y=-143+J*45;
            Tube(P(-575,Y,95),P(2550,Y,95),1.67,J==1?0x926444:0x47575C);
            for(int I=0;I<8;++I) Brick(I*313-130,Y,22,47,92,4,.39,0x41464A);
        }
        for(int I=0;I<3;++I)
        {
            double X=1804+I*88;
            Wire(P(X-807,-261,95),P(X,372,78),19+I*4,.52,I?0x13191B:0x74492E);
            Tube(P(X,-380,89),P(X,935,89),2,0x535457);
            for(int K=0;K<3;K++) Brick(X,50+K*228,52,26,86,6,.38,0x323537);
        }
        Brick(15,383,496,602,76,22,1.3,0x384442);
        Brick(2,398,445,540,74,4,.89,0x161F20);
        for(int J=0;J<3;++J)
        {
            Brick(3,190+J*90,425,84,70,4,.63,0x424948);
            for(int K=0;K<6;++K)
            {
                Brick(-161+K*62,188+J*90,43,46,69,2,.43,0x1A2425);
                Brick(-161+K*62,182+J*90,36,18,68,2,.23,(K+J)%7?0x575C51:0xDE9446);
            }
        }
        for(int I=0;I<2;I++)
        {
            Wire(P(-122,585,58),P(197,634,63),14+5*I,.74,I?0x151315:0x7D4B30);
            Brick(2015,540+I*238,385,202,64,22,1.1,0x474C47);
            Brick(2010,513+I*238,327,115,61,4,.64,0x161B1E);
            for(int K=0;K<8;K++) Brick(1886+K*35,513+I*238,15,70,60,1,.3,K<2?0x976443:0x333B3A);
            Brick(2015,648+I*238,435,26,57,36,.63,0x6D5644);
        }
        // Real horizontal worktop with an inlaid insulating mat and baked
        // contact falloff. No light rigs or shadow maps needed for a fixed lens.
        const double Z=P(960,1101,-8).Z;
        Block({-72,0,Z-3.4},286,6.8,174,1.1,0x503A30);
        for(int I=0;I<8;I++)
        {
            double X=-71+I*17.5;
            Block({X,0,Z-.12},282,.67,17.31,.09,I%2?0x785641:0x604938);
        }
        for(int I=0;I<5;I++)
        {
            const uint32 Colors[]={0x604C37,0x57422C,0x453626,0x332516,0x231515};
            Block({-38.+I*2.4,-3,Z+.21+I*.03},212-6*I, .21,87,.05,Colors[I]);
        }
        for(int J:{-1,1})
        {
            for(int K=0;K<4;++K)
            {
                const double Y=J*(90+K*3.);
                Block({-31,Y,Z+1.47},1.8,2.2,11,.28,0x302D2B);
                Block({-31.3,Y,Z+1.47},1.1,1.2,1,.12,K==1?0xC88834:0x55575B);
            }
        }
    }
    // One folded shell: continuous top across both instruments, swept rear
    // shoulder, and a tapered return around the recessed five-drum opening.
    void Machine()
    {
        bFascia=true;
        constexpr uint32 Enamel=0x304849,Shadow=0x10191B,Inlay=0x966636;
        auto Ring=[this](double U,double V,double W,double H,double X,double R)
        {
            Loop A=Rect(0,0,0,W*SlatroBench::Cm,H*SlatroBench::Cm,R);
            for(auto& Q:A) Q=P(U+Q.Y/SlatroBench::Cm,V-Q.Z/SlatroBench::Cm,X);
            return A;
        };
        auto Shell=[this](double X,double In)
        {
            return Loop{
                P(86+In,4+In,X),P(1690-In,4+In,X),
                P(1754-In,73+In,X),P(1754-In,958-In,X),
                P(1706-In,1012-In,X),P(61+In,1012-In,X),
                P(12+In,967-In,X),P(12+In,79+In,X)};
        };
        auto Front=Shell(-1,16), Rim=Shell(0,0), Step=Shell(2.7,0), Rear=Step;
        for(auto& Pt:Rear) Pt+=FVector(49,1.25,-.68);
        Band(Rear,Step,0x3C5352,.76,.52);
        Band(Step,Rim,0x243535,.98,.35);
        Band(Rim,Front,0x627370,1.02,.8);
        auto Hood=Ring(1144,634,1192,441,-1,1.74);
        auto Bead=Ring(1144,634,1167,420,-3.2,1.25);
        auto Lip=Ring(1144,634,1158,413,-3.17,1.18);
        auto Reveal=Ring(1144,634,1119,388,1.18,.72);
        Band(Front,Hood,Enamel,.93,.1);
        Band(Hood,Bead,0x53625D,.95,.84);
        Band(Bead,Lip,Inlay,1.18,.2);
        Band(Lip,Reveal,0x201F1C,.9,.7);
        Band(Reveal,Ring(1144,634,1129,439,9,.6),0x110F10,.7);
        Brick(1144,634,1181,480,55,3,.76,Shadow);
        for(int I=1;I<5;I++)
        {
            Brick(584+224*I,634,14,388,-.42,1.65,.21,0x201F20);
            Brick(583+224*I,634,4,373,-.49,.3,.08,0x716149);
        }
        // Ribbed side casting. Stations at both ends of the same shaft.
        for(int I=0;I<9;++I)
        {
            const auto A=P(1755,196+18*I,2.7);
            Tube(A+FVector(6,0,0),A+FVector(34,-.32,-1.9),.40,Shadow);
        }
        for(double Y:{155.,777.})
        {
            const FVector End=P(1755,Y,2.7);
            Tube(End,End+FVector(48,-.56,-3.3),.63,0x566661);
        }
        // Shared eyebrow and rack. No independent floating score box.
        Brick(938,118,1804,18,-4.1,7,.34,Shadow);
        Brick(945,59,1819,103,-5,10,1.26,Enamel,2.2);
        Brick(269,64,406,79,-5.5,1.8,.51,0x162526,1.);
        for(int I=0;I<4;++I)
            Brick(622+345*I,66,311,68,-6,3,.53,0x131E1D);
        Brick(269,475,468,703,-1.98,6,.96,0x1A2A2E,1.85);
        Brick(268,202,421,128,-2.87,1.6,.66,0x263939);
        Brick(515,480,14,692,-3.2,7,.39,0x72817C);
        Brick(1190,235,1316,205,-3.4,9,.82,0x162223);
        Brick(1190,330,1320,27,-5.23,5,.52,0x51605C);
        Brick(1190,147,1320,26,-5.42,6,.58,0x71807B);
        Brick(1144,350,1188,13,-2.39,5,.38,Shadow);
        Brick(1144,387,1195,63,-2.42,4,.82,0x39534F);
        for (int I=0;I<5;++I)
            Brick(SlatroCabinet::Reel(I),390,183,52,-3.51,5,.68,Shadow);

        // Thick returned work deck with a continuous sloping face across the
        // score and reel modules. The rear edge is tucked below the gate.
        auto Apron=[this](double L,double R,double T,double D,double Rise)
        {
            auto Q=[&](double A,double V){return P(A,V,SlatroBench::Ramp(V)+Rise);};
            return Loop{Q(L+20,T),Q(R-20,T),Q(R,T+18),Q(R,D-28),
                Q(R-31,D),Q(L+31,D),Q(L,D-28),Q(L,T+18)};
        };
        auto DeckFace=Apron(22,1891,844,1025,0), Bevel=Apron(9,1904,833,1041,1.24);
        auto Base=Bevel;
        for(auto& Q:Base) Q+=FVector(5.1,0,-4.05);
        Band(Base,Bevel,0x263331,1,.45);
        Band(Bevel,DeckFace,0x687C74,1,.73);
        Face(DeckFace,0x3B5352,1,.38);
        // Three instrument plinths bridge the inclined casting. The lower
        // readouts and the archive meter land on one flush front plane.
        Brick(274,911,428,189,-16.7,16.8,.52,0x213135);
        Brick(1144,874,1156,69,-8.2,6.7,.44,0x263A3B);
        Brick(1190,975,1334,83,-16.7,9.2,.49,0x213135);
        // Front kickstrip and endcaps close the wedge at both sides.
        Brick(956,1056,1826,44,-13,46,.94,0x1E2929);
        Brick(961,1034,1784,8,-14.5,4,.17,Inlay);
        for(int Side:{-1,1})
        {
            const double X=Side<0?41:1880;
            auto A=P(X,849,-3.),D=P(X,1016,-17.);
            Tube(A,D,1.35,0x536663);
            Tube(A+FVector(.1,0,.9),D+FVector(.1,0,.9),.31,0x85938C);
            const auto Toe=P(Side<0?207:1650,1071,-12.);
            const double Floor=SlatroBench::At(960,1101,-8).Z+.44;
            Block({Toe.X,Toe.Y,(Toe.Z+Floor)*.5},17,Toe.Z-Floor,14,.55,Shadow);
        }
        for(int J=0;J<5;++J)
        {
            const double X=SlatroCabinet::Reel(J);
            Tube(P(X-80,850,-5),P(X+80,850,-5),.63,0x182422);
        }
        // Bolted worm-drive housing on the visible right cheek.
        const auto HubPos=P(1810,634,-5);
        // Stepped return from the dispenser to the bearing. It also
        // keeps the stalk legible against the wiring behind the desk.
        Brick(1807,470,128,306,3.1,14,.72,0x253536,1.6);
        Brick(1808,627,149,245,1,17,1.28,0x2E3F3E,2.8);
        Brick(1807,624,128,224,-.92,6,.61,0x192120,1.9);
        Tube(HubPos+FVector(10,-8,0),HubPos,3.14,0x57605F);
        auto Axis=FRotationMatrix::MakeFromZ(SlatroBench::Eye-HubPos).Rotator();
        Turned({{5.6,-7},{5.74,-5},{5.31,-3},{5.3,-1.2},{4.6,-.48}},0xAF8352,Axis,HubPos);
        Turned({{3.93,-1},{3.57,-.12},{2.48,.76}},Shadow,Axis,HubPos);
        for (int I:{-1,1})
            Turned({{1.,0},{.74,1}},0xACA288,Axis,P(1810,630+I*85,-2));
    }
};
}

void BakeSlatroFascia(UMaterial* Finish)
{
    FFoundry Shell;
    Shell.Machine();
    Shell.Bake("Press",Finish);

    // A long payout key needs a narrower end bevel than a square switch.
    // Give the skirt and face separate sections so the corners do not fan
    // out across the inscription when the key is stretched to a wide slot.
    FForm Paddle;
    Paddle.Block({0,0,0},12,10,1.1,.12,0x1C2726);
    Paddle.Block({-.23,0,0},11.80,9.34,.39,.09,0x474D46);
    const auto Skirt=FForm::Rect(-.31,0,-.08,11.62,9.06,.19);
    const auto Edge=FForm::Rect(-.71,0,.32,11.62,8.53,.18);
    const auto Face=FForm::Rect(-.94,0,.32,11.43,7.66,.13);
    Paddle.Band(Skirt,Edge,0x929D99,.77,.32);
    Paddle.Band(Edge,Face,0xE7EBE6,.98,.53);
    Paddle.Face(Face,0xFFFFFF,1.,.15);
    Paddle.Block({-1.02,0,3.63},10.84,.26,.13,.035,0xFFF2DA);
    Paddle.Bake("Paddle",Finish);
}

void BakeSlatroBench(UMaterial* Finish)
{
    FFoundry Shop;
    Shop.Room();
    Shop.Bake("Workshop",Finish);
    BakeSlatroFascia(Finish);

    // Packed hardware kit. Every control has a local front-centre pivot.
    FFoundry Terminal;
    Terminal.Monitor();
    Terminal.Bake("Monitor",Finish);
    // Steel service bed with end clamps, support legs and isolated sockets.
    FForm Table;
    Table.Block({1.8,0,-.11},12.25,10.51,14,.26,0x162321,.43);
    Table.Block({.5,0,.02},12.20,10.25,2,.16,0x536762);
    Table.Block({0,0,0},11.98,10,1,.11,0x233533);
    for (int Side:{-1,1})
    {
        Table.Block({-.08,5.98*Side,0},.23,9.91,3,.056,0x927344);
        Table.Block({-.10,5.97*Side,3.59},.31,2.15,4,.08,0x324341);
        Table.Block({-.10,5.97*Side,-3.59},.31,2.15,4,.08,0x324341);
        Table.Block({.5,3.67*Side,-5.41},1.5,.69,5,.12,0x212726);
    }
    Table.Bake("Switchboard",Finish);

    FForm Wheel;
    Wheel.Cog();
    const auto Out=FRotator(90,0,0);
    Wheel.Turned({{1.55,.55},{1.4,.73},{.92,.81}},0xCFB783,Out);
    Wheel.Turned({{.85,.83},{.82,.92}},0x342C24,Out);
    Wheel.Turned({{.51,.94},{.38,1.12}},0xD5D8BD,Out);
    Wheel.Bake("DriveWheel",Finish);
    FForm Socket;
    Socket.Turned({{5.0,-.43},{4.71,.34},{4.23,.48}},0xA79C84,Out);
    Socket.Turned({{4.07,.49},{3.88,.53}},0x171D1D,Out);
    Socket.Turned({{1.44,.56},{1.06,1.8}},0x807A64,Out);
    Socket.Bake("Socket",Finish);

    FForm Dial;
    Dial.Block({0,0,0},12,10,2.15,.51,0x797C6C,1.8);
    Dial.Block({-.37,0,0},11.35,9.24,.59,.24,0x151C1B,1.37);
    for(int J=-6;J<=6;++J)
    {
        const double A=J*.177;
        const auto V=FVector(-.76,FMath::Sin(A)*5,-2.44+5*FMath::Cos(A));
        Dial.Block(V,.22,J%3?.73:1.18,.18,.033,J>4?0xEF7958:0xEBDDB9);
    }
    Dial.Turned({{.77,0},{.63,1.1}},0x9D8254,Out,{0,0,-2.44});
    Dial.Bake("Dial",Finish);

    FForm Relay;
    Relay.Block({.35,0,0},12,10,2.1,.35,0x5F5145);
    Relay.Block({-.28,0,.14},11.67,9.62,1.5,.32,0x94A5A4,1.15);
    Relay.Block({-.51,0,.16},10.84,8.41,.57,.16,0x394647);
    for (int I=0;I<4;++I) Relay.Block({-.59,-1.68+I*1.12,4.49},.76,.43,.18,.055,0xFFCC81);
    Relay.Bake("Relay",Finish);

    FForm Roll;
    Roll.Block({.28,0,0},12,10,1.91,.46,0x242F31);
    // Porcelain selector with a curved face between two hard stops.
    for(int I=-4;I<4;++I)
    {
        auto Pt=[](int T,double U) { const double A=T*.25; return FVector(-1.44*FMath::Cos(A),U,5.15*FMath::Sin(A)); };
        Roll.Face({Pt(I,-5.31),Pt(I,5.31),Pt(I+1,5.31),Pt(I+1,-5.31)},0xFFFAE4,1.-.042*I*I);
    }
    for(int Side:{-1,1}) Roll.Block({-.96,5.52*Side,0},.51,9.,1.54,.16,0xA88C62);
    Roll.Bake("Roll",Finish);

    FForm Plinth;
    Plinth.Block({0,0,0},12,10,2.8,.33,0xCECECE,.48);
    Plinth.Block({-.1,0,0},11.72,9.75,.36,.1,0x777777,.28);
    Plinth.Bake("Plinth",Finish);

    FForm Glass;
    Glass.Block({0,0,0},12,10,1.6,.23,0x797975,.32);
    Glass.Block({-.14,0,0},11.55,9.36,.3,.071,0x2F383D,.22);
    Glass.Bake("Scope",Finish);

    FForm Key;
    Key.Block({1.23,0,-.37},12,9.45,1.58,.3,0x282628);
    Key.Block({0,0,.39},11.81,8.76,1.38,.46,0xFAFAFA,.75);
    Key.Bake("Switch",Finish);

    FForm Slot;
    Slot.Block({0,0,0},12,10,2.1,.43,0x414748,.67);
    Slot.Block({-.21,0,0},11.09,9.19,.37,.14,0x0C1216,.42);
    Slot.Block({-.38,0,-3.84},7,1.2,.35,.13,0x55432D);
    for(int I=0;I<7;I++) Slot.Block({-.45,(I-3)*.83,-3.8},.43,.92,.16,.05,0xCB9952);
    for(int Side:{-1,1})
    {
        Slot.Block({-1.05,5.60*Side,0},.65,9.57,2.28,.14,0x696F66);
        Slot.Block({-1.22,5.6*Side,-3.86},.72,1.39,2,.12,0x97714A);
    }
    Slot.Bake("Receiver",Finish);

    FForm Module;
    Module.Block({.85,0,-.41},11.88,9.84,3.52,.32,0x141E22,.82);
    Module.Block({0,0,.16},11.46,9.22,2.62,.37,0x84938D,.77);
    Module.Block({-.3,0,.11},10.79,8.73,.62,.18,0x263539,.59);
    Module.Block({-.51,0,1.12},9.52,4.78,.38,.12,0xF3E2B9,.35);
    for(int I=-2;I<=2;++I) Module.Block({.28,I*.98,4.97},.52,.63,2.28,.13,0xC4B481);
    for(int S:{-1,1}) Module.Block({-.64,S*5.14,-.23},.39,6.84,1.4,.08,0xB2A080);
    Module.Bake("Pack",Finish);

    FForm Lamp;
    Lamp.Block({0,0,0},12,10,.7,.19,0xFFFFFF);
    Lamp.Bake("Needle",Finish);

    FForm Ball;
    Ball.Turned({{1.22,-4.22},{2.35,-3.67},{3.34,-2.28},{3.85,-.61},{3.84,1.04},
        {3.33,2.37},{2.28,3.47},{1.02,3.97}},0xEA3B24);
    Ball.Turned({{1.2,-5.26},{1.61,-4.42},{1.41,-3.88}},0xA77A42);
    Ball.Bake("Knob",Finish);
}
