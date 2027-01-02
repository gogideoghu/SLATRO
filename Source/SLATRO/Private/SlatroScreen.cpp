#include "SlatroHUDWidget.h"
#include "SlatroCabinet.h"
#include "SlatroKeywords.h"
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
uint32 AlloyFor(ESlatroRarity Tier)
{
    constexpr uint32 Alloys[]={0xB1C2CE,0x50E9AC,0x62C9FF,Gold};
    return Alloys[int32(Tier)];
}
FString N(int64 V)
{
    FString S=LexToString(V);
    for (int i=S.Len()-3;i>0;i-=3) S.InsertAt(i,TEXT(","));
    return S;
}
FString Dollars(int64 V) {return TEXT("$")+N(V);}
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
FString TargetLabel(double Raw)
{
    return ShortScore(FMath::CeilToDouble(Raw));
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

    using Tool=SlatroBench::EPart;
    using Station=SlatroBench::EStation;
    SlatroBench::FPlan Mounts;
    bool Physical() const { return Mounts.Station!=Station::Idle; }
    void Open(Station Mode)
    {
        if (!U.bWorkshopView || !U.Drum || !U.Drum->Worktop) return;
        const auto Id=U.Modal;
        if (Mode==Station::Terminal && (Id=="gears" || Id=="wild" || Id=="controls" || Id=="energy" ||
            Id=="station" || Id=="facility" || Id=="reels")) Mode=Station::Toolboard;
        Mounts.Station=Mode;
        Image(U.Drum->Worktop,960-SlatroBench::Width/2,540-SlatroBench::Height/2,SlatroBench::Width,SlatroBench::Height,true);
        if (Mode==Station::Console)
        {
            Mounts.Add(Tool::Console,11,94,1882,955,-25,G.Phase==Phase::MapSelect?0xB2EECD:0xFBD7B4);
            Mounts.Add(Tool::Case,28,118,1847,916,-31,0x778383);
            Mounts.Add(Tool::Glass,44,129,464,888,-34,0xD1C5AD);
        }
        if (Mode==Station::Console)
            Mounts.Add(Tool::Case,54,22,1788,92,-36,0x89918C);
        if (Mode==Station::Terminal || Mode==Station::Toolboard)
        {
            // Two telescopic risers pin even the short option panels to the desk.
            for (int Side:{-1,1})
            {
                Mounts.Add(Tool::Glass,920+Side*219,604,80,432,-19,0xB7976C);
                Mounts.Add(Tool::Case,863+Side*219,1020,194,36,-22,0x93816D);
            }
            Mounts.Add(Tool::Case,540,1041,840,39,-25,0x5A534B);
        }
    }
    void Present()
    {
        if (Physical()) U.Drum->Present(Mounts);
        Mounts.Station=Station::Idle; // Remaining tips and effects belong above the glass.
    }
    void Switch(float X,float Y,float W,float H,uint32 Color,bool Hot)
    {
        const bool Paddle=W>=3.5f*H || Mounts.Station==Station::Toolboard ||
            (Mounts.Station==Station::Play && (Y<120 || Y>=935));
        Mounts.Add(Paddle?Tool::Paddle:Tool::Key,X,Y,W,H,Hot && !U.bReducedMotion?-66.f:-64.f,Color);
        if (Hot) Rim(X+2,Y+1,W-4,H-2,0xFFDE81,3.f);
    }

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
    void Icon(FName Id,float x,float y,float size,float maxWidth=0)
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
        // Align the visible silhouette, not the transparent 512px canvas. Draw the whole
        // texture at its native aspect ratio. Wider emblems may use the horizontal gutter.
        if (const FVector4* B=G.CartridgeBounds.Find(Id))
        {
            const float W=maxWidth>0?maxWidth:size;
            const float Scale=FMath::Min(W/float(B->Z-B->X),size/float(B->W-B->Y));
            x+=size*.5f-float(B->X+B->Z)*.5f*Scale;
            y+=size*.5f-float(B->Y+B->W)*.5f*Scale;
            size=512.f*Scale;
        }
        Image(G.Textures.FindRef(Id),x,y,size,size);
    }
    enum class ETypeFace { Body, Bold, Logo };
    FSlateFontInfo FontFor(ETypeFace Style,float Pt) const
    {
        return U.InterfaceStyle(Pt,Style!=ETypeFace::Body);
    }
    void Text(const FString& Input,float x,float y,float w,float h,float Pt,uint32 c=Pearl,ETypeFace Style=ETypeFace::Body,int align=0,FName Context=NAME_None)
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
        if(U.SessionStep>0 && !U.bLayoutWarning && (Size.X>w+.5f || Size.Y>h+3.5f || Font.Size<14.f) &&
           (U.SessionMode.ToString().StartsWith(TEXT("Keyword")) || U.SessionMode=="BayProof" || U.SessionMode.ToString().StartsWith(TEXT("Station")) || U.SessionMode.ToString().StartsWith(TEXT("Energy")) || U.SessionMode.ToString().StartsWith(TEXT("Drive")) || U.SessionMode.ToString().StartsWith(TEXT("Gear")) || U.SessionMode.ToString().StartsWith(TEXT("Wild")) || U.SessionMode.ToString().StartsWith(TEXT("Map")) || U.SessionMode.ToString().StartsWith(TEXT("Circuit"))))
        {
            U.bLayoutWarning=true;
            UE_LOG(LogTemp,Warning,TEXT("SLATRO text check %s %.1fx%.1f in %.1fx%.1f size=%.1f"),*S,Size.X,Size.Y,w,h,float(Font.Size));
        }
        float Left=x+(align<0 ? 0 : (align>0?w-Size.X:(w-Size.X)*.5f));
        FSlateDrawElement::MakeText(Out,Z++,Place(Left,y+(h-Size.Y)*.5f,Size.X,Size.Y),S,Font,ESlateDrawEffect::None,RGB(c));
        if (Context.IsNone()) return;
        for (const auto& Span:SlatroKeywords::Spans(G,Context,S))
        {
            const float L=Left+Measure->Measure(S.Left(Span.Start),Font).X;
            const float R=Left+Measure->Measure(S.Left(Span.Start+Span.Length),Font).X;
            const uint32 Accent=FParse::HexNumber(*G.Keyword(Span.Id)->Tint);
            Box(L,y+(h+Size.Y)*.5f-2,R-L,2,Accent,1);
            if (U.Modal=="card" && Hover(L,y,R-L,h)) FocusTerm(Span.Id,L,y,R-L,h);
        }
    }
    // Keep full words and parenthetical modifiers together.
    void Paragraph(FString S,float x,float y,float w,float h,int Pt,uint32 c,int Rows,int align=-1,FName Context=NAME_None)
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
            const int Paren=S.Left(end).Find(TEXT(" ("),ESearchCase::CaseSensitive,ESearchDir::FromEnd);
            if(Paren>0 && !S.Mid(Paren,end-Paren).Contains(TEXT(")"))) end=Paren;
            if(end==0) end=lo;
            Lines.Add(S.Left(end).TrimEnd());
            S=S.Mid(end).TrimStart();
        }
        Lines.Add(S);
        const float Step=h/Rows;
        y+=(h-Step*Lines.Num())*.5f;
        for (const FString& Line:Lines)
        {
            Text(Line,x,y,w,Step,Pt,c,ETypeFace::Body,align,Context);
            y+=Step;
        }
    }
    void ShopEffect(FName Id,FString S,float x,float y)
    {
        // Expose the full rule on hover. Preserve the value and its unit on one line.
        TArray<FString,TInlineAllocator<3>> Lines;
        FString Prefix,Amount;
        if (Id=="solo_drive" && S.Split(TEXT(" · "),&Prefix,&Amount))
            Lines={TEXT("스핀 후"),TEXT("릴 하나 재회전"),Amount};
        else if (Id=="all_in_jackpot" && S.Split(TEXT(" ×"),&Prefix,&Amount))
            Lines={TEXT("포 오브 어 카인드"),TEXT("또는 잭팟"),TEXT("×")+Amount};
        else if (Id=="resonance_amp" && S.Split(TEXT("오른쪽 릴 "),&Prefix,&Amount))
            Lines={TEXT("연결된 두 릴이"),TEXT("같은 심볼로 득점"),TEXT("오른쪽 ")+Amount};
        else if (Id=="dual_reader" && S.Split(TEXT("심볼 "),&Prefix,&Amount,ESearchCase::CaseSensitive,ESearchDir::FromEnd))
            Lines={TEXT("득점 심볼 중"),TEXT("기본 칩 최고"),Amount};
        else if (Id=="memory_core" && S.Split(TEXT(" · "),&Prefix,&Amount))
            Lines={TEXT("직전 정산"),TEXT("심볼 하나 복원"),Amount};
        else if (Id=="symbol_copier" && S.Split(TEXT(" · "),&Prefix,&Amount))
            Lines={TEXT("이웃 릴에"),TEXT("심볼 복사"),Amount};
        else if (Id=="enhance_copier" && S.Split(TEXT(" · "),&Prefix,&Amount))
            Lines={TEXT("득점 칸의 강화"),TEXT("옆 릴에 임시 복제"),Amount};
        else if (Id=="full_restore" && S.Split(TEXT(" · "),&Prefix,&Amount))
            Lines={TEXT("직전 정산"),TEXT("한 줄 복원"),Amount};
        else if ((Id=="gear_dynamo" || Id=="conversion_dynamo") && S.Split(TEXT(" +"),&Prefix,&Amount))
        {
            Lines={Id=="gear_dynamo"?TEXT("릴 연동마다"):TEXT("WILD 변경당"),TEXT("전력 +")+Amount};
        }
        else if ((Id=="heat_gen" || Id=="friction_gear" || Id=="overvoltage") && S.Split(TEXT(" 열 +"),&Prefix,&Amount))
            Lines={Prefix,TEXT("열 +")+Amount};
        else if (Id=="reel_gen" && S.Split(TEXT(" 전력 +"),&Prefix,&Amount))
            Lines={TEXT("주 정산"),TEXT("득점 릴마다"),TEXT("전력 +")+Amount};
        else if (Id=="electric_control" && S.Split(TEXT(" · "),&Prefix,&Amount))
            Lines={Prefix,Amount};
        else if (Id=="electric_motor" && S.Split(TEXT(" · "),&Prefix,&Amount))
        {
            FString Gain,Rule;
            Amount.Split(TEXT(" · "),&Gain,&Rule);
            Lines={Prefix,Gain,Rule};
        }
        else if (Id=="compound_plant" && S.Split(TEXT(" 영구 "),&Prefix,&Amount))
            Lines={TEXT("전력 소비 시"),TEXT("스핀 발전량"),TEXT("영구 ")+Amount};
        else if (Id=="immortal_engine" && S.Split(TEXT(" 배율 "),&Prefix,&Amount))
            Lines={TEXT("소비한 열당"),TEXT("영구 배율"),Amount};
        else if (Id=="critical_mass" && S.Split(TEXT(" · "),&Prefix,&Amount))
            Lines={TEXT("열 100 이상"),TEXT("전부 방출"),Amount};
        else if (Id=="runaway" && S.Split(TEXT(" ×"),&Prefix,&Amount))
            Lines={TEXT("열 50 이상"),TEXT("득점 심볼마다"),TEXT("×")+Amount};
        else if (Id=="overclock" && S.Split(TEXT(" 릴 "),&Prefix,&Amount))
            Lines={TEXT("열 20 소비"),TEXT("주 정산 득점 릴"),Amount};
        else if (Id=="discharge" && S.Split(TEXT(" ×"),&Prefix,&Amount))
            Lines={TEXT("전력 전부 소비"),TEXT("전력당"),TEXT("×")+Amount};
        else if (Id=="interest_coil" && S.Split(TEXT(" +"),&Prefix,&Amount))
            Lines={TEXT("$10 이상"),TEXT("보유하고 통과"),TEXT("+")+Amount};
        else if (S.Split(TEXT(" 배수 ×"),&Prefix,&Amount))
        {
            // Keep the factor together and avoid wrapping a Korean suffix onto its own line.
            const FString Factor=TEXT("배수 ×")+Amount;
            if (Id=="symmetry_xmult") Lines={TEXT("1·5번과 2·4번"),TEXT("모두 대칭"),Factor};
            else if (Id=="foil_overclock") Lines={TEXT("페이라인 강화"),TEXT("2개 이상"),Factor};
            else if (Id=="nudge_overdrive") Lines={TEXT("이번 스핀 너지"),TEXT("2회 이상"),Factor};
            else if (Id=="no_nudge_zen") Lines={TEXT("이번 스핀"),TEXT("너지 미사용"),Factor};
            else if (Id=="poly_conductor") Lines={TEXT("폴리·홀로"),TEXT("심볼마다"),Factor};
            else if (Id=="rainbow_xmult") Lines={TEXT("페이라인 심볼"),TEXT("5종 모두 다름"),Factor};
            else
            {
                Prefix.RemoveFromEnd(TEXT(" 시"));
                Prefix.RemoveFromEnd(TEXT("에서"));
                Lines={Prefix,Factor};
            }
        }
        else if(S.RemoveFromEnd(TEXT(" (기본 ×1)")) && S.Split(TEXT(" 배율 "),&Prefix,&Amount))
        {
            Prefix.RemoveFromStart(TEXT("장착한 "));
            if(Id=="minimalist") Lines={TEXT("빈 카트리지"),TEXT("슬롯당 ")+Amount,TEXT("기본 배율 ×1")};
            else Lines={Prefix,TEXT("배율 ")+Amount,TEXT("기본 ×1")};
        }
        else if(Id=="blueprint" && S.Split(TEXT(" 모든 능력 "),&Prefix,&Amount))
            Lines={TEXT("오른쪽 카트리지"),TEXT("모든 능력"),Amount};
        else if((Id=="odd_reels" || Id=="even_reels") && S.Split(TEXT(" +"),&Prefix,&Amount))
        {
            FString Chips,Mult;
            Amount.Split(TEXT(" · "),&Chips,&Mult);
            Lines={Id=="odd_reels"?TEXT("홀수 득점 릴당"):TEXT("짝수 득점 릴당"),TEXT("+")+Chips,Mult};
        }
        else if(Id=="piggy_bank" && S.Split(TEXT(" +"),&Prefix,&Amount))
            Lines={Prefix,TEXT("+")+Amount};
        else if(Id=="clone_center") Lines={TEXT("3번 릴 심볼을"),TEXT("2·4번 릴에"),TEXT("임시 복사")};
        else if(Id=="midas_ticket") Lines={TEXT("중앙 무작위 1칸"),TEXT("영구 골드 강화"),TEXT("+$4")};
        else if(Id=="poly_beam") Lines={TEXT("중앙 무작위 1칸"),TEXT("영구 폴리 강화"),TEXT("배수 ×1.5")};
        else if(S.Split(TEXT(" · "),&Prefix,&Amount))
        {
            int32 Plus=Prefix.Find(TEXT(" +"));
            if(Plus<0) Plus=Prefix.Find(TEXT(" ×"));
            if(Plus>0)
            {
                FString Condition=Prefix.Left(Plus);
                if (Id=="reel_trimmer") Condition=TEXT("줄인 릴 칸당");
                else if (Id=="streak_capacitor") Condition=TEXT("직전 족보 반복");
                else if (Id=="boss_hunter") Condition=TEXT("엘리트·보스전");
                else if (Id=="combo_scholar") Condition=TEXT("족보 레벨당");
                Lines={Condition,Prefix.Mid(Plus+1),Amount};
            }
            else if(Amount.Find(TEXT(" +"))>0)
            {
                const int At=Amount.Find(TEXT(" +"));
                Lines={Prefix,Amount.Left(At),Amount.Mid(At+1)};
            }
            else Lines={Prefix,Amount};
        }
        else if((S.EndsWith(TEXT(" 배수")) || S.EndsWith(TEXT(" 칩"))) &&
                S.Split(TEXT(" +"),&Prefix,&Amount,ESearchCase::CaseSensitive,ESearchDir::FromEnd))
        {
            // Never strand a unit on a separate line from its number.
            if(Measure->Measure(Prefix,FontFor(ETypeFace::Body,18)).X>156.f && Prefix.Contains(TEXT(" ")))
            {
                const int Space=Prefix.Find(TEXT(" "),ESearchCase::CaseSensitive,ESearchDir::FromEnd);
                Lines={Prefix.Left(Space),Prefix.Mid(Space+1),TEXT("+")+Amount};
            }
            else Lines={Prefix,TEXT("+")+Amount};
        }
        else
        {
            Paragraph(S,x,y,156,84,18,Muted,3,0,Id);
            return;
        }
        for(int i=0;i<Lines.Num();i++)
            Text(Lines[i],x,y+14*(3-Lines.Num())+28*i,156,28,18,Muted,ETypeFace::Body,0,Id);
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
        if (Physical())
        {
            const bool Mechanical=Mounts.Station==Station::Toolboard;
            if ((Mechanical || Mounts.Station==Station::Terminal) && !Mounts.Parts.ContainsByPredicate(
                [](const auto& P){return P.Type==Tool::Monitor || P.Type==Tool::Console;}))
            {
                const uint32 Coat=U.Modal=="wild"?0xEFCCB2:U.Modal=="energy"?0x9CD2E3:
                    U.Modal=="gears" || U.StationId=="gear_forge"?0xFFD694:0xB6DBBE;
                Mounts.Add(Mechanical?Tool::Console:Tool::Monitor,x-24,y-22,w+48,U.Modal=="station"?837:h+49,-31,Mechanical?Coat:0xFFFFFF);
                for (int Side:{-1,1})
                    Mounts.Add(Tool::Gauge,x+w*.5f+Side*(w*.5f-64)-27,y+h+9,54,6,-38,
                        Side==1?Mint:0x707675);
            }
            const bool Small=w<500 && h<300;
            Mounts.Add(Tool::Case,x,y,w,h,Small?-49.f:-41.f,Small?0x98A9AB:0x879699);
            Box(x+6,y+6,w-12,h-12,c,4,Mechanical?.16f:.25f);
            if (edge!=Edge) Rim(x+2,y+2,w-4,h-4,edge,3);
            return;
        }
        Box(x-4,y-4,w+8,h+14,Ink,r+4);
        Box(x,y,w,h,edge,r);
        Box(x+3,y+4,w-6,h-7,c,r-2);
        Box(x+14,y+3,w-28,2,Snow,1,.24f);
        Box(x+10,y+h-7,w-20,4,Ink,2,.52f);
        Shade(x+5,y+8,w-10,FMath::Min(70.f,h*.48f),.14f);
    }
    void Inset(float x,float y,float w,float h,float r=9)
    {
        if (Physical())
        {
            Mounts.Add(Tool::Glass,x,y,w,h,-46,0xBDCDD2);
            return;
        }
        Box(x,y+3,w,h,Steel,r);
        Box(x,y,w,h,Ink,r);
        Box(x+3,y+4,w-6,h-7,Well,r-2);
        Shade(x+5,y+4,w-10,h*.4f,.67f);
    }
    // Opaque Slate paint on a control row would hide the physical switch
    // under its caption. Always put the backing behind the key in the capture.
    void ControlRow(float x,float y,float w,float h,float r)
    {
        if (Physical()) Mounts.Add(Tool::Glass,x,y,w,h,-47,0xDAE0CE);
        else Box(x,y,w,h,Deck,r);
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
        if (Physical()) Switch(x,y-Rise,w,h,Enabled?c:0x343935,Hot && Enabled);
        else if(!Enabled)
        {
            Box(x-3,y-3,w+6,h+10,Ink,R+3);
            Box(x,y,w,h+3,Deck,R);
            Box(x+6,y+h*.25f,4,h*.5f,Steel,2);
            Box(x+w-10,y+h*.25f,4,h*.5f,Steel,2);
        }
        else
        {
            Box(x-3,y-3,w+6,h+10,Ink,R+3);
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
    void Lever(bool Available);
    void NudgeKey(int r,bool Up,bool Enabled);
    void WildPicker();
    void GearForge();
    void GearPanel();
    void FacilityPanel();
    void DrivePanel();
    void GearRail();
    void Cog(float X,float Y,float Size,uint32 Color,bool Installed=true);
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
                Box(X+x*S,Y+y*S,w*S,h*S,Lit?0x90FFDC:0x213840,1*S,Lit?1.f:.29f);
            };
            Segment(0,5,0,29,7); Segment(1,32,5,7,26); Segment(2,32,35,7,26);
            Segment(3,5,59,29,7); Segment(4,0,35,7,26); Segment(5,0,5,7,26);
            Segment(6,5,29.5f,29,7);
        }
    }
    void Header();
    void Particle(float x,float y,float size,uint32 tint,float opacity)
    {
        if (!U.ParticleImage || opacity<=0.f) return;
        FSlateBrush Sprite;
        Sprite.SetResourceObject(U.ParticleImage);
        Sprite.DrawAs=ESlateBrushDrawType::Image;
        FSlateDrawElement::MakeBox(Out,Z++,Place(x-size/2,y-size/2,size,size),&Sprite,
            ESlateDrawEffect::None,RGB(tint,opacity));
    }
    void ScoreGlow();
    void Score();
    void ScoreDetails(bool Pinned);
    void Tray(bool Service=false);
    void BossGuide()
    {
        if (!U.Modal.IsNone()) return;
        const bool Map=G.Phase==Phase::MapSelect;
        if (Map && U.MapFocus!=INDEX_NONE) return;
        if (Map?!Hover(784,376,728,88):!Hover(840,314,691,49)) return;
        const auto Id=Map?G.UpcomingBoss():G.Boss;
        if (Id!=ESlatroBossGimmick::Overdrive) return;
        const TCHAR* Effects[]={
            TEXT("자석 · 2·4번 릴이 같은 방향으로 이동"),TEXT("시계 · 3번 릴 정지 후 한 칸 이동"),
            TEXT("역순 · 오른쪽부터 정산"),TEXT("표적 · 표적 심볼로 득점한 릴마다 배수 +6"),
            TEXT("행 전환 · 상단 → 하단 → 중앙 순환"),TEXT("변이 · 체리를 세븐으로 판독"),
            TEXT("메아리 · 직전 정산의 첫 득점 심볼 복원"),TEXT("클러치 · 첫 기어를 번갈아 차단·연결"),
            TEXT("발전 · 너지당 전력 +3 및 배수 +4"),TEXT("용광로 · 열 +10 · 배수 +3 · 다음 목표에 기본값의 10% 추가"),
            TEXT("공명 · 직전 족보 반복 시 주 배수 ×1.6")};
        const float Y=Map?465:367;
        Panel(708,Y,952,536,Deck,Edge,12);
        Text(TEXT("작동 순서   /   이전 효과 유지   /   매 스핀 주 배수 +2 누적"),728,Y+12,912,48,21,Gold);
        for (int32 I=0;I<int32(UE_ARRAY_COUNT(Effects));++I)
        {
            const bool Active=!Map && I<G.Circuit.Turn;
            const float Top=Y+61+I*41;
            Box(736,Top,68,37,Active?Mint:Ink,6);
            Text(N(I+1),736,Top,68,37,18,Active?Ink:Muted);
            Text(Effects[I],826,Top,808,37,19,Active?Mint:Pearl,ETypeFace::Body,-1);
        }
    }
    void Machine();
    void Hub();
    void Board();
    void RouteStatus();
    void RouteBrief(int32 Id,TConstArrayView<int32> Choices);
    void Rewards();
    void MainMenu();
    void SettingsModal();
    void Scanlines();
    void Dialog();
    void Effects();
    FString AbilityText(const FJokerAbilityInstance& A) const;
    FName HintContext=NAME_None;
    FSlateRect HintAnchor{};
    void Area(FName Id,float X,float Y,float W,float H)
    {
        if (Hover(X,Y,W,H)) { HintContext=Id; HintAnchor=FSlateRect(X,Y,X+W,Y+H); }
    }
    void FocusTerm(FName Id,float X,float Y,float W,float H);
    void Glossary();
    void CardGuide(const FJokerCardInstance& J);
    void Summaries(const TArray<FName>& Terms,float X,float Y,float W);
    void PartTip();
    void Housing(float x,float y,float w,float h,ESlatroRarity Tier,bool Power,bool Fused=false,bool Cursed=false);
    void Card(const FJokerCardInstance& J,float x,float y,float w,int Idx,bool bFloating=false);
    void FloatingCards();
    void ScoreNumbers();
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
    if (Physical())
    {
        for(int j=0;j<3;++j) Bar(94+18*j,48,12,40,15,j==0?Red:j==1?Gold:Mint);
        Text("SLATRO",165,25,271,89,41,Pearl,ETypeFace::Logo,-1);
        Btn("keywords",0,TEXT("도감 K"),486,39,272,53,0x354342,0x8EECD6);
        Btn("hands",0,TEXT("족보표"),831,39,272,53,0x424649);
        Btn("reels",0,TEXT("릴 구성"),1176,39,272,53,0x424649);
        Btn("optionsmenu",0,TEXT("메뉴"),1521,39,272,53,0x343636);
        return;
    }
    // Stamped nameplate and the service controls share the cabinet's top rail.
    Box(25,15,1869,1040,Ink,32,.42f);
    Box(30,14,1859,1030,Ink,30);
    Box(34,16,1851,1018,Edge,25);
    Box(38,22,1843,1007,Deck,22);
    Wash(51,27,1818,88,0x293C4B,0x182733);
    Box(45,114,1828,7,Ink,3);
    Box(46,122,1826,2,Steel);
    Bolt(61,70); Bolt(1858,70);
    for(int j=0;j<3;++j) Bar(88+21*j,48,15,45,15,j==0?Red:j==1?Gold:Mint);
    Text("SLATRO",174,25,271,96,46,Ink,ETypeFace::Logo,-1);
    Text("SLATRO",174,21,271,96,46,Pearl,ETypeFace::Logo,-1);
    // Secondary controls recede behind the active playfield.
    constexpr uint32 Key=0x304453;
    Btn("keywords",0,TEXT("도감 K"),455,42,330,54,0x244859,0x98E7F3,21);
    Btn("hands",0,TEXT("족보표"),800,42,330,54,Key,Pearl,21);
    Btn("reels",0,TEXT("릴 구성"),1145,42,330,54,Key,Pearl,21);
    Btn("optionsmenu",0,TEXT("메뉴"),1490,42,330,54,Slate,Pearl,21);
    // Connector rails are visible between subassemblies.
    for(int i=0;i<5;++i)
    {
        float x=ReelCenter(i);
        const bool Live=G.BayOrder(i+FMath::Clamp(U.Page,0,(G.MaxBagSlots-1)/5)*5)!=INDEX_NONE;
        const float Current=U.bReducedMotion?.5f:FMath::Frac(U.Clock*1.4f+i*.19f);
        Box(x-41,320,82,43,Ink,4);
        for(int j:{-1,1})
        {
            Box(x+27*j-6,322,12,38,Steel,2);
            Box(x+27*j-4,322,3,38,Edge,1);
        }
        Box(x-14,321,8,38,Live?Brass:Steel,1);
        Box(x+3,321,11,38,Live?0x19796E:Steel,1);
        if(Live)
        {
            Box(x-14,334,8,12,Gold,2);
            Box(x-2,333,21,17,Mint,6,.16f);
            Box(x+4,331+Current*12,9,7,Mint,2);
        }
    }
    Box(506,142,22,868,Ink,9);
    for(int i=0;i<5;i++)
    {
        Box(510,162+i*169,14,142,Steel,6);
        Box(513,166+i*169,4,134,Edge,2);
        Bolt(517,317+i*169);
    }
}

