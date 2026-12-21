#include "SlatroHUDWidget.h"
#include "SlatroRunSaveGame.h"
#include "SlotDrumActor.h"
#include "SlatroAudioFXSubsystem.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"

namespace SlatroArt
{
using Phase=ESlatroGamePhase;
constexpr uint32 Ink=0x080F17, Slate=0x24313D, Well=0x111D28, Steel=0x425464, Pearl=0xFFF3D9, Muted=0xCFDDE3,
    Gold=0xFFBD52, Blue=0x63CFF9, Red=0xFF705C, Mint=0x69E7CB, Violet=0xCEB0FF, Snow=0xFFFFFF,
    Edge=0x647887, Deck=0x192631, Brass=0xAC7335;
// Preserve the drum render target's aspect ratio. Art, controls and FX use the same centres.
constexpr float ReelLeft=584, Pitch=224, ReelWidth=Pitch*5, ReelHeight=ReelWidth*437/1260;
constexpr float AxisY=634, ReelTop=AxisY-ReelHeight*.5f;
constexpr float LineTop=ReelTop+ReelHeight*(133.f/437), LineBottom=ReelTop+ReelHeight*(298.f/437);
constexpr float ReelCenter(int i) { return ReelLeft+Pitch*(i+.5f); }

FLinearColor RGB(uint32 C,float A=1)
{
    FLinearColor L=FLinearColor::FromSRGBColor(FColor((C>>16)&255,(C>>8)&255,C&255));
    L.A=A;
    return L;
}
FString N(int64 V)
{
    FString S=LexToString(V);
    for (int i=S.Len()-3;i>0;i-=3) S.InsertAt(i,TEXT(","));
    return S;
}
FString Dollars(int V) {return TEXT("$")+N(V);}
FString Scientific(double Value,int32 Precision=2)
{
    const FString Form=Precision==2?FString::Printf(TEXT("%.2e"),Value):FString::Printf(TEXT("%.16e"),Value);
    FString Base,Exp;
    if(!Form.Split(TEXT("e"),&Base,&Exp)) return Form;
    if(Precision!=2)
    {
        while(Base.EndsWith(TEXT("0"))) Base.LeftChopInline(1);
        Base.RemoveFromEnd(TEXT("."));
    }
    return Base+TEXT("e")+LexToString(FCString::Atoi(*Exp));
}
FString Factor(double V)
{
    if(V>=1.e12) return Scientific(V);
    return FString::SanitizeFloat(FMath::RoundToDouble(V*100.)/100.,0);
}
FString ExactScore(double Value)
{
    return Value>=1.e12?Scientific(Value,16):N(int64(Value));
}
FString ShortScore(double Value)
{
    if(Value>=1.e12) return Scientific(Value);
    if(Value<10000000.) return N(int64(Value));
    const double Divisor=Value>=1.e8?1.e8:1.e4;
    const double Scaled=FMath::FloorToDouble(Value/Divisor*100.)/100.;
    return FString::SanitizeFloat(Scaled,0)+(Divisor==1.e8?TEXT("억"):TEXT("만"));
}
FString ShortFactor(double Value)
{
    return Value>=10000000.?ShortScore(Value):Factor(Value);
}
// The supplied fonts map precomposed syllables and compatibility letters.
// Compose modern L + V [+ T] runs before measuring. Preserve the underlying game text.
static FString DisplayHangul(const FString& Source)
{
    static constexpr TCHAR Initial[]=TEXT("ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ");
    static constexpr TCHAR Final[]=TEXT("ㄱㄲㄳㄴㄵㄶㄷㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅄㅅㅆㅇㅈㅊㅋㅌㅍㅎ");
    FString Result;
    Result.Reserve(Source.Len());
    for(int i=0;i<Source.Len();++i)
    {
        int Ch=Source[i];
        if(Ch>=0x1100 && Ch<=0x1112)
        {
            const int V=i+1<Source.Len()?int(Source[i+1])-0x1161:-1;
            if(V>=0 && V<21) { Ch=0xAC00+((Ch-0x1100)*21+V)*28; ++i; }
            else Ch=Initial[Ch-0x1100];
        }
        else if(Ch>=0x1161 && Ch<=0x1175) Ch=0x314F+(Ch-0x1161);
        else if(Ch>=0x11A8 && Ch<=0x11C2) Ch=Final[Ch-0x11A8];
        if(Ch>=0xAC00 && Ch<=0xD7A3 && (Ch-0xAC00)%28==0 && i+1<Source.Len())
        {
            const int T=int(Source[i+1])-0x11A7;
            if(T>0 && T<28) { Ch+=T; ++i; }
        }
        Result.AppendChar(TCHAR(Ch));
    }
    return Result;
}
static bool HasJamo(const FString& S)
{
    for(const TCHAR Ch:S) if(Ch>=0x1100 && Ch<=0x11FF) return true;
    return false;
}
struct FTable
{
    const USlatroHUDWidget& U;
    USlatroGameSubsystem& G;
    FGeometry Canvas;
    FSlateWindowElementList& Out;
    int32 Z;
    TSharedRef<FSlateFontMeasure> Measure=FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    const FSlateBrush* White=FCoreStyle::Get().GetBrush("WhiteBrush");

