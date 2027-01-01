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
// The drawing controls front-face registration only. Each extrusion continues
// along the real cabinet depth axis, including the partly visible right cheek.
struct FFoundry : FForm
{
    using FPoint=FVector;
    static FPoint P(double U,double V,double X) { return SlatroBench::At(U,V,X); }
    void Brick(double U,double V,double W,double H,double X,double D,double Bevel,uint32 Paint,double Cut=0.)
    {
        const double Step=SlatroBench::Cm;
        const double C=FMath::Max(Cut,Bevel*1.8);
        auto Section=[&](double Z,double Shrink)
        {
            Loop Points=Rect(0,0,0,W*Step-2*Shrink,H*Step-2*Shrink,C-Shrink*.65);
            for (auto& L:Points) L=P(U+L.Y/Step,V-L.Z/Step,X)+FVector(Z,0,0);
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
        for(int J=0;J<6;++J)
        {
            Brick(3,190+J*79,425,72,70,4,.63,0x485050);
            for(int K=0;K<6;++K)
            {
                Brick(-161+K*62,188+J*79,43,46,69,2,.43,0x1A2425);
                Brick(-161+K*62,182+J*79,36,18,68,2,.23,(K+J)%7?0x575C51:0xDE9446);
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
        const double Z=P(960,1077,0).Z;
        Block({-43,0,Z-3.4},286,6.8,152,1.1,0x745039);
        for(int I=0;I<8;I++)
        {
            double X=-41+I*17.5;
            Block({X,0,Z-.12},282,.67,17.31,.09,I%2?0x785641:0x604938);
        }
        for(int I=0;I<5;I++)
        {
            const uint32 Colors[]={0x604C37,0x57422C,0x453626,0x332516,0x231515};
            Block({-23.+I*3,-3,Z+.21+I*.03},202-6*I, .21,87,.05,Colors[I]);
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
    void Machine()
    {
        constexpr uint32 Iron=0x435052,Seam=0x171C1C,Paint=0x436563,Trim=0x95623C;
        // A continuous cast hood, stepped to the aperture. Back edges enter
        // the real space behind the 12-facet drum, never the read window.
        auto Ring=[](double U,double V,double W,double H,double X,double R)
        {
            Loop A=Rect(0,0,0,W*SlatroBench::Cm,H*SlatroBench::Cm,R);
            for(auto& Q:A) Q=P(U+Q.Y/SlatroBench::Cm,V-Q.Z/SlatroBench::Cm,X);
            return A;
        };
        auto Outer=Ring(1134,574,1220,915,0,3.6);
        Loop Rear=Outer;
        for (auto& Pt:Rear) Pt.X+=63;
        auto Edge=Ring(1134,574,1188,883,-1.36,2.63);
        auto Mouth=Ring(1144,634,1164,423,-1.36,1.55);
        auto Return=Ring(1144,634,1132,399,-.94,.95);
        auto Lining=Ring(1144,634,1117,388,1.07,.62);
        auto Back=Ring(1144,634,1160,466,18,1.25);
        Band(Rear,Outer,Iron,.75,.29);
        Band(Outer,Edge,Paint,1,.72);
        Band(Edge,Mouth,0x33484A,.96,.08);
        Band(Mouth,Return,Trim,.98,.86);
        Band(Return,Lining,0x232421,.91,.63);
        Band(Lining,Back,0x100E0F);
        Brick(1144,634,1164,472,61,3,.76,0x0C1013);
        for (int I=1;I<5;++I)
            Brick(584+224*I,634,12,390,.98,1.75,.16,0x433B32);
        // Sloping top hood, cap ridge and two rubber end guards.
        Brick(1137,136,1218,43,-2.4,54,.85,0x5A716C);
        Brick(906,86,1591,99,1,16,1.2,0x313936);
        for (int I=0;I<16;++I)
        {
            const auto A=P(826+18*I,114,0)+FVector(35,0,0);
            Block(A, .76, .54, 11, .12,0x192324);
        }
        for (int S:{-1,1})
        {
            Brick(1130+S*464,1049,126,54,-1,21,.9,0x373937);
            Brick(1130+S*464,1073,151,16,-1.5,22,.26,0x161919);
        }
        for(int J:{-1,1})
        {
            Brick(1135+J*590,316,34,398,-2,47,.72,Seam);
            Brick(1135+J*590,320,18,362,-2.65,1,.27,Trim);
        }
        for(int K=0;K<13;++K)
        {
            const FVector F=P(1745,350+K*21,0);
            Block(F+FVector(12,0,0),.94,.88,27,.16,0x101719);
        }
        // Independent instrument head with rubber boot and lower feet.
        Brick(271,577,460,908,-2,38,1.38,0x545651,2.8);
        Brick(272,577,446,886,-3.1,4,.66,0x363B3A);
        Brick(268,1042,371,40,1,23,.62,Seam);
        Brick(1144,1040,1057,54,1,40,1,Seam);
        Brick(1142,1031,1084,23,.1,3,.47,Trim);
        // Extended lower deck and hooded upper bank.
        Brick(1140,884,1220,81,-6,12,.98,Iron);
        Brick(1198,978,1359,118,-11,22,1.21,0x526765);
        Brick(1198,1023,1320,16,-11.1,3,.23,Seam);
        Brick(1140,386,1207,76,-3.2,5,.91,0x536562);
        Brick(1204,234,1345,188,-4.5,13,1.2,0x615B4F);
        Brick(1130,337,1162,20,-4.4,5,.36,Seam);
        for (int J=0;J<5;++J)
        {
            for(int K=-2;K<=2;++K)
                Brick(SlatroCabinet::Reel(J)+K*16,340,9,14,-4.58,.5,.17,K==0?Trim:Iron);
        }
        // Bearing, double retaining ring, axle running through the right cheek.
        const auto HubPos=P(1810,634,-5);
        // Keep the inboard end behind the right cheek, outside column 5.
        Tube(HubPos+FVector(6,-8,0),HubPos,3.14,0x57605F);
        for (int J=0;J<7;++J)
            Brick(1770+J*12,645,5,98,5.3,.4,.11,0x202323);
        Turned({{5.57,-9},{5.71,-6},{5.23,-4.6},{5.23,-1.12},{4.51,-.44}},0x8E794F,SlatroBench::View+FRotator(90,0,0),HubPos);
        Turned({{3.93,-1},{3.57,-.12},{2.48,.76}},Seam,SlatroBench::View+FRotator(90,0,0),HubPos);
    }
};
}

void BakeSlatroBench(UMaterial* Finish)
{
    FFoundry Shop;
    Shop.Room();
    Shop.Bake("Workshop",Finish);
    FFoundry Shell;
    Shell.Machine();
    Shell.Bake("Press",Finish);

    // Packed hardware kit. Every control has a local front-centre pivot.
    FFoundry Terminal;
    Terminal.Monitor();
    Terminal.Bake("Monitor",Finish);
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
    Slot.Bake("Receiver",Finish);

    FForm Module;
    Module.Block({0,0,0},12,10,3.78,.42,0x687477,1);
    Module.Block({-.14,0,0},11.28,9.04,.55,.11,0x1F2C33,.53);
    for(int I=-2;I<=2;++I) Module.Block({-.43,I*.98,4.62},.49,.49,.66,.12,0xD4C08E);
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