// Keep the jackpot burst behind the readouts, including the hand and level.
void FTable::ScoreGlow()
{
    if (U.bReducedMotion || U.Flame<=0.f) return;
    if (U.ParticleType==2) Particle(277,572,425,Gold,U.Flame*.36f);
    for (int i=0;i<32;i++)
    {
        const float T=FMath::Frac(U.Clock*2.1f+i*.618f);
        const float X=77+(i*101)%389;
        Box(X,571-T*72,8,12+10*(1-T),T<.55f?Gold:Red,0,.48f*(1-T)*U.Flame);
    }
}

void FTable::Score()
{
    const bool Boss=G.Boss!=ESlatroBossGimmick::None;
    const uint32 Accent=Boss?Red:(G.Ante>3?Violet:Gold);
    if (!Physical()) Panel(55,141,439,874,0x1B2A36);
    Box(71,157,407,122,Ink,12);
    Box(75,161,399,114,Boss?0x42232B:0x293B48,9);
    Box(75,161,99,114,Accent,8);
    Box(80,163,89,4,Pearl,2,.5f);
    Area("hud_run",86,174,88,87);
    Text("ANTE",83,173,82,31,17,Ink,ETypeFace::Bold);
    Text(N(G.Ante),82,198,85,66,37,Ink,ETypeFace::Bold);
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
        Text(G.BlindName.Left(Split),190,163,269,27,20,Pearl,ETypeFace::Bold,-1);
        Text(G.BlindName.Mid(Split+Skip).TrimStart(),190,188,269,27,20,Pearl,ETypeFace::Bold,-1);
    }
    else Text(G.BlindName,190,167,269,48,28,Pearl,ETypeFace::Bold,-1);
    Area("hud_goal",188,174,275,87);
    Text(TEXT("통과 보상"),191,214,150,34,18,Muted,ETypeFace::Bold,-1);
    Text(FString(TEXT("+"))+Dollars(G.BlindReward),338,212,118,37,22,Gold,ETypeFace::Bold,1);
    for(int i=0;i<3;i++) Box(192+90*i,255,84,7,Accent,2,i<=G.BlindIndex%3?1.f:.18f);
    ScoreGlow();
    if (Physical()) Inset(68,284,413,227);
    else
    {
        Box(72,290,405,221,Ink,10);
        Box(76,294,397,213,0x0B1923,7);
    }
    // Do not display 100% before the goal is reached.
    const bool Reached=G.RoundScore>=G.TargetScore;
    const double Percent=Reached?1.:FMath::Min(.99,double(G.RoundScore)/G.TargetScore);
    const bool SameLabel=!Reached && G.RoundScore>=10000000 && ShortScore(G.RoundScore)==TargetLabel(G.TargetScore);
    const FString Status=SameLabel?TargetLabel(G.TargetScore-G.RoundScore)+TEXT("점 남음"):N(int(100*Percent))+TEXT("%");
    Text(TEXT("현재 점수"),94,297,160,42,22,Mint,ETypeFace::Bold,-1);
    Text(Status,258,297,196,42,20,Reached?Gold:Muted,ETypeFace::Bold,1);
    Meter(G.RoundScore);
    Box(94,421,361,2,0x263A47);
    Text(TEXT("목표"),94,429,84,41,21,Pearl,ETypeFace::Bold,-1);
    Text(TargetLabel(G.TargetScore),179,421,275,54,32,Gold,ETypeFace::Bold,1);
    Box(94,480,360,14,0x263B49,3);
    if(Percent>0) Box(94,480,360*Percent,14,Reached?Gold:Mint,3);
    for(int i=1;i<10;i++) Box(93+i*36,480,3,14,Ink);

    const bool Empty=G.Hand.IsNone();
    Area("hud_hand",128,515,300,50);
    Area("hud_score",75,570,400,117);
    Area("hud_nudge",209,709,129,99);
    if (Empty)
    {
        Box(76,539,64,3,Steel);
        Box(409,539,64,3,Steel);
        Text(TEXT("점수 계산"),142,515,265,50,20,Muted,ETypeFace::Bold);
    }
    else
    {
        Text(G.Combo(G.Hand).DisplayName,80,513,290,54,25,Pearl,ETypeFace::Bold,-1);
        const int Level=G.ComboLevels.FindRef(G.Hand);
        if (Level>0) Text(TEXT("Lv.")+N(Level),373,515,98,51,19,Gold,ETypeFace::Bold,1);
    }
    // The readouts stay in the physical locations used by the score pops.
    for(int k=0;k<2;k++)
    {
        const float X=73+k*220;
        const float R=k?19.f:7.f;
        if (Physical()) Mounts.Add(Tool::Key,X-2,566,189,129,-57,k?0xD6424B:0x1688BB);
        else
        {
        Box(X-3,567,189,129,Ink,R+3);
        Box(X,570,183,121,k?0x872B3B:0x105278,R);
        Box(X,570,183,114,k?0xC43648:0x096FAE,R);
        Box(X+12,571,159,4,k?0xFF897D:0x65D5FF,2);
        }
        if(k)
        {
            Bar(X+40,589,6,18,17,0xFFDFCF);
            Bar(X+57,589,6,18,-17,0xFFDFCF);
        }
        else for(int n=0;n<3;n++) Box(X+48,587+n*8,23,5,0xBEEFFF,2);
        Text(k?TEXT("배수"):TEXT("칩"),X+67,577,79,41,21,Snow,ETypeFace::Bold);
        const double Value=k?G.Display.Mult:G.Display.Chips;
        Text(Empty?TEXT("0"):ShortFactor(Value),X+7,610,169,72,45,Snow,ETypeFace::Bold);
    }
    Bar(262,619,6,18,18,Pearl);
    Bar(280,619,6,18,-18,Pearl);
    const TCHAR* Labels[]={TEXT("스핀"),TEXT("너지"),TEXT("골드")};
    const uint32 Colors[]={Blue,Mint,Gold};
    for(int k=0;k<3;k++)
    {
        const float X=73+k*137;
        const uint32 Color=Colors[k];
        if (Physical()) Inset(X,707,129,102);
        else { Box(X,707,129,102,Ink,8); Box(X+3,710,123,96,Well,6); }
        Text(Labels[k],X+4,708,121,37,19,Muted,ETypeFace::Bold);
        Text(k==2?Dollars(G.Gold):N(k?G.NudgesLeft:G.SpinsLeft),X+5,738,119,62,35,Color,ETypeFace::Bold);
        Box(X+14,799,101,4,Color,2,.65f);
    }
    Inset(72,823,405,175);
    if ((G.Phase==Phase::Ready || G.Phase==Phase::Nudging || G.Phase==Phase::Spinning || G.Phase==Phase::Scoring) && G.EnergyVisible())
    {
        const auto& E=G.Energy;
        const float Pulse=U.bReducedMotion?0.f:FMath::Clamp(1.f-float(FPlatformTime::Seconds()-E.ChangedAt)*1.6f,0.f,1.f);
        for (int i=0;i<2;++i)
        {
            const float X=88+i*192;
            const uint32 Color=i?Gold:Blue;
            const int64 Gain=i?E.Heated:E.Produced,Cost=i?E.Cooled:E.Spent;
            Text(i?TEXT("열"):TEXT("전력"),X+2,831,57,42,20,Color,ETypeFace::Bold,-1);
            Text(ShortScore(i?E.Heat:E.Power),X+62,827,116,49,28,Pearl,ETypeFace::Bold,1);
            if (Physical())
            {
                const int64 Stored=i?E.Heat:E.Power;
                // 5 power / 10 heat per indicator. The counter stays exact above the dial.
                for (int J=0;J<9;++J) Mounts.Add(Tool::Gauge,X+20*J,875,15,7,-54,
                    Stored>J*(i?10:5)?Color:Steel);
            }
            else Box(X,876,178,3+4*Pulse,Color,1,.3f+.7f*Pulse);
            const FString Inflow=TEXT("+")+ShortScore(Gain), Outflow=TEXT("-")+ShortScore(Cost);
            if (Inflow.Len()>5 || Outflow.Len()>5)
                Text(Inflow+TEXT("  ")+Outflow,X,884,178,40,19,Muted,ETypeFace::Bold);
            else
            {
                Text(Inflow,X,884,88,40,19,Gain?Mint:Muted,ETypeFace::Bold,-1);
                Text(Outflow,X+90,884,88,40,19,Cost?0xFFA79B:Muted,ETypeFace::Bold,1);
            }
        }
        Area("hud_power",78,830,384,96);
        Btn(G.Busy()?NAME_None:FName("energy"),0,TEXT("자원 제어  P"),91,935,221,45,Blue,Ink,19);
        Btn("details",0,TEXT("기록  I"),326,935,132,45,Steel,Pearl,17);
        return;
    }
    Text(TEXT("최고 단일 스핀"),92,833,234,40,19,Muted,ETypeFace::Bold,-1);
    Btn("details",0,TEXT("상세  I"),337,835,117,35,Steel,Pearl,16);
    Text(ShortScore(G.Records.BestSpinScore),93,874,361,55,25,Pearl,ETypeFace::Bold,1);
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
        if(!U.Modal.IsNone() || U.bSettings || U.bSwapping || U.Drag.Active() || G.Busy() || G.Phase==Phase::Scoring) return;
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
    const double Scores[]={G.RoundScore,FMath::CeilToDouble(G.TargetScore),G.LastGain,G.RunBest,G.Records.BestSpinScore};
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
    if (A.JokerId=="immortal_engine") return G.Describe(A.JokerId,A.Level)+TEXT(" · 현재 ×")+Factor(A.StoredMult);
    if (A.JokerId=="compound_plant") return G.Describe(A.JokerId,A.Level)+TEXT(" · 현재 +")+Factor(A.StoredMult);
    if (A.JokerId=="super_bank" && A.Level>1)
        return TEXT("전력 전부 보존 · 전력이 있으면 +")+Factor(10.*(G.EffectiveLevel(A.Level)-1.))+TEXT(" 칩");
    if (D.InitialStoredMult<=0)
    {
        FString Detail=G.Describe(A.JokerId,A.Level);
        if (A.JokerId=="adaptive_memory")
            Detail+=TEXT(" · 누적 +")+Factor(A.StoredMult)+TEXT(" 칩");
        if (A.Level>1)
        {
            if (A.JokerId=="reverse_cpu") Detail.ReplaceInline(TEXT(" · +"),TEXT(" · 역방향 시 +"));
            if (A.JokerId=="variable_bus") Detail.ReplaceInline(TEXT(" · +"),TEXT(" · 행 혼합 시 +"));
            if (A.JokerId=="upper_sensor" || A.JokerId=="lower_sensor")
                Detail.ReplaceInline(TEXT(" · +"),TEXT(" · 해당 줄 사용 시 +"));
        }
        return Detail;
    }
    return FString(TEXT("현재 ×"))+Factor(A.StoredMult)+
        (A.JokerId=="vampire_reel"?TEXT("   강화 칸당 +"):TEXT("   정산당 +"))+
        Factor(D.Value*G.EffectiveLevel(A.Level));
}

#include "SlatroGlossary.inl"

void FTable::Housing(float x,float y,float w,float h,ESlatroRarity Tier,bool Power,bool Fused,bool Cursed)
{
    const uint32 Alloy=AlloyFor(Tier);
    if (Physical())
    {
        const bool Short=h<180;
        const bool Raise=Short && !U.bReducedMotion && !U.Drag.bMoving && Hover(x,y,w,h);
        Mounts.Add(Short?Tool::Cartridge:Tool::Node,x,y,w,h,Raise?-62.f:-57.f,0xF2ECDA);
        Mounts.Add(Tool::Gauge,x+w*.25f,y+2,w*.5f,5,-60,Alloy);
        if (!Short) Rim(x+4,y+4,w-8,h-8,Alloy,2);
    }
    else
    {
    Box(x-3,y-3,w+6,h+10,Ink,10);
    Box(x,y,w,h,Alloy,8);
    Box(x+3,y+4,w-6,h-7,Steel,6);
    Box(x+5,y+5,w-10,h-10,Deck,5);
    Box(x+10,y+1,w-20,2,Pearl,1,.5f);
    }
    if(Fused)
    {
        // Parallel traces remain distinct even on a cursed module.
        for(float Side:{x+5,x+w-10})
        {
            Box(Side-4,y+15,13,h-30,Mint,5,.20f);
            Box(Side,y+13,5,h-26,Mint,2);
        }
        Box(x+10,y+20,w-20,3,Gold,1);
        Box(x+10,y+h-7,w-20,3,Mint,1);
    }
    for(float X:{x+9,x+w-9}) for(float Y:{y+9,y+h-9})
    {
        Box(X-5,Y-5,10,10,Ink,5);
        Box(X-3,Y-4,6,7,Muted,3);
        Box(X-3,Y-1,6,2,Steel);
    }
    const float Light=x+w-31;
    const float Flicker=Cursed && !U.bReducedMotion ? .68f+.24f*FMath::Sin(U.Clock*9.f)+.08f*FMath::Sin(U.Clock*17.f):1.f;
    // Count the lit contacts (one to four) even on a monochrome display.
    const uint32 Lamp=Alloy;
    Box(Light-14,y+6,28,15,Ink,6);
    if(Power || Cursed) Box(Light-17,y+2,34,23,Lamp,10,.24f*Flicker);
    const float Step=25.f/(int32(Tier)+1);
    for (int32 i=0;i<=int32(Tier);++i)
        Box(Light-12+i*Step,y+9,Step-2,9,Lamp,1,Power?1.f:.88f);
    if(Cursed)
    {
        for(int i=0;i<3;i++)
            Box(Light-23-i*4,y+7+i*4,7,4,0xCD81FF,1,Flicker);
        Box(x+5,y+23,5,h-46,Violet,2,Flicker);
        Box(x+w-10,y+23,5,h-46,Violet,2,Flicker);
    }
}

void FTable::Card(const FJokerCardInstance& J,float x,float y,float w,int Idx,bool bFloating)
{
    const auto& A=J.Abilities[0];
    const auto& Data=G.Joker(A.JokerId);
    const bool Hot=!bFloating && Hit("card",Idx,x,y,w,143) && !U.Drag.bMoving;
    const bool Pulse=G.Phase==Phase::Scoring && G.Display.JokerIndex==Idx && !U.bStash;
    const bool Active=U.Selected==J.InstanceUid || U.Second==J.InstanceUid;
    const float T=!bFloating && !U.bStash && U.SeatedCartridge==J.InstanceUid?U.SeatPhase():1.f;
    const float Seat=FMath::SmoothStep(0.f,.54f,T);
    const float Bounce=FMath::SmoothStep(.54f,1.f,T);
    const float Snap=-17.f*(1.f-Seat)+12.f*Bounce*(1.f-Bounce);
    const uint32 Alloy=AlloyFor(Data.Tier());
    if(T<1.f) Inset(x,y,w,144);
    if(!U.bReducedMotion) y+=T<1.f?Snap:Hot?-5.f:Pulse?-U.Spark*10.f:0.f;
    if(Active || Pulse || Hot || T<1.f)
    {
        const uint32 Tint=Active?Gold:T<1.f?Mint:Pearl;
        if (Physical()) Rim(x-4,y-4,w+8,151,Tint,4);
        else Box(x-6,y-6,w+12,160,Tint,11);
    }
    const bool InBay=bFloating && U.Drag.bMoving?U.Drag.From.Container==ESlatroCardContainer::Equipped:!U.bStash;
    Housing(x,y,w,144,Data.Tier(),InBay,J.IsFused(),J.bIsCursed);
    if (!Physical())
    {
        Box(x+13,y+23,w-26,72,0xC4BA9F,5);
        Box(x+13,y+23,w-26,69,Pearl,5);
    }
    const int32 Count=J.Abilities.Num();
    if(Count==1) Icon(*Data.TextureName,x+(w-63)*.5f,y+26,63,FMath::Min(w-32.f,88.f));
    else
    {
        const float Size=FMath::Min(w-66.f,62.f);
        Icon(*Data.TextureName,x+13+(w-60-Size)*.5f,y+58-Size*.5f,Size);
        for(int k=1;k<Count;++k)
        {
            const float Y=y+(Count==2?40.f:24.f+34*(k-1));
            Box(x+w-50,Y,35,34,Deck,5);
            Box(x+w-48,Y+2,31,30,Mint,4);
            Icon(*G.Joker(J.Abilities[k].JokerId).TextureName,x+w-46,Y+3,27);
        }
    }
    Text("L"+N(A.Level),x+17,y-1,46,25,15,Alloy,ETypeFace::Bold,-1);
    const int Break=Data.DisplayName.Find(TEXT(" "));
    if(Break>0 && Measure->Measure(Data.DisplayName,FontFor(ETypeFace::Bold,16)).X>w-22)
    {
        Text(Data.DisplayName.Left(Break),x+10,y+92,w-20,22,16,Pearl,ETypeFace::Bold);
        Text(Data.DisplayName.Mid(Break+1),x+10,y+112,w-20,22,16,Pearl,ETypeFace::Bold);
    }
    else Text(Data.DisplayName,x+10,y+94,w-20,37,18,Pearl,ETypeFace::Bold);
    if (InBay && G.DisabledCard(Idx))
    {
        Box(x+4,y+4,w-8,133,Ink,7,.62f);
        Box(x+9,y+41,w-18,46,Ink,6);
        Text(TEXT("작동 정지"),x+10,y+42,w-20,44,18,Red,ETypeFace::Bold);
        Rim(x+4,y+4,w-8,134,Red,3);
    }
    if (!Physical()) for(int Pin=0;Pin<6;Pin++)
        Box(x+w*.5f-28+10*Pin,y+134,6,8,T<1.f?Mint:Brass,1);
}