    FPaintGeometry Place(float x,float y,float w,float h) const
    {
        return Canvas.ToPaintGeometry(FVector2f(w,h),FSlateLayoutTransform(FVector2f(x,y)));
    }
    void Box(float x,float y,float w,float h,uint32 c,float rad=0,float a=1)
    {
        if (w<=0 || h<=0 || a<=0) return;
        if (rad>0)
        {
            FSlateRoundedBoxBrush Brush(FLinearColor::White,rad);
            FSlateDrawElement::MakeBox(Out,Z++,Place(x,y,w,h),&Brush,ESlateDrawEffect::None,RGB(c,a));
        }
        else FSlateDrawElement::MakeBox(Out,Z++,Place(x,y,w,h),White,ESlateDrawEffect::None,RGB(c,a));
    }
    void Image(UObject* Obj,float x,float y,float w,float h,bool Opaque=false,float Opacity=1.f)
    {
        if (!Obj || Opacity<=0) return;
        FSlateBrush Brush;
        Brush.SetResourceObject(Obj);
        Brush.DrawAs=ESlateBrushDrawType::Image;
        FSlateDrawElement::MakeBox(Out,Z++,Place(x,y,w,h),&Brush,Opaque?ESlateDrawEffect::IgnoreTextureAlpha:ESlateDrawEffect::None,FLinearColor(1,1,1,Opacity));
    }
    void Icon(FName Id,float x,float y,float size)
    {
        if (Id=="T_Ticket_golden_lever")
        {
            // The boost ticket is a miniature of the installed pull handle.
            const float cx=x+size*.5f, s=size/128.f;
            Box(cx-36*s,y+87*s,72*s,22*s,Ink,6*s);
            Box(cx-30*s,y+92*s,60*s,11*s,Brass,3*s);
            Box(cx-14*s,y+39*s,28*s,59*s,Ink,5*s);
            Box(cx-8*s,y+44*s,16*s,49*s,Gold,3*s);
            Box(cx-6*s,y+44*s,5*s,49*s,Pearl,2*s);
            Grip(cx,y+41*s,s,true,true);
            return;
        }
        Image(G.Textures.FindRef(Id),x,y,size,size);
    }
    enum class ETypeFace { Body, Bold, Logo };
    FSlateFontInfo FontFor(ETypeFace Style,float Pt) const
    {
        return U.InterfaceStyle(Pt,Style!=ETypeFace::Body);
    }
    void Text(const FString& Input,float x,float y,float w,float h,float Pt,uint32 c=Pearl,ETypeFace Style=ETypeFace::Body,int align=0)
    {
        if (Input.IsEmpty()) return;
        FString Composed;
        const FString& S=HasJamo(Input)?(Composed=DisplayHangul(Input)):Input;
        if(Style==ETypeFace::Body) Pt=FMath::Max(Pt,18.f);
        FSlateFontInfo Font=FontFor(Style,Pt);
        if(S.Len()>=13 && !S.Contains(TEXT(" ")) && FChar::IsDigit(S[0])) Font.LetterSpacing=-75;
        FVector2f Size=Measure->Measure(S,Font);
        if (Size.X>w || Size.Y>h+3)
        {
            Font.Size=FMath::Max(1.f,FMath::FloorToFloat(Pt*FMath::Min(w/FMath::Max(1.f,Size.X),(h+3)/FMath::Max(1.f,Size.Y))));
            Size=Measure->Measure(S,Font);
            while(Size.X>w && Font.Size>1) { Font.Size-=1; Size=Measure->Measure(S,Font); }
        }
        float Left=x+(align<0 ? 0 : (align>0?w-Size.X:(w-Size.X)*.5f));
        FSlateDrawElement::MakeText(Out,Z++,Place(Left,y+(h-Size.Y)*.5f,Size.X,Size.Y),S,Font,ESlateDrawEffect::None,RGB(c));
    }
    // Break at word boundaries before shrinking text. Only shop previews are abbreviated.
    void Paragraph(FString S,float x,float y,float w,float h,int Pt,uint32 c,int Rows,int align=-1,bool Preview=false)
    {
        if(HasJamo(S)) S=DisplayHangul(S);
        Pt=FMath::Max(Pt,18);
        const auto Font=FontFor(ETypeFace::Body,Pt);
        auto Fits=[&](const FString& Line){return Measure->Measure(Line,Font).X<=w;};
        TArray<FString,TInlineAllocator<3>> Lines;
        while(!S.IsEmpty() && Lines.Num()+1<Rows && !Fits(S))
        {
            int lo=1, hi=S.Len();
            while(lo+1<hi)
            {
                const int mid=(lo+hi)/2;
                if(Fits(S.Left(mid))) lo=mid; else hi=mid;
            }
            int end=lo;
            while(end>0 && S[end]!=' ') --end;
            if(end==0) end=lo;
            Lines.Add(S.Left(end).TrimEnd());
            S=S.Mid(end).TrimStart();
        }
        if(Preview && !Fits(S))
        {
            do { S.LeftChopInline(1); } while(!S.IsEmpty() && !Fits(S+TEXT("…")));
            S=S.TrimEnd()+TEXT("…");
        }
        Lines.Add(S);
        const float Step=h/Rows;
        y+=(h-Step*Lines.Num())*.5f;
        for (const FString& Line:Lines)
        {
            Text(Line,x,y,w,Step,Pt,c,ETypeFace::Body,align);
            y+=Step;
        }
    }
    bool Hover(float x,float y,float w,float h) const
    {
        return U.Mouse.X>=x && U.Mouse.X<x+w && U.Mouse.Y>=y && U.Mouse.Y<y+h;
    }
    bool Hit(FName Id,int i,float x,float y,float w,float h)
    {
        if (!Id.IsNone()) U.Hits.Add({FSlateRect(x,y,x+w,y+h),Id,i});
        return Hover(x,y,w,h) && !Id.IsNone();
    }
    void Wash(float x,float y,float w,float h,uint32 a,uint32 b)
    {
        TArray<FSlateGradientStop> Stops;
        Stops.Emplace(FVector2f(0,0),RGB(a));
        Stops.Emplace(FVector2f(0,h),RGB(b));
        FSlateDrawElement::MakeGradient(Out,Z++,Place(x,y,w,h),MoveTemp(Stops),Orient_Horizontal);
    }
    void Panel(float x,float y,float w,float h,uint32 c=Slate,uint32 edge=Edge,float r=14)
    {
        Box(x-4,y-4,w+8,h+14,Ink,r+4);
        Box(x,y,w,h,edge,r);
        Box(x+3,y+4,w-6,h-7,c,r-2);
        Box(x+14,y+3,w-28,2,Snow,1,.24f);
        Box(x+10,y+h-7,w-20,4,Ink,2,.52f);
        Shade(x+5,y+8,w-10,FMath::Min(70.f,h*.48f),.14f);
    }
    void Inset(float x,float y,float w,float h,float r=9)
    {
        Box(x,y+3,w,h,Steel,r);
        Box(x,y,w,h,Ink,r);
        Box(x+3,y+4,w-6,h-7,Well,r-2);
        Shade(x+5,y+4,w-10,h*.4f,.67f);
    }
    void Bar(float x,float y,float w,float h,float skew,uint32 c)
    {
        TArray<FVector2f> V={FVector2f(x+w*.5f,y+h),FVector2f(x+w*.5f+skew,y)};
        FSlateDrawElement::MakeLines(Out,Z++,Canvas.ToPaintGeometry(),V,ESlateDrawEffect::None,RGB(c),true,w);
    }
    void Slits(float x,float y,int Count)
    {
        for(int i=0;i<Count;i++)
        {
            Box(x+11*i,y+2,6,21,Steel,3);
            Box(x+11*i,y,6,21,Ink,3);
        }
    }
    void Rim(float x,float y,float w,float h,uint32 c,float Thick)
    {
        Box(x,y,w,Thick,c); Box(x,y+h-Thick,w,Thick,c);
        Box(x,y,Thick,h,c); Box(x+w-Thick,y,Thick,h,c);
    }
    void Btn(FName Id,int i,const FString& Label,float x,float y,float w,float h,uint32 c=Steel,uint32 fg=Pearl,float Size=20)
    {
        const bool Enabled=!Id.IsNone();
        const bool Hot=Hit(Id,i,x,y,w,h+5);
        const float Rise=Hot && !U.bReducedMotion?2.f:0.f;
        const float R=h>55?9.f:7.f;
        Box(x-3,y-3,w+6,h+10,Ink,R+3);
        if(!Enabled)
        {
            Box(x,y,w,h+3,Deck,R);
            Box(x+6,y+h*.25f,4,h*.5f,Steel,2);
            Box(x+w-10,y+h*.25f,4,h*.5f,Steel,2);
        }
        else
        {
            Box(x,y+5,w,h,c,R);
            Box(x,y+5,w,h,Ink,R,.52f);
            Box(x,y-Rise,w,h,c,R);
            Box(x+4,y+1-Rise,w-8,3,Snow,1.5f,.29f);
            Shade(x+4,y+h*.58f-Rise,w-8,h*.42f,.13f,true);
            if (Hot)
            {
                Box(x,y-Rise,w,h,Snow,R,.13f);
                Box(x+9,y+h-5-Rise,w-18,4,Pearl,2);
            }
        }
        if (Label==TEXT(">") || Label==TEXT("<"))
            Chevron(x+w*.5f,y+h*.5f-Rise,Label[0]=='>'?1:-1,0,Enabled?fg:Muted,11,5);
        else if (Id=="next")
        {
            Text(Label,x+7,y-Rise,w-46,h,FMath::Max(Size,20.f),fg,ETypeFace::Bold);
            Chevron(x+w-48,y+h*.5f-Rise,1,0,fg,13,6);
        }
        else Text(Label,x+7,y-Rise,w-14,h,FMath::Max(Size,20.f),Enabled?fg:Muted,ETypeFace::Bold);
    }
    void Bolt(float x,float y)
    {
        Box(x-7,y-7,14,15,Ink,7);
        Box(x-5,y-6,10,10,0x93A5AA,5);
        Box(x-4,y-2,8,2,0x445565);
    }
    // An open, die-cut arrow. The unit vector points towards the tip.
    void Chevron(float x,float y,float dx,float dy,uint32 c,float span,float stroke)
    {
        const FVector2f Mid(x,y), D(dx,dy), Across(-dy*span,dx*span);
        const FVector2f Tip=Mid+D*(span*.40f), Base=Mid-D*(span*.40f);
        TArray<FVector2f> V={Base-Across,Tip,Base+Across};
        FSlateDrawElement::MakeLines(Out,Z++,Canvas.ToPaintGeometry(),V,ESlateDrawEffect::None,RGB(c),true,stroke);
        // Slate's square stroke ends otherwise leave a notch at the joint.
        Box(Tip.X-stroke*.5f,Tip.Y-stroke*.5f,stroke,stroke,c,stroke*.45f);
    }
    void Grip(float x,float y,float s,bool Lit,bool Gilded=false);
    void Lever(bool Ready);
    void NudgeKey(int r,bool Up,bool Enabled);
    void Meter(double Score)
    {
        if (Score>=1.e7 || Score<0) {Text(ShortScore(Score),94,338,361,79,44,Mint,ETypeFace::Bold,1);return;}
        const FString Digits=LexToString(int64(Score));
        // Seven-segment display, right-justified with dim unlit positions.
        const int32 Count=FMath::Max(7,Digits.Len());
        const float S=FMath::Min(1.f,357.f/(Count*48.f+((Count-1)/3)*9.f));
        static constexpr uint8 Masks[]={63,6,91,79,102,109,125,7,127,111};
        for (int i=0;i<Count;++i)
        {
            const bool On=i<Digits.Len();
            const int32 Mask=On?Masks[Digits[Digits.Len()-i-1]-'0']:0;
            const float X=454-(39+i*48+9*(i/3))*S;
            const float Y=379-33*S;
            if(i && i%3==0 && On) Box(X+44*S,Y+57*S,7*S,9*S,Mint,2);
            auto Segment=[&](int b,float x,float y,float w,float h)
            {
                const bool Lit=(Mask&(1<<b))!=0;
                Box(X+x*S,Y+y*S,w*S,h*S,Lit?0x89FFE1:0x29424B,2*S,Lit?1.f:.26f);
            };
            Segment(0,5,0,29,7); Segment(1,32,5,7,26); Segment(2,32,35,7,26);
            Segment(3,5,59,29,7); Segment(4,0,35,7,26); Segment(5,0,5,7,26);
            Segment(6,5,29.5f,29,7);
        }
    }
    void Header();
    void Score();
    void ScoreDetails(bool Pinned);
    void Tray(bool Service=false);
    void Machine();
    void Hub();
    void MainMenu();
    void SettingsModal();
    void Scanlines();
    void Dialog();
    void Effects();
    FString AbilityText(const FJokerAbilityInstance& A) const;
    void PartTip();
    void Card(const FJokerCardInstance& J,float x,float y,float w,int Idx);
    void Shade(float x,float y,float w,float h,float alpha,bool Invert=false)
    {
        TArray<FSlateGradientStop> Stops;
        Stops.Emplace(FVector2f(0,0),RGB(Ink,Invert?0.f:alpha));
        Stops.Emplace(FVector2f(0,h),RGB(Ink,Invert?alpha:0.f));
        FSlateDrawElement::MakeGradient(Out,Z++,Place(x,y,w,h),MoveTemp(Stops),Orient_Horizontal);
    }
};

void FTable::Header()
{
    // Stamped nameplate and the service controls share the cabinet's top rail.
    Box(25,15,1869,1040,Ink,32,.42f);
    Box(30,14,1859,1030,Ink,30);
    Box(34,16,1851,1018,Edge,25);
    Box(38,22,1843,1007,Deck,22);
    Wash(51,27,1818,88,0x394C5C,0x253442);
    Box(45,114,1828,7,Ink,3);
    Box(46,122,1826,2,Steel);
    Bolt(61,70); Bolt(1858,70);
    for(int j=0;j<3;++j) Bar(88+21*j,48,15,45,15,j==0?Red:j==1?Gold:Mint);
    Text("SLATRO",174,25,271,96,46,Ink,ETypeFace::Logo,-1);
    Text("SLATRO",174,21,271,96,46,Pearl,ETypeFace::Logo,-1);
    Box(474,51,57,36,Ink,5);
    Text("V8",474,50,57,36,18,Gold,ETypeFace::Logo);
    Btn("stats",0,TEXT("플레이 분석"),560,42,168,54,Steel,Pearl,17);
    Btn("hands",0,TEXT("족보표"),741,42,119,54,Steel,Pearl,17);
    Btn("reels",0,TEXT("릴 구성"),873,42,125,54,Steel,Pearl,17);
    Btn("help",0,TEXT("조작법"),1011,42,120,54,Steel,Pearl,17);
    Btn("speed",0,FString::Printf(TEXT("속도 %d×"),int(G.Speed)),1144,42,133,54,0x25505A,Mint,17);
    Btn("sound",0,U.FX->bMuted?TEXT("소리 OFF"):TEXT("소리 ON"),1290,42,137,54,Steel,Pearl,17);
    Btn("motion",0,U.bReducedMotion?TEXT("모션 감소"):TEXT("모션 기본"),1440,42,143,54,U.bReducedMotion?Gold:Steel,U.bReducedMotion?Ink:Pearl,17);
    Btn(G.Phase==Phase::Spinning || G.Phase==Phase::Scoring?NAME_None:FName("settings"),0,TEXT("설정"),1596,42,126,54,Steel,Pearl,17);
    Btn("menu",0,TEXT("메뉴"),1735,42,90,54,Slate,Pearl,17);
    // Connector rails are visible between subassemblies.
    for(int i=0;i<5;++i)
    {
        float x=ReelCenter(i);
        Box(x-35,321,70,39,Ink,4);
        for(int j=0;j<4;j++) Box(x-24+j*13,322,7,35,j?Steel:Brass);
    }
    Box(506,142,22,868,Ink,9);
    for(int i=0;i<5;i++)
    {
        Box(510,162+i*169,14,142,Steel,6);
        Box(513,166+i*169,4,134,Edge,2);
        Bolt(517,317+i*169);
    }
}

void FTable::Score()
{
    const bool Boss=G.Boss!=ESlatroBossGimmick::None;
    const uint32 Accent=Boss?Red:(G.Ante>3?Violet:Gold);
    Panel(55,141,439,874);
    Box(71,157,407,122,Ink,12);
    Box(75,161,399,114,Accent,9);
    Box(80,164,389,3,Pearl,1,.56f);
    Shade(78,232,393,42,.13f,true);
    Box(87,174,88,87,Ink,7);
    Text("ANTE",89,178,84,28,15,Accent,ETypeFace::Bold);
    Text(N(G.Ante),91,198,80,58,31,Pearl,ETypeFace::Bold);
    if(G.BlindName.Len()>11)
    {
        int Split=G.BlindName.Find(TEXT(" · "));
        if(Split<1)
        {
            Split=G.BlindName.Len()/2;
            for(int k=0;k<4;++k)
            {
                if(G.BlindName[Split-k]==' ') {Split-=k;break;}
                if(G.BlindName[Split+k]==' ') {Split+=k;break;}
            }
        }
        const int Skip=G.BlindName.Mid(Split,3)==TEXT(" · ")?3:0;
        Text(G.BlindName.Left(Split),190,163,269,27,20,Ink,ETypeFace::Bold,-1);
        Text(G.BlindName.Mid(Split+Skip).TrimStart(),190,188,269,27,20,Ink,ETypeFace::Bold,-1);
    }
    else Text(G.BlindName,190,167,269,48,28,Ink,ETypeFace::Bold,-1);
    Text(TEXT("통과 보상"),191,210,150,37,20,Ink,ETypeFace::Bold,-1);
    Text(FString(TEXT("+"))+Dollars(G.BlindReward),338,210,118,37,20,Ink,ETypeFace::Bold,1);
    for(int i=0;i<3;i++) Box(192+90*i,252,84,8,Ink,3,i<=G.BlindIndex%3?1.f:.24f);
    Inset(72,290,405,221);
    // Do not display 100% before the goal is reached.
    const bool Reached=G.RoundScore>=G.TargetScore;
    const double Percent=Reached?1.:FMath::Min(.99,double(G.RoundScore)/G.TargetScore);
    const bool SameLabel=!Reached && G.RoundScore>=10000000 && ShortScore(G.RoundScore)==ShortScore(G.TargetScore);
    const FString Status=SameLabel?ShortScore(G.TargetScore-G.RoundScore)+TEXT("점 남음"):N(int(100*Percent))+TEXT("%");
    Text(TEXT("현재 점수"),94,299,228,40,21,Pearl,ETypeFace::Bold,-1);
    Text(Status,234,300,220,38,20,Mint,ETypeFace::Bold,1);
    Meter(G.RoundScore);
    Box(95,422,359,2,Steel);
    Text(TEXT("목표"),94,429,84,41,21,Muted,ETypeFace::Bold,-1);
    Text(ShortScore(G.TargetScore),179,426,275,48,26,Gold,ETypeFace::Bold,1);
    Box(95,480,360,13,0x324653,4);
    if(Percent>0) Box(95,480,360*Percent,13,Mint,4);
    for(int i=1;i<12;i++) Box(94+i*30,480,3,13,Well);
    const bool Empty=G.Hand.IsNone();
    const FString Hand=Empty?(Boss?G.BossText:FString(TEXT("점수 계산"))):G.Combo(G.Hand).DisplayName;
    Box(76,539,55,3,Edge,1);
    Box(418,539,55,3,Edge,1);
    Text(Hand,132,515,284,50,Empty?20:24,Empty?Muted:Pearl,ETypeFace::Bold);
    for(int k=0;k<2;k++)
    {
        const float X=73+k*220;
        const uint32 C=k?0xFF9486:0x84DCFF;
        const float R=k?29.f:6.f;
        Box(X-3,568,189,128,Ink,R+3);
        Box(X,571,183,119,C,R);
        Box(X+3,574,177,113,k?0x4B2530:0x10354F,R-2);
        if(k)
        {
            Bar(X+37,590,6,19,18,C);
            Bar(X+55,590,6,19,-18,C);
        }
        else for(int n=0;n<3;n++) Box(X+42,589+n*8,24,5,C,2);
        Text(k?TEXT("배수"):TEXT("칩"),X+69,578,82,42,23,C,ETypeFace::Bold);
        const double Value=k?G.Display.Mult:G.Display.Chips;
        Text(Empty?TEXT("0"):ShortFactor(Value),X+8,614,167,67,40,Snow,ETypeFace::Bold);
    }
    Bar(263,622,5,18,18,Pearl);
    Bar(281,622,5,18,-18,Pearl);
    const TCHAR* Labels[]={TEXT("스핀"),TEXT("너지"),TEXT("골드")};
    const uint32 Colors[]={Blue,Mint,Gold};
    for(int k=0;k<3;k++)
    {
        const float X=73+k*137;
        Inset(X,709,129,99);
        Text(Labels[k],X+4,714,121,37,20,Muted,ETypeFace::Bold);
        Text(k==2?Dollars(G.Gold):N(k?G.NudgesLeft:G.SpinsLeft),X+6,746,117,55,30,Colors[k],ETypeFace::Bold);
    }
    Inset(72,823,405,175);
    Text(TEXT("최고 단일 스핀"),92,833,234,40,20,Gold,ETypeFace::Bold,-1);
    Btn("details",0,TEXT("상세  I"),337,835,117,35,Steel,Pearl,16);
    Text(ShortScore(G.Records.BestSpinScore),93,874,361,55,29,Pearl,ETypeFace::Bold,1);
    Box(94,936,360,2,Steel);
    Text(TEXT("최고 앤티"),93,942,114,45,18,Muted,ETypeFace::Bold,-1);
    Text(N(G.Records.BestAnte),209,942,60,45,21,Pearl,ETypeFace::Bold,1);
    Box(289,949,2,32,Steel);
    Text(TEXT("통과"),309,942,66,45,18,Muted,ETypeFace::Bold,-1);
    Text(N(G.Records.BestBlindsCleared),376,942,78,45,21,Pearl,ETypeFace::Bold,1);
}

void FTable::ScoreDetails(bool Pinned)
{
    const bool Title=G.bAtMenu;
    if(!Pinned)
    {
        if(!U.Modal.IsNone() || U.bSettings || U.bSwapping || G.Busy() || G.Phase==Phase::Scoring) return;
        if(Title)
        {
            if(!Hover(456,351,494,145)) return;
        }
        else if(G.Phase==Phase::GameOver || G.Phase==Phase::VictoryEndlessPrompt ||
            !(Hover(74,158,401,354) || Hover(74,824,401,111) || Hover(778,941,333,62))) return;
    }
    if(!Pinned && U.SessionMode=="ScoreProof" && !U.bProofHovered)
    {
        U.bProofHovered=true;
        UE_LOG(LogTemp,Display,TEXT("SLATRO SCORE full value hover painted"));
    }
    const float X=Title?509:553, Y=Title?514:248;
    const bool Limited=G.Records.bLegacySaturated;
    const float H=Title?203:563;
    Box(X+7,Y+10,902,H,Ink,16,.6f);
    Panel(X,Y,902,H,Deck,Edge,15);
    Box(X+25,Y+25,8,41,Gold,3);
    Text(Title?TEXT("최고 단일 스핀"):TEXT("점수 상세"),X+52,Y+14,484,61,25,Gold,ETypeFace::Bold,-1);
    if(Pinned) Btn("close",0,TEXT("닫기  ESC"),X+691,Y+21,178,49,Steel,Pearl,18);
    if(!Title)
    {
        Text(G.BlindName+(G.BossText.IsEmpty()?FString():TEXT("   ·   ")+G.BossText),X+36,Y+83,830,54,22,Pearl,ETypeFace::Body,-1);
    }
    const TCHAR* Names[]={TEXT("현재 점수"),TEXT("목표"),TEXT("이번 스핀"),TEXT("이번 판 최고"),TEXT("최고 단일 스핀")};
    const double Scores[]={G.RoundScore,G.TargetScore,G.LastGain,G.RunBest,G.Records.BestSpinScore};
    for(int i=Title?4:0;i<5;i++)
    {
        const float Top=Y+(Title?76:151+71*i);
        Box(X+26,Top,850,64,Well,6);
        if(!Title) Text(Names[i],X+42,Top,197,64,20,Muted,ETypeFace::Bold,-1);
        Text(ExactScore(Scores[i]),X+(Title?43:248),Top,Title?816:610,64,Title?30:23,i==0?Mint:i==1?Gold:Pearl,ETypeFace::Bold,1);
    }
    Text(Limited?TEXT("이전 버전의 상한 기록입니다. 더 높은 점수로 갱신할 수 있습니다."):TEXT("1조 이상은 지수로 표시합니다. 1.23e12는 1조 2,300억입니다."),
        X+40,Y+H-55,822,45,18,Limited?Gold:Muted,ETypeFace::Body,-1);
}

FString FTable::AbilityText(const FJokerAbilityInstance& A) const
{
    const auto& D=G.Joker(A.JokerId);
    if (D.InitialStoredMult<=0) return G.Describe(A.JokerId,A.Level);
    return FString(TEXT("현재 ×"))+Factor(A.StoredMult)+
        (A.JokerId=="vampire_reel"?TEXT("   강화 칸당 +"):TEXT("   정산당 +"))+
        Factor(D.Value*G.EffectiveLevel(A.Level));
}

void FTable::PartTip()
{
    // Only the visible layer's hit boxes survive Dialog(). The tip is paint-only.
    if(G.bOverloading) return;
    const FSlatroHit* Hot=U.Hits.FindByPredicate([this](const FSlatroHit& H)
    {
        return (H.Action=="card" || (H.Action=="buy" && H.Index<4)) && H.Rect.ContainsPoint(U.Mouse);
    });
    if(!Hot) return;
    const bool Shop=Hot->Action=="buy";
    const auto& List=U.bStash?G.StorageStash:G.ActiveBag;
    const int32 I=Hot->Index;
    FJokerAbilityInstance Offer;
    FString Location;
    if(Shop)
    {
        if(!G.Offers.IsValidIndex(I) || G.Offers[I].IsNone()) return;
        Offer.JokerId=G.Offers[I];
        const auto& Row=G.Joker(Offer.JokerId);
        Offer.Level=1;
        Offer.StoredMult=Row.InitialStoredMult;
        for(const auto& J:G.ActiveBag)
        {
            if(J.bIsCursed || J.Abilities.Num()!=1 || J.Abilities[0].JokerId!=Offer.JokerId) continue;
            Offer=J.Abilities[0];
            Offer.Level=FMath::Min(10,Offer.Level+1);
            break;
        }
        Location=Offer.Level>1?TEXT("구매 후 강화"):TEXT("상점 부품");
    }
    else
    {
        if(!List.IsValidIndex(I) || List[I].Abilities.IsEmpty()) return;
        Location=U.bStash?TEXT("창고 보관 중"):TEXT("장착 부품");
        if(List[I].IsFused()) Location+=TEXT("  ·  융합");
    }
    const bool Cursed=!Shop && List[I].bIsCursed;
    const int Count=Shop?1:List[I].Abilities.Num();
    const uint32 Accent=Cursed?Violet:Shop?Gold:U.bStash?Blue:Mint;
    const float W=674, H=61+Count*126+(Cursed?48:0);
    const float Anchor=Hot->Rect.GetCenter().X;
    const float X=FMath::Clamp(Anchor-W*.5f,55.f,1860.f-W);
    const float Y=Shop?Hot->Rect.Top-H-23:Hot->Rect.Bottom+20;
    Box(X-7,Y-4,W+14,H+20,Ink,15,.55f);
    Panel(X,Y,W,H,Well,Accent,12);
    Box(X+7,Y+7,W-14,45,Deck,6);
    Text(Location,X+22,Y+7,287,45,18,Accent,ETypeFace::Body,-1);
    FString Note;
    if(Shop) Note=Dollars(G.OfferPrice(I));
    else if(U.bStash) Note=TEXT("장착 시 발동");
    else if(Count>1) Note=TEXT("능력 ")+N(Count)+TEXT("개");
    Text(Note,X+316,Y+7,W-339,45,17,Pearl,ETypeFace::Body,1);
    for (int k=0;k<Count;++k)
    {
        const auto& A=Shop?Offer:List[I].Abilities[k];
        const auto& D=G.Joker(A.JokerId);
        const float Top=Y+55+k*126;
        if(k>0) Box(X+17,Top,W-34,2,Steel);
        Box(X+18,Top+24,70,70,Pearl,7);
        Icon(*D.TextureName,X+21,Top+27,64);
        Text(D.DisplayName+TEXT("  Lv.")+N(A.Level),X+104,Top+6,W-203,44,23,Pearl,ETypeFace::Bold,-1);
        Text(D.Rarity,X+W-92,Top+6,68,44,16,D.Rarity==TEXT("전설")?Gold:D.Rarity==TEXT("희귀")?Violet:Muted,ETypeFace::Body,1);
        Paragraph(AbilityText(A),X+104,Top+48,W-127,68,21,Mint,2);
    }
    if(Cursed) Text(TEXT("저주  ·  장착 시 정산마다 -$1  ·  판매 불가"),X+16,Y+H-54,W-32,44,17,Violet);
    for(int k=0;k<5;++k)
        Box(Anchor-12+k*2.5f,Shop?Y+H-1+2*k:Y-1-2*k,24-5*k,3,Accent);
}

void FTable::Card(const FJokerCardInstance& J,float x,float y,float w,int Idx)
{
    const auto& A=J.Abilities[0];
    const auto& Data=G.Joker(A.JokerId);
    bool Hot=Hit("card",Idx,x,y,w,143);
    bool Pulse=G.Phase==Phase::Scoring && G.Display.JokerIndex==Idx && !U.bStash;
    const uint32 C=J.bIsCursed?Violet:J.IsFused()?Gold:(Data.Rarity==TEXT("전설")?Gold:Data.Rarity==TEXT("희귀")?Blue:Mint);
    const bool Active=U.Selected==J.InstanceUid || U.Second==J.InstanceUid;
    const float Lift=U.bReducedMotion?0:Hot?5:Pulse?U.Spark*10:0;
    y-=Lift;
    Box(x-3,y-2,w+6,152,Ink,10);
    Box(x,y,w,144,Active?Gold:Hot||Pulse?Pearl:Edge,9);
    Box(x+3,y+3,w-6,138,Deck,7);
    Box(x+6,y+6,w-12,91,0xD3CFB7,4);
    Box(x+8,y+8,w-16,85,Pearl,4);
    Icon(*Data.TextureName,x+(w-91)*.5f,y+5,91);
    if(J.IsFused())
    {
        Box(x+w-54,y+51,48,46,Gold,7);
        Icon(*G.Joker(J.Abilities.Last().JokerId).TextureName,x+w-53,y+51,46);
    }
    Box(x+5,y+5,48,24,Ink,5);
    Text("L"+N(A.Level),x+6,y+5,46,24,16,C,ETypeFace::Bold);
    Box(x+w-26,y+9,14,14,Ink,7);
    Box(x+w-23,y+12,8,8,C,4);
    Text(Data.DisplayName,x+4,y+96,w-8,36,18,Pearl,ETypeFace::Bold);
    Box(x+16,y+132,w-32,6,C,2);
}

void FTable::Tray(bool Service)
{
    Panel(540,141,1324,184);
    Inset(551,151,219,158);
    Bolt(555,232); Bolt(764,232);
    const auto& List=U.bStash?G.StorageStash:G.ActiveBag;
    int Capacity=U.bStash?4:G.MaxBagSlots;
    const int Pages=(Capacity+4)/5;
    const int Page=FMath::Min(U.Page,Pages-1);
    const int Count=FMath::Min(Capacity-Page*5,5);
    Btn("bag",0,FString::Printf(TEXT("장착 부품 %d/%d"),G.ActiveBag.Num(),G.MaxBagSlots),558,164,204,58,U.bStash?Steel:Mint,U.bStash?Pearl:Ink,18);
    Btn("stash",0,FString::Printf(TEXT("창고  %d/4"),G.StorageStash.Num()),558,241,204,56,U.bStash?Gold:Steel,U.bStash?Ink:Pearl,18);
    float W=(Pages>1?675.f:720.f)/Count;
    for (int k=0;k<Count;k++)
    {
        int I=Page*5+k;
        float x=786+W*k;
        if (List.IsValidIndex(I)) Card(List[I],x,161,W-14,I);
        else
        {
            Inset(x,159,W-14,145);
            const float M=x+(W-14)*.5f;
            for(int n=0;n<6;n++) Box(M-26+n*10,165,5,9,0x806C47,2);
            Box(x+10,184,4,94,Steel,1); Box(x+W-28,184,4,94,Steel,1);
            Text(FString::Printf(TEXT("%02d"),I+1),x+3,182,W-20,63,30,0x8498A5,ETypeFace::Bold);
            Text(U.bStash?TEXT("창고"):TEXT("빈 부품 칸"),x+9,243,W-32,36,18,Muted);
            Box(M-28,290,56,5,Steel,2);
        }
    }
    if (Pages>1) Btn("page",(Page+1)%Pages,">",1460,205,40,50,Steel,Pearl,18);
    Box(1513,157,3,151,Steel);
    for (int k=0;k<2;k++)
    {
        float x=1538+155*k;
        bool Has=G.OwnedTickets.IsValidIndex(k);
        bool Hot=Hit(Has && !Service?FName("ticket"):NAME_None,k,x,163,141,141);
        Box(x,163,141,141,Has?Gold:0x6D6251,10);
        Box(x+2,165,137,137,Has?0x362C24:Well,9);
        Box(x-3,226,16,16,Slate,8);
        Box(x+128,226,16,16,Slate,8);
        if (Has)
        {
            const auto& T=*G.Tickets->FindRow<FSlatroTicketRow>(G.OwnedTickets[k],TEXT("Held"));
            Icon(*T.TextureName,x+21,171,99);
            Text(T.DisplayName,x+7,264,127,33,18,Gold);
            if (Hot)
            {
                Box(1032,307,815,54,Ink,10);
                Text(T.Description,1057,309,762,50,18,Gold);
            }
        }
        else
        {
            Box(x+44,200,53,33,0x968569,4);
            Box(x+39,210,11,12,Well,6); Box(x+91,210,11,12,Well,6);
            for (int j=0;j<3;j++) Box(x+77,205+j*8,3,5,Well);
            Text(TEXT("티켓"),x+4,244,133,36,16,0xCEB88B);
        }
    }
}

void FTable::Grip(float x,float y,float s,bool Lit,bool Gilded)
{
    // Steel ferrules, enamel cap, and recessed grip flutes.
    auto Part=[&](float dx,float dy,float w,float h,uint32 c,float r)
    {
        Box(x+dx*s,y+dy*s,w*s,h*s,c,r*s);
    };
    Part(-47,-20,94,46,Ink,10);
    Part(-43,-16,86,35,Edge,6);
    Part(-42,-13,84,15,Muted,4);
    Part(-36,-24,72,50,Ink,10);
    Part(-32,-20,64,42,Gilded?Brass:0x8F3039,7);
    Part(-32,-20,64,34,Gilded?Gold:Lit?Red:0xBB514C,7);
    Part(-28,-17,56,4,Gilded?Pearl:Lit?0xFFD09E:0xE89376,2);
    for(int j=-1;j<=1;++j)
    {
        Part(j*12-2,-8,5,18,Gilded?Brass:0x9E3939,2);
        Part(j*12-2,10,5,2,Gilded?Pearl:0xFF9577,1);
    }
}

void FTable::Lever(bool Ready)
{
    constexpr float X=1810, Travel=155;
    const bool Focus=U.CanPull() && U.LeverFocused();
    const bool Hot=U.CanPull() && Hit("lever",0,X-51,358,102,550);
    if(Focus) Rim(X-59,349,118,570,Mint,5);
    // The arm swings towards the player, rests against the stop, then springs back.
    const float T=U.LeverPhase();
    const float Down=FMath::SmoothStep(0.f,.34f,T);
    const float Release=FMath::SmoothStep(.51f,U.bReducedMotion?1.f:.85f,T);
    const float Seat=FMath::SmoothStep(.85f,1.f,T);
    const float Stroke=Down-Release;
    const float Pull=U.bReducedMotion?.11f*Stroke:Stroke+.11f*Seat*(1.f-Seat);
    const float Depth=U.bReducedMotion?0.f:4.f*Pull*(1.f-Pull);
    const float Contact=FMath::SmoothStep(.8f,1.f,Stroke);
    const float Y=AxisY-Travel+2*Travel*Pull;
    const bool Lit=Ready || G.Phase==Phase::Spinning;
    Panel(X-54,354,108,560,Slate,Hot?Gold:Edge,15);
    Inset(X-43,401,86,464,12);
    for (int i : {-1,1})
    {
        Bolt(X+i*31,378);
        Bolt(X+i*31,888);
    }
    Box(X-17,373,34,10,Ink,5);
    Box(X-14,375,28,5,Ready || Contact>.5f?Gold:Steel,2);
    if(Ready)
    {
        Box(X-44,869,88,34,Ink,6);
        Text(Focus?TEXT("SPACE"):TEXT("레버 L"),X-41,868,82,34,16,Focus?Mint:Gold,ETypeFace::Bold);
    }
    else for (int i=-2;i<=2;++i) Box(X+i*8-2,880,4,14,Ink,2);
    // Recessed slide, end stops and graduations retain the fixed pivot as the lever travels.
    Box(X-20,438,40,392,Steel,14);
    Box(X-16,441,32,385,Ink,12);
    for(int i : {-1,1})
    {
        Box(X-25,AxisY+i*189-6,50,12,Ink,5);
        Box(X-22,AxisY+i*189-4,44,6,Edge,3);
        if(i==1 && Contact>0.f) Box(X-22,AxisY+185,44,6,Gold,3,Contact);
        for(int j=-4;j<=4;j++)
        {
            float w=j%2?7:12;
            const float MarkY=AxisY+35*j;
            Box(X+i*31-w*.5f,MarkY-2,w,4,j==0 || Hot?Gold:Edge,2);
            const float Proximity=1.f-FMath::Abs(Y-MarkY)/54.f;
            if(T<1.f && Proximity>0.f)
                Box(X+i*31-w*.5f,MarkY-2,w,4,Gold,2,Proximity*Down*(1.f-Release));
        }
    }
    const float ArmTop=FMath::Min(Y,AxisY), Length=FMath::Abs(Y-AxisY);
    Box(X-11,ArmTop,22,Length,Edge,3);
    Box(X-9,ArmTop,13,Length,Muted,2);
    Box(X-7,ArmTop,5,Length,Pearl,2);
    Box(X-28,AxisY-28,56,59,Ink,28);
    Box(X-24,AxisY-24,48,48,Steel,24);
    Box(X-21,AxisY-22,42,41,Edge,21);
    Box(X-17,AxisY-17,34,34,Ink,17);
    Box(X-13,AxisY-13,26,26,Brass,13);
    Bolt(X,AxisY);
    Box(X-44,Y-13+Depth*10.f,88,50,Ink,9,.65f-.25f*Depth);
    if(Hot)
    {
        Box(X-50,Y-23,100,52,Gold,12);
        Box(X-39,Y-27,78,56,Gold,13);
    }
    Grip(X,Y,1.f+.105f*Depth,Lit || T<1.f);
    Chevron(X,838,0,1,Ready || Contact>.5f?Gold:Steel,12,5);
}

void FTable::NudgeKey(int r,bool Up,bool Enabled)
{
    const float x=ReelCenter(r), y=Up?397:871;
    const bool Hot=Hit(Enabled?(Up?FName("up"):FName("down")):NAME_None,r,x-88,y-29,176,58);
    const bool Chosen=Enabled && U.KeyboardReel==r;
    const uint32 Face=Hot?Gold:Chosen?Mint:Enabled?0x356965:Slate;
    const uint32 Mark=Hot || Chosen?Ink:Enabled?Pearl:0x8A9DAA;
    const float Top=y-(Enabled?24:19)-(Hot && !U.bReducedMotion?2:0);
    Box(x-84,y-24,168,51,Ink,9);
    if(Enabled) Box(x-80,y-12,160,35,Chosen?0x248D83:0x23403F,6);
    Box(x-80,Top,160,40,Face,6);
    Box(x-74,Top+1,148,3,Enabled?Pearl:Steel,2,Enabled?.48f:1.f);
    for(int i : {-1,1})
    {
        Box(x+i*52-12,Top+19,24,3,Mark,1,.45f);
        if(Chosen) Box(x+i*70-2,Top+10,4,21,Ink,2);
    }
    Chevron(x,Top+20,0,Up?-1:1,Mark,16,6);
}

void FTable::Machine()
{
    const bool Ready=G.Phase==Phase::Ready, Nudge=G.Phase==Phase::Nudging, Scoring=G.Phase==Phase::Scoring;
    Panel(540,354,1208,560,0x30424F,Edge,17);
    constexpr float X=ReelLeft, Y=ReelTop, Width=ReelWidth, Height=ReelHeight;
    Box(X-15,Y-11,Width+30,Height+22,Ink,11);
    Box(X-10,Y-8,Width+20,Height+16,Edge,8);
    Box(X-6,Y-5,Width+12,Height+10,Ink,6);
    if (U.Drum && U.Drum->Panel) Image(U.Drum->Panel,X,Y,Width,Height,true);
    Box(X,Y,Width,LineTop-Y,Ink,0,.24f);
    Box(X,LineBottom,Width,Y+Height-LineBottom,Ink,0,.29f);
    Shade(X,Y,Width,LineTop-Y,.74f);
    Shade(X,LineBottom,Width,Y+Height-LineBottom,.78f,true);
    constexpr float RowY=LineTop+6, RowH=LineBottom-LineTop-9;
    for (int r=0;r<5;r++)
    {
        const float x=X+r*Pitch;
        if (r)
        {
            Box(x-7,Y,14,Height,Ink);
            Box(x-2,Y,3,Height,Steel);
        }
        if(G.Phase!=Phase::Spinning)
        {
            const auto& S=G.Symbol(G.Cell(r).SymbolId);
            Box(x+14,LineBottom-44,54,31,0x153549,5);
            Text(TEXT("+")+N(S.BaseChips),x+16,LineBottom-44,50,31,18,0xBAF0FF,ETypeFace::Bold);
        }
        const bool Enabled=G.CanNudge(r);
        NudgeKey(r,true,Enabled);
        NudgeKey(r,false,Enabled);
        if (Nudge && G.ScoresReel(r)) Rim(x+5,RowY,Pitch-10,RowH,Mint,4);
        if ((Nudge || Scoring) && ((G.Boss==ESlatroBossGimmick::NoCherry && G.Cell(r).SymbolId=="cherry") ||
            (G.Boss==ESlatroBossGimmick::EdgeLock && (r==0 || r==4) && G.ScoredSpinsThisRound==(Scoring?1:0))))
        {
            Box(x+7,RowY,Pitch-14,RowH,Ink,0,.62f);
            Text(TEXT("무효"),x+20,AxisY-27,Pitch-40,54,22,Red);
        }
        if (Scoring && G.Display.Reel==r) Rim(x+5,RowY,Pitch-10,RowH,Blue,5);
        if (G.Phase!=Phase::Spinning)
            for (int j=-1;j<=1;j++)
            {
                const auto& F=G.Cell(r,j);
                if (F.EnhancementId.IsNone() && !(j==0 && G.Copies.Contains(r))) continue;
                const float Top=RowY+6+j*(Height/3);
                Box(x+12,Top,73,27,Ink,6);
                Text(F.EnhancementId.IsNone()?TEXT("복사"):G.Enhancement(F.EnhancementId).Label,x+12,Top,73,27,16,Gold,ETypeFace::Bold);
            }
    }
    // Flush brass rails terminate in two matching, non-interactive arrow plates.
    for (float y : {LineTop,LineBottom})
    {
        Box(X-6,y-2,Width+12,9,0x6F4724,2);
        Box(X-6,y,Width+12,5,Gold,1);
        Box(X-5,y,Width+10,2,0xFFEBAB);
    }
    for (int d : {-1,1})
    {
        const float a=d>0?X-22:X+Width+22;
        Bolt(a,397); Bolt(a,871);
        Box(a-16,AxisY-76,32,152,Ink,9);
        Box(a-13,AxisY-73,26,145,Steel,7);
        Box(a-13,AxisY-43,26,86,Well,5);
        Bolt(a,AxisY-58); Bolt(a,AxisY+58);
        Chevron(a,AxisY,d,0,Gold,15,6);
    }
    Lever(Ready);
    Panel(540,932,1324,84,Slate,Edge,12);
    Inset(552,942,566,61,8);
    Text(TEXT("행운 ")+N(G.LuckMeter)+TEXT(" / 100")+(G.LuckMeter>=60?TEXT("  MAX"):TEXT("")),556,940,223,51,19,G.LuckMeter>=60?Gold:Mint);
    Box(577,987,181,6,Steel,3); Box(577,987,181*G.LuckMeter/100.f,6,Mint,3);
    FString Hint=Ready ? (G.LastGain ? TEXT("이번 스핀  +")+ShortScore(G.LastGain) : (G.Settings->bInstantSpin?TEXT("레버 클릭 또는 SPACE"):TEXT("오른쪽 레버를 당기세요"))) :
        Nudge?(G.NudgesLeft>0?TEXT("화살표로 릴을 밀어보세요"):TEXT("너지를 모두 사용했습니다")) :
        Scoring?G.Display.Caption:G.Phase==Phase::Spinning?
            (G.NudgesLeft>0?TEXT("멈춘 뒤 너지를 쓸 수 있어요"):TEXT("멈춘 뒤 점수를 정산하세요")):TEXT("");
    if (G.Boost>1 && (Ready || Nudge)) Hint+=FString::Printf(TEXT("   ×%d"),G.Boost);
    Text(Hint,779,944,333,58,20,Ready&&G.LastGain?Mint:Pearl);
    const bool Enabled=G.CanSettle() && !G.Busy() && !U.bSettings && U.Modal.IsNone() && !U.bSwapping;
    const bool Hot=Enabled && Hover(1136,941,714,63);
    Btn(Enabled?FName("settle"):NAME_None,0,TEXT(""),1136,941,714,62,Mint,Ink);
    const float Rise=Hot && !U.bReducedMotion?2:0;
    if(Enabled)
    {
        for(int n=0;n<3;++n) Bar(1157+17*n,955-Rise,8,33,11,Ink);
        Text(TEXT("점수 정산"),1220,939-Rise,392,63,30,Ink,ETypeFace::Bold);
        Box(1631,950-Rise,200,42,Ink,7);
        Text("ENTER",1631,950-Rise,200,42,20,Mint,ETypeFace::Bold);
    }
    else
    {
        const TCHAR* Status=Ready?TEXT("회전 전"):Scoring?TEXT("정산 중"):Nudge?TEXT("너지 중"):TEXT("회전 중");
        Box(1165,965,25,19,Steel,4);
        Box(1170,954,15,16,Steel,6);
        Box(1174,958,7,7,Deck,3);
        Text(TEXT("점수 정산"),1211,939,270,64,24,Muted,ETypeFace::Bold,-1);
        Text(Status,1500,940,312,62,20,Scoring?Mint:Muted,ETypeFace::Body,1);
    }
}

void FTable::Hub()
{
    Panel(540,354,1324,664);
    Btn("shop",0,TEXT("상점"),564,374,181,56,U.bEvents?Steel:Gold,U.bEvents?Pearl:Ink,21);
    Btn("events",0,TEXT("이벤트 스테이션"),763,374,280,56,U.bEvents?Violet:Steel,U.bEvents?Ink:Pearl,20);
    FString Bonus=TEXT("총 ")+Dollars(G.Payout)+TEXT("   기본 ")+N(G.BlindReward)+TEXT(" · 스핀 ")+N(G.SpinsLeft)+TEXT(" · 이자 ")+N(G.Interest);
    if(G.bOverkill) Bonus+=TEXT(" · 오버킬 2");
    if(G.BlindIndex%3==2) Bonus+=TEXT(" · 부품 칸 +1");
    if(!G.BossTicket.IsNone()) Bonus+=TEXT(" · ")+G.Tickets->FindRow<FSlatroTicketRow>(G.BossTicket,TEXT("bonus"))->DisplayName;
    Text(Bonus,1064,369,761,65,17,Gold,ETypeFace::Body,1);
    Box(560,453,1283,3,Steel);
    if (U.bEvents)
    {
        for (int i=0;i<2;i++)
        {
            float x=569+645*i;
            auto Id=G.ActiveEventStations[i];
            auto& Event=*G.EventStations->FindRow<FSlatroEventStationRow>(Id,TEXT("Event"));
            bool Forge=Id=="fusion_forge", Altar=Id=="upgrade_altar", Anvil=Id=="gambler_anvil";
            uint32 Color=Forge?Gold:Altar?0x68C1FF:Anvil?Violet:Mint;
            Box(x,476,617,401,Ink,13);
            Box(x+4,480,609,389,Color,11,.092f);
            for(int j=0;j<4;j++) Box(x+172+j*23,500+j*15,273-j*46,164-j*30,Color,60,.05f);
            const FName EventIcon=Altar?FName("T_Ticket_poly_beam"):FName(*G.Joker(Forge?"fusion_reactor":Anvil?"compound_wizard":"chain_reactor").TextureName);
            Icon(EventIcon,x+218,489,182);
            Text(Event.DisplayName,x+20,671,577,49,27,Color);
            Paragraph(Event.Description,x+24,719,569,62,19,Pearl,2,0);
            FString Label=Id=="dismantle_bench"?FString(TEXT("분해하기")):TEXT("이용하기  ")+Dollars(G.StationCost(Id));
            if (Id=="dismantle_bench" && G.bDismantled) Btn(NAME_None,0,TEXT("이용 완료"),x+85,787,447,56,Slate,Muted);
            else Btn("station",i,Label,x+85,787,447,56,Color,Ink,20);
        }
    }
    else
    {
        FString Detail;
        for (int i=0;i<7;i++)
        {
            const float x=562+184*i;
            const auto Id=G.Offers[i];
            bool Hot=!Id.IsNone() && Hit("buy",i,x,455,174,284);
            float y=Hot && !U.bReducedMotion?451:455;
            Box(x,y,174,284,Ink,11);
            if(Id.IsNone()) {Text(i==6 && G.OwnedVouchers.Num()>=3?TEXT("모두 보유"):TEXT("판매 완료"),x+3,y+92,168,54,16,Muted);continue;}
            FString Label,Info,Kind;
            FName Pic;
            uint32 Color=Pearl;
            if(i<4)
            {
                const auto& J=G.Joker(Id);
                Label=J.DisplayName; Pic=*J.TextureName;
                const int32 Lv=G.UpgradeLevel(Id);
                Kind=Lv?TEXT("강화  Lv.")+N(Lv+1):J.Rarity+TEXT(" 조커");
                Info=G.Describe(Id,Lv+1);
                Color=Lv?Mint:J.Rarity==TEXT("전설")?Gold:J.Rarity==TEXT("희귀")?Violet:0xbbe6de;
            }
            else if(i<6)
            {
                const auto& T=*G.Tickets->FindRow<FSlatroTicketRow>(Id,TEXT("Held"));
                Pic=*T.TextureName; Label=T.DisplayName; Kind=TEXT("티켓"); Info=T.Description; Color=0x78cfff;
            }
            else
            {
                const auto& V=*G.Vouchers->FindRow<FSlatroVoucherRow>(Id,TEXT("Perk"));
                Pic="T_UI_logo"; Label=V.DisplayName; Kind=TEXT("바우처"); Info=V.Description; Color=Gold;
            }
            Box(x+3,y+3,168,277,Hot?Pearl:Steel,8);
            Box(x+6,y+6,162,271,Deck,6);
            Box(x+9,y+9,156,65,Pearl,5);
            Icon(Pic,x+52,y+6,70);
            Box(x+9,y+70,156,5,Color,2);
            Text(Kind,x+7,y+77,160,28,17,Color);
            Text(Label,x+6,y+103,162,34,20,Pearl,ETypeFace::Bold);
            Paragraph(Info,x+8,y+135,158,84,18,Muted,3,0,true);
            bool Can=G.Gold>=G.OfferPrice(i);
            Btn("buy",i,(Can?TEXT("구매 "):TEXT("부족 "))+Dollars(G.OfferPrice(i)),x+12,y+222,150,44,Can?Gold:Steel,Can?Ink:Pearl,19);
            if(Hot && i>=4) Detail=Label+TEXT("   ·   ")+Info;
        }
        Text(Detail.IsEmpty()?TEXT("카드에 마우스를 올려 자세한 효과를 확인하세요"):Detail,566,743,1275,42,19,Detail.IsEmpty()?Muted:Mint);
        for(int i=0;i<2;++i)
        {
            FName H=G.ComboOffers[i], M=G.ModOffers[i];
            float x=564+i*320;
            FString Label=H.IsNone()?TEXT("강화 완료"):G.Combo(H).DisplayName+TEXT(" +1   ")+Dollars(G.LevelPrice(H));
            Btn(H.IsNone()?NAME_None:FName("upgrade"),i,Label,x,791,309,64,H.IsNone()?Well:0x205954,Mint,16);
            FString Mod;
            if(M=="compress") Mod=TEXT("원하는 칸 삭제 5회");
            else if(M=="inject" || M=="diamond_pack") Mod=M=="inject"?TEXT("세븐 팩 · 자유 추가 2회"):TEXT("다이아 팩 · 자유 추가 2회");
            else if(!M.IsNone()) Mod=G.Enhancement(M).Label+((M=="foil" || M=="gold")?TEXT(" 무작위 2칸"):TEXT(" 무작위 1칸"));
            if(!M.IsNone()) Mod+=TEXT("   ")+Dollars(G.ModPrice(M));
            Btn(M.IsNone()?NAME_None:FName("mod"),i,M.IsNone()?TEXT("개조 완료"):Mod,x+640,791,309,64,M.IsNone()?Well:0x243F62,0x91D7FF,16);
        }
    }
    if (!U.bEvents)
    {
        Btn("roll",0,TEXT("리롤  ")+Dollars(G.Price(2+G.Rerolls)),565,893,214,82,Steel,Pearl,20);
        Btn("reels",0,TEXT("릴 커스텀"),797,893,294,82,Gold,Ink,22);
    }
    Text(TEXT("다음 목표  ")+ShortScore(G.ComputeTargetScore((G.BlindIndex+1)/3+1,(G.BlindIndex+1)%3)),1104,894,332,82,16,Muted);
    Btn("next",0,TEXT("다음 블라인드"),1451,893,381,82,Mint,Ink,21);
}

void FTable::MainMenu()
{
    Panel(394,83,1132,904,Slate,Edge,30);
    for(float X:{428.f,1492.f}) for(float Y:{118.f,949.f}) Bolt(X,Y);
    Inset(456,130,1008,199,15);
    Slits(493,214,6); Slits(1340,214,6);
    for(int j=0;j<3;++j) Bar(619+35*j,188,29,80,25,j==0?Red:j==1?Gold:Mint);
    Text(TEXT("SLATRO"),754,144,556,163,88,Pearl,ETypeFace::Logo);
    for(int i=0;i<2;++i)
    {
        const float X=456+i*514;
        Inset(X,351,494,145);
        Icon(i?"T_Sym_crown":"T_UI_chip",X+21,383,80);
        Text(i?TEXT("최고 도달 ANTE"):TEXT("최고 단일 스핀"),X+117,364,350,48,21,Muted,ETypeFace::Body,-1);
        Text(ShortScore(i?G.Records.BestAnte:G.Records.BestSpinScore),X+117,409,350,67,30,i?Gold:Blue,ETypeFace::Bold,-1);
    }
    const auto* R=G.SavedRun.Get();
    const bool Valid=R && G.bHasSlot;
    Inset(456,521,1008,179);
    Btn(Valid?FName("resume"):NAME_None,0,TEXT("이어하기"),467,531,986,94,Valid?Mint:Steel,Valid?Ink:Muted,30);
    const FString Info=Valid?FString(TEXT("ANTE "))+N(R->Ante)+TEXT("  ·  ")+R->BlindName+TEXT("  ·  ")+Dollars(R->Gold)+TEXT("  ·  조커 ")+N(R->ActiveBag.Num())+TEXT("장"):
        G.bHasSlot?TEXT("저장된 게임을 읽을 수 없습니다"):TEXT("저장된 게임 없음");
    Text(Info,488,632,944,57,21,Valid?Mint:Muted);
    Btn("play",0,TEXT("새 게임"),456,719,1008,95,Gold,Ink,28);
    Btn("settings",0,TEXT("설정"),456,836,494,86,Steel,Pearl,24);
    Btn("quit",0,TEXT("종료"),970,836,494,86,Steel,Pearl,24);
}

void FTable::SettingsModal()
{
    const auto& S=*G.Settings;
    Box(-960,-540,3840,2160,Ink,0,.82f);
    Panel(326,73,1268,934,Slate,Edge,21);
    Box(359,111,9,53,Gold,3);
    Text(TEXT("설정"),392,100,355,74,33,Pearl,ETypeFace::Bold,-1);
    Btn("done",0,TEXT("완료"),1321,105,223,67,Mint,Ink,23);
    Inset(369,194,1182,393);
    Btn("sound",0,S.bMuted?TEXT("전체 음소거   ON"):TEXT("전체 음소거   OFF"),401,221,380,64,S.bMuted?Red:Steel,S.bMuted?Ink:Pearl);
    Btn("testaudio",0,TEXT("사운드 테스트"),1136,221,381,64,Steel,Gold);
    const TCHAR* Labels[]={TEXT("마스터"),TEXT("슬롯 · UI"),TEXT("정산 · 이벤트")};
    const int Volume[]={S.Master,S.Machine,S.Scoring};
    for(int I=0;I<3;I++)
    {
        const float Y=307+I*87;
        const uint32 Accent=S.bMuted?Muted:I==0?Pearl:I==1?Blue:Gold;
        const float Length=4.6f*Volume[I];
        Text(Labels[I],414,Y,305,68,21,Pearl,ETypeFace::Body,-1);
        Btn("less",I,TEXT("-"),728,Y,62,65);
        Btn("more",I,TEXT("+"),1310,Y,62,65);
        const bool Hot=Hit("volume",I,808,Y,484,66);
        Box(820,Y+25,460,16,Steel,6);
        if(Length>0) Box(820,Y+25,Length,16,Accent,6);
        Box(807+Length,Y+8,26,50,Ink,6);
        Box(811+Length,Y+12,18,42,Hot?Mint:Accent,4);
        Text(N(Volume[I])+TEXT("%"),1386,Y,136,68,21,Accent,ETypeFace::Bold);
    }
    Text(TEXT("조작과 연출"),387,596,400,69,21,Muted,ETypeFace::Body,-1);
    Btn("instant",0,S.bInstantSpin?TEXT("스페이스바 즉시 스핀  ON"):TEXT("스페이스바 즉시 스핀  OFF"),907,598,640,55,Steel,S.bInstantSpin?Mint:Pearl,20);
    Btn("speed",0,FString(TEXT("연출 속도  "))+N(int(G.Speed))+TEXT("×"),374,666,358,76,Steel,Mint,21);
    Btn("crt",0,S.bCRT?TEXT("CRT 스캔라인  ON"):TEXT("CRT 스캔라인  OFF"),750,666,417,76,Steel,S.bCRT?Mint:Pearl,20);
    Btn("motion",0,S.bReduced?TEXT("모션 감소  ON"):TEXT("모션 감소  OFF"),1185,666,362,76,Steel,S.bReduced?Mint:Pearl,20);
    Text(TEXT("진행 데이터"),387,765,300,63,21,Muted,ETypeFace::Body,-1);
    Text(TEXT("최고 기록과 설정은 별도로 유지됩니다"),691,765,839,63,18,Muted,ETypeFace::Body,1);
    const bool Save=!G.bAtMenu && G.Phase!=Phase::GameOver;
    const bool Erase=Save || G.bHasSlot;
    Btn(Save?FName("manual"):NAME_None,0,TEXT("수동 저장"),374,837,576,90,Save?Gold:Steel,Save?Ink:Muted,23);
    Btn(Erase?FName("erase"):NAME_None,0,TEXT("진행 세이브 삭제"),971,837,576,90,Erase?0x743D48:Steel,Erase?Pearl:Muted,22);
}

void FTable::Scanlines()
{
    if(G.Settings->bCRT) for(int i=0;i<1080;i+=4) Box(0,i,1920,1,Ink,0,.085f);
    if(G.Busy())
    {
        U.Hits.Reset();
        Box(660,476,600,122,Ink,13,.96f);
        Text(TEXT("진행 데이터 처리 중"),680,494,560,82,24,Gold);
    }
}

void FTable::Dialog()
{
    FName Id=U.Modal;
    if (Id.IsNone() && G.Phase==Phase::GameOver) Id="over";
    if (Id.IsNone() && G.Phase==Phase::VictoryEndlessPrompt) Id="won";
    if (Id.IsNone() && U.bSwapping)
    {
        Box(547,349,1305,93,Ink,10);
        Text(TEXT("교환할 조커를 선택하세요"),589,363,915,60,24,Gold);
        Btn("close",0,TEXT("취소"),1577,363,242,54);
        return;
    }
    if (Id.IsNone()) return;
    U.Hits.Reset();
    Box(28,14,1864,1034,0x030B12,26,.82f);
    if(Id=="scores") {ScoreDetails(true);return;}
    if(Id=="stats")
    {
        Panel(252,98,1416,882);
        Box(260,109,1400,91,Deck,8);
        Box(270,123,7,61,Gold,3);
        Bolt(278,951); Bolt(1640,951);
        Text(TEXT("플레이 분석"),306,128,380,56,28,Gold,ETypeFace::Body,-1);
        Btn("close",0,TEXT("닫기  X"),1450,131,166,52);
        Text(TEXT("이번 판    스핀 ")+N(G.RunSpins)+TEXT("회    최고 ")+ShortScore(G.RunBest)+TEXT("점    통과 ")+N(G.Cleared)+TEXT("회"),719,130,690,55,18,Mint);
        int Last=G.BlindIndex;
        for(const auto& Pair:G.Records.Attempts) Last=FMath::Max(Last,Pair.Key);
        int Start=FMath::Min(U.StatsPage,Last/9)*9;
        Btn(Start>0?FName("statpage"):NAME_None,-1,"<",310,215,54,44);
        Btn(Start+9<=Last?FName("statpage"):NAME_None,1,">",1542,215,54,44);
        const TCHAR* Head[]={TEXT("블라인드"),TEXT("목표"),TEXT("통과 / 도전"),TEXT("통과율")};
        for(int k=0;k<4;k++) Text(Head[k],370+k*292,211,292,54,18,Muted);
        for(int i=0;i<9;i++)
        {
            int B=Start+i,T=G.Records.Attempts.FindRef(B),Wins=G.Records.Wins.FindRef(B);
            float Y=278+66*i;
            Box(313,Y,1292,57,B==G.BlindIndex?0x205954:Well,9);
            Text(TEXT("A")+N(1+B/3)+(B%3==0?TEXT("  스몰"):B%3==1?TEXT("  빅"):TEXT("  보스")),370,Y,292,57,18,B%3==2?Gold:Pearl);
            Text(ShortScore(G.ComputeTargetScore(1+B/3,B%3)),662,Y,292,57,18);
            Text(N(Wins)+TEXT(" / ")+N(T),954,Y,292,57,18);
            Text(T?FString::Printf(TEXT("%.1f%%"),100.*Wins/T):FString(TEXT("—")),1246,Y,292,57,18,T?Mint:Muted);
        }
        Text(TEXT("v8부터 이 기기에서 끝낸 블라인드만 집계합니다. 진행 중인 판과 중도 재시작은 제외합니다."),317,888,1280,53,16,Muted);
        return;
    }
    if (Id=="hands" || Id=="reels" || Id=="help")
    {
        Panel(252,98,1416,882);
        Box(260,109,1400,91,Deck,8);
        Box(270,123,7,61,Gold,3);
        Bolt(278,951); Bolt(1640,951);
        Text(Id=="hands"?TEXT("족보표"):Id=="reels"?(G.Phase==Phase::HubShopAndEvents?TEXT("릴 커스텀"):TEXT("릴 구성")):TEXT("조작법"),313,131,631,67,31,Gold,ETypeFace::Body,-1);
        Btn("close",0,TEXT("닫기  X"),1450,131,166,52);
        Box(300,211,1320,3,Steel);
        if (Id=="hands")
        {
            const TCHAR* Titles[]={TEXT("족보"),TEXT("레벨"),TEXT("조건"),TEXT("칩"),TEXT("배수")};
            for (int i=0;i<5;i++) Text(Titles[i],322+i*255,224,230,42,18,Muted);
            for (int i=0;i<8;i++)
            {
                auto Key=G.ComboOrder[i];
                auto& H=G.Combo(Key);
                int L=G.ComboLevels.FindRef(Key)-1;
                float y=275+i*76;
                Box(304,y,1312,68,G.Hand==Key?0x305D52:Well,9);
                Text(H.DisplayName,325,y,242,68,19,i==0?Gold:Pearl);
                Text(N(L+1),579,y,230,68,19,Mint,ETypeFace::Bold);
                Text(H.Description,774,y,365,68,19,Muted);
                Text(N(H.BaseChips+L*H.AddChipsPerLevel+G.ExtraChips),1087,y,230,68,22,0x5DBAFF,ETypeFace::Bold);
                Text(FString(TEXT("× "))+N(H.BaseMult+L*H.AddMultPerLevel+G.ExtraMult),1342,y,230,68,22,Red);
            }
            Text(TEXT("위에서부터 처음 일치하는 족보 한 개가 적용됩니다. 심볼과 조커 효과는 이후에 더해집니다."),337,893,1251,59,17,Muted);
        }
        else if (Id=="reels")
        {
            const bool Edit=G.Phase==Phase::HubShopAndEvents;
            int MaxLen=0;
            for(const auto& Strip:G.ReelStrips) MaxLen=FMath::Max(MaxLen,Strip.Num());
            const float Step=1212.f/FMath::Max(12,MaxLen);
            const float Cell=Step-6, FaceSize=FMath::Min(Cell-2,70.f);
            Text(Edit?TEXT("바꿀 칸을 선택하세요   ·   릴당 5~20칸   ·   금색 점은 중앙 칸"):TEXT("금색 점은 중앙 칸   ·   정비소에서 편집 가능"),550,141,848,49,16,Muted);
            for(int r=0;r<5;r++)
            {
                const auto& Strip=G.ReelStrips[r];
                float y=231+r*78;
                Text(N(r+1)+TEXT("번 릴"),295,y,104,38,17,Pearl);
                Text(N(Strip.Num())+TEXT("칸"),295,y+33,104,29,17,Muted);
                for(int C=0;C<MaxLen;C++)
                {
                    if(!Strip.IsValidIndex(C)) continue;
                    const auto& F=Strip[C];
                    const float x=409+C*Step;
                    const bool Picked=Edit && U.ReelPick==r && U.EditIndex==C;
                    const bool Hot=Edit && Hit("pickcell",C*5+r,x,y,Cell,70);
                    Box(x,y,Cell,70,Picked?Mint:Hot?Steel:Ink,9);
                    if(Picked) Box(x+4,y+4,Cell-8,62,Pearl,6);
                    Icon(*G.Symbol(F.SymbolId).TextureName,x+(Cell-FaceSize)*.5f,y+34-FaceSize*.5f,FaceSize);
                    if(G.ReelIndices[r]==C) Box(x+6,y+6,11,11,Gold,6);
                    if(!F.EnhancementId.IsNone())
                    {
                        Box(x+1,y+39,Cell-2,30,0x19385A,5);
                        Text(G.Enhancement(F.EnhancementId).Label,x+2,y+39,Cell-4,30,16,Mint);
                    }
                }
            }
            if(Edit)
            {
                const FName Modes[]={"replace","add","cut","enhance"};
                const TCHAR* Labels[]={TEXT("심볼 교체"),TEXT("뒤에 추가"),TEXT("칸 삭제"),TEXT("칸 강화")};
                for(int m=0;m<4;++m)
                {
                    bool On=U.EditType==Modes[m];
                    Btn("editmode",m,Labels[m],305+m*194,633,181,48,On?Mint:Steel,On?Ink:Pearl,17);
                }
                Text(TEXT("보유 ")+Dollars(G.Gold)+TEXT("    추가권 ")+N(G.FreeAdds)+TEXT("    삭제권 ")+N(G.FreeCuts),1090,633,516,50,17,Gold,ETypeFace::Body,1);
                const bool Cut=U.EditType=="cut", Enh=U.EditType=="enhance", Add=U.EditType=="add";
                const auto Ids=Enh?TArray<FName>{"foil","mult","glass","gold","poly","holo"}:G.Symbols->GetRowNames();
                if(Cut) Text(TEXT("선택한 칸과 그 강화를 함께 삭제합니다. 릴마다 최소 5칸이 남아야 합니다."),318,727,1282,73,19,Red);
                else for(int i=0;i<Ids.Num();++i)
                {
                    const float W=1316.f/Ids.Num(),X=305+i*W;
                    const bool On=Ids[i]==U.EditSymbol;
                    const bool Hot=Hit("picktype",i,X,708,W-10,99);
                    Box(X,708,W-10,99,On?Gold:Hot?Steel:Well,10);
                    if(!Enh)
                    {
                        Icon(*G.Symbol(Ids[i]).TextureName,X+(W-80)/2,705,69);
                        Text(G.Symbol(Ids[i]).DisplayName,X,772,W-10,31,15,On?Ink:Pearl);
                    }
                    else
                    {
                        Text(G.Enhancement(Ids[i]).Label,X,721,W-10,39,19,On?Ink:Pearl);
                        Paragraph(G.Enhancement(Ids[i]).Description,X+6,751,W-22,56,17,On?Ink:Muted,2,0);
                    }
                }
                const auto& Strip=G.ReelStrips[U.ReelPick];
                const bool Has=Strip.IsValidIndex(U.EditIndex);
                bool Ready=Has && (Cut || !U.EditSymbol.IsNone());
                FString Desc=TEXT("위에서 원하는 릴의 칸을 선택하세요");
                if(Has)
                {
                    const auto& Face=Strip[U.EditIndex];
                    Desc=N(U.ReelPick+1)+TEXT("번 릴  ")+N(U.EditIndex+1)+TEXT("번 칸    ")+G.Symbol(Face.SymbolId).DisplayName;
                    if(!Face.EnhancementId.IsNone()) Desc+=TEXT(" (")+G.Enhancement(Face.EnhancementId).Label+TEXT(")");
                    if(Cut) {Desc+=TEXT(" 삭제   ·   ")+N(Strip.Num())+TEXT(" → ")+N(Strip.Num()-1)+TEXT("칸"); Ready=Strip.Num()>5;}
                    else if(Ready)
                    {
                        Desc+=Add?TEXT(" 뒤에 "):TEXT("   →   ");
                        Desc+=Enh?G.Enhancement(U.EditSymbol).Label:G.Symbol(U.EditSymbol).DisplayName;
                        if(Add && Strip.Num()>=20) { Desc=TEXT("한 릴에는 최대 20칸까지 추가할 수 있습니다"); Ready=false; }
                        else if(Add) Desc+=TEXT(" 추가");
                        else if((Enh?Face.EnhancementId:Face.SymbolId)==U.EditSymbol) {Desc+=TEXT("   ·   변경 없음"); Ready=false;}
                        else if(!Enh) Desc+=(Face.EnhancementId.IsNone()?TEXT(""):TEXT("   ·   강화 유지"));
                    }
                    else Desc+=TEXT("   →   종류를 선택하세요");
                }
                const int Cost=G.EditCost(U.EditType,U.EditSymbol);
                Box(305,835,925,85,Ink,11);
                FString Synergy;
                if(Ready && !Cut && !Enh)
                {
                    for(const auto& Card:G.ActiveBag) for(const auto& Ability:Card.Abilities)
                    {
                        const FName J=Ability.JokerId, S=U.EditSymbol;
                        if((J=="lemon_battery" && S=="lemon") || (J=="golden_bell" && (S=="lemon" || S=="bell")) ||
                           (J=="cherry_pop" && S=="cherry") || (J=="clover_luck" && S=="clover") ||
                           (J=="diamond_cut" && S=="diamond") || (J=="lucky_seven" && S=="seven") ||
                           (J=="crown_tax" && S=="crown"))
                        {
                            if(!Synergy.IsEmpty()) Synergy+=TEXT("   /   ");
                            Synergy+=G.Joker(J).DisplayName+TEXT("  ")+G.Describe(J,Ability.Level);
                        }
                    }
                }
                Text(Desc,324,839,884,Synergy.IsEmpty()?74:42,18,Pearl,ETypeFace::Body,-1);
                if(!Synergy.IsEmpty()) Text(TEXT("득점 시   ")+Synergy,324,880,884,33,15,Mint,ETypeFace::Body,-1);
                Btn(Ready?FName("applyedit"):NAME_None,0,Ready?(Cut?FString(TEXT("삭제 확정  ")):FString(TEXT("적용  ")))+(Cost?Dollars(Cost):FString(TEXT("이용권"))):FString(TEXT("선택 대기")),1250,836,360,78,Ready?(Cut?Red:Mint):Steel,Ready?Ink:Muted,21);
            }
            else
            {
                int i=0;
                for (auto Key:G.Symbols->GetRowNames())
                {
                    const auto& S=G.Symbol(Key);
                    Icon(*S.TextureName,345+i*183,710,105);
                    Text(S.DisplayName+TEXT("  +")+N(S.BaseChips),311+i*183,824,175,36,16,Pearl);
                    Text(S.ColorGroup,318+i*183,872,162,29,14,S.ColorGroup=="gold"?Gold:S.ColorGroup=="red"?Red:Mint,ETypeFace::Bold);
                    i++;
                }
            }
        }
        else
        {
            const TCHAR* Keys[] = {TEXT("오른쪽 레버"),TEXT("방향키"),TEXT("ENTER"),TEXT("부품"),TEXT("티켓"),TEXT("상점"),TEXT("단축키")};
            const TCHAR* Lines[]={
                G.Settings->bInstantSpin?TEXT("레버를 클릭하거나 대기 중 Space를 누르세요. 설정에서 즉시 스핀을 끌 수 있습니다."):TEXT("오른쪽 레버를 클릭하거나 L로 레버를 선택한 뒤 Space로 당기세요."),
                TEXT("좌우로 릴을 고르고 위아래로 한 칸씩 밉니다. 너지는 라운드 내내 나눠 씁니다."),
                TEXT("릴이 멈춘 뒤 Enter 또는 점수 정산 버튼으로 확정하세요. I로 전체 점수를 봅니다."),
                TEXT("조커는 장착 부품에서만 발동합니다. 창고로 옮기거나 순서 변경, 합성, 판매할 수 있습니다."),
                TEXT("스핀 후 정산 전에 티켓을 눌러 사용하세요. 보유 한도는 두 장입니다."),
                TEXT("릴 커스텀에서 칸을 고른 뒤 심볼 교체·추가·삭제·강화 중 하나를 선택하고 적용하세요."),
                TEXT("TAB 속도 변경   /   M 소리   /   H 도움말   /   ESC 닫기 또는 게임 종료")
            };
            for (int i=0;i<7;i++)
            {
                float y=243+i*98;
                Box(305,y,1308,84,Well,11);
                Text(Keys[i],324,y,189,84,20,Gold,ETypeFace::Bold);
                Paragraph(Lines[i],550,y,1021,84,22,Pearl,2);
            }
        }
        return;
    }
    if (Id=="station")
    {
        Tray(true);
        Panel(540,375,1324,555);
        auto& Service=*G.EventStations->FindRow<FSlatroEventStationRow>(U.StationId,TEXT("Station"));
        Text(Service.DisplayName,602,402,843,63,28,Gold,ETypeFace::Body,-1);
        Btn("close",0,TEXT("닫기"),1629,404,181,53);
        Text(Service.Description,601,480,1191,54,20,Muted,ETypeFace::Body,-1);
        const bool Pair=U.StationId=="fusion_forge";
        for (int k=0;k<(Pair?2:1);k++)
        {
            auto* J=G.FindCard(k?U.Second:U.Selected);
            float x=Pair?604+k*620:914;
            Inset(x,553,570,185,14);
            if (!J) Text(TEXT("장착 부품 또는 창고에서 조커 선택"),x+21,583,528,124,20,Muted);
            else
            {
                Box(x+18,568,149,149,Pearl,9);
                Icon(*G.Joker(J->Abilities[0].JokerId).TextureName,x+24,574,137);
                for (int i=0;i<J->Abilities.Num();i++)
                {
                    auto& A=J->Abilities[i];
                    Text(G.Joker(A.JokerId).DisplayName+TEXT("  Lv.")+N(A.Level),x+172,575+i*45,365,43,18,Mint);
                }
            }
        }
        if (U.StationId=="dismantle_bench")
        {
            Btn(U.Selected.IsValid()?FName("service"):NAME_None,0,TEXT("모든 족보 +1 Lv"),672,796,516,75,Blue,Ink,20);
            Btn(U.Selected.IsValid()?FName("service"):NAME_None,1,TEXT("+$8 · 빈칸에 랜덤 티켓"),1211,796,516,75,Red,Ink,20);
        }
        else
        {
            bool Can=U.Selected.IsValid() && (!Pair || U.Second.IsValid());
            int Cost=G.StationCost(U.StationId);
            Btn(Can?FName("service"):NAME_None,0,Can?Service.DisplayName+TEXT(" 이용  ")+Dollars(Cost):TEXT("카드를 선택하세요"),836,791,729,78,Can?Gold:Steel,Can?Ink:Muted,21);
        }
        return;
    }
    if (Id=="card")
    {
        auto* J=G.FindCard(U.Selected);
        if (!J) return;
        Panel(360,221,1200,638);
        Inset(397,282,302,366,14);
        Box(414,303,268,268,Pearl,9);
        Box(414,564,268,10,J->bIsCursed?Violet:J->IsFused()?Gold:Mint,4);
        Icon(*G.Joker(J->Abilities[0].JokerId).TextureName,429,317,237);
        Slits(731,255,12);
        Bolt(383,245); Bolt(1535,833);
        Text(J->bIsCursed?TEXT("저주 · 정산당 -$1"):J->IsFused()?TEXT("하이브리드"):U.bStash?TEXT("창고 보관 중"):TEXT("장착 중"),396,584,308,57,19,J->bIsCursed?Violet:Mint);
        Btn("close",0,TEXT("닫기"),1362,249,152,49);
        for(int i=0;i<J->Abilities.Num();i++)
        {
            const auto& A=J->Abilities[i];
            const auto& D=G.Joker(A.JokerId);
            float y=308+121*i;
            Text(D.DisplayName+TEXT("   Lv.")+N(A.Level),744,y,749,53,24,Gold,ETypeFace::Body,-1);
            const FString Description=AbilityText(A);
            Paragraph(Description,745,y+49,733,70,22,Pearl,2);
        }
        Box(408,691,1101,3,Steel);
        if (!U.bStash)
        {
            Btn("order",-1,"<",409,738,78,64);
            Btn("order",1,">",497,738,78,64);
        }
        Btn("move",0,U.bStash?TEXT("부품 장착"):TEXT("창고로"),598,738,213,64,Mint,Ink);
        Btn("swap",0,TEXT("교환"),831,738,160,64,Steel);
        bool Merge=G.Match(*J).IsValid();
        Btn(Merge?FName("merge"):NAME_None,0,TEXT("동일합성"),1011,738,207,64,Merge?Violet:Well,Merge?Ink:Muted);
        Btn(J->bIsCursed?NAME_None:FName("sell"),0,J->bIsCursed?FString(TEXT("판매 불가")):TEXT("판매  ")+Dollars(G.SellPrice(*J)),1238,738,272,64,J->bIsCursed?Steel:Red,Ink,20);
        return;
    }
    bool Over=Id=="over", Win=Id=="won", Sell=Id=="sell", Exit=Id=="quit";
    Panel(477,298,966,479);
        Icon(Over?FName(*G.Joker("last_stand").TextureName):FName(Win?"T_Sym_crown":"T_UI_chip"),892,315,136);
    FString Title=Over?TEXT("스핀을 모두 사용했습니다"):Win?TEXT("모든 블라인드 클리어!"):Sell?TEXT("조커를 판매할까요?"):Exit?TEXT("게임을 종료할까요?"):TEXT("새 게임을 시작할까요?");
    if(Id=="new") Title=TEXT("기존 저장 데이터를 덮어쓰고 새 게임을 시작할까요?");
    if(Id=="erase") Title=TEXT("진행 세이브를 삭제할까요?");
    Text(Title,536,463,847,67,30,Win?Gold:Pearl);
    FString Desc=(Over||Win)?FString(TEXT("앤티 "))+N(G.Ante)+TEXT("   /   클리어 ")+N(G.Cleared)+TEXT("   /   라운드 점수 ")+ShortScore(G.RoundScore):
        Sell?TEXT("이 조커를 팔면 장착 부품과 창고에서 사라집니다."):TEXT("최고 기록은 유지되며 진행 중인 게임은 종료됩니다.");
    if(Id=="erase" || Id=="new") Desc=TEXT("현재 진행은 사라지며 최고 기록과 설정은 유지됩니다.");
    if(Exit) Desc=G.bAtMenu?TEXT("SLATRO를 종료합니다."):TEXT("진행 상태를 저장한 뒤 종료합니다.");
    Text(Desc,524,547,871,48,19,Muted);
    Btn(Over||Win?"menu":"close",0,Over||Win?TEXT("메인 메뉴"):TEXT("취소"),544,638,352,78);
    Btn(Id=="erase"?"eraseyes":Win?"next":Sell?"confirm":Exit?"exit":"restart",0,Id=="erase"?TEXT("진행 삭제"):Win?TEXT("무한 모드 계속"):Sell?TEXT("판매"):Exit?TEXT("종료"):TEXT("새 게임 시작"),922,638,453,78,Gold,Ink,23);
}

void FTable::Effects()
{
    if (!U.bReducedMotion && U.ParticleImage && U.ParticleType>=0)
    {
        float L=U.ParticleType==2?425.f:U.ParticleType==1?590.f:250.f;
        float x=U.ParticleType==2?277.f:U.ParticleType==1?1199.f:G.Display.Reel>=0?ReelCenter(G.Display.Reel):279.f;
        float y=U.ParticleType==2?572.f:U.ParticleType==1?543.f:615.f;
        FSlateBrush Sprite;
        Sprite.SetResourceObject(U.ParticleImage);
        Sprite.DrawAs=ESlateBrushDrawType::Image;
        FSlateDrawElement::MakeBox(Out,Z++,Place(x-L/2,y-L/2,L,L),&Sprite,ESlateDrawEffect::None,
            RGB(U.ParticleType==0?Mint:Gold,U.ParticleType==2?U.Flame*.6f:FMath::Max(U.Fusion,U.Spark)));
    }
    if (!U.bReducedMotion && U.Flame>0)
    {
        for (int i=0;i<62;i++)
        {
            float T=FMath::Frac(U.Clock*2.1f+i*.618f);
            float X=77+(i*101)%389;
            Box(X,579-T*107,9,15+13*(1-T),T<.55f?Gold:Red,0,(1-T)*U.Flame);
        }
    }
    float K=FMath::Max(U.Spark,U.Fusion);
    if (!U.bReducedMotion && K>0)
    {
        bool Forge=U.Fusion>0;
        float X=Forge?1198:G.Display.Reel>=0?ReelCenter(G.Display.Reel):279;
        float Y=Forge?543:615;
        for (int i=0;i<(Forge?42:15);i++)
        {
            float Angle=i*2.4f;
            float Radius=(Forge?325:115)*(1-K*.8f)*(1-(i%4)*.09f);
            float Size=(Forge?16:10)*K;
            Box(X+Radius*FMath::Cos(Angle),Y+Radius*FMath::Sin(Angle),Size,Size,i%3?Gold:Pearl,1,K);
        }
        if (Forge && K>.5f) for (int j:{-1,1}) Image(G.Textures.FindRef("T_UI_logo"),X-69+j*564*(K-.5f),Y-69,138,138);
    }
    if (G.bOverloading)
    {
        const float T=U.bReducedMotion?1.f:FMath::Clamp((U.Clock-U.OverloadStart)/G.OverloadSeconds,0.f,1.f);
        const float Burn=1.f-FMath::Square(1.f-T);
        const float Wave=FMath::Sin(T*UE_PI);
        const float X=ReelCenter(2), Y=AxisY;
        Box(ReelLeft,ReelTop,ReelWidth,ReelHeight,Ink,6,.27f+.21f*Wave);
        for(int i=0;!U.bReducedMotion && i<24;i++)
        {
            const float A=i*2.39996f;
            const float R=FMath::Frac(T*1.7f+i*.619f);
            Box(X+(390+143*R)*FMath::Cos(A),Y+(100+85*R)*FMath::Sin(A),
                9+R*12,6,i%3?Gold:Red,1,1-R);
        }
        Box(X-417,Y-104,834,208,Ink,16,.98f);
        Rim(X-417,Y-104,834,208,T<.23f?Red:Gold,4);
        for(int j=0;j<2;++j)
        {
            const float Left=X+(j?252:-378);
            for(int i=0;i<6;++i)
                Box(Left+22*i,Y-57,13,39,T*9>i?Gold:0x843432,2);
        }
        Text(TEXT("기계 과부하"),X-235,Y-87,470,79,43,Red);
        Text(TEXT("고속 집계   +")+N(G.FastJokers)+TEXT("회"),X-345,Y-6,690,57,27,Pearl);
        for(int i=0;i<38;i++) Box(X-379+20*i,Y+62,17,15,i<38*Burn?Gold:Steel,2);
        Box(X-379+744*Burn,Y+58,15,23,Pearl,2);
    }
    if (!G.Notice.IsEmpty() && FPlatformTime::Seconds()<G.NoticeUntil)
    {
        Box(547,26,821,90,Ink,16,.98f);
        Box(549,29,9,83,Gold,4);
        Text(G.Notice,580,40,759,61,21,Gold);
    }
}

}