void FTable::FloatingCards()
{
    using BoxType=ESlatroCardContainer;
    const float T=U.GlideProgress();
    if (!U.Drag.Active() && U.Glide.Crossed() && U.Glide.Time>=0 && U.Clock-U.Glide.Time<1.7f &&
        U.Modal.IsNone() && !U.bSettings && U.bStash && G.CanManage())
    {
        const auto Bay=U.Glide.From.Container==BoxType::Equipped?U.Glide.From:U.Glide.To;
        const auto Store=U.Glide.From.Container==BoxType::Stash?U.Glide.From:U.Glide.To;
        Panel(702,338,865,70,Well,Edge,10);
        auto Result=[&](FSlatroCardSlot Place,float X,uint32 Accent,const TCHAR* Label)
        {
            const auto* Item=G.CardAt(Place);
            Text(FString(Label)+TEXT(" ")+N(Place.Index+1),X,345,100,54,18,Accent,ETypeFace::Bold);
            if (Item)
            {
                const auto& D=G.Joker(Item->Abilities[0].JokerId);
                Icon(*D.TextureName,X+106,349,44);
                Text(D.DisplayName,X+161,345,210,54,18,Pearl,ETypeFace::Bold,-1);
            }
            else Text(TEXT("빈 칸"),X+111,345,200,54,18,Muted,ETypeFace::Body,-1);
        };
        Result(Bay,715,Mint,TEXT("장착"));
        Box(1108,349,3,48,Edge,1);
        Result(Store,1135,Gold,TEXT("창고"));
    }
    if (!U.Drag.bMoving && T>=1.f) return;
    const auto Container=U.Drag.bMoving?U.Drag.From.Container:U.TrayContainer();
    const auto& List=Container==BoxType::Stash?G.StorageStash:G.ActiveBag;
    const FSlatroBayLayout Layout{G.CardCapacity(Container)};
    for (FGuid Key:{U.Glide.Other,U.Drag.bMoving?U.Drag.Card:U.Glide.Card})
    {
        if (!Key.IsValid()) continue;
        const int32 Order=List.IndexOfByPredicate([Key](const auto& C){return C.InstanceUid==Key;});
        if (Order==INDEX_NONE) continue;
        const int32 Slot=G.CardSlot(Container,Order);
        if (!U.Drag.bMoving && Slot/5!=U.Page) continue;
        const FVector2f Start=Key==U.Glide.Other?U.Glide.OtherStart:U.Glide.Start;
        const FVector2f At=U.Drag.bMoving?U.Mouse-U.Drag.Grab:
            FMath::Lerp(Start,Layout.Socket(Slot).GetTopLeft2f(),T);
        const float W=U.Drag.bMoving?U.Drag.Width:Layout.Pitch()-14;
        Box(At.X+6,At.Y+8,W+3,147,Ink,10,.64f);
        Card(List[Order],At.X,At.Y,W,Order,true);
        if (U.Drag.bMoving)
        {
            const bool Valid=G.CanMoveCard(Key,U.Drag.From,U.Drag.Target);
            const bool Cross=Container!=U.TrayContainer();
            Rim(At.X-3,At.Y-3,W+6,150,Valid?Mint:Muted,3);
            FString Action=TEXT("원위치");
            if (U.Drag.SwitchAt>=0) Action=U.bStash?TEXT("장착 보기"):TEXT("창고 열기");
            else if (U.Drag.PageHover>=0) Action=TEXT("다음 쪽");
            else if (Valid)
            {
                if (G.CardAt(U.Drag.Target)) Action=TEXT("교환");
                else if (Cross) Action=U.bStash?TEXT("보관"):TEXT("장착");
                else Action=TEXT("이동");
            }
            const float X=At.X+W*.5f-61;
            Box(X,At.Y-39,122,32,Ink,6);
            Text(Action,X+2,At.Y-39,118,32,17,Valid?Mint:Pearl,ETypeFace::Bold);
        }
    }
}