int32 USlatroHUDWidget::NativePaint(const FPaintArgs& Args,const FGeometry& Geo,const FSlateRect& Bounds,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const
{
    using namespace SlatroArt;
    int32 Base=Super::NativePaint(Args,Geo,Bounds,Out,Layer,Style,bEnabled);
    if (!Game || !InterfaceFont || !FX) return Base;
    const FVector2f Size=Geo.GetLocalSize();
    const FVector2f Virtual(1920,1080);
    const float Scale=CabinetScale(Size);
    if (Scale<=0) return Base;
    const FVector2f Shift=FVector2f(FMath::Sin(Clock*175),FMath::Cos(Clock*122))*Shake;
    auto Child=Geo.MakeChild(Virtual,FSlateLayoutTransform(Scale,(Size-Virtual*Scale)*.5f+Shift));
    Hits.Reset();
    FTable D{*this,*Game,Geo,Out,Base+1};
    D.Box(0,0,Size.X,Size.Y,0x0B3833);
    D.Image(Game->bAtMenu && TitleFelt?TitleFelt.Get():Felt.Get(),0,0,Size.X,Size.Y);
    if(Game->bAtMenu) return D.Z;
    // The procedural felt fills the viewport independently of cabinet aspect.
    D.Canvas=Child;
    D.Header();
    D.Score();
    if (Game->Phase==Phase::HubShopAndEvents) D.Hub(); else D.Machine();
    D.Tray();
    if(bSettings || Modal=="reels") {Hits.Reset();return D.Z;}
    D.Dialog();
    D.Effects();
    D.PartTip();
    D.ScoreDetails(false);
    D.Scanlines();
    if (bFontProof && Clock<3)
    {
        const FString Sample=TEXT("다람쥐 헌 쳇바퀴에 타고파. 1234567890");
        D.Panel(290,254,1340,575);
        D.Text(Sample,334,288,1252,80,33,Pearl);
        D.Text(Sample,334,381,1252,80,33,Gold,FTable::ETypeFace::Bold);
        D.Text(TEXT("가나다라마바사   ㄱㄴㄷ   ᄀᄂᄃ   한글   +25 칩   ×1.5 배수   $10   100%"),334,480,1252,68,24,Mint);
        D.Inset(344,576,1232,198);
        D.Paragraph(TEXT("릴 커스텀에서 칸을 고른 뒤 심볼 교체·추가·삭제·강화 중 하나를 선택하고 적용하세요."),381,597,764,145,24,Pearl,3);
        D.Paragraph(Sample,1193,597,338,145,19,Muted,4);
    }
    return D.Z;
}

int32 USlatroPanelWidget::NativePaint(const FPaintArgs& Args,const FGeometry& Geo,const FSlateRect& Bounds,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const
{
    using namespace SlatroArt;
    const int32 Base=Super::NativePaint(Args,Geo,Bounds,Out,Layer,Style,bEnabled);
    if(!Host || !Host->Game || !Host->InterfaceFont) return Base;
    const FVector2f Size=Geo.GetLocalSize(), Virtual(1920,1080);
    const float Scale=USlatroHUDWidget::CabinetScale(Size);
    if(Scale<=0) return Base;
    auto Child=Geo.MakeChild(Virtual,FSlateLayoutTransform(Scale,(Size-Virtual*Scale)*.5f));
    FTable D{*Host,*Host->Game,Child,Out,Base+1};
    Host->Hits.Reset();
    if(PageId=="WBP_MainMenu")
    {
        D.MainMenu();
        D.ScoreDetails(false);
        if(Host->bSettings) {Host->Hits.Reset();return D.Z;}
        if(!Host->Modal.IsNone()) D.Dialog();
    }
    else if(PageId=="WBP_SettingsModal")
    {
        D.SettingsModal();
        if(Host->Modal=="erase") D.Dialog();
    }
    else D.Dialog();
    D.Effects();
    D.Scanlines();
    return D.Z;
}