void FTable::Tray(bool Service)
{
    if (Mounts.Station!=Station::Play) Panel(540,141,1324,184);
    Inset(551,151,219,158);
    Bolt(555,232); Bolt(764,232);
    const auto& List=U.bStash?G.StorageStash:G.ActiveBag;
    int Capacity=U.bStash?G.MaxStashSlots:G.MaxBagSlots;
    const FSlatroBayLayout Layout{Capacity};
    const int Pages=Layout.Pages();
    const int Page=FMath::Min(U.Page,Pages-1);
    const int Count=FMath::Min(Capacity-Page*5,5);
    const uint32 Label=U.bStash?Pearl:Ink;
    Area("hud_stash",557,235,206,69);
    Btn("bag",0,TEXT(""),558,161,204,72,U.bStash?Steel:Mint,Label,18);
    Text(TEXT("장착 카트리지"),562,162,196,35,21,Label,ETypeFace::Bold);
    Text(FString::Printf(TEXT("%d/%d"),G.ActiveBag.Num(),G.MaxBagSlots),565,195,85,32,18,Label,ETypeFace::Bold);
    Box(654,202,98,17,Ink,4);
    const int Segments=FMath::Clamp(G.MaxBagSlots,1,14);
    const float PitchX=92.f/Segments;
    for(int n=0;n<Segments;n++)
        Box(658+n*PitchX,206,PitchX-2,9,G.BayOrder(n)!=INDEX_NONE?Mint:Steel,2);
    Btn("stash",0,FString::Printf(TEXT("창고  %d/%d"),G.StorageStash.Num(),G.MaxStashSlots),558,246,204,50,U.bStash?Gold:Steel,U.bStash?Ink:Pearl,18);
    if (U.Drag.bMoving)
    {
        const float Y=U.bStash?161.f:246.f, H=U.bStash?72.f:50.f;
        const uint32 Accent=U.bStash?Mint:Gold;
        Rim(554,Y-4,212,H+8,Accent,3);
        if (U.Drag.SwitchAt>=0)
        {
            const float Progress=1.f-FMath::Clamp(float((U.Drag.SwitchAt-FPlatformTime::Seconds())/FSlatroCardDrag::TabDelay),0.f,1.f);
            Box(559,Y+H-6,202*Progress,6,Accent,2);
        }
    }
    // The partial last page uses the same physical socket pitch as the first.
    const float W=Layout.Pitch();
    for (int k=0;k<Count;k++)
    {
        int I=Page*5+k;
        const float x=Layout.Socket(I).Left;
        if (Physical()) Mounts.Add(Tool::Dock,x-5,151,W-4,165,-49,U.bStash?0xFFCE8D:0xCFDED7);
        const int32 Order=G.CardOrder({U.TrayContainer(),I});
        const bool Source=U.Drag.bMoving && U.Drag.From.Container==U.TrayContainer() && I==U.Drag.From.Index;
        const bool Target=U.Drag.bMoving && I==U.Drag.Target.Index && G.CanMoveCard(U.Drag.Card,U.Drag.From,U.Drag.Target);
        if (List.IsValidIndex(Order) && !Source)
        {
            const auto& Item=List[Order];
            if (U.GlideProgress()<1.f && (U.Glide.Card==Item.InstanceUid || U.Glide.Other==Item.InstanceUid))
            {
                Inset(x,159,W-14,145);
                Hit("card",Order,x,161,W-14,143);
            }
            else Card(Item,x,161,W-14,Order);
        }
        else
        {
            Inset(x,159,W-14,145);
            // Empty sockets stay quiet until they become valid drop targets.
            const float M=x+(W-14)*.5f;
            const bool Moving=U.Drag.bMoving;
            const uint32 Tint=Source?Gold:Target?Mint:Moving?Muted:0x8397A7;
            if (!Physical()) for(int n=0;n<6;n++) Box(M-27+n*10,165,5,9,0x786444,1);
            Box(x+10,190,4,83,0x304150,1); Box(x+W-28,190,4,83,0x304150,1);
            Text(FString::Printf(TEXT("%02d"),I+1),x+7,Moving?182:200,W-28,54,29,Tint,ETypeFace::Bold);
            if (Moving)
                Text(Source?TEXT("이동 중"):U.bStash?TEXT("보관"):U.Drag.From.Container==ESlatroCardContainer::Equipped?
                    TEXT("이동"):TEXT("장착"),x+7,237,W-28,37,18,Tint,ETypeFace::Bold);
            if (!Physical() || Moving) Box(M-27,284,54,5,Moving?Tint:Steel,2);
        }
        if (U.Drag.bMoving)
        {
            Rim(x-4,155,W-6,155,Source?Gold:Target?Mint:Edge,Target?5:2);
            if (Target) Box(x+10,309,W-34,6,Mint,2);
        }
    }
    if(Pages>1)
    {
        for(int k=Count;k<5;k++)
        {
            const float x=786+W*k;
            Box(x,160,W-14,145,Ink,8);
            Box(x+3,164,W-20,137,Slate,6);
            Bolt(x+15,177); Bolt(x+W-29,287);
            for(int j=0;j<5;j++)
            {
                Box(x+22,199+14*j,77,9,Steel,4);
                Box(x+22,197+14*j,77,8,Ink,4);
            }
        }
        Btn("page",(Page+1)%Pages,">",1460,205,40,50,Steel,Pearl,18);
    }
    if (!Service && G.Boss!=ESlatroBossGimmick::None && !G.IsService() && G.Phase!=Phase::MapSelect && G.Phase!=Phase::VictoryEndlessPrompt)
    {
        FString Hint=G.RuleHint();
        if (G.Boss==ESlatroBossGimmick::Overheat)
        {
            const int Step=FMath::Max(0,G.ScoredSpinsThisRound-int(G.Phase==Phase::Scoring));
            Hint=FString::Printf(TEXT("과열 회로   ·   이번 정산 배수 %d%%   ·   최소 1"),FMath::Max(0,100-14*Step));
        }
        if (G.Boss==ESlatroBossGimmick::HighVoltage && G.ActiveBag.Num()<2) Hint=TEXT("카트리지 1개 이하 · 정지한 카트리지 없음");
        Box(840,314,691,49,Ink,9);
        Box(843,317,685,43,Brass,7);
        Box(846,320,679,37,Well,6);
        const FName Emblem=G.BossIcon(G.Boss);
        if (Emblem.IsNone()) Bolt(860,338);
        else
        {
            const float Glow=U.bReducedMotion?0.f:2.f*FMath::Sin(U.Clock*4.f);
            Icon(Emblem,847-Glow,318-Glow,42+2*Glow);
        }
        Bolt(1511,338);
        Area(SlatroKeywords::Key(TEXT("boss"),*G.BossRow(G.Boss).BossGimmickId),893,318,603,40);
        Text(Hint,893,318,603,40,19,Gold,ETypeFace::Bold);
    }
    Box(1513,157,3,151,Steel);
    for (int k=0;k<2;k++)
    {
        float x=1538+155*k;
        bool Has=G.OwnedTickets.IsValidIndex(k);
        bool Hot=Hit(Has && !Service?FName("ticket"):NAME_None,k,x,163,141,141);
        if (Physical()) Mounts.Add(Has?Tool::Node:Tool::Glass,x,163,141,141,-52,Has?Gold:0xB8A589);
        else
        {
            Box(x,163,141,141,Has?Gold:0x6D6251,10);
            Box(x+2,165,137,137,Has?0x362C24:Well,9);
        }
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

void FTable::Lever(bool Available)
{
    constexpr float X=SlatroCabinet::Hub;
    const bool Focus=Available && U.LeverFocused();
    const bool Hot=Available && Hit("lever",0,X-51,358,102,550);
    if (Physical())
    {
        const uint32 Light=Focus?Mint:Hot?Pearl:Gold;
        if (Available)
        {
            Text(TEXT("스핀"),X-50,365,100,44,23,Light,ETypeFace::Bold);
            Box(X-49,856,98,42,Ink,4,.86f);
            Text(Focus?TEXT("SPACE"):TEXT("레버 L"),X-48,856,96,42,18,Light,ETypeFace::Bold);
            if (Focus || Hot)
            {
                for (int Side:{-1,1}) Box(X+Side*55-2,437,4,89,Light,2);
            }
            for (int J=0;J<2;++J) Chevron(X,747+J*38,0,1,Light,14+J*3,6);
        }
        return;
    }
    if(Focus) Rim(X-59,349,118,570,Mint,5);
    const float T=U.LeverPhase();
    const float Contact=FMath::SmoothStep(.8f,1.f,SlatroCabinet::Stroke(T,U.bReducedMotion));
    const uint32 Accent=Focus?Mint:Hot?0xFFDE87:Gold;
    Panel(X-54,354,108,560,Available?0x4C3824:Slate,Available?Accent:Edge,15);
    Inset(X-43,401,86,464,12);
    if(Available)
    {
        Box(X-46,362,92,37,Accent,6);
        Text(TEXT("스핀"),X-46,361,92,39,21,Ink,ETypeFace::Bold);
        Box(X-44,869,88,34,Ink,6);
        Text(Focus?TEXT("SPACE"):TEXT("레버 L"),X-41,868,82,34,17,Accent,ETypeFace::Bold);
    }
    else
    {
        for (int i : {-1,1})
        {
            Bolt(X+i*31,378);
            Bolt(X+i*31,888);
        }
        Box(X-17,373,34,10,Ink,5);
        Box(X-14,375,28,5,Contact>.5f?Gold:Steel,2);
        for (int i=-2;i<=2;++i) Box(X+i*8-2,880,4,14,Ink,2);
    }
    // Only the moving assembly is rendered in 3D. The bezel, label and
    // keyboard focus share the same layout and hit region as the other keys.
    constexpr float W=SlatroCabinet::TrackW, H=SlatroCabinet::TrackH;
    static_assert(AxisY==SlatroCabinet::CentreV);
    if (U.Drum && U.Drum->LeverPanel)
    {
        Image(U.Drum->LeverPanel,X-W/2,AxisY-H/2,W,H,true);
        if (!Available && T>=1.f) Box(X-W/2,AxisY-H/2,W,H,Ink,0,.23f);
    }
    else Grip(X,AxisY-SlatroCabinet::Travel,1.f,Available);
    if(Available)
    {
        const float Slide=U.bReducedMotion?0.f:3.f*FMath::Sin(U.Clock*3.f);
        Chevron(X,760+Slide,0,1,Accent,13,6);
        Chevron(X,791+Slide,0,1,Accent,17,6);
        Chevron(X,822+Slide,0,1,Accent,20,6);
    }
    else Chevron(X,838,0,1,Contact>.5f?Gold:Steel,12,5);
}

void FTable::NudgeKey(int r,bool Up,bool Enabled)
{
    const float x=ReelCenter(r), y=Up?397:871;
    if (Physical())
    {
        const float Half=!Up && (G.Gears.Installed() || G.Rule(ESlatroBossGimmick::Clutch))?44.f:84.f;
        const bool Hot=Hit(Enabled?(Up?FName("up"):FName("down")):NAME_None,r,x-Half,y-29,2*Half,58);
        const bool Chosen=Enabled && U.KeyboardReel==r;
        const auto Face=Hot?Gold:Chosen?Mint:Enabled?0x34665F:0x343C40;
        const auto Mark=Hot || Chosen?Ink:Enabled?Pearl:0x8D9B9B;
        const bool Moving=G.Phase==Phase::Nudging && U.Drum && U.Drum->Pressing(r,Up);
        const float Travel=Moving && !U.bReducedMotion?5.f:0.f;
        Mounts.Add(Tool::Key,x-Half,y-26+Travel,2*Half,49,-57+Travel*.23f,Face);
        if(G.LockedForNudge(r)) Text(TEXT("잠금"),x-40,y-22,80,42,18,Gold,ETypeFace::Bold);
        else Chevron(x,y-3+Travel,0,Up?-1:1,Mark,17,6);
        return;
    }
    if (!Up && (G.Gears.Installed() || G.Rule(ESlatroBossGimmick::Clutch)))
    {
        const bool Over=Hit(Enabled?FName("down"):NAME_None,r,x-45,y-29,90,58);
        const uint32 Tint=Over?Gold:Enabled?(U.KeyboardReel==r?Mint:0x356965):Steel;
        Box(x-44,y-25,88,54,Ink,7);
        Box(x-40,y-23,80,44,Tint,6);
        if (G.LockedForNudge(r)) Text(TEXT("잠금"),x-40,y-21,80,40,18,Ink,ETypeFace::Bold);
        else Chevron(x,y-1,0,1,Enabled?(Over || U.KeyboardReel==r?Ink:Pearl):0x8295A4,16,6);
        return;
    }
    const bool Hot=Hit(Enabled?(Up?FName("up"):FName("down")):NAME_None,r,x-88,y-29,176,58);
    const bool Chosen=Enabled && U.KeyboardReel==r;
    const uint32 Face=Hot?Gold:Chosen?Mint:Enabled?0x356965:0x21303D;
    const uint32 Mark=Hot || Chosen?Ink:Enabled?Pearl:0x708390;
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
    if (G.LockedForNudge(r)) Text(TEXT("잠금"),x-40,Top+1,80,38,18,Gold,ETypeFace::Bold);
    else Chevron(x,Top+20,0,Up?-1:1,Mark,16,6);
}

void FTable::Machine()
{
    const bool Ready=G.Phase==Phase::Ready, Nudge=G.Phase==Phase::Nudging, Scoring=G.Phase==Phase::Scoring;
    if (!Physical()) Panel(540,354,1208,560,0x30424F,Edge,17);
    constexpr float X=ReelLeft, Y=ReelTop, Width=ReelWidth, Height=ReelHeight;
    if (!Physical())
    {
    Box(X-15,Y-11,Width+30,Height+22,Ink,11);
    Box(X-10,Y-8,Width+20,Height+16,Edge,8);
    Box(X-6,Y-5,Width+12,Height+10,Ink,6);
    if (U.Drum && U.Drum->Panel) Image(U.Drum->Panel,X,Y,Width,Height,true);
    }
    // Illuminate the row being read. Auxiliary passes can use a different row.
    auto ActiveRow=[&](int R)
    {
        if (Scoring && G.Display.Reel==R) return G.Display.Row;
        return Nudge || Scoring?G.ReadRow(R):0;
    };
    auto Dim=[&](float Left,float Span,int Row)
    {
        if (Row!=-1)
        {
            Box(Left,Y,Span,LineTop-Y,Ink,0,.24f);
            Shade(Left,Y,Span,LineTop-Y,.74f);
        }
        if (Row!=1)
        {
            Box(Left,LineBottom,Span,Y+Height-LineBottom,Ink,0,.29f);
            Shade(Left,LineBottom,Span,Y+Height-LineBottom,.78f,true);
        }
        if (Row) Box(Left,LineTop,Span,LineBottom-LineTop,Ink,0,.56f);
    };
    bool CenterOnly=true;
    for (int R=0;R<5;++R) CenterOnly&=ActiveRow(R)==0;
    if (CenterOnly) Dim(X,Width,0);
    else for (int R=0;R<5;++R) Dim(X+R*Pitch,Pitch,ActiveRow(R));
    constexpr float RowY=LineTop+6, RowH=LineBottom-LineTop-9;
    bool HasWild=false, HasNudge=false;
    for (int r=0;r<5;r++)
    {
        const float x=X+r*Pitch;
        if (r && !Physical())
        {
            Box(x-7,Y,14,Height,Ink);
            Box(x-2,Y,3,Height,Steel);
        }
        const bool Scored=Nudge && G.EligibleFace(r);
        if(G.Phase!=Phase::Spinning)
        {
            const auto& S=G.Symbol(G.Cell(r,ActiveRow(r)).SymbolId);
            const float ChipY=ActiveRow(r)<0?LineTop-42:LineBottom-44+ActiveRow(r)*Height/3;
            Box(x+14,ChipY,64,31,Scored?0x096FAE:0x142C3E,5);
            Text(TEXT("+")+N(S.BaseChips),x+16,ChipY,60,31,18,Scored?Snow:Muted,ETypeFace::Bold);
        }
        const bool Enabled=G.CanNudge(r);
        HasNudge|=Enabled;
        NudgeKey(r,true,Enabled);
        NudgeKey(r,false,Enabled);
        const bool Noise=G.Noisy(r) && (Nudge || Scoring || G.Phase==Phase::Spinning);
        if (Noise)
        {
            Box(x+7,Y,Pitch-14,Height,Ink,5,.63f);
            const int32 Offset=U.bReducedMotion?0:int32(U.Clock*9)%13;
            for (int j=0;j<37;++j)
            {
                const int32 Drift=(Offset+j*13+7*j*j)%81;
                Box(x+14+Drift,Y+9+j*10,54+(j*19)%52,2+j%3,j%3?Violet:Blue,1,.45f);
            }
            Rim(x+7,RowY,Pitch-14,RowH,Violet,4);
            Box(x+19,AxisY-44,Pitch-38,88,Ink,7);
            Text(TEXT("노이즈"),x+22,AxisY-43,Pitch-44,45,22,Violet,ETypeFace::Bold);
            Text(TEXT("심볼 무효"),x+22,AxisY+1,Pitch-44,37,18,Pearl);
        }
        const float SelectedY=RowY+ActiveRow(r)*Height/3;
        if (Nudge && G.Boss>=ESlatroBossGimmick::Magnet)
        {
            using RuleId=ESlatroBossGimmick;
            const bool Marked=(G.Rule(RuleId::Magnet) && (r==1 || r==3)) ||
                (G.Rule(RuleId::Clock) && r==2 && !(G.HeldThisSpin & 4)) ||
                (r==G.Circuit.EchoReel && G.ReelIndices[r]==G.Circuit.EchoAt) ||
                (G.Rule(RuleId::Chameleon) && G.ReadFace(r).SymbolId==G.Circuit.Mark) ||
                (G.Rule(RuleId::Mutator) && G.Cell(r).SymbolId=="seven" &&
                 G.ReelStrips[r][G.ReelIndices[r]].SymbolId=="cherry");
            if (Marked)
            {
                Box(x+12,SelectedY+7,44,44,Ink,8);
                Icon(G.BossIcon(G.Boss),x+14,SelectedY+9,40);
            }
            if (G.Rule(RuleId::Mirror)) Chevron(x+Pitch*.5f,SelectedY+11,G.ReverseRead()?-1:1,0,Brass,10,4);
        }
        if (!Noise && Nudge && G.ReadRow(r)!=0)
        {
            Rim(x+8,SelectedY+4,Pitch-16,RowH-8,Gold,5);
            const float TagY=G.ReadRow(r)<0?LineTop-42:SelectedY+RowH-40;
            Box(x+Pitch-75,TagY,61,31,Ink,6);
            Text(TEXT("선택"),x+Pitch-75,TagY,61,31,17,Gold);
        }
        if ((Ready && (G.Drive.Held & (1<<r))) || (G.HeldThisSpin & (1<<r)))
        {
            Rim(x+7,RowY,Pitch-14,RowH,Gold,5);
            Box(x+14,RowY+9,68,34,Ink,5); Text(TEXT("고정"),x+14,RowY+9,68,34,18,Gold);
        }
        if (Scored)
        {
            Rim(x+5,SelectedY,Pitch-10,RowH,Mint,5);
            Box(x+Pitch*.5f-34,SelectedY+RowH-8,68,7,Mint,2);
        }
        if (!Noise && (Nudge || Scoring) && ((G.Boss==ESlatroBossGimmick::NoCherry && G.Cell(r,ActiveRow(r)).SymbolId=="cherry") ||
            (G.Boss==ESlatroBossGimmick::EdgeLock && (r==0 || r==4) && G.ScoredSpinsThisRound==(Scoring?1:0))))
        {
            Box(x+7,SelectedY,Pitch-14,RowH,Ink,0,.62f);
            Text(TEXT("무효"),x+20,SelectedY+RowH/2-27,Pitch-40,54,22,Red);
        }
        // Boss suppression affects the face. WILD is still selectable above it.
        if (G.Phase!=Phase::Spinning)
        {
            for (int32 j=-1;j<=1;++j)
            {
                if (!G.Cell(r,j).bWild) continue;
                const bool Active=j==0 && G.CanChooseWild(r);
                HasWild|=Active;
                const float Y0=RowY+7+j*Height/3;
                const bool Hot=Active && Hit("wild",r,x+7,RowY,Pitch-14,RowH);
                const bool Picked=j==0 && G.WildSelections.Contains(G.WildKey(r));
                const uint32 Accent=Active?(Hot?Pearl:Picked?Mint:Gold):Muted;
                if (Active)
                {
                    const float T=U.Clock-U.WildPulseAt;
                    if (!U.bReducedMotion && U.WildPulseReel==r && T>=0 && T<.34f)
                        Box(x+8,RowY+3,Pitch-16,RowH-6,Mint,5,.56f*(1.f-T/.34f));
                    Rim(x+10,RowY+3,Pitch-20,RowH-6,Ink,5);
                    Rim(x+11,RowY+4,Pitch-22,RowH-8,Accent,3);
                    Box(x+Pitch-83,RowY+RowH-41,69,34,Ink,6);
                    Text(Picked?TEXT("변경"):TEXT("선택"),x+Pitch-81,RowY+RowH-41,65,34,17,Accent,ETypeFace::Bold);
                }
                Box(x+Pitch-105,Y0,91,31,Ink,6);
                Box(x+Pitch-102,Y0+3,85,25,Accent,4);
                Text(TEXT("WILD"),x+Pitch-101,Y0+1,83,28,17,Ink,ETypeFace::Bold);
            }
        }
        if (Noise) continue;
        if (Scoring && G.Display.Reel==r) Rim(x+5,RowY+G.Display.Row*Height/3,Pitch-10,RowH,Blue,5);
        if (G.Phase!=Phase::Spinning)
            for (int j=-1;j<=1;j++)
            {
                const auto F=j==G.ReadRow(r)?G.ReadFace(r):G.Cell(r,j);
                if (F.EnhancementId.IsNone() && !(j==0 && G.Copies.Contains(r))) continue;
                const float Top=RowY+6+j*(Height/3);
                Box(x+12,Top,73,27,Ink,6);
                Text(F.EnhancementId.IsNone()?TEXT("복사"):G.Enhancement(F.EnhancementId).Label,x+12,Top,73,27,16,Gold,ETypeFace::Bold);
            }
    }
    // Flush brass rails terminate in two matching, non-interactive arrow plates.
    for (float y : {LineTop,LineBottom})
    {
        if (Physical()) { Box(X,y,Width,2,Gold,1,.71f); continue; }
        Box(X-6,y-2,Width+12,9,0x6F4724,2);
        Box(X-6,y,Width+12,5,Gold,1);
        Box(X-5,y,Width+10,2,0xFFEBAB);
    }
    for (int d : {-1,1})
    {
        const float a=d>0?X-22:X+Width+22;
        if (Physical()) { Chevron(a,AxisY,d,0,Gold,14,6); continue; }
        Bolt(a,397); Bolt(a,871);
        Box(a-16,AxisY-76,32,152,Ink,9);
        Box(a-13,AxisY-73,26,145,Steel,7);
        Box(a-13,AxisY-43,26,86,Well,5);
        Bolt(a,AxisY-58); Bolt(a,AxisY+58);
        Chevron(a,AxisY,d,0,Gold,15,6);
    }
    GearRail();
    const bool Pullable=U.CanPull() && !U.Drag.Active();
    Lever(Pullable);
    if (!Physical()) Panel(540,932,1324,84,Slate,Edge,12);
    else if (!G.CanSettle()) Inset(1131,938,722,70);
    Inset(552,942,566,61,8);
    Area("hud_luck",556,940,223,51);
    const uint32 LuckColor=G.LuckMeter>=60?Gold:Mint;
    Text(TEXT("행운 ")+N(G.LuckMeter)+TEXT("/100")+(G.LuckMeter>=60?TEXT(" MAX"):TEXT("")),556,942,219,43,19,LuckColor,ETypeFace::Bold);
    Box(577,987,181,7,Steel,3);
    Box(577,987,181*G.LuckMeter/100.f,7,LuckColor,3);
    Box(577+181*.6f,985,3,11,Pearl); // Luck reaches its normal sampling maximum at 60.
    Box(777,952,2,41,Steel);
    const bool Enabled=G.CanSettle() && !G.Busy() && !U.bSettings && U.Modal.IsNone() && !U.bSwapping;
    if (G.ControlAvailable()) Btn("controls",0,TEXT("기계 제어   C"),790,946,308,48,Blue,Ink,20);
    else
    {
        FString Hint;
        if (Ready && G.LastGain>0) Hint=TEXT("직전 스핀  +")+ShortScore(G.LastGain);
        else if (Nudge) Hint=HasWild?TEXT("WILD 칸을 눌러 선택"):HasNudge?
            (G.NudgesLeft>0?TEXT("화살표로 릴을 밀어보세요"):TEXT("무료 너지 가능")):TEXT("너지 없음");
        else if (Scoring) Hint=TEXT("정산 중");
        else if (G.Phase==Phase::Spinning) Hint=TEXT("회전 중");
        else if (Pullable) Hint=U.LeverFocused()?TEXT("선택 해제  ESC"):TEXT("레버 선택  L");
        const bool Boosted=G.Boost>1 && (Ready || Nudge);
        if (Boosted) Hint=FString::Printf(TEXT("이번 스핀  ×%d"),G.Boost);
        Text(Hint,786,944,323,58,20,Boosted?Gold:Ready && G.LastGain>0?Mint:Pearl);
    }
    // A status strip has no hit target. Only the live payout is a button.
    if (Enabled)
    {
        const float Rise=Hover(1136,941,714,63) && !U.bReducedMotion?2:0;
        Btn("settle",0,TEXT(""),1136,941,714,62,Mint,Ink);
        if (Physical()) Slits(1190,960-Rise,3);
        else for(int n=0;n<3;++n) Bar(1157+17*n,955-Rise,8,33,11,Ink);
        Text(TEXT("점수 정산"),1220,939-Rise,392,63,31,Ink,ETypeFace::Bold);
        Box(1631,950-Rise,200,42,Ink,7);
        Text("ENTER",1631,950-Rise,200,42,21,Mint,ETypeFace::Bold);
    }
    else if (Pullable)
    {
        const bool Focus=U.LeverFocused();
        const uint32 Color=Focus?Mint:Gold;
        Text(Focus?TEXT("Space로 레버를 당기세요"):TEXT("오른쪽 레버를 당기세요"),
            1148,939,587,64,24,Color,ETypeFace::Bold,1);
        Chevron(1770,970,1,0,Color,14,6);
        Chevron(1796,970,1,0,Color,14,6);
        Chevron(1822,970,1,0,Color,14,6);
    }
    else if (Scoring)
    {
        Text(G.Display.Caption,1150,940,674,62,23,Mint,ETypeFace::Bold);
    }
    else if (G.Phase==Phase::Spinning)
    {
        Text(G.NudgesLeft>0 || G.FreeNudge()?TEXT("멈춘 뒤 너지를 쓸 수 있어요"):TEXT("멈춘 뒤 점수를 정산하세요"),
            1150,940,674,62,21,Muted);
    }
    else if (Nudge) Text(TEXT("너지 중"),1150,940,674,62,21,Muted);
}

namespace
{
    const TCHAR* NodeName[]={TEXT("전투"),TEXT("엘리트"),TEXT("상점"),TEXT("작업장"),TEXT("? 이벤트"),TEXT("보스")};
    constexpr uint32 NodeColor[]={Blue,Gold,Mint,0x8CDDE5,Violet,Red};

    // The banner already states the rule. Use this space for its consequences.
    FString BossBrief(const USlatroGameSubsystem& G)
    {
        using B=ESlatroBossGimmick;
        switch (G.UpcomingBoss())
        {
        case B::HeavyLever: return TEXT("너지가 줄어듭니다. 연결한 릴은 한 번에 조정할 수 있습니다.");
        case B::NoCherry: return TEXT("체리 자체의 득점은 막혀도 족보 판정에는 포함됩니다.");
        case B::LessSpin: return TEXT("스핀이 줄어듭니다. 정산 전에 너지로 족보를 맞춰 보세요.");
        case B::TaxMan: return TEXT("정산마다 골드를 잃습니다. 골드가 부족하면 남은 만큼만 잃습니다.");
        case B::EdgeLock: return TEXT("첫 정산은 가운데 세 릴로 득점하세요. 이후에는 양 끝 릴로도 득점할 수 있습니다.");
        case B::Overheat: return TEXT("첫 정산은 배수 손실이 없습니다. 높은 배율을 초반에 노리세요.");
        case B::StaticNoise: return TEXT("멈춘 뒤 노이즈가 낀 릴을 확인하세요. 득점은 못 해도 족보 판정에는 포함됩니다.");
        case B::HighVoltage: return TEXT("핵심 카트리지를 오른쪽 끝에서 다른 자리로 옮겨 두세요.");
        case B::LockedReel: return TEXT("3번 릴 양쪽의 기어도 막힙니다. 좌우를 따로 조정하세요.");
        case B::Magnet: return TEXT("기어가 없어도 2·4번 릴 중 하나를 밀면 다른 릴도 따라 움직입니다.");
        case B::Mirror: return TEXT("5번 릴부터 읽습니다. 역방향 프로세서로 다시 뒤집을 수 있습니다.");
        case B::Generator: return TEXT("목표 점수에 증가분이 이미 반영됐습니다. 발전기 없이도 너지로 배수를 얻습니다.");
        case B::Furnace: return TEXT("두 번째 스핀에는 목표가 ")+TargetLabel(G.EncounterTarget(G.Ante,2,B::Furnace,2))+TEXT("점으로 오릅니다.");
        case B::Clock: return TEXT("3번 릴을 고정하면 자동 이동을 막을 수 있습니다.");
        case B::Echo: return TEXT("첫 득점 릴을 다음 스핀에 고정하면 심볼이 복원되지 않습니다.");
        case B::Mutator: return TEXT("릴 배열은 그대로입니다. 와일드에서 직접 고른 심볼이 우선합니다.");
        case B::Switch: return TEXT("두 번째 스핀은 상단, 세 번째는 하단을 정산합니다. 이후 중앙부터 반복합니다.");
        case B::Clutch: return TEXT("짝수 번째 스핀에는 첫 기어가 멈춥니다. 기어가 없으면 2·3번 릴에 적용됩니다.");
        case B::Resonance: return TEXT("목표 점수에 증가분이 이미 반영됐습니다. 주 페이라인에서 직전 족보를 노리세요.");
        case B::Chameleon: return TEXT("표적이 득점 릴에 있어야 합니다. 같은 표적을 여러 릴에서 맞춰 보세요.");
        case B::Overdrive: return TEXT("2·4번 릴 연동으로 시작합니다. 다음 스핀에 3번 릴 자동 이동이 더해집니다.");
        default: return G.BossRow(G.UpcomingBoss()).BossRule;
        }
    }
}

void FTable::RouteStatus()
{
    Panel(55,141,439,184);
    Panel(77,159,395,116,Ink,Gold,10);
    Text(TEXT("ANTE  ")+N(G.Ante),98,167,346,56,29,Gold,ETypeFace::Bold,-1);
    const int32 Floor=G.Route.Path.Num();
    Text(G.Phase==Phase::MapSelect?TEXT("다음 경로  ")+N(Floor+1)+TEXT("층"):TEXT("현재 위치  ")+N(Floor)+TEXT("층"),98,220,345,42,22,Pearl,ETypeFace::Body,-1);
    for (int i=0;i<6;i++) Box(83+65*i,293,57,10,i<Floor?Mint:Steel,2);

    // The board draws the briefing once the node positions are known.
    if (G.Phase==Phase::MapSelect) return;
    const float Height=G.PendingSpinPenalty?442.f:376.f;
    const float Y=686.f-Height*.5f;
    Panel(55,Y,439,Height);
    Inset(77,Y+22,395,156);
    Text(TEXT("보유 골드"),93,Y+34,363,46,22,Muted);
    Text(Dollars(G.Gold),93,Y+80,363,82,38,Gold,ETypeFace::Bold);
    Inset(77,Y+196,395,156);
    Text(TEXT("창고"),93,Y+208,363,46,22,Muted);
    Text(N(G.StorageStash.Num())+TEXT(" / ")+N(G.MaxStashSlots),93,Y+254,363,82,34,Pearl,ETypeFace::Bold);
    if (G.PendingSpinPenalty)
        Text(TEXT("다음 전투 스핀 -")+N(G.PendingSpinPenalty)+TEXT("회"),88,Y+364,370,58,21,Gold,ETypeFace::Bold);
}

void FTable::RouteBrief(int32 Id,TConstArrayView<int32> Choices)
{
    using Kind=ESlatroMapNodeType;
    const auto& R=G.Route;
    const auto Boss=G.UpcomingBoss();
    const bool Compare=Id==INDEX_NONE && Choices.Num()>1;
    if (Id==INDEX_NONE && Choices.Num()==1) Id=Choices[0];
    const bool Active=R.CanEnter(Id);
    const bool Past=R.Path.Contains(Id);
    const bool Current=Past && R.Current==Id;
    // Walk only the descendants of open exits. Saved nodes are ordered by floor.
    TArray<bool,TInlineAllocator<16>> Live;
    Live.Init(false,R.Nodes.Num());
    for (int32 I:Choices) Live[I]=true;
    for (int32 I=0;I<Id;++I)
        if (Live[I]) for (int32 Next:R.Nodes[I].Next) Live[Next]=true;
    const bool Reachable=Live.IsValidIndex(Id) && Live[Id];
    const uint32 StateColor=Compare || Active?Mint:Past?Gold:Reachable?Blue:Muted;
    const FString Status=Compare?N(Choices.Num())+TEXT("개 경로"):Active?TEXT("선택 가능"):
        Current?TEXT("현재 위치"):Past?TEXT("통과 완료"):Reachable?TEXT("이후 경로"):TEXT("진입 불가");
    Panel(55,354,439,664,Slate,Edge);
    Text(Compare?TEXT("경로 비교"):TEXT("경로 브리핑"),86,372,229,68,25,Pearl,ETypeFace::Bold,-1);
    Box(321,385,146,43,StateColor,6);
    Text(Status,326,385,136,43,18,Ink,ETypeFace::Bold);
    Box(80,448,389,2,Steel);

    auto Blind=[](Kind Type){return Type==Kind::Boss?2:Type==Kind::Elite?1:Type==Kind::Battle?0:INDEX_NONE;};
    auto Target=[&](int32 B)
    {
        const double Score=FMath::CeilToDouble(G.EncounterTarget(G.Ante,B,Boss));
        return Score<1.e12?ExactScore(Score):TargetLabel(Score);
    };
    auto Reward=[&](int32 B){return TEXT("+")+Dollars(G.ComputeBlindReward(G.Ante,B));};
    auto NextNames=[&](const FSlatroMapNode& Node)
    {
        FString Names;
        for (int32 Next:Node.Next)
        {
            if (!Names.IsEmpty()) Names+=TEXT(" · ");
            Names+=R.Nodes[Next].Type==Kind::Event?TEXT("이벤트"):NodeName[int32(R.Nodes[Next].Type)];
        }
        return Names;
    };
    if (Compare)
    {
        // Match the actual top-to-bottom ports, including like-typed branches.
        const float PitchY=378.f/Choices.Num();
        for (int32 I=0;I<Choices.Num();++I)
        {
            const auto& Node=R.Nodes[Choices[I]];
            const int32 K=int32(Node.Type), B=Blind(Node.Type);
            const float Y=467+PitchY*I, H=PitchY-11;
            Inset(77,Y,395,H);
            Box(85,Y+10,6,H-20,NodeColor[K],3);
            Text(NodeName[K],105,Y+8,139,43,22,NodeColor[K],ETypeFace::Bold,-1);
            const FString Value=B>=0?TEXT("목표 ")+Target(B):
                Node.Type==Kind::Shop?TEXT("카트리지 구매"):Node.Type==Kind::Workshop?TEXT("릴 편집"):TEXT("시설 2곳");
            Text(Value,248,Y+8,207,43,19,Pearl,ETypeFace::Bold,1);
            const FString Benefit=B>=0?TEXT("기본 ")+Reward(B)+(B==1?TEXT("  ·  고급 이상 + 티켓"):TEXT("  ·  카트리지 3택 1")):
                Node.Type==Kind::Shop?(G.Ante==1?TEXT("첫 칸 고급 이상 · 족보 강화"):TEXT("첫 칸 희귀 이상 · 족보 강화")):
                Node.Type==Kind::Workshop?TEXT("심볼 강화 · 기어 재배치"):TEXT("입장 시 시설 확인");
            Text(Benefit,105,Y+45,350,35,19,Pearl,ETypeFace::Body,-1);
            if (Choices.Num()==2)
            {
                Box(105,Y+92,347,2,Steel);
                Text(TEXT("다음 층"),105,Y+99,345,31,18,Muted,ETypeFace::Body,-1);
            }
            Text((Choices.Num()==2?FString():TEXT("다음 층  "))+NextNames(Node),
                105,Y+H-38,350,33,18,Muted,ETypeFace::Body,-1);
        }
    }
    else if (R.Nodes.IsValidIndex(Id))
    {
        const auto& Node=R.Nodes[Id];
        const int32 K=int32(Node.Type), B=Blind(Node.Type);
        const bool Final=Node.Type==Kind::Boss;
        Inset(77,467,395,365);
        Box(96,489,7,38,NodeColor[K],3);
        Text(Final?G.BossRow(Boss).DisplayName:FString(NodeName[K]),117,478,250,56,24,NodeColor[K],ETypeFace::Bold,-1);
        Text(N(Node.Floor)+TEXT("층"),373,480,77,51,19,Muted,ETypeFace::Bold,1);
        auto Row=[&](float Y,const FString& Label,const FString& Value,uint32 C)
        {
            Text(Label,98,Y,140,52,20,Muted,ETypeFace::Body,-1);
            Text(Value,238,Y,213,52,23,C,ETypeFace::Bold,1);
        };
        if (Past)
        {
            Row(561,TEXT("연결된 길"),N(Node.Next.Num())+TEXT("곳"),Pearl);
            Text(TEXT("이동 기록"),97,632,357,37,19,Muted,ETypeFace::Body,-1);
            const FString Prior=Node.Floor==1?FString(TEXT("시작")):FString(NodeName[int32(R.Nodes[R.Path[Node.Floor-2]].Type)]);
            Text(Prior+TEXT("  →  ")+NodeName[K],97,675,356,53,23,Gold,ETypeFace::Bold,-1);
        }
        else if (B>=0)
        {
            Row(543,Final?TEXT("첫 목표"):TEXT("목표 점수"),Target(B),Pearl);
            Row(599,TEXT("기본 보상"),Reward(B),Gold);
            if (Final)
            {
                Text(TEXT("통과 시 장착 슬롯 +1"),98,653,352,46,20,Mint,ETypeFace::Bold,-1);
                Box(98,706,353,2,Steel);
                Paragraph(BossBrief(G),98,712,352,112,19,Pearl,3);
            }
            else
            {
                Text(B==1?TEXT("고급 이상 3택 1 + 티켓"):TEXT("카트리지 3장 중 1장 선택"),98,662,352,49,21,Pearl,ETypeFace::Bold,-1);
                Text(TEXT("카트리지 대신 골드  +$3"),98,709,352,41,19,Muted,ETypeFace::Body,-1);
            }
        }
        else
        {
            const bool Shop=Node.Type==Kind::Shop, Edit=Node.Type==Kind::Workshop;
            const FString Title=Shop?TEXT("카트리지 5장 · 티켓 2장"):Edit?TEXT("릴 편집 · 기어 작업대"):TEXT("이벤트 시설 2곳");
            Text(Title,98,548,354,57,22,Pearl,ETypeFace::Bold,-1);
            const FString Detail=Shop?TEXT("바우처를 구매하거나 족보를 강화할 수 있습니다."):
                Edit?TEXT("심볼을 교체·추가·삭제하거나 강화할 수 있습니다."):
                TEXT("입장하면 두 시설이 공개됩니다. 각각 따로 이용할 수 있습니다.");
            Paragraph(Detail,98,607,350,104,20,Muted,3);
            const FString Note=Shop?(G.Ante==1?TEXT("첫 칸 고급 이상 보장"):TEXT("첫 칸 희귀 이상 보장")):
                Edit?TEXT("첫 교체 ")+Dollars(G.ReplacementPrice(0))+TEXT("  ·  기어 이동 무료"):TEXT("이용 조건은 시설마다 다릅니다");
            Text(Note,98,709,352,43,19,Mint,ETypeFace::Bold,-1);
        }
        if (!Final)
        {
            Box(98,762,353,2,Steel);
            const FString Path=!Reachable && !Past?TEXT("현재 경로에서 갈 수 없습니다"):
                Past && !Current?TEXT("이후  ")+FString(NodeName[int32(R.Nodes[R.Path[Node.Floor]].Type)]):
                TEXT("다음 층  ")+NextNames(Node);
            Text(Path,98,772,353,46,19,Muted,ETypeFace::Body,-1);
        }
    }

    const bool Warning=G.PendingSpinPenalty>0;
    const float H=Warning?94.f:139.f;
    Inset(77,853,395,H);
    Box(281,868,2,H-30,Steel);
    Text(TEXT("보유 골드"),84,858,190,H*.4f,19,Muted);
    Text(TEXT("창고"),288,858,177,H*.4f,19,Muted);
    Text(Dollars(G.Gold),86,853+H*.4f,185,H*.56f,30,Gold,ETypeFace::Bold);
    Text(N(G.StorageStash.Num())+TEXT(" / ")+N(G.MaxStashSlots),290,853+H*.4f,174,H*.56f,27,Pearl,ETypeFace::Bold);
    if (Warning) Text(TEXT("다음 전투 스핀 -")+N(G.PendingSpinPenalty)+TEXT("회"),85,951,379,51,20,Gold,ETypeFace::Bold);
}

void FTable::Board()
{
    const auto& Route=G.Route;
    Panel(540,354,1324,664,0x142E33,Edge);
    Inset(563,376,1278,88);
    Text(TEXT("경로 선택"),588,380,318,78,29,Mint,ETypeFace::Bold,-1);
    const auto& Preview=G.BossRow(G.UpcomingBoss());
    if (U.MapFocus==INDEX_NONE)
    {
        Area("hud_route",566,376,220,88);
        Area(SlatroKeywords::Key(TEXT("boss"),*Preview.BossGimmickId),786,376,720,88);
    }
    const FName Emblem=G.BossIcon(G.UpcomingBoss());
    if (!Emblem.IsNone()) Icon(Emblem,789,382,75);
    Text(Preview.DisplayName,874,378,623,42,22,Red,ETypeFace::Bold);
    Text(Preview.BossRule,864,419,643,40,18,Pearl);
    Text(TEXT("목표  ")+TargetLabel(G.EncounterTarget(G.Ante,2,G.UpcomingBoss())),1488,380,330,78,21,Gold,ETypeFace::Body,1);
    const bool Start=Route.Path.IsEmpty() && Route.HasSingleStart();
    const int32 NextFloor=Route.Path.Num()+1;
    TArray<int32,TInlineAllocator<3>> Choices;
    for (int32 Id=0;Id<Route.Nodes.Num();++Id) if (Route.CanEnter(Id)) Choices.Add(Id);
    for (int32 x=580;x<1830;x+=32) for (int32 y=524;y<942;y+=32) Box(x,y,3,3,0x365158,1);
    TArray<FVector2f> Pos;
    for (int32 F=1;F<=6;++F)
    {
        const float X=667+(F-1)*213;
        const bool Focus=F==NextFloor;
        if (Focus) Box(X-64,474,128,37,Mint,6);
        Text(N(F)+TEXT("층"),X-64,471,128,43,19,Focus?Ink:F<NextFloor?Gold:Muted,ETypeFace::Bold);
        int32 Count=0;
        for (const auto& Node:Route.Nodes) Count+=Node.Floor==F;
        for (int32 i=0;i<Count;++i) Pos.Add(FVector2f(X,720+(i-(Count-1)*.5f)*143));
    }

    // Chamfered circuit traces share a bus. Draw each layer's outlines before
    // its cores so the middle outlet of a three-way junction stays connected.
    enum class ETrace : uint8 { Idle, Preview, Visited, Live };
    for (ETrace Layer:{ETrace::Idle,ETrace::Preview,ETrace::Visited,ETrace::Live})
    {
        const uint32 Tint=Layer==ETrace::Live?Mint:Layer==ETrace::Visited?Gold:
            Layer==ETrace::Preview?0x58A8AE:0x56727B;
        for (bool Outline:{true,false}) for (int32 i=0;i<Route.Nodes.Num();++i)
        {
            for (int32 j:Route.Nodes[i].Next)
            {
                const ETrace State=i==Route.Current?ETrace::Live:Start && i==0?ETrace::Preview:
                    Route.Path.Contains(i) && Route.Path.Contains(j)?ETrace::Visited:ETrace::Idle;
                if (State!=Layer) continue;
                const FVector2f A=Pos[i], B=Pos[j];
                const float Mid=(A.X+B.X)*.5f;
                TArray<FVector2f> Wire;
                Wire.Add(Physical()?A+FVector2f(79,0):A);
                if (A.Y!=B.Y)
                {
                    const float Bend=B.Y>A.Y?11.f:-11.f;
                    Wire.Add({Mid-11,A.Y}); Wire.Add({Mid,A.Y+Bend});
                    Wire.Add({Mid,B.Y-Bend}); Wire.Add({Mid+11,B.Y});
                }
                Wire.Add(Physical()?B-FVector2f(79,0):B);
                const float Width=Layer==ETrace::Live?6.f:Layer==ETrace::Visited?5.f:3.f;
                if (Physical())
                {
                    for (int K=1;K<Wire.Num();++K)
                    {
                        const FVector2f Delta=Wire[K]-Wire[K-1], Centre=(Wire[K]+Wire[K-1])*.5f;
                        const float Length=Delta.Size()+3, Gauge=Outline?Width+6:Width;
                        Mounts.Add(Tool::Gauge,Centre.X-Length*.5f,Centre.Y-Gauge*.5f,Length,Gauge,
                            Outline?-43.f:-45.f,Outline?Ink:Tint,FMath::RadiansToDegrees(FMath::Atan2(Delta.Y,Delta.X)));
                    }
                    continue;
                }
                FSlateDrawElement::MakeLines(Out,Z++,Canvas.ToPaintGeometry(),Wire,ESlateDrawEffect::None,
                    RGB(Outline?Ink:Tint),true,Outline?Width+5.f:Width);
            }
        }
    }

    const bool Inspectable=U.Modal.IsNone() && !U.bSettings && !U.bSwapping && !U.Drag.Active();
    const bool Keyboard=Inspectable && Route.Nodes.IsValidIndex(U.MapFocus);
    int32 Inspect=Keyboard?U.MapFocus:Inspectable && Hover(786,376,1055,88)?Route.Nodes.Num()-1:INDEX_NONE;
    for (int32 i=0;i<Route.Nodes.Num();++i)
    {
        const auto& Node=Route.Nodes[i];
        const int32 K=int32(Node.Type);
        const float X=Pos[i].X-82, Y=Pos[i].Y-56;
        const bool Active=Route.CanEnter(i), Past=Route.Path.Contains(i);
        if (Active) Hit("node",i,X,Y,164,112);
        if (Inspectable && !Keyboard && Hover(X,Y,164,112)) Inspect=i;
        const bool Hot=Inspect==i;
        const uint32 Color=NodeColor[K];
        if (Active) Box(X-6,Y-6,176,124,Mint,14,Hot?.65f:.24f);
        if (Physical())
        {
            Mounts.Add(Tool::Node,X,Y,164,112,Hot?-56.f:-50.f,Active?0x9AFEDC:0xB0B7BC);
            Rim(X,Y,164,112,Hot?Pearl:Active?Mint:Past?Gold:Steel,Active?3:2);
        }
        else Panel(X,Y,164,112,Active?0x24464B:Well,Hot?Pearl:Active?Mint:Past?Gold:Steel,9);
        for(int Side=0;Side<2;++Side)
        {
            if ((!Side && Node.Floor==1) || (Side && Node.Floor==6)) continue;
            const float Port=X+Side*164;
            const bool Live=Side?i==Route.Current:Active;
            Box(Port-6,Y+48,12,16,Ink,4);
            Box(Port-3,Y+51,6,10,Live?Mint:Past?Gold:Edge,2);
        }
        for(int pin=0;pin<4;pin++) Box(X+54+16*pin,Y+3,10,6,Active?Gold:Brass,1);
        Text(NodeName[K],X+7,Y+14,150,46,21,Active||Past?Color:Muted,ETypeFace::Bold);
        const bool Combat=K<2 || K==5;
        const int32 Blind=K==5?2:K;
        const FString Label=Active?(Start?TEXT("> 시작"):TEXT("> 선택")):Past?(i==Route.Current?TEXT("현재 위치"):TEXT("통과")):
            Combat?TargetLabel(G.EncounterTarget(G.Ante,Blind,G.UpcomingBoss())):FString(TEXT("대기"));
        Box(X+18,Y+62,128,36,Active?Mint:Deck,5);
        Text(Label,X+19,Y+61,126,37,17,Active?Ink:Past?Gold:Muted,ETypeFace::Bold);
        if (Hot && Active && Node.Type==ESlatroMapNodeType::Shop && U.SessionMode=="MapStart") U.bProofHovered=true;
    }
    RouteBrief(Inspect,Choices);
    FString Hint=TEXT("마우스 또는 방향키로 살펴보세요  ·  밝은 경로만 선택할 수 있습니다");
    if (Inspect!=INDEX_NONE)
    {
        if (U.MapFocus==Inspect && Route.CanEnter(Inspect)) Hint=TEXT("방향키로 경로 확인  ·  ENTER로 선택한 곳에 입장");
        else if (Route.Path.Contains(Inspect)) Hint=TEXT("지나온 경로는 다시 선택할 수 없습니다");
        else if (Route.Nodes[Inspect].Type==ESlatroMapNodeType::Boss)
        {
            if (G.UpcomingBoss()==ESlatroBossGimmick::Overdrive)
                Hint=TEXT("위 보스 이름에 마우스를 올리면 작동 순서를 볼 수 있습니다");
            else Hint=TEXT("보스를 통과할 때 티켓 칸이 비어 있으면 티켓도 받습니다.");
        }
        else if (!Route.CanEnter(Inspect)) Hint=TEXT("미리보기  ·  이번 층에서 진입할 수 있는 경로는 민트색으로 표시됩니다");
        else if (Start) Hint=TEXT("첫 전투 보상 후 2층에서 ")+N(Route.Nodes[0].Next.Num())+TEXT("개 경로 중 하나를 선택합니다");
    }
    Box(568,935,1268,2,Steel);
    Box(572,950,211,42,Deck,6);
    Text(Start?FString(TEXT("시작 전투")):N(Choices.Num())+TEXT("개 경로"),574,949,207,44,19,Mint,ETypeFace::Bold);
    Text(Hint,800,938,1032,66,19,Pearl);
}

void FTable::Rewards()
{
    Panel(540,354,1324,664);
    const bool Elite=G.BlindIndex%3==1;
    Text(Elite?TEXT("엘리트 통과"):TEXT("전투 통과"),579,369,414,69,29,Gold,ETypeFace::Bold,-1);
    FString Bonus=TEXT("통과 보상  +")+Dollars(G.Payout);
    if (Elite && !G.BossTicket.IsNone())
        Bonus+=TEXT("    ·    ")+G.Tickets->FindRow<FSlatroTicketRow>(G.BossTicket,TEXT("Reward"))->DisplayName+
            (G.ReserveTickets.IsEmpty()?TEXT(" 획득"):TEXT(" 대기열에 보관"));
    Text(Bonus,933,369,879,69,20,Mint,ETypeFace::Body,1);
    for (int32 i=0;i<G.RewardChoices.Num();++i)
    {
        const auto Id=G.RewardChoices[i];
        const auto& D=G.Joker(Id);
        const float X=590+416*i;
        const uint32 Color=AlloyFor(D.Tier());
        const bool Hot=Hit("reward",i,X,457,388,409);
        Housing(X,457,388,409,D.Tier(),Hot);
        Box(X+22,486,344,138,Pearl,6);
        Icon(*D.TextureName,X+130,491,128,184);
        Text(D.Rarity+TEXT(" 카트리지"),X+20,627,348,39,19,Color);
        Text(D.DisplayName,X+18,665,352,52,26,Pearl,ETypeFace::Bold);
        Area(Id,X+20,625,348,159);
        Paragraph(G.Describe(Id,1),X+24,713,340,71,19,Muted,2,0,Id);
        Btn("reward",i,TEXT("선택"),X+23,790,342,54,Hot?Pearl:Color,Ink,21);
    }
    Text(TEXT("카트리지를 하나 고르거나 골드를 받으세요"),587,894,815,87,21,Muted,ETypeFace::Body,-1);
    Btn("skip",0,TEXT("건너뛰기  +$3"),1410,899,404,78,Steel,Gold,23);
}

void FTable::Hub()
{
    Panel(540,354,1324,664);
    const bool Legacy=G.Phase==Phase::HubShopAndEvents;
    const bool Workshop=G.Phase==Phase::Workshop;
    const bool ShowEvent=G.Phase==Phase::Event || (Legacy && U.bEvents);
    if (Legacy)
    {
        Btn("shop",0,TEXT("상점"),564,374,181,56,ShowEvent?Steel:Gold,ShowEvent?Pearl:Ink,21);
        Btn("events",0,TEXT("이벤트 스테이션"),763,374,280,56,ShowEvent?Violet:Steel,ShowEvent?Ink:Pearl,20);
        Btn("reels",0,TEXT("릴 커스텀"),1064,374,220,56,Mint,Ink,19);
        Text(TEXT("이전 진행 상태 복원"),1324,374,478,56,20,Muted,ETypeFace::Body,1);
    }
    else
    {
        Text(Workshop?TEXT("릴 작업장"):ShowEvent?TEXT("이벤트 스테이션"):TEXT("카트리지 상점"),573,368,550,68,30,Workshop?Mint:ShowEvent?Violet:Gold,ETypeFace::Bold,-1);
        if (ShowEvent && G.bLegacyGear && !G.Gears.Offers.IsEmpty())
            Btn("gears",0,G.Gears.bClaimed?TEXT("기어 제작소  ·  완료"):TEXT("기어 제작소  ·  무료 1회"),1310,371,509,55,G.Gears.bClaimed?Steel:Gold,G.Gears.bClaimed?Pearl:Ink);
        else Text(Workshop?TEXT("원하는 릴과 칸을 직접 편집합니다"):ShowEvent?TEXT("두 시설을 자유롭게 이용하세요"):
            G.Ante==1?TEXT("첫 칸  ·  고급 이상 보장"):TEXT("첫 칸  ·  희귀 이상 보장"),1125,372,694,62,21,Muted,ETypeFace::Body,1);
    }
    Box(560,448,1283,3,Steel);
    if (Workshop)
    {
        Inset(584,481,1234,374);
        for (int i=0;i<5;++i)
        {
            float x=612+i*238;
            Panel(x,512,220,205,Deck,Steel,9);
            Text(TEXT("릴 ")+N(i+1),x,521,220,39,20,Mint);
            Icon(*G.Symbol(G.Cell(i).SymbolId).TextureName,x+60,558,100);
            Text(N(G.ReelStrips[i].Num())+TEXT(" / 20칸"),x,657,220,47,19,Pearl);
        }
        Btn("reels",0,TEXT("릴 커스텀 열기"),627,749,547,78,Mint,Ink,24);
        Btn("gears",0,TEXT("기어 작업대"),1215,749,547,78,Gold,Ink,24);
    }
    else if (ShowEvent)
    {
        for (int i=0;i<2;i++)
        {
            float x=569+645*i;
            auto Id=G.ActiveEventStations[i];
            auto& Event=*G.EventStations->FindRow<FSlatroEventStationRow>(Id,TEXT("Event"));
            bool Forge=Id=="fusion_forge", Altar=Id=="upgrade_altar", Anvil=Id=="gambler_anvil";
            const bool Market=Id=="black_market", Bench=Id=="overclock_bench", Choice=G.IsChoice(Id);
            uint32 Color=Forge?Gold:Altar?0x68C1FF:Anvil||Market?Violet:Bench?Blue:Choice?Gold:Mint;
            if (Physical()) Mounts.Add(Tool::Node,x,476,617,401,-53);
            else Box(x,476,617,401,Ink,13);
            Box(x+4,480,609,389,Color,11,.092f);
            for(int j=0;j<4;j++) Box(x+172+j*23,500+j*15,273-j*46,164-j*30,Color,60,.05f);
            const FName EventIcon=G.Facility(Id)?FName(*Event.TextureName):Altar?FName("T_Ticket_poly_beam"):FName(*G.Joker(Forge?"fusion_reactor":Anvil?"compound_wizard":Market?"curse_eater":Bench?"neon_overdrive":Choice?"piggy_bank":"chain_reactor").TextureName);
            Icon(EventIcon,x+218,489,182);
            Area(SlatroKeywords::Key(TEXT("event"),Id),x+20,671,577,110);
            Text(Event.DisplayName,x+20,671,577,49,27,Color);
            Paragraph(Event.Description,x+24,719,569,62,19,Pearl,2,0);
            FString Label=G.Facility(Id)?FString(TEXT("무료 1회  ·  선택하기")):Choice?FString(TEXT("선택지 보기")):Id=="dismantle_bench"?FString(TEXT("분해하기")):TEXT("이용하기  ")+Dollars(G.StationCost(Id));
            if (Id=="gear_forge" && G.Gears.bClaimed)
                Btn("station",i,TEXT("이용 완료  ·  연결 보기"),x+85,787,447,56,Steel,Pearl,20);
            else if (G.ResolvedChoices.Contains(Id) || (Id=="dismantle_bench" && G.bDismantled)) Btn(NAME_None,0,TEXT("이용 완료"),x+85,787,447,56,Slate,Muted);
            else Btn("station",i,Label,x+85,787,447,56,Color,Ink,20);
        }
    }
    else
    {
        FString Detail;
        for (int i=0;i<8;i++)
        {
            const auto Id=G.Offers[i];
            const bool Sold=G.Sold(i) || Id.IsNone();
            const bool Can=!Sold && G.Gold>=G.OfferPrice(i);
            const FString Price=Sold?FString(TEXT("판매 완료")):(Can?FString(TEXT("구매 ")):FString(TEXT("가격 ")))+Dollars(G.OfferPrice(i));
            if (i>=5)
            {
                const float X=1486, Y=455+(i-5)*96;
                const bool Hot=!Sold && Hit("buy",i,X,Y,352,89);
                Inset(X,Y,352,87,7);
                if (Sold) {Text(Id.IsNone() && i==7?TEXT("모두 보유"):TEXT("판매 완료"),X,Y,352,87,19,Muted);continue;}
                const auto* T=i<7?G.Tickets->FindRow<FSlatroTicketRow>(Id,TEXT("Offer")):nullptr;
                const auto* V=i==7?G.Vouchers->FindRow<FSlatroVoucherRow>(Id,TEXT("Offer")):nullptr;
                Box(X+8,Y+12,64,63,Pearl,7);
                Icon(T?FName(*T->TextureName):FName("T_UI_logo"),X+10,Y+14,60);
                Text(T?TEXT("티켓"):TEXT("바우처"),X+82,Y+6,133,30,16,T?Blue:Gold,ETypeFace::Body,-1);
                Text(T?T->DisplayName:V->DisplayName,X+82,Y+33,142,43,19,Pearl,ETypeFace::Bold,-1);
                Btn("buy",i,Price,X+231,Y+18,111,51,Can?Gold:Steel,Can?Ink:Pearl,17);
                if(Hot) Detail=T?T->Description:V->Description;
                continue;
            }
            const float x=562+184*i;
            bool Hot=!Sold && Hit("buy",i,x,455,174,284);
            float y=Hot && !U.bReducedMotion?451:455;
            if (Physical()) Mounts.Add(Tool::Dock,x,y,174,284,-50);
            else Box(x,y,174,284,Ink,11);
            if(Id.IsNone()) {Text(TEXT("판매 완료"),x+3,y+92,168,54,16,Muted);continue;}
            const auto& J=G.Joker(Id);
            const int32 Lv=G.UpgradeLevel(Id);
            const FString Kind=Lv && !Sold?J.Rarity+TEXT(" 강화 Lv.")+N(Lv+1):J.Rarity+TEXT(" 카트리지");
            if (Hot && Physical()) Rim(x-3,y-3,180,289,Gold,4);
            else if(Hot) Box(x-3,y-3,180,289,Pearl,9);
            Housing(x,y,174,280,J.Tier(),false);
            Box(x+14,y+10,34,6,Steel,2);
            Box(x+12,y+22,150,54,Pearl,4);
            Icon(*J.TextureName,x+63,y+25,48,70);
            Text(Kind,x+7,y+77,160,28,17,AlloyFor(J.Tier()));
            Text(J.DisplayName,x+6,y+103,162,34,20,Pearl,ETypeFace::Bold);
            if (!Sold) ShopEffect(Id,G.Describe(Id,Lv+1),x+9,y+135);
            else Box(x+4,y+4,166,212,Ink,7,.5f);
            Btn(Sold?NAME_None:FName("buy"),i,Price,x+12,y+222,150,44,Can?Gold:Steel,Can?Ink:Pearl,19);
        }
        Area("hud_shop",566,743,1275,42);
        Text(Detail.IsEmpty()?TEXT("새 카트리지는 빈 슬롯에 바로 장착됩니다. 슬롯이 가득 차면 창고로 보냅니다."):Detail,566,743,1275,42,19,Detail.IsEmpty()?Muted:Mint);
        for(int i=0;i<2;++i)
        {
            const FName H=G.ComboOffers[i];
            Area("hud_combo",564+i*454,791,442,64);
            const FString Label=H.IsNone()?FString(TEXT("강화 완료")):G.Combo(H).DisplayName+TEXT(" +1   ")+Dollars(G.LevelPrice(H));
            Btn(H.IsNone()?NAME_None:FName("upgrade"),i,Label,564+i*454,791,442,64,H.IsNone()?Well:0x205954,Mint,20);
        }
        Text(TEXT("족보 업그레이드"),1486,791,352,64,20,Muted);
    }
    if (Workshop || (Legacy && !ShowEvent))
    {
        for (int i=0;i<2;i++)
        {
            const FName M=G.ModOffers[i];
            FString Mod;
            if(M=="compress") Mod=TEXT("원하는 칸 삭제 5회");
            else if(M=="inject" || M=="diamond_pack") Mod=TEXT("자유 추가 2회");
            else if(!M.IsNone()) Mod=G.Enhancement(M).Label+((M=="foil" || M=="gold")?TEXT(" 무작위 2칸"):TEXT(" 무작위 1칸"));
            if(!M.IsNone()) Mod+=TEXT("   ")+Dollars(G.ModPrice(M));
            Btn(M.IsNone()?NAME_None:FName("mod"),i,M.IsNone()?TEXT("개조 완료"):Mod,566+i*420,893,402,82,M.IsNone()?Well:0x243F62,0x91D7FF,18);
        }
    }
    else Text(TEXT("떠나면 이 노드로 돌아올 수 없습니다"),578,893,821,82,19,Muted,ETypeFace::Body,-1);
    Btn("next",0,TEXT("경로로 복귀"),1451,893,381,82,Mint,Ink,21);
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
    FString Location;
    if (Valid)
    {
        switch (R->GamePhase)
        {
        case ESlatroGamePhase::MapSelect: Location=TEXT("경로 선택"); break;
        case ESlatroGamePhase::Reward: Location=TEXT("전투 보상"); break;
        case ESlatroGamePhase::Shop: Location=TEXT("상점"); break;
        case ESlatroGamePhase::Workshop: Location=TEXT("릴 작업장"); break;
        case ESlatroGamePhase::Event: Location=TEXT("이벤트"); break;
        case ESlatroGamePhase::HubShopAndEvents: Location=TEXT("정비소"); break;
        default: Location=R->BlindName; break;
        }
    }
    const FString Info=Valid?FString(TEXT("ANTE "))+N(R->Ante)+TEXT("  ·  ")+Location+TEXT("  ·  ")+Dollars(R->Gold)+TEXT("  ·  카트리지 ")+N(R->ActiveBag.Num())+TEXT("개"):
        G.bHasSlot?TEXT("저장된 게임을 읽을 수 없습니다"):TEXT("저장된 게임 없음");
    Text(Info,488,632,944,57,21,Valid?Mint:Muted);
    Btn("play",0,TEXT("새 게임"),456,719,1008,95,Gold,Ink,28);
    Btn("settings",0,TEXT("설정"),456,836,494,86,Steel,Pearl,24);
    Btn("quit",0,TEXT("종료"),970,836,494,86,Steel,Pearl,24);
}

void FTable::SettingsModal()
{
    const auto& S=*G.Settings;
    if (!Physical()) Box(-960,-540,3840,2160,Ink,0,.82f);
    Panel(326,73,1268,934,Slate,Edge,21);
    Box(359,111,9,53,Gold,3);
    Text(TEXT("설정"),392,100,355,74,33,Pearl,ETypeFace::Bold,-1);
    if (U.Drum && U.Drum->Worktop)
        Btn("view",0,U.bWorkshopView?TEXT("2D 보기로 전환   F3"):TEXT("3D 보기로 전환   F3"),795,105,486,67,Steel,Gold,21);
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
        if (Physical())
        {
            Mounts.Add(Tool::Key,804+Length,Y+4,32,58,-58,Hot?Mint:Accent);
            Rim(807+Length,Y+7,26,52,Ink,3);
        }
        else
        {
            Box(807+Length,Y+8,26,50,Ink,6);
            Box(811+Length,Y+12,18,42,Hot?Mint:Accent,4);
        }
        Text(N(Volume[I])+TEXT("%"),1386,Y,136,68,21,Accent,ETypeFace::Bold);
    }
    Text(TEXT("조작과 연출"),387,596,400,69,21,Muted,ETypeFace::Body,-1);
    Text(TEXT("레버 선택  L   ·   당기기  SPACE   ·   정산  ENTER"),774,596,773,69,19,Pearl,ETypeFace::Body,1);
    Btn("speed",0,FString(TEXT("연출 속도  "))+N(int(G.Speed))+TEXT("×"),374,666,358,76,Steel,Mint,21);
    Btn("crt",0,S.bCRT?TEXT("CRT 스캔라인  ON"):TEXT("CRT 스캔라인  OFF"),750,666,417,76,Steel,S.bCRT?Mint:Pearl,20);
    Btn("motion",0,S.bReduced?TEXT("모션 감소  ON"):TEXT("모션 감소  OFF"),1185,666,362,76,Steel,S.bReduced?Mint:Pearl,20);
    Text(TEXT("진행 데이터"),387,765,300,63,21,Muted,ETypeFace::Body,-1);
    Text(TEXT("최고 기록과 설정은 별도로 유지됩니다"),691,765,839,63,18,Muted,ETypeFace::Body,1);
    const bool Save=!G.bAtMenu && G.Phase!=Phase::GameOver;
    const bool Erase=Save || G.bHasSlot;
    Btn(Save?FName("manual"):NAME_None,0,TEXT("수동 저장"),374,837,576,90,Save?Gold:Steel,Save?Ink:Muted,23);
    Btn(Erase?FName("erase"):NAME_None,0,TEXT("진행 데이터 삭제"),971,837,576,90,Erase?0x743D48:Steel,Erase?Pearl:Muted,22);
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

namespace
{
    uint32 GearColor(ESlatroGear Kind)
    {
        const uint32 Colors[]={Muted,Mint,Blue,Gold};
        return Colors[FSlatroGearTrain::Spec(Kind).Tier];
    }
}

void FTable::Cog(float X,float Y,float Size,uint32 Color,bool Installed)
{
    const float R=Size*.5f;
    if (Physical())
    {
        Mounts.Add(Tool::Socket,X-R-3,Y-R-3,Size+6,Size+6,-54);
        if (Installed) Mounts.Add(Tool::Gear,X-R,Y-R,Size,Size,-58,Color);
        return;
    }
    for (int32 I=0;I<8;++I)
    {
        const float A=I*PI*.25f;
        Box(X+FMath::Cos(A)*R*.82f-R*.17f,Y+FMath::Sin(A)*R*.82f-R*.17f,R*.34f,R*.34f,Color,2);
    }
    Box(X-R*.82f,Y-R*.82f,R*1.64f,R*1.64f,Color,R);
    Box(X-R*.52f,Y-R*.52f,R*1.04f,R*1.04f,Ink,R);
    Box(X-R*.24f,Y-R*.24f,R*.48f,R*.48f,Color,3);
}

void FTable::GearRail()
{
    if (!G.Gears.Installed() && !G.Rule(ESlatroBossGimmick::Clutch)) return;
    for (int32 I=0;I<4;++I)
    {
        const auto& Link=G.Gears.Links[I];
        const float X=ReelLeft+Pitch*(I+1);
        const bool Clutch=Link.Kind==ESlatroGear::Clutch;
        const bool Blocked=G.BlockedLink(I);
        const bool Timed=G.TimedLink(I);
        const bool Toggle=Clutch && !Timed && !Blocked && G.Phase==Phase::Nudging;
        const bool Active=G.Phase==Phase::Ready || G.Phase==Phase::Nudging;
        const bool Hot=Hit(Active?FName(Toggle?"clutch":"gears"):NAME_None,I,X-63,840,126,62);
        if (Link.Kind!=ESlatroGear::None) Area(SlatroKeywords::Gear(int32(Link.Kind)),X-63,840,126,62);
        const uint32 Color=Hot?Pearl:Blocked?Red:Toggle?Gold:Timed?Mint:Link.Kind==ESlatroGear::None?0x899EAD:GearColor(Link.Kind);
        FString Name=FSlatroGearTrain::Spec(Link.Kind).Label;
        if (Blocked) Name=TEXT("차단");
        else if (G.Drive.Bypass & (1<<I)) Name=TEXT("우회");
        else if (Timed) Name=TEXT("연결");
        else if (Clutch) Name=Link.bEngaged?TEXT("연결"):TEXT("해제");
        else if (Link.bHalf) Name=TEXT("1/2");
        if (Physical())
        {
            Mounts.Add(Tool::Glass,X-64,842,128,60,-55);
            if (Link.Kind!=ESlatroGear::None)
                Mounts.Add(Tool::Gear,X-56,851,40,40,-57,0xFFFFFF,U.bReducedMotion?0.f:U.Drum->WheelAngle(I));
            else Cog(X-36,871,30,Steel,false);
            if (Hot || Toggle) Rim(X-63,843,126,58,Color,2);
        }
        else
        {
        Box(X-64,842,128,60,Ink,10);
        Box(X-61,845,122,52,Color,7);
        Box(X-58,848,116,46,Toggle?Gold:Well,5);
        Cog(X-37,871,30,Toggle?Ink:Color);
        }
        Text(Name,X-16,850,70,42,18,Toggle && !Physical()?Ink:Color,ETypeFace::Bold);
        if (G.LinkActive(I)) Box(X-45,892,90,3,Color,1);
        if (Hot && Active && U.Modal.IsNone())
        {
            Box(624,753,1040,63,Ink,8,.96f);
            const auto& Info=FSlatroGearTrain::Spec(Link.Kind);
            const FString Note=Timed?FString(TEXT("보스 제어 · 홀수 스핀 연결 / 짝수 스핀 차단")):
                Blocked?FString(TEXT("잠긴 중앙 릴에서 연동이 멈춥니다")):
                Toggle?FString(Link.bEngaged?TEXT("클릭하면 연결 해제"):TEXT("클릭하면 연결")):FString(Info.Rule);
            Text(FString(Info.Name)+TEXT("   ·   ")+Note,643,757,1002,54,19,Pearl);
        }
    }
}

void FTable::FacilityPanel()
{
    const FName Id=U.StationId;
    const auto& P=U.StationPlan;
    const auto& Site=*G.EventStations->FindRow<FSlatroEventStationRow>(Id,TEXT("Facility"));
    const auto V=G.PreviewStation(Id,P);
    const auto& Offers=G.StationOffers(Id);
    Panel(133,53,1654,974,Slate,Edge,22);
    ControlRow(155,74,1610,108,12);
    Icon(*Site.TextureName,173,82,92);
    Area(SlatroKeywords::Key(TEXT("event"),Id),285,87,1195,78);
    Text(Site.DisplayName,285,87,336,78,31,Mint,ETypeFace::Bold,-1);
    Paragraph(Site.Description,628,84,870,90,21,Pearl,2,-1);
    Btn("close",0,TEXT("취소   ESC"),1525,100,212,55);
    auto Pick=[&](FName Act,int32 I,FString Label,float X,float Y,float Width,bool On)
    {
        Btn(Act,I,Label,X,Y,Width,56,On?Mint:Steel,On?Ink:Pearl,20);
    };
    const bool Mode=Id=="power_plant" || Id=="hot_foundry";
    if (Mode)
    {
        Pick("process",0,TEXT("카트리지 획득"),184,206,760,!P.bModify);
        Pick("process",1,Id=="power_plant"?TEXT("전력 회로 강화"):TEXT("열 발생기 부여"),976,206,760,P.bModify);
    }
    if (!Offers.IsEmpty() && !P.bModify)
    {
        if (!Mode) Text(TEXT("카트리지 세 장 중 한 장을 고르세요"),184,204,1552,62,24,Gold);
        for (int32 I=0;I<Offers.Num();++I)
        {
            const auto& J=G.Joker(Offers[I]);
            const float X=184+I*524;
            Inset(X,282,504,406);
            Icon(*J.TextureName,X+174,296,156);
            Text(J.DisplayName,X+15,454,474,48,25,P.Offer==I?Mint:Pearl);
            Area(Offers[I],X+16,302,466,298);
            Paragraph(G.Describe(Offers[I],1),X+23,502,458,100,20,Pearl,3,0,Offers[I]);
            Pick("grant",I,P.Offer==I?TEXT("선택됨"):TEXT("이 카트리지 선택"),X+22,611,460,P.Offer==I);
        }
    }
    else if (Mode || Id=="reverse_lab" || Id=="machine_forge")
    {
        const int32 Count=G.ActiveBag.Num()+G.StorageStash.Num();
        if (!Mode) Text(Id=="machine_forge"?TEXT("기계형 카트리지와 융합할 상대를 차례로 고르세요"):TEXT("회로를 고른 뒤 그 회로를 받을 카트리지를 선택하세요"),184,206,1552,56,24,Gold);
        if (!Count) Text(TEXT("보유 카트리지가 없습니다. 취소 후 다른 시설을 이용할 수 있습니다"),188,324,1544,137,25,Pearl);
        for (int32 Row=0;Count && Row<(Mode?1:2);++Row)
        {
            const float Y=Row?523:287;
            const auto Key=Row?P.Target:P.Source;
            const FName Act=Row?"targetcard":"sourcecard";
            Inset(184,Y,1552,153);
            int32 At=INDEX_NONE;
            for (int32 I=0;I<Count;++I)
            {
                const bool Bag=I<G.ActiveBag.Num();
                const auto& C=Bag?G.ActiveBag[I]:G.StorageStash[I-G.ActiveBag.Num()];
                if (C.InstanceUid!=Key) continue;
                At=I;
                Icon(*G.Joker(C.Abilities[0].JokerId).TextureName,551,Y+19,115);
                Text(FString(Bag?TEXT("장착"):TEXT("창고"))+TEXT("   ")+N(I+1)+TEXT(" / ")+N(Count)+(C.bIsCursed?TEXT("   저주"):TEXT("")),
                    706,Y+12,741,51,22,C.bIsCursed?Violet:Mint,ETypeFace::Bold,-1);
                TArray<FString> Names;
                for (const auto& A:C.Abilities)
                    Names.Add(G.Joker(A.JokerId).DisplayName+TEXT(" Lv.")+N(A.Level));
                Paragraph(FString::Join(Names,TEXT("  +  ")),706,Y+63,765,78,20,Pearl,2,-1);
                if (!Row && (Id=="power_plant" || Id=="reverse_lab"))
                    for (int32 J=0;J<Names.Num();++J) Pick("circuit",J,Names[J],184+J*524,452,505,P.Ability==J);
                break;
            }
            Text(Row?TEXT("대상"):Mode?TEXT("보유"):TEXT("원본"),200,Y+46,158,61,23,Gold);
            if (At<0) Text(TEXT("화살표로 카트리지를 고르세요"),582,Y+44,871,62,23,Muted);
            Btn(Act,At<0?Count-1:At-1,TEXT("<  이전"),364,Y+47,157,60);
            Btn(Act,At+1,TEXT("다음  >"),1528,Y+47,176,60);
        }
        if (Count && Mode) Text(Id=="power_plant"?TEXT("레벨을 올릴 전력 회로 하나를 선택하세요"):TEXT("열 발생기를 추가하려면 빈 회로 칸이 필요합니다"),184,547,1552,84,23,Pearl);
    }
    else
    {
        const bool Copy=Id=="copy_factory",To=Copy && U.Page;
        const bool Cut=Id=="reel_compress",Add=Id=="reel_expand",Enh=Id=="special_mod";
        const int32 R=To?P.Other:P.Reel;
        const auto& Strip=G.ReelStrips[R];
        for (int32 I=0;I<5;++I)
            Pick("facilityreel",I,TEXT("릴 ")+N(I+1)+TEXT("   /   ")+N(G.ReelStrips[I].Num())+TEXT("칸"),184+I*314,204,296,R==I);
        for (int32 I=0;I<Strip.Num();++I)
        {
            const auto& F=Strip[I];
            const float X=184+(I%10)*157, Y=283+(I/10)*143;
            const bool Chosen=Cut?P.Cuts.Contains(I):I==(To?P.Destination:P.Index);
            const bool Locked=Cut && (F.bWild || (!Chosen && P.Cuts.Num()>=3));
            const bool Hover=!Locked && Hit("socket",I,X,Y,139,132);
            Box(X,Y,139,132,Chosen?Mint:Hover?Gold:F.bWild?Violet:Steel,10);
            Box(X+4,Y+4,131,124,Chosen?Deck:Well,7);
            Text(N(I+1),X+8,Y+6,50,31,17,Chosen?Mint:Pearl,ETypeFace::Bold,-1);
            Icon(*G.Symbol(F.SymbolId).TextureName,X+47,Y+10,80);
            Area(F.bWild?FName("hud_wild"):SlatroKeywords::Key(TEXT("slot"),F.EnhancementId.IsNone()?FName("plain"):F.EnhancementId),X+4,Y,131,120);
            Text(FString(F.bWild?TEXT("W "):TEXT(""))+G.Enhancement(F.EnhancementId).Label,X+4,Y+90,131,34,17,F.bWild?Violet:Chosen?Mint:Pearl);
            if (Chosen) Box(X+10,Y+51,22,8,Mint);
        }
        if (Copy)
        {
            auto Selection=[](int32 I){return I<0?FString(TEXT("선택")):N(I+1)+TEXT("칸");};
            Pick("copytab",0,TEXT("복제 원본   R")+N(P.Reel+1)+TEXT("   ")+Selection(P.Index),184,595,751,!To);
            Pick("copytab",1,TEXT("붙여넣기   R")+N(P.Other+1)+TEXT("   ")+Selection(P.Destination),971,595,751,To);
        }
        else if (Cut)
            Text(TEXT("삭제할 칸을 다시 누르면 선택을 해제합니다    ·    WILD 보호    ·    ")+N(P.Cuts.Num())+TEXT(" / 3"),186,587,1548,76,22,Gold);
        else
        {
            const auto Items=Enh?TArray<FName>{"foil","mult","glass","gold","poly","holo"}:G.Symbols->GetRowNames();
            const float Step=Enh?261:Add?197:224;
            for (int32 I=0;I<Items.Num();++I)
            {
                const auto Item=Items[I];
                Pick(Add && P.Inserts.Num()>=3?NAME_None:FName("material"),I,
                    Enh?G.Enhancement(Item).Label:G.Symbol(Item).DisplayName,184+I*Step,595,Step-17,
                    (Enh?P.Enhancement:P.Symbol)==Item);
            }
            if (Add) Btn(P.Inserts.IsEmpty()?NAME_None:FName("undoadd"),0,TEXT("마지막 칸 취소"),1563,595,173,56);
        }
    }
    Inset(178,716,1560,166);
    for (int32 I=0;I<2;++I)
    {
        const float X=201+I*778;
        Text(I?TEXT("변경 후"):TEXT("변경 전"),X,724,723,49,20,I?Mint:Muted,ETypeFace::Bold,-1);
        const auto& Detail=I?V.After:V.Before;
        Paragraph(Detail.IsEmpty()?FString(TEXT("선택 대기")):Detail,X,777,730,94,22,Pearl,2);
    }
    Box(957,737,3,121,Steel);
    Paragraph(V.Allowed()?V.Note:V.Blocked,188,896,1075,89,21,V.Allowed()?Pearl:Gold,2);
    Btn(V.Allowed()?FName("commitstation"):NAME_None,0,TEXT("무료 1회   ·   확정"),1293,906,442,66,Gold,Ink,23);
}

void FTable::DrivePanel()
{
    const int32 R=U.DriveReel;
    const bool Hold=G.Phase==Phase::Ready;
    Panel(182,88,1556,895,Slate,Edge,22);
    ControlRow(199,105,1522,96,12);
    Cog(251,153,54,Gold);
    Text(TEXT("기계 제어"),304,112,383,73,32,Gold,ETypeFace::Bold,-1);
    Text(Hold?TEXT("회전 전  ·  고정할 릴 선택"):TEXT("정산 전  ·  릴과 작동 방식 선택"),676,118,745,62,23,Pearl);
    Btn("close",0,TEXT("취소   ESC"),1474,121,206,54);
    const bool Memory=G.Drive.Previous.Num()==5 && (G.HasDrive("full_restore") || G.HasDrive("memory_core"));
    for (int32 I=0;I<5;++I)
    {
        const float X=229+I*295;
        const bool Lock=G.LockedForNudge(I);
        const bool Hot=Hit("pickreel",I,X,228,280,261);
        const uint32 C=I==R?Gold:Hot?Mint:Steel;
        if (Physical())
        {
            Mounts.Add(Tool::Node,X,228,280,261,-50);
            Rim(X,228,280,261,C,I==R?4:2);
        }
        else
        {
            Box(X,228,280,261,C,10);
            Box(X+4,232,272,253,Well,8);
        }
        Text(TEXT("릴  ")+N(I+1),X+(Physical()?31:13),Physical()?248:238,113,47,23,C==Steel?Pearl:C,ETypeFace::Bold,-1);
        const bool Fixed=(G.Drive.Held & (1<<I))!=0;
        Text(Lock?TEXT("잠금"):Fixed?TEXT("고정"):G.Noisy(I)?TEXT("노이즈"):
            G.ReadRow(I)<0?TEXT("상단"):G.ReadRow(I)>0?TEXT("하단"):TEXT("중앙"),X+121,Physical()?251:241,Physical()?127:139,43,19,Lock?Red:Fixed?Gold:Mint,ETypeFace::Bold,1);
        for (int32 J=-1;J<=1;++J)
        {
            const int32 Left=X+16+(J+1)*84;
            const bool Active=J==G.ReadRow(I);
            if (Physical())
            {
                Mounts.Add(Tool::Roll,Left,301,79,83,-57,Active?0xFFFFFF:0x889EA6);
                if (Active) Rim(Left,301,79,83,Gold,3);
            }
            else
            {
                Box(Left,301,79,83,Active?Gold:Slate,7);
                Box(Left+4,305,71,75,Active?Pearl:Muted,5);
            }
            const auto Face=G.Cell(I,J);
            Icon(*G.Symbol(Face.SymbolId).TextureName,Left+9,312,61);
            Text(J<0?TEXT("상"):J>0?TEXT("하"):TEXT("중"),Left,386,79,39,17,Active?Gold:Pearl);
        }
        if (Memory)
        {
            Text(TEXT("이전"),X+54,430,96,42,18,Muted);
            Icon(*G.Symbol(G.Drive.Previous[I].SymbolId).TextureName,X+157,426,44);
        }
        else Text(I==R?TEXT("선택 중"):TEXT("선택"),X+13,427,254,43,19,I==R?Gold:Muted);
    }
    int32 Count=0;
    FString Caption=TEXT("릴을 고른 뒤 아래에서 제어 방식을 선택하세요");
    auto Option=[&](FName Id,int32 Value,FString Label,bool Enabled=true,bool Meter=false)
    {
        if (!G.HasDrive(Id)) return;
        const float X=230+(Count%4)*371, Y=523+(Count/4)*75;
        ++Count;
        if (Meter)
        {
            const int32 NLeft=G.UsesLeft(Id);
            Label+=TEXT("   ")+N(NLeft)+TEXT("회");
            Enabled&=NLeft>0;
        }
        const bool Chosen=Id==U.DrivePick && U.DriveOption==Value;
        Btn(Enabled?Id:NAME_None,Value+1,Label,X,Y,347,54,Chosen?Gold:Steel,Chosen?Ink:Pearl,20);
        if (Chosen) Caption=N(R+1)+TEXT("번 릴  ·  ")+G.Joker(Id).DisplayName+TEXT("  /  ")+Label;
    };
    const bool Locked=G.LockedForNudge(R);
    if (Hold)
    {
        const bool Fixed=G.Drive.Held & (1<<R);
        const int32 Remaining=G.Capacity("hold_control")-int32(FPlatformMath::CountBits(G.Drive.Held));
        Option("hold_control",0,Fixed?TEXT("고정 풀기"):TEXT("릴 고정"),!Locked && (Fixed || Remaining>0));
        Text(TEXT("추가 고정 가능  ")+N(FMath::Min(Remaining,5))+TEXT("개   ·   고정은 다음 스핀 한 번에만 적용됩니다"),227,636,1460,75,24,Mint);
    }
    else
    {
        Option("solo_drive",0,TEXT("이 릴 재회전"),!Locked,true);
        Option("memory_core",0,TEXT("이전 심볼 복원"),Memory && !Locked,true);
        Option("full_restore",0,TEXT("이전 줄 전체 복원"),Memory,true);
        for (int D:{-1,1})
        {
            const bool Valid=G.ReelIndices.IsValidIndex(R+D) && !G.LockedForNudge(R+D) && !Locked && !G.Noisy(R);
            Option("symbol_copier",D,D<0?TEXT("심볼 왼쪽 복사"):TEXT("심볼 오른쪽 복사"),
                Valid && G.Cell(R).SymbolId!=G.Cell(R+D).SymbolId,true);
            Option("enhance_copier",D,D<0?TEXT("강화 왼쪽 복제"):TEXT("강화 오른쪽 복제"),
                Valid && G.EligibleFace(R) && !G.ReadFace(R).EnhancementId.IsNone() &&
                G.ReadFace(R+D).EnhancementId!=G.ReadFace(R).EnhancementId,true);
        }
        Option("fine_clutch",0,(G.Drive.Bypass & (1<<R))?TEXT("오른쪽 기어 연결"):TEXT("오른쪽 기어 우회"),
            R<4 && !G.BlockedLink(R) && G.Gears.Links[R].Transmits() && int32(FPlatformMath::CountBits(G.Drive.Bypass^(1<<R)))<=G.Capacity("fine_clutch"));
        Option("reverse_cpu",0,G.ReverseRead()?TEXT("왼쪽부터 정산"):TEXT("오른쪽부터 정산"));
        Option("parallel_cpu",0,G.Drive.Auxiliary<0?TEXT("보조 줄   상 > 하"):TEXT("보조 줄   하 > 상"));
        Option("upper_sensor",-1,TEXT("전체를 상단으로"));
        Option("lower_sensor",1,TEXT("전체를 하단으로"));
        if (G.HasDrive("upper_sensor") || G.HasDrive("lower_sensor"))
            Option(G.HasDrive("upper_sensor")?"upper_sensor":"lower_sensor",0,TEXT("전체를 중앙으로"));
        Option("variable_bus",-1,TEXT("이 릴만 상단"));
        Option("variable_bus",0,TEXT("이 릴만 중앙"));
        Option("variable_bus",1,TEXT("이 릴만 하단"));
    }
    ControlRow(225,847,1468,100,10);
    Text(Caption,254,862,1057,66,21,Pearl,ETypeFace::Body,-1);
    Btn(U.DrivePick.IsNone()?NAME_None:FName("applydrive"),0,TEXT("적용"),1343,862,322,61,Mint,Ink,24);
}

void FTable::GearForge()
{
    const auto& Train=G.Gears;
    const auto& Pick=U.StationPlan;
    const bool Done=Train.bClaimed;
    const bool Selected=Train.Offers.IsValidIndex(Pick.Offer);
    const auto Chosen=Selected?Train.Offers[Pick.Offer]:ESlatroGear::None;
    const TCHAR* Tier[]={TEXT("일반"),TEXT("고급"),TEXT("희귀"),TEXT("전설")};

    Panel(172,107,1576,858,Slate,Edge,21);
    ControlRow(190,122,1540,101,13);
    Icon("T_Event_gear_forge_512",216,126,90);
    Area("event_gear_forge",216,126,90,90);
    Text(TEXT("기어 제작소"),320,133,386,73,32,Mint,ETypeFace::Bold,-1);
    Text(Done?TEXT("무료 장착 완료"):Selected?TEXT("무료 1회   ·   연결점을 누르면 즉시 장착"):TEXT("무료 1회   ·   장착할 기어를 고르세요"),
        716,136,720,70,22,Done?Mint:Gold,ETypeFace::Bold,1);
    Btn("close",0,Done?TEXT("닫기"):TEXT("취소   ESC"),1485,140,207,56);

    for (int32 I=0;I<Train.Offers.Num();++I)
    {
        const auto Kind=Train.Offers[I];
        const auto& Spec=FSlatroGearTrain::Spec(Kind);
        const float X=228+I*495;
        const bool On=I==Pick.Offer;
        const bool Hot=!Done && Hit("pickgear",I,X,252,471,283);
        const uint32 Color=GearColor(Kind);
        Panel(X,252,471,283,On?0x163836:Deck,On?Mint:Hot?Pearl:Steel,14);
        Cog(X+62,Physical()?313:317,Physical()?84:66,Color);
        Area(SlatroKeywords::Gear(int32(Kind)),X+24,279,76,76);
        Text(Tier[Spec.Tier],X+116,267,330,36,18,Color,ETypeFace::Body,-1);
        Text(Spec.Name,X+116,301,330,54,27,Pearl,ETypeFace::Bold,-1);
        Paragraph(Spec.Rule,X+23,358,425,96,20,Muted,3,0);
        if (!Done || On)
        {
            if (Physical()) Switch(X+21,464,429,50,On?Mint:Hot?Pearl:Steel,Hot);
            else Box(X+21,464,429,50,On?Mint:Hot?Pearl:Steel,8);
            Text(Done?TEXT("장착 완료"):On?TEXT("선택 중"):TEXT("이 기어 선택"),X+25,464,421,50,20,
                On || Hot?Ink:Pearl,ETypeFace::Bold);
        }
    }

    FString Prompt=TEXT("현재 릴 연결 상태");
    if (Done && Selected)
        Prompt=FString::Printf(TEXT("%d–%d번 릴에 %s 장착 완료"),Pick.Link+1,Pick.Link+2,FSlatroGearTrain::Spec(Chosen).Name);
    else if (!Done && Selected)
        Prompt=FString(FSlatroGearTrain::Spec(Chosen).Name)+TEXT("   ·   어느 릴 사이에 장착할까요?");
    Text(Prompt,226,553,1468,72,25,Selected?Mint:Pearl,ETypeFace::Bold);
    if (Physical()) Mounts.Add(Tool::Gauge,272,739,1368,10,-45,Gold);
    else Box(272,739,1368,10,Ink,5);
    for (int32 I=0;I<Train.Links.Num();++I)
    {
        const float X=228+I*371;
        const auto Old=Train.Links[I].Kind;
        const bool Empty=Old==ESlatroGear::None;
        const bool Installed=Done && Selected && I==Pick.Link;
        const bool Ready=Selected && !Done && Old!=Chosen;
        const bool Hot=Ready && Hit("gearlink",I,X,636,347,204);
        const uint32 Color=Empty?Mint:Gold;
        Panel(X,636,347,204,Hot?Slate:Well,Hot?Pearl:Installed?Mint:Ready?Color:Steel,12);
        Text(N(I+1)+TEXT("  –  ")+N(I+2)+TEXT("번 릴"),X+12,652,323,51,24,Pearl,ETypeFace::Bold);
        if (Empty && !Ready)
        {
            Cog(X+174,732,43,Steel,false);
            Text(TEXT("빈 연결점"),X+22,773,303,46,19,Muted,ETypeFace::Bold);
            continue;
        }
        Cog(X+60,732,43,Empty?Steel:GearColor(Old),!Empty);
        Text(Empty?TEXT("비어 있음"):FSlatroGearTrain::Spec(Old).Name,X+94,705,236,52,21,Muted,ETypeFace::Body,-1);
        if (Ready && Physical()) Switch(X+20,773,307,46,Hot?Pearl:Color,Hot);
        else if (Ready) Box(X+20,773,307,46,Hot?Pearl:Color,8);
        const TCHAR* Label=Ready?(Empty?TEXT("여기에 장착"):TEXT("교체 · 기존 기어 회수")):
            Installed?TEXT("장착 완료"):Selected && !Done?TEXT("같은 기어 장착 중"):TEXT("장착 중");
        Text(Label,X+22,773,303,46,19,Ready?Ink:Installed?Mint:Muted,ETypeFace::Bold);
    }
    Text(Done?TEXT("기어 작업대에서 무료로 옮기거나 해제할 수 있습니다."):
        Selected?TEXT("교체하면 기존 기어를 회수합니다. 기어 작업대에서 다시 쓸 수 있습니다."):
        TEXT("기어를 고른 뒤 원하는 연결점을 누르면 즉시 장착됩니다."),
        225,861,1470,68,20,Muted);
}

void FTable::GearPanel()
{
    if (G.Phase==Phase::Event) { GearForge(); return; }
    const bool Workshop=G.AtService(Phase::Workshop);
    const bool Swapping=U.GearSwapFrom!=INDEX_NONE;
    const auto& Train=G.Gears;
    const auto& Link=Train.Links[U.GearLink];
    Panel(172,107,1576,858,Slate,Edge,21);
    ControlRow(190,122,1540,101,13);
    Cog(250,172,60,Gold);
    Text(Workshop?TEXT("기어 작업대"):TEXT("릴 연결 상태"),306,129,480,79,33,Gold,ETypeFace::Bold,-1);
    Text(Workshop?TEXT("장착 · 이동 · 해제 무료"):TEXT("한 번에 너지 1회 소모"),775,136,667,70,21,Muted,ETypeFace::Body,1);
    Btn("close",0,TEXT("닫기"),1485,140,207,56);
    if (Physical()) Mounts.Add(Tool::Gauge,277,350,1348,10,-45,Gold);
    else Box(277,350,1348,10,Ink,5);
    for (int32 I=0;I<4;++I)
    {
        const auto& L=Train.Links[I];
        const float X=228+I*371;
        Area(SlatroKeywords::Gear(int32(L.Kind)),X,255,347,173);
        const bool Hot=Hit("gearlink",I,X,255,347,173);
        const bool Pick=I==U.GearLink;
        const uint32 Accent=Pick?Gold:Hot?Pearl:Steel;
        Panel(X,255,347,173,Pick?Deck:Well,Accent,12);
        const uint32 Legend=Physical() && !Pick && !Hot?Muted:Accent;
        Text(N(I+1)+TEXT("  –  ")+N(I+2)+TEXT("번 릴"),X+9,265,329,52,22,Legend,ETypeFace::Bold);
        Cog(X+53,356,56,GearColor(L.Kind),L.Kind!=ESlatroGear::None);
        Text(FSlatroGearTrain::Spec(L.Kind).Name,X+92,317,241,58,22,Pearl,ETypeFace::Bold);
        const TCHAR* Status=L.Kind==ESlatroGear::None?TEXT("비어 있음"):
            !Workshop && G.BlockedLink(I)?TEXT("연동 차단"):
            L.Kind==ESlatroGear::Clutch?(L.bEngaged?TEXT("연결"):TEXT("해제")):
            L.Kind==ESlatroGear::Reduce?(L.bHalf?TEXT("1 / 2"):TEXT("0 / 2")):TEXT("장착 중");
        Text(Status,X+95,375,232,38,18,Legend);
    }
    const auto& Info=FSlatroGearTrain::Spec(Link.Kind);
    Inset(228,460,1460,88);
    Text(Info.Rule,254,470,1410,68,22,Pearl);
    if (Workshop)
    {
        Text(Swapping?TEXT("기어를 옮길 연결점을 위에서 고르세요"):TEXT("연결점을 고른 뒤 기어를 눌러 장착하세요   ·   숫자는 남은 기어 수입니다"),252,557,1416,63,21,Mint);
        for (int32 I=0;I<8;++I)
        {
            const auto Kind=ESlatroGear(I+1);
            const int32 Left=Train.Available(Kind);
            const float X=234+(I%4)*370, Y=633+90*(I/4);
            const bool Enabled=!Swapping && Left>0 && Kind!=Link.Kind;
            Btn(Enabled?FName("fitgear"):NAME_None,I+1,FString(FSlatroGearTrain::Spec(Kind).Name)+TEXT("   ")+N(Left),X,Y,337,64,GearColor(Kind),Ink,20);
        }
        const bool Mounted=Link.Kind!=ESlatroGear::None;
        Btn(Mounted?FName("swapgear"):NAME_None,0,Swapping?TEXT("이동 취소"):TEXT("이동 · 맞교환"),474,837,465,68,Mint,Ink);
        Btn(Mounted && !Swapping?FName("fitgear"):NAME_None,0,TEXT("장착 해제"),974,837,465,68,Steel,Pearl);
    }
    else
    {
        const bool Switch=G.Phase==Phase::Nudging && !G.BlockedLink(U.GearLink) && Link.Kind==ESlatroGear::Clutch;
        Text(TEXT("가속은 다음 릴에만 적용됩니다. 감속은 양방향의 이동을 함께 셉니다."),245,581,1430,61,22,Pearl);
        Text(TEXT("잠긴 중앙 릴을 지나갈 수 없습니다. 클러치 기어를 선택한 뒤 아래 버튼으로 연결하거나 해제하세요."),245,651,1430,61,21,Muted);
        Btn(Switch?FName("clutch"):NAME_None,U.GearLink,Link.bEngaged?TEXT("클러치 해제"):TEXT("클러치 연결"),710,785,500,78,Gold,Ink);
    }
}

void FTable::WildPicker()
{
    const int32 R=U.WildReel;
    if (!G.CanChooseWild(R)) { Btn("close",0,TEXT("닫기"),810,506,300,68); return; }
    const auto Face=G.Cell(R);
    const auto Ids=G.Symbols->GetRowNames();
    Panel(207,256,1506,564,Slate,Edge,20);
    ControlRow(220,269,1480,91,12);
    Bolt(240,314); Bolt(1680,314);
    Box(266,287,252,54,Gold,8);
    Area("hud_wild",266,287,252,54);
    Text(TEXT("WILD SLOT"),270,287,244,54,27,Ink,ETypeFace::Bold);
    Text(N(R+1)+TEXT("번 릴  ·  심볼 선택"),554,284,508,60,28,Pearl,ETypeFace::Bold,-1);
    Btn("close",0,TEXT("취소   ESC"),1420,284,219,54,Steel,Pearl,19);
    const bool Blocked=G.Noisy(R) || (G.Boss==ESlatroBossGimmick::EdgeLock && (R==0 || R==4) && G.ScoredSpinsThisRound==0);
    for (int32 i=0;i<Ids.Num();++i)
    {
        const auto& S=G.Symbol(Ids[i]);
        const bool Current=Ids[i]==Face.SymbolId;
        const float x=257+i*203;
        const bool Hot=!Current && Hit("wildpick",i,x,388,188,290);
        const float y=388-(Hot && !U.bReducedMotion?5:0);
        const uint32 RimColor=Current?Mint:Hot?Gold:Steel;
        if (Physical())
        {
            Mounts.Add(Tool::Dock,x-4,383,196,306,-46);
            Mounts.Add(Tool::Node,x,y,188,290,-51);
            Mounts.Add(Tool::Roll,x+9,y+10,170,137,Hot?-60.f:-57.f);
            if (Current || Hot) Rim(x,y,188,290,RimColor,3);
        }
        else
        {
            Box(x-3,y+4,194,296,Ink,12);
            Box(x,y,188,290,RimColor,10);
            Box(x+4,y+5,180,280,Well,8);
            Box(x+9,y+10,170,137,Pearl,6);
        }
        Icon(*S.TextureName,x+33,y+16,123);
        Box(x+9,y+10,35,31,Ink,4);
        Text(N(i+1),x+9,y+10,35,31,17,Pearl,ETypeFace::Bold);
        Text(S.DisplayName,x+5,y+152,178,43,21,Pearl,ETypeFace::Bold);
        const bool Null=Blocked || (G.Boss==ESlatroBossGimmick::NoCherry && Ids[i]=="cherry");
        Text(Null?FString(TEXT("심볼 무효")):TEXT("+")+N(S.BaseChips)+TEXT(" 칩"),x+6,y+193,176,38,18,Null?Red:Blue);
        if (Physical()) Switch(x+9,y+238,170,39,Current?Mint:Hot?Gold:Deck,Hot);
        else Box(x+9,y+238,170,39,Current?Mint:Hot?Gold:Deck,6);
        Text(Current?FString(TEXT("현재 심볼")):G.ReadRow(R)!=0?FString(TEXT("중앙 줄만")):G.Combo(G.EvaluateWith(R,Ids[i])).DisplayName,
             x+12,y+238,164,39,17,Current||Hot?Ink:Pearl,ETypeFace::Bold);
    }
    Inset(257,716,1012,70);
    FString Note=Face.EnhancementId.IsNone()?FString():G.Enhancement(Face.EnhancementId).Label+TEXT(" 유지  ·  ");
    Note+=G.ReadRow(R)!=0?TEXT("중앙 칸만 바뀝니다. 이 릴의 주 페이라인에는 다른 칸이 선택돼 있습니다."):
        TEXT("이번 스핀에만 적용됩니다. 정산 전까지 다시 고를 수 있습니다.");
    Text(Note,277,723,974,56,19,Muted);
    const bool Changed=G.WildSelections.Contains(G.WildKey(R));
    Btn(Changed?FName("wildpick"):NAME_None,INDEX_NONE,TEXT("선택 되돌리기"),1290,718,371,60,Steel,Pearl,20);
}

void FTable::Dialog()
{
    FName Id=U.Modal;
    if (Id.IsNone() && G.Phase==Phase::GameOver) Id="over";
    if (Id.IsNone() && G.Phase==Phase::VictoryEndlessPrompt) Id="won";
    if (Id.IsNone() && U.bSwapping)
    {
        Box(547,349,1305,93,Ink,10);
        Text(TEXT("교환할 카트리지를 선택하세요"),589,363,915,60,24,Gold);
        Btn("close",0,TEXT("취소"),1577,363,242,54);
        return;
    }
    if (Id.IsNone()) return;
    U.Hits.Reset();
    HintContext=NAME_None;
    if (!Physical()) Box(28,14,1864,1034,0x030B12,26,.82f);
    if (Id=="optionsmenu")
    {
        Panel(615,191,690,701,0x232B36,Steel,21);
        Text(TEXT("메뉴"),691,220,538,81,34,Pearl,ETypeFace::Bold);
        const bool Busy=G.Phase==Phase::Spinning || G.Phase==Phase::Scoring;
        Btn(Busy?NAME_None:FName("settings"),0,Busy?TEXT("연출이 끝나면 옵션을 열 수 있습니다"):TEXT("옵션"),686,321,548,84,Busy?Slate:Mint,Busy?Muted:Ink,23);
        Btn("stats",0,TEXT("플레이 분석"),686,430,548,78,Steel,Pearl,23);
        Btn("help",0,TEXT("조작법"),686,527,548,78,Steel,Pearl,23);
        Btn("menu",0,TEXT("타이틀로 돌아가기"),686,624,548,78,Steel,Pearl,23);
        Btn("close",0,TEXT("닫기  ESC"),686,757,548,72,Slate,Gold,21);
        return;
    }
    if (Id=="keywords") { Glossary(); return; }
    if (Id=="energy")
    {
        Panel(296,108,1328,857,Slate,Edge,22);
        Cog(367,178,48,Mint);
        Text(TEXT("자원 제어"),423,138,330,75,33,Pearl,ETypeFace::Bold,-1);
        Text(TEXT("전력과 열이 없어도 스핀과 너지는 그대로 작동합니다."),693,141,686,70,20,Muted);
        Btn("close",0,TEXT("닫기  ESC"),1413,149,160,52);
        const auto& E=G.Energy;
        const FName Switches[]={"electric_motor","electric_control","discharge","critical_mass","cooling_fan","overclock"};
        const TCHAR* Costs[]={TEXT("10"),TEXT("5"),TEXT("전부"),TEXT("100 이상 전부"),TEXT("10"),TEXT("20")};
        for (int i=0;i<2;++i)
        {
            const float X=344+634*i;
            const uint32 Color=i?Gold:Blue;
            Area("hud_power",X,241,598,167);
            Inset(X,241,598,167);
            const float Gap=Physical()?135:0;
            if (Physical())
            {
                // A soft range keeps the needle useful above the first threshold.
                // The adjacent digital meter always shows the unmodified value.
                const double Value=i?E.Heat:E.Power;
                const float Degrees=FMath::Lerp(-70.,70.,Value/(Value+(i?50.:10.)));
                const float Angle=FMath::DegreesToRadians(Degrees);
                Mounts.Add(Tool::Dial,X+10,250,145,142,-51);
                Mounts.Add(Tool::Gauge,X+79.5f+27*FMath::Sin(Angle),328.65f-27*FMath::Cos(Angle),6,54,-57,Color,Degrees);
            }
            Text(i?TEXT("열   HEAT"):TEXT("전력   POWER"),X+27+Gap,259,283-Gap,56,25,Color,ETypeFace::Bold,-1);
            Text(ShortScore(i?E.Heat:E.Power),X+311,254,255,64,32,Pearl,ETypeFace::Bold,1);
            Box(X+26+Gap,327,546-Gap,3,Steel);
            Text(TEXT("이번 스핀   +")+ShortScore(i?E.Heated:E.Produced)+TEXT(" 생산    -")+ShortScore(i?E.Cooled:E.Spent)+TEXT(" 소비"),X+20+Gap,336,558-Gap,58,21,Muted);
            for (int j=0;j<3;++j)
            {
                const int k=i*3+j;
                const FName Item=Switches[k];
                const float Y=435+j*103;
                const bool Equipped=G.HasDrive(Item),On=Equipped && !E.Paused.Contains(Item);
                ControlRow(X,Y,598,90,10);
                if (Equipped) Area(Item,X,Y,410,90);
                Text(G.Joker(Item).DisplayName,X+20,Y+16,206,54,23,Equipped?Pearl:Muted,ETypeFace::Bold,-1);
                Text(FString(i?TEXT("열 "):TEXT("전력 "))+Costs[k],X+227,Y+16,195,54,19,Equipped?Color:Muted);
                Btn(Equipped?Item:NAME_None,0,!Equipped?TEXT("미연결"):On?TEXT("켜짐"):TEXT("꺼짐"),X+438,Y+16,141,53,On?Color:Steel,On?Ink:Pearl,20);
            }
        }
        Inset(344,762,1232,154);
        Text(TEXT("정산할 때 켜 둔 효과만 자원을 씁니다. 같은 효과의 복사본도 함께 켜지거나 꺼집니다."),372,775,1176,54,22,Mint);
        Text(TEXT("전력은 장착 순서대로 소비합니다. 열은 임계점이 우선이며 터빈이 만든 전력은 다음 정산에 씁니다."),368,839,1184,52,20,Pearl);
        return;
    }
    if(Id=="facility") {FacilityPanel();return;}
    if(Id=="controls") {DrivePanel();return;}
    if(Id=="gears") {GearPanel();return;}
    if(Id=="wild") {WildPicker();return;}
    if(Id=="scores") {ScoreDetails(true);return;}
    if(Id=="stats")
    {
        Panel(252,98,1416,882);
        ControlRow(260,109,1400,91,8);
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
            Text(TargetLabel(G.ComputeTargetScore(1+B/3,B%3)),662,Y,292,57,18);
            Text(N(Wins)+TEXT(" / ")+N(T),954,Y,292,57,18);
            Text(T?FString::Printf(TEXT("%.1f%%"),100.*Wins/T):FString(TEXT("—")),1246,Y,292,57,18,T?Mint:Muted);
        }
        Text(TEXT("v8부터 이 기기에서 끝낸 블라인드만 집계합니다. 진행 중인 판과 중도 재시작은 제외합니다."),317,888,1280,53,16,Muted);
        return;
    }
    if (Id=="hands" || Id=="reels" || Id=="help")
    {
        Panel(252,98,1416,882);
        ControlRow(260,109,1400,91,8);
        Box(270,123,7,61,Gold,3);
        Bolt(278,951); Bolt(1640,951);
        Text(Id=="hands"?TEXT("족보표"):Id=="reels"?(G.AtService(Phase::Workshop)?TEXT("릴 커스텀"):TEXT("릴 구성")):TEXT("조작법"),313,131,631,67,31,Gold,ETypeFace::Body,-1);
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
                Area("hud_hand",304,y,1312,68);
                Text(H.DisplayName,325,y,242,68,19,i==0?Gold:Pearl);
                Text(N(L+1),579,y,230,68,19,Mint,ETypeFace::Bold);
                Text(H.Description,774,y,365,68,19,Muted);
                Text(N(H.BaseChips+L*H.AddChipsPerLevel+G.ExtraChips),1087,y,230,68,22,0x5DBAFF,ETypeFace::Bold);
                Text(FString(TEXT("× "))+N(H.BaseMult+L*H.AddMultPerLevel+G.ExtraMult),1342,y,230,68,22,Red);
            }
            Text(TEXT("위에서부터 처음 일치하는 족보 한 개가 적용됩니다. 심볼과 카트리지 효과는 이후에 더해집니다."),337,893,1251,59,17,Muted);
        }
        else if (Id=="reels")
        {
            const bool Edit=G.AtService(Phase::Workshop);
            int MaxLen=0;
            for(const auto& Strip:G.ReelStrips) MaxLen=FMath::Max(MaxLen,Strip.Num());
            const float Step=1212.f/FMath::Max(12,MaxLen);
            const float Cell=Step-6, FaceSize=FMath::Min(Cell-2,70.f);
            Text(Edit?TEXT("바꿀 칸을 선택하세요   ·   릴당 5~20칸   ·   금색 점은 중앙 칸"):TEXT("금색 점은 중앙 칸   ·   작업장에서 편집 가능"),550,141,848,49,16,Muted);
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
                    if(F.bWild)
                    {
                        Box(x+Cell-32,y+2,30,28,Ink,5);
                        Text(TEXT("W"),x+Cell-32,y+2,30,28,17,Gold,ETypeFace::Bold);
                    }
                    if(!F.EnhancementId.IsNone())
                    {
                        Box(x+1,y+39,Cell-2,30,0x19385A,5);
                        Area(F.bWild?FName("hud_wild"):SlatroKeywords::Key(TEXT("slot"),F.EnhancementId.IsNone()?FName("plain"):F.EnhancementId),x,y,Cell-4,70);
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
                    if (Enh) Area(SlatroKeywords::Key(TEXT("slot"),Ids[i]),X,708,W-10,99);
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
                    if(Face.bWild) Desc+=TEXT("  WILD");
                    if(Cut && Face.bWild) {Desc+=TEXT("  ·  삭제 불가"); Ready=false;}
                    else if(Cut) {Desc+=TEXT(" 삭제   ·   ")+N(Strip.Num())+TEXT(" → ")+N(Strip.Num()-1)+TEXT("칸"); Ready=Strip.Num()>5;}
                    else if(Ready)
                    {
                        Desc+=Add?TEXT(" 뒤에 "):TEXT("   →   ");
                        Desc+=Enh?G.Enhancement(U.EditSymbol).Label:G.Symbol(U.EditSymbol).DisplayName;
                        if(Add && Strip.Num()>=20) { Desc=TEXT("릴 한 개의 최대 길이는 20칸입니다"); Ready=false; }
                        else if(Add) Desc+=TEXT(" 추가");
                        else if((Enh?Face.EnhancementId:Face.SymbolId)==U.EditSymbol) {Desc+=TEXT("   ·   변경 없음"); Ready=false;}
                        else if(!Enh) Desc+=(Face.EnhancementId.IsNone()?TEXT(""):TEXT("   ·   강화 유지"));
                    }
                    else Desc+=TEXT("   →   종류를 선택하세요");
                }
                const int64 Cost=G.EditCost(U.EditType,U.EditSymbol);
                if (U.EditType=="replace")
                {
                    FString Quote=TEXT("교체 ")+Dollars(Cost);
                    if (Cost<=G.Gold) Quote+=TEXT("   →   다음 ")+Dollars(G.ReplacementPrice(G.PaidReplacements+1));
                    if (G.OwnedVouchers.Contains("vip_discount")) Quote+=TEXT("   (VIP)");
                    Text(Quote,326,925,540,43,18,Cost<=G.Gold?Mint:Gold,ETypeFace::Bold,-1);
                    Text(TEXT("5개 릴 공통  ·  교체마다 기본가 1.5배  ·  다음 작업장 초기화"),867,925,728,43,17,Pearl,ETypeFace::Body,1);
                }
                Box(305,835,925,85,Ink,11);
                FString Synergy;
                if(Ready && !Cut && !Enh)
                {
                    TArray<FString> Names;
                    for(const auto& Card:G.ActiveBag) for(const auto& Ability:Card.Abilities)
                    {
                        const FName J=Ability.JokerId;
                        if(!G.MatchesSymbol(J,U.EditSymbol)) continue;
                        const auto& Name=G.Joker(J).DisplayName;
                        Names.Add(Name);
                        if(!Synergy.IsEmpty()) Synergy+=TEXT("   /   ");
                        Synergy+=Name+TEXT("  ")+G.Describe(J,Ability.Level);
                    }
                    if(Measure->Measure(Synergy,FontFor(ETypeFace::Body,18)).X>770)
                    {
                        const int32 Count=Names.Num();
                        if(Count>4) Names.SetNum(4);
                        Synergy=FString::Join(Names,TEXT("  ·  "));
                        if(Count>4) Synergy+=TEXT("  외 ")+N(Count-4)+TEXT("개");
                    }
                }
                Text(Desc,324,839,884,Synergy.IsEmpty()?74:42,18,Pearl,ETypeFace::Body,-1);
                if(!Synergy.IsEmpty()) Text(TEXT("득점 시   ")+Synergy,324,880,884,33,15,Mint,ETypeFace::Body,-1);
                const bool Affordable=G.Gold>=Cost;
                const bool CanApply=Ready && Affordable;
                FString EditLabel=TEXT("선택 대기");
                if (Ready)
                {
                    if (!Affordable) EditLabel=Dollars(Cost-G.Gold)+TEXT(" 부족");
                    else if (!Cost) EditLabel=TEXT("이용권 사용");
                    else EditLabel=FString(Cut?TEXT("삭제 "):TEXT("적용 "))+Dollars(Cost)+TEXT("  ·  잔액 ")+Dollars(G.Gold-Cost);
                }
                Btn(CanApply?FName("applyedit"):NAME_None,0,EditLabel,1250,836,360,78,
                    CanApply?(Cut?Red:Mint):Steel,CanApply?Ink:Ready?Pearl:Muted,20);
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
            const TCHAR* Keys[] = {TEXT("오른쪽 레버"),TEXT("방향키"),TEXT("ENTER"),TEXT("카트리지"),TEXT("티켓 · WILD"),TEXT("상점"),TEXT("단축키")};
            const TCHAR* Lines[]={
                TEXT("클릭 또는 L → Space로 스핀   /   C 기계 제어 · G 기어 · P 자원 제어"),
                TEXT("좌우로 릴을 고르고 위아래로 한 칸씩 밉니다. 너지는 라운드 내내 나눠 씁니다."),
                TEXT("릴이 멈추면 Enter나 점수 정산 버튼을 누르세요. I로 상세 점수를 확인하세요."),
                TEXT("장착해야 발동합니다. 같은 카트리지는 합성하고 대장간에서 회로를 융합하세요. 등급 표시등은 일반 1칸, 고급 2칸, 희귀 3칸, 전설 4칸입니다."),
                TEXT("티켓은 정산 전에 쓰세요. 너지 배터리와 황금 레버는 스핀 전에도 쓸 수 있습니다. 중앙 WILD 칸을 클릭하거나 W로 열고 1~7로 심볼을 고르세요."),
                TEXT("상점에서 카트리지를 사고 작업장에서 릴을 편집하세요. 물음표는 이벤트입니다."),
                TEXT("TAB 속도  /  M 소리  /  H 조작법  /  ESC 닫기 또는 종료 확인")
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
        Area(SlatroKeywords::Key(TEXT("event"),U.StationId),602,402,831,116);
        Text(Service.DisplayName,602,402,843,63,28,Gold,ETypeFace::Body,-1);
        Btn("close",0,TEXT("닫기"),1629,404,181,53);
        Text(Service.Description,601,480,1191,54,20,Muted,ETypeFace::Body,-1);
        if (G.IsChoice(U.StationId))
        {
            const bool Market=U.StationId=="black_market", Salvage=U.StationId=="scrap_salvage";
            const auto* Card=G.FindCard(U.Selected);
            Inset(597,553,516,313,12);
            const auto* Pick=Salvage?nullptr:Card;
            const FName IconId=Pick?Pick->Abilities[0].JokerId:Salvage?"piggy_bank":Market?"curse_eater":"neon_overdrive";
            Box(789,580,132,125,Pearl,9);
            Icon(*G.Joker(IconId).TextureName,796,583,117);
            Text(Pick?G.Joker(IconId).DisplayName:Salvage?FString(TEXT("인양 성공률 50%")):FString(TEXT("상단 슬롯이나 창고에서 선택")),
                 613,716,484,51,22,Pearl,ETypeFace::Bold);
            FString Note;
            if (Salvage) Note=TEXT("실패 시  ")+Dollars(G.Gold)+TEXT("  →  ")+Dollars(G.Gold-FMath::Min(G.Gold,FMath::Max(1,FMath::RoundToInt(G.Gold*.2))));
            else if (!Card) Note=Market?TEXT("선택하지 않으면 새 카트리지에 저주 부여"):TEXT("기존 강화는 유지됩니다");
            else if (Market) Note=Card->bIsCursed?TEXT("저주 상태 · 정화 가능"):TEXT("이 카트리지에 저주 부여");
            else
            {
                for (const auto& A:Card->Abilities)
                {
                    if (!Note.IsEmpty()) Note+=TEXT("  /  ");
                    Note+=N(A.Level)+TEXT(" > ")+N(FMath::Min(10,A.Level+2));
                }
                Note=TEXT("Lv. ")+Note;
            }
            Text(Note,612,769,486,59,18,Gold);
            auto Option=[&](int Index,const FString& Label,float Y,uint32 Color,bool Enabled)
            {
                Btn(Enabled?FName("choice"):NAME_None,Index,Label,1140,Y,661,80,Enabled?Color:Steel,Enabled?Ink:Muted,20);
            };
            if (Salvage)
            {
                Option(0,TEXT("위험 인양   50%  ·  +$10과 티켓 1장"),600,Gold,true);
                Option(1,TEXT("안전 회수   +$4"),721,Mint,true);
            }
            else
            {
                const bool Space=G.ActiveBag.Num()<G.MaxBagSlots || G.StorageStash.Num()<G.MaxStashSlots;
                const bool Upgradeable=Card && Card->Abilities.ContainsByPredicate([](const auto& A){return A.Level<10;});
                int32 Free=0;
                if (!Market)
                    for (const auto& Strip:G.ReelStrips) for (const auto& F:Strip) Free+=F.EnhancementId.IsNone();
                const FString Deal=Market?(Space?TEXT("저주 1개  ·  희귀 또는 전설 1개 획득"):TEXT("장착 또는 창고 한 칸 필요")):
                    (Card && !Upgradeable?TEXT("모든 회로가 최고 레벨입니다"):TEXT("회로 +2 Lv  ·  다음 블라인드 스핀 -1"));
                Option(0,Deal,556,Gold,Market?Space && (!Card || !Card->bIsCursed):Upgradeable);
                const FString Upgrade=Free<2?FString(TEXT("강화되지 않은 칸 2개 필요")):
                    FString::Printf(TEXT("무작위 2칸 강화  ·  칸마다 WILD %d%%"),FMath::RoundToInt(Service.WildChance*100));
                Option(1,Market?FString(TEXT("선택한 카트리지 정화   $6")):Upgrade,663,Mint,
                    Market?(Card && Card->bIsCursed && G.Gold>=6):Free>=2);
                Option(2,TEXT("거절"),770,Muted,true);
            }
            return;
        }
        const bool Pair=U.StationId=="fusion_forge";
        for (int k=0;k<(Pair?2:1);k++)
        {
            auto* J=G.FindCard(k?U.Second:U.Selected);
            float x=Pair?604+k*620:914;
            Inset(x,553,570,185,14);
            if (!J) Text(TEXT("상단 슬롯이나 창고에서 카트리지 선택"),x+21,583,528,124,20,Muted);
            else
            {
                const auto& Main=G.Joker(J->Abilities[0].JokerId);
                Housing(x+18,568,149,149,Main.Tier(),true,J->IsFused(),J->bIsCursed);
                Box(x+33,592,119,108,Pearl,6);
                Icon(*Main.TextureName,x+41.5f,595,102,113);
                for (int i=0;i<J->Abilities.Num();i++)
                {
                    auto& A=J->Abilities[i];
                    Area(A.JokerId,x+172,575+i*45,365,43);
                    Text(G.Joker(A.JokerId).DisplayName+TEXT("  Lv.")+N(A.Level),x+172,575+i*45,365,43,18,Mint);
                }
            }
        }
        if (U.StationId=="dismantle_bench")
        {
            Btn(U.Selected.IsValid()?FName("service"):NAME_None,0,TEXT("모든 족보 +1 Lv"),672,796,516,75,Blue,Ink,20);
            Btn(U.Selected.IsValid()?FName("service"):NAME_None,1,G.OwnedTickets.Num()>=2?TEXT("+$8 · 티켓 가득 참"):TEXT("+$8 · 랜덤 티켓 1장"),1211,796,516,75,Red,Ink,20);
        }
        else
        {
            const int Cost=G.StationCost(U.StationId);
            const auto* A=G.FindCard(U.Selected);
            const auto* B=G.FindCard(U.Second);
            FString Block;
            if (!A || (Pair && (!B || A==B))) Block=Pair?TEXT("서로 다른 두 장을 선택하세요"):TEXT("카트리지를 선택하세요");
            else if (Pair && A->Abilities.Num()+B->Abilities.Num()>3) Block=TEXT("한 장에 최대 3회로까지 융합됩니다");
            else if (!Pair && !A->Abilities.ContainsByPredicate([](const auto& X){return X.Level<10;})) Block=TEXT("모든 회로가 최고 레벨입니다");
            else if (G.Gold<Cost) Block=TEXT("골드 부족  ·  필요 ")+Dollars(Cost);
            const bool Can=Block.IsEmpty();
            if (Can)
            {
                FString Effect;
                if (Pair)
                    Effect=FString(TEXT("두 장을 한 장으로 융합  ·  회로 "))+N(A->Abilities.Num()+B->Abilities.Num())+TEXT("개")+
                        (A->bIsCursed || B->bIsCursed?TEXT("  ·  저주 유지"):TEXT(""));
                else
                {
                    const bool Gamble=U.StationId=="gambler_anvil";
                    for (const auto& X:A->Abilities)
                    {
                        if (!Effect.IsEmpty()) Effect+=TEXT("    /    ");
                        Effect+=N(X.Level)+TEXT(" → ")+N(FMath::Min(10,X.Level+(Gamble?2:1)));
                        if (Gamble) Effect+=TEXT(" 또는 ")+N(FMath::Min(10,X.Level+1))+TEXT(" 저주");
                    }
                }
                Text(Effect+TEXT("    ·    ")+Dollars(G.Gold)+TEXT(" → ")+Dollars(G.Gold-Cost),620,744,1164,38,18,Mint);
            }
            Btn(Can?FName("service"):NAME_None,0,Can?Service.DisplayName+TEXT(" 이용  ")+Dollars(Cost):Block,836,791,729,78,Can?Gold:Steel,Can?Ink:Muted,21);
        }
        return;
    }
    if (Id=="card")
    {
        auto* J=G.FindCard(U.Selected);
        if (!J) return;
        CardGuide(*J);
        if (!U.bStash)
        {
            Btn("order",-1,"<",409,738,78,64);
            Btn("order",1,">",497,738,78,64);
        }
        Btn("move",0,U.bStash?TEXT("카트리지 장착"):TEXT("창고 보관"),598,738,213,64,Mint,Ink);
        Btn("swap",0,TEXT("교환"),831,738,160,64,Steel);
        bool Merge=G.Match(*J).IsValid();
        Btn(Merge?FName("merge"):NAME_None,0,TEXT("같은 종류 합성"),1011,738,207,64,Merge?Violet:Well,Merge?Ink:Muted);
        Btn(J->bIsCursed?NAME_None:FName("sell"),0,J->bIsCursed?FString(TEXT("판매 불가")):TEXT("판매  ")+Dollars(G.SellPrice(*J)),1238,738,272,64,J->bIsCursed?Steel:Red,Ink,20);
        return;
    }
    bool Over=Id=="over", Win=Id=="won", Sell=Id=="sell", Exit=Id=="quit";
    Panel(477,298,966,479);
        Icon(Over?FName(*G.Joker("last_stand").TextureName):FName(Win?"T_Sym_crown":"T_UI_chip"),892,315,136);
    FString Title=Over?TEXT("스핀을 모두 사용했습니다"):Win?TEXT("모든 블라인드 클리어!"):Sell?TEXT("카트리지를 판매할까요?"):Exit?TEXT("게임을 종료할까요?"):TEXT("새 게임을 시작할까요?");
    if(Id=="new") Title=TEXT("기존 저장 데이터를 덮어쓰고 새 게임을 시작할까요?");
    if(Id=="erase") Title=TEXT("저장된 진행 데이터를 삭제할까요?");
    Text(Title,536,463,847,67,30,Win?Gold:Pearl);
    FString Desc=(Over||Win)?FString(TEXT("앤티 "))+N(G.Ante)+TEXT("   /   클리어 ")+N(G.Cleared)+TEXT("   /   라운드 점수 ")+ShortScore(G.RoundScore):
        Sell?TEXT("판매한 카트리지는 되돌릴 수 없습니다."):TEXT("최고 기록은 유지되며 진행 중인 게임은 종료됩니다.");
    if(Id=="erase" || Id=="new") Desc=TEXT("현재 진행은 사라지며 최고 기록과 설정은 유지됩니다.");
    if(Exit) Desc=G.bAtMenu?TEXT("SLATRO를 종료합니다."):TEXT("진행 상태를 저장한 뒤 종료합니다.");
    Text(Desc,524,547,871,48,19,Muted);
    Btn(Over||Win?"menu":"close",0,Over||Win?TEXT("메인 메뉴"):TEXT("취소"),544,638,352,78);
    Btn(Id=="erase"?"eraseyes":Win?"next":Sell?"confirm":Exit?"exit":"restart",0,Id=="erase"?TEXT("진행 삭제"):Win?TEXT("무한 모드 계속"):Sell?TEXT("판매"):Exit?TEXT("종료"):TEXT("새 게임 시작"),922,638,453,78,Gold,Ink,23);
}

void FTable::ScoreNumbers()
{
    if (G.Phase!=Phase::Scoring || G.bOverloading || !U.Modal.IsNone() ||
        U.bSettings || U.Drag.Active() || U.ScorePops.Live.IsEmpty()) return;

    using K=FSlatroScorePops::EKind;
    const FSlatroBayLayout Bay{G.MaxBagSlots};
    const int32 VisiblePage=FMath::Min(U.Page,Bay.Pages()-1);
    // Paint newest first. Two off-page cards can share a panel fallback.
    TArray<FSlateRect,TInlineAllocator<FSlatroScorePops::Capacity>> Used;
    for (int32 I=U.ScorePops.Live.Num()-1;I>=0;--I)
    {
        const auto& P=U.ScorePops.Live[I];
        const auto Pose=P.Pose(U.Clock);
        if (Pose.Alpha<=0.f) continue;
        const bool Score=P.Kind==K::Score, Chips=P.Kind==K::Chips, Times=P.Kind==K::Multiply;
        const uint32 Color=Score?Mint:Chips?0x85E2FF:Times?0xFFCE68:0xFF9586;
        const FString Label=FString(Times?TEXT(""):TEXT("+"))+(Score?N(int64(P.Amount)):
            FString::SanitizeFloat(FMath::RoundToDouble(P.Amount*10000.)/10000.,0));
        auto Font=FontFor(ETypeFace::Bold,Score?38.f:31.f);
        Font.OutlineSettings.OutlineSize=3;
        Font.OutlineSettings.OutlineColor=RGB(Ink);
        const FVector2f Size=Measure->Measure(Label,Font);
        const float Sign=Times?29.f:0.f;
        const float Span=Size.X+Sign;
        const int32 Slot=P.Card>=0 && G.ActiveBag.IsValidIndex(P.Card)?G.BaySlot(P.Card):INDEX_NONE;
        const bool OnCard=!U.bStash && Slot>=0 && Slot/FSlatroBayLayout::PerPage==VisiblePage;
        // Use the same cabinet, physical socket and auxiliary row coordinates as
        // the underlying artwork. Stay outside the score and target digits.
        float X=Chips?83.f:466.f, Y=576.f, Width=106.f, Lift=.68f;
        if (Score)
        {
            Width=338.f;
            X=505.f+FMath::Min(Width,Span*FSlatroScorePops::PeakScale)*.5f;
            Y=383.f; Lift=.84f;
        }
        else if (P.Reel>=0)
        {
            // Leave the upper-left enhancement tag and the printed chip price clear.
            X=ReelCenter(P.Reel)+35.f;
            Y=AxisY+P.Row*ReelHeight/3.f-39.f;
            Width=Pitch-100.f; Lift=1.f;
        }
        else if (OnCard)
        {
            X=Bay.Socket(Slot).GetCenter().X;
            Y=362.f; Width=Bay.Pitch()-6.f; Lift=.59f;
        }
        const float Scale=FMath::Min(Pose.Scale,Width/FMath::Max(1.f,Span));
        Y-=Lift*Pose.Lift;
        const FVector2f Half=FVector2f(Span,Size.Y)*(.5f*Scale);
        const FSlateRect Rect(X-Half.X,Y-Half.Y,X+Half.X,Y+Half.Y);
        if (Used.ContainsByPredicate([&](const FSlateRect& R){return FSlateRect::DoRectanglesIntersect(Rect,R);})) continue;
        Used.Add(Rect);

        // A render transform keeps the glyph atlas at two fixed sizes. No hits,
        // extra widgets, camera shake, timers or random particles.
        auto Draw=[&](float Offset,uint32 Tint,float Alpha)
        {
            const auto Geo=Canvas.ToPaintGeometry(Size,FSlateLayoutTransform(FVector2f(X+Sign*Scale*.5f,Y+Offset)-Size*.5f),
                FSlateRenderTransform(FScale2f(Scale)),FVector2f(.5f,.5f));
            FSlateDrawElement::MakeText(Out,Z++,Geo,Label,Font,ESlateDrawEffect::None,RGB(Tint,Alpha));
        };
        if (!P.bStill)
        {
            Draw(4.f+3.f*P.Strength,Color,Pose.Alpha*.22f);
            const float Glint=Pose.Alpha*P.Strength;
            if (Glint>.2f)
            {
                const float A=Rect.Right+4.f, B=Y-Half.Y*.44f;
                Box(A-6,B-1.5f,12,3,Color,0,Glint);
                Box(A-1.5f,B-7,3,14,Snow,0,Glint);
            }
        }
        if (Times)
        {
            // The pixel font's multiplication glyph closes up at 720p.
            const float Mid=Rect.Left+Sign*Scale*.5f;
            for (float Pad:{3.f,0.f})
            {
                const float W=(22.f+2*Pad)*Scale, H=(5.f+2*Pad)*Scale;
                for (float Angle:{-.25f,.25f})
                    FSlateDrawElement::MakeRotatedBox(Out,Z++,Place(Mid-W*.5f,Y-H*.5f,W,H),White,
                        ESlateDrawEffect::None,UE_PI*Angle,TOptional<FVector2f>(),FSlateDrawElement::RelativeToElement,
                        RGB(Pad>0?Ink:Color,Pose.Alpha));
            }
        }
        Draw(0,Color,Pose.Alpha);
    }
}

void FTable::Effects()
{
    if (!U.bReducedMotion && U.ParticleImage && (U.ParticleType==0 || U.ParticleType==1))
    {
        const float L=U.ParticleType==1?590.f:250.f;
        const float x=U.ParticleType==1?1199.f:G.Display.Reel>=0?ReelCenter(G.Display.Reel):279.f;
        const float y=U.ParticleType==1?543.f:615.f;
        Particle(x,y,L,U.ParticleType==0?Mint:Gold,FMath::Max(U.Fusion,U.Spark));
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
    if (bWorkshopView)
    {
        D.Box(0,0,Size.X,Size.Y,0x0A0D10);
        if (Game->bAtMenu || bSettings || Modal=="reels") return D.Z;
    }
    else
    {
    D.Box(0,0,Size.X,Size.Y,0x0B3833);
    D.Image(Game->bAtMenu && TitleFelt?TitleFelt.Get():Felt.Get(),0,0,Size.X,Size.Y);
    if(Game->bAtMenu) return D.Z;
    }
    // The procedural felt fills the viewport independently of cabinet aspect.
    D.Canvas=Child;
    const bool Overlay=bWorkshopView && (!Modal.IsNone() || Game->Phase==Phase::GameOver || Game->Phase==Phase::VictoryEndlessPrompt);
    if (Overlay)
    {
        D.Open(SlatroBench::EStation::Terminal);
        D.Dialog();
        D.Present();
        D.PartTip();
        D.FloatingCards();
        D.Scanlines();
        return D.Z;
    }
    D.Open(Game->Phase==Phase::MapSelect || Game->IsService() || Game->Phase==Phase::Reward?
        SlatroBench::EStation::Console:SlatroBench::EStation::Play);
    D.Header();
    if (Game->Phase==Phase::MapSelect || Game->IsService()) D.RouteStatus(); else D.Score();
    if (Game->Phase==Phase::MapSelect) D.Board();
    else if (Game->Phase==Phase::Reward) D.Rewards();
    else if (Game->IsService()) D.Hub();
    else D.Machine();
    D.Tray();
    D.Present();
    if(bSettings || Modal=="reels") {Hits.Reset();return D.Z;}
    // A just-completed payout may still be emitting sparks when the
    // operator opens the resource controls. Keep the switches legible.
    if (Modal=="energy" || Modal=="keywords") D.Effects();
    D.Dialog();
    if (Modal!="energy" && Modal!="keywords") D.Effects();
    D.ScoreNumbers();
    D.PartTip();
    D.BossGuide();
    D.ScoreDetails(false);
    D.FloatingCards();
    D.Scanlines();
    if (bFontProof && Clock<3)
    {
        const FString Sample=TEXT("다람쥐 헌 쳇바퀴에 타고파. 1234567890");
        D.Panel(290,254,1340,575);
        D.Text(Sample,334,288,1252,80,33,Pearl);
        D.Text(Sample,334,381,1252,80,33,Gold,FTable::ETypeFace::Bold);
        D.Text(TEXT("가나다라마바사   ㄱㄴㄷ   ᄀᄂᄃ   한글   +25 칩   ×1.5 배수   $10   100%"),334,480,1252,68,24,Mint);
        D.Inset(344,576,1232,198);
        D.Paragraph(TEXT("상점에서 카트리지를 사고 작업장에서 릴을 편집하세요. 물음표는 이벤트입니다."),381,597,764,145,24,Pearl,3);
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
    const float Scale=Host->CabinetScale(Size);
    if(Scale<=0) return Base;
    auto Child=Geo.MakeChild(Virtual,FSlateLayoutTransform(Scale,(Size-Virtual*Scale)*.5f));
    FTable D{*Host,*Host->Game,Child,Out,Base+1};
    Host->Hits.Reset();
    if (Host->bWorkshopView)
    {
        if (PageId=="WBP_MainMenu" && Host->bSettings) return D.Z;
        D.Open(SlatroBench::EStation::Terminal);
        if (!Host->Modal.IsNone()) D.Dialog();
        else if (PageId=="WBP_MainMenu") D.MainMenu();
        else if (PageId=="WBP_SettingsModal") D.SettingsModal();
        D.Present();
        if (PageId=="WBP_MainMenu") D.ScoreDetails(false);
    }
    else if(PageId=="WBP_MainMenu")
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
    if (PageId=="WBP_ReelCustomizer") D.PartTip();
    D.Scanlines();
    return D.Z;
}
