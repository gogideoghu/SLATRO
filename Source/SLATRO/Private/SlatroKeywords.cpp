#include "SlatroKeywords.h"
#include "SlatroGameSubsystem.h"

namespace SlatroKeywords
{
    static FString Fold(FString Text)
    {
        Text.ReplaceInline(TEXT(" "),TEXT(""));
        Text.ReplaceInline(TEXT("-"),TEXT(""));
        return Text.ToLower();
    }

    // Only an authored ID can mark a run. Allow common Korean particles at
    // the end of a complete word, never an arbitrary substring (열 vs 배열).
    TArray<FSpan> Spans(const USlatroGameSubsystem& Game,FName Context,const FString& Line)
    {
        static const TSet<FString> Tails={TEXT("은"),TEXT("는"),TEXT("이"),TEXT("가"),TEXT("을"),TEXT("를"),
            TEXT("의"),TEXT("와"),TEXT("과"),TEXT("로"),TEXT("으로"),TEXT("에"),TEXT("에서"),TEXT("마다"),
            TEXT("당"),TEXT("만"),TEXT("별"),TEXT("된"),TEXT("한"),TEXT("시"),TEXT("부터"),TEXT("까지")};
        auto Letter=[](TCHAR C){ return (C>=0xAC00 && C<=0xD7A3) || FChar::IsAlpha(C); };
        TArray<FSpan> Runs;
        for (FName Id:Game.TermsFor(Context))
        {
            const auto* Row=Game.Keyword(Id);
            if (!Row) continue;
            TArray<FString> Forms={Row->Korean};
            if (Id=="wild") Forms.Add(TEXT("WILD"));
            if (Id=="line") Forms.Add(TEXT("중앙 줄"));
            if (Id=="link") Forms.Add(TEXT("연결"));
            if (Id=="round") Forms.Add(TEXT("라운드"));
            if (Id=="factor") { Forms.Add(TEXT("×")); Forms.Add(TEXT("배율")); }
            if (Id=="copy" || Id=="clone") Forms.Add(TEXT("복사"));
            if (Id=="money") Forms.Add(TEXT("골드"));
            if (Id=="aux") Forms.Add(TEXT("보조 줄"));
            for (const auto& Word:Forms)
            {
                int32 Pos=0;
                // FString::Find clamps Len() back to Len()-1, which would
                // rediscover a one-character suffix forever.
                while (!Word.IsEmpty() && Pos+Word.Len()<=Line.Len() && (Pos=Line.Find(Word,ESearchCase::IgnoreCase,ESearchDir::FromStart,Pos))!=INDEX_NONE)
                {
                    const int32 Start=Pos,End=Pos+Word.Len();
                    Pos=End;
                    if (Word!=TEXT("×"))
                    {
                        if (Start && Letter(Line[Start-1])) continue;
                        int32 Next=End;
                        while (Next<Line.Len() && Letter(Line[Next])) ++Next;
                        if (Next>End && !Tails.Contains(Line.Mid(End,Next-End))) continue;
                    }
                    if (!Runs.ContainsByPredicate([&](const FSpan& S){return S.Start<End && Start<S.Start+S.Length;}))
                        Runs.Add({Id,Start,Word.Len()});
                }
            }
        }
        return Runs;
    }
}

const FSlatroKeywordRow* USlatroGameSubsystem::Keyword(FName Id) const
{
    return Keywords?Keywords->FindRow<FSlatroKeywordRow>(Id,TEXT("Keyword"),false):nullptr;
}

TArray<FName> USlatroGameSubsystem::TermsFor(FName Context) const
{
    const auto* Row=KeywordLinks?KeywordLinks->FindRow<FSlatroKeywordLinkRow>(Context,TEXT("Context"),false):nullptr;
    return Row?SlatroKeywords::Ids(Row->Terms):TArray<FName>{};
}

TArray<FName> USlatroGameSubsystem::SearchTerms(const FString& Query,int32 Category) const
{
    using namespace SlatroKeywords;
    TArray<FName> Result;
    const FString Needle=Fold(Query);
    for (FName Id:Keywords->GetRowNames())
    {
        const auto* K=Keyword(Id);
        if (!K || (Category && K->Category!=Category)) continue;
        if (Needle.IsEmpty() || Fold(K->Korean).Contains(Needle) || Fold(K->English).Contains(Needle) ||
            Fold(K->Aliases).Contains(Needle)) Result.Add(Id);
    }
    Result.Sort([&](FName A,FName B)
    {
        const auto& L=*Keyword(A);
        const auto& R=*Keyword(B);
        const bool LA=Fold(L.Korean)==Needle || Fold(L.English)==Needle;
        const bool RA=Fold(R.Korean)==Needle || Fold(R.English)==Needle;
        if (LA!=RA) return LA;
        return L.Category==R.Category?L.Korean<R.Korean:L.Category<R.Category;
    });
    return Result;
}

bool USlatroGameSubsystem::ValidateKeywords() const
{
    using namespace SlatroKeywords;
    if (!Keywords || !KeywordLinks || Keywords->GetRowStruct()!=FSlatroKeywordRow::StaticStruct() ||
        KeywordLinks->GetRowStruct()!=FSlatroKeywordLinkRow::StaticStruct()) return false;
    auto Fail=[](FName Key)
    {
        UE_LOG(LogTemp,Error,TEXT("Invalid SLATRO keyword definition or binding [%s]"),*Key.ToString());
        return false;
    };
    const TSet<FName> Metrics={NAME_None,"power","heat","links","spins","nudges","luck","gold"};
    const TMap<FName,FName> Live={{"power_chip","power"},{"power_amp","power"},{"heat_amp","heat"},
        {"gear_master","link"},{"blueprint","copy"},{"transmission","link"},{"inertia_motor","nudge"},
        {"reverse_amp","reverse"},{"power_bank","bank"},{"super_bank","bank"},{"heat_bank","heat_bank"},{"discharge","discharge"}};
    TSet<FName> Used;
    TSet<FString> Labels;
    for (FName Id:Keywords->GetRowNames())
    {
        const auto& K=*Keyword(Id);
        if (K.Category<1 || K.Category>Categories || !Textures.FindRef(K.Icon) ||
            !Metrics.Contains(K.Metric) || K.Tint.Len()!=6 || !FParse::HexNumber(*K.Tint) ||
            K.Related.IsEmpty() || Id.IsNone() || Labels.Contains(K.Korean)) return Fail(Id);
        Labels.Add(K.Korean);
        for (const auto* V:{&K.Korean,&K.English,&K.Summary,&K.Detail,&K.Condition,&K.Timing,&K.Target,&K.Duration,&K.Reset,&K.Stacking})
            if (V->TrimStartAndEnd().IsEmpty()) return Fail(Id);
        for (FName Sibling:Ids(K.Related)) if (Sibling==Id || !Keyword(Sibling)) return Fail(Id);
    }
    for (FName Context:KeywordLinks->GetRowNames())
    {
        const auto& Row=*KeywordLinks->FindRow<FSlatroKeywordLinkRow>(Context,TEXT("Keyword links"));
        const auto Terms=TermsFor(Context);
        if (Terms.IsEmpty() || Row.Preview!= (Live.Contains(Context)?Context:NAME_None) ||
            (!Row.Preview.IsNone() && !Terms.Contains(Live[Context]))) return Fail(Context);
        TSet<FName> Seen;
        for (FName Id:Terms)
        {
            if (!Keyword(Id) || Seen.Contains(Id)) return Fail(Context);
            Seen.Add(Id); Used.Add(Id);
        }
        const bool Card=Jokers->GetRowMap().Contains(Context);
        if (Card ? Joker(Context).Hooks!=Row.Hook : Row.Hook!=TEXT("context")) return Fail(Context);
    }
    for (FName Id:Keywords->GetRowNames()) if (!Used.Contains(Id)) return Fail(Id);
    for (FName Id:Jokers->GetRowNames()) if (TermsFor(Id).IsEmpty()) return Fail(Id);
    for (FName Id:EventStations->GetRowNames()) if (TermsFor(Key(TEXT("event"),Id)).IsEmpty()) return Fail(Id);
    for (FName Id:Blinds->GetRowNames())
        if (!Blinds->FindRow<FSlatroBlindRow>(Id,TEXT("Boss"))->BossRule.IsEmpty() && TermsFor(Key(TEXT("boss"),Id)).IsEmpty()) return Fail(Id);
    for (FName Id:Enhancements->GetRowNames()) if (TermsFor(Key(TEXT("slot"),Id)).IsEmpty()) return Fail(Id);
    for (int32 I=0;I<=FSlatroGearTrain::Count;++I) if (TermsFor(Gear(I)).IsEmpty()) return Fail(Gear(I));
    UE_LOG(LogTemp,Display,TEXT("SLATRO keyword catalog %d definitions %d contexts %d cartridges, all referenced"),
        Used.Num(),KeywordLinks->GetRowMap().Num(),Jokers->GetRowMap().Num());
    return true;
}

bool USlatroGameSubsystem::ConnectedReel(int32 Reel) const
{
    return LinkActive(Reel-1) || LinkActive(Reel);
}

FString USlatroGameSubsystem::KeywordValue(FName Metric) const
{
    if (bAtMenu) return {};
    if (Metric=="links")
    {
        int32 Count=0;
        for (int32 R=0;R<5;++R) Count+=int32(ConnectedReel(R));
        return FString::Printf(TEXT("연결된 릴 %d개"),Count);
    }
    if (Metric=="power") return TEXT("전력 ")+LexToString(Energy.Power);
    if (Metric=="heat") return TEXT("열 ")+LexToString(Energy.Heat);
    if (Metric=="spins") return TEXT("남은 스핀 ")+LexToString(SpinsLeft);
    if (Metric=="nudges") return TEXT("남은 너지 ")+LexToString(NudgesLeft);
    if (Metric=="luck") return TEXT("행운 ")+LexToString(LuckMeter)+TEXT(" / 100");
    if (Metric=="gold") return TEXT("보유 $")+LexToString(Gold);
    return {};
}

FString USlatroGameSubsystem::CircuitPreview(const FJokerAbilityInstance& A,int32 Slot) const
{
    if (Slot>=0 && DisabledCard(Slot)) return TEXT("보스 규칙 · 이 카트리지 정지");
    const auto* Row=KeywordLinks->FindRow<FSlatroKeywordLinkRow>(A.JokerId,TEXT("Preview"),false);
    if (!Row || Row->Preview.IsNone()) return {};
    const FName Id=Row->Preview;
    if (Energy.Paused.Contains(Id)) return TEXT("자원 제어에서 사용 중지");
    if (Id=="gear_master") return KeywordValue("links")+TEXT(" · 득점한 릴만 적용");
    if (Id=="blueprint")
    {
        if (Slot<0) return TEXT("장착하면 오른쪽 카트리지의 능력을 복사");
        if (!ActiveBag.IsValidIndex(Slot+1) || DisabledCard(Slot+1)) return TEXT("오른쪽 복사 대상 없음");
        const auto& Target=ActiveBag[Slot+1].Abilities;
        return TEXT("복사 대상 · ")+Joker(Target[0].JokerId).DisplayName+FString::Printf(TEXT(" (%d회로)"),Target.Num());
    }
    const bool Thermal=Id=="heat_amp" || Id=="heat_bank";
    if (Id=="power_bank" || Id=="heat_bank" || Id=="super_bank")
        return KeywordValue(Thermal?"heat":"power")+TEXT(" · 지금 통과 시 예상 보존 ")+
            LexToString(FSlatroEnergy::Keep(Thermal?Energy.Heat:Energy.Power,Id=="super_bank"?100:FSlatroEnergy::Retention(A.Level)));
    const bool Scoring=Phase==ESlatroGamePhase::Scoring;
    int64 Value=Thermal?(Scoring?Energy.Peak:Energy.Heat):(Scoring?Energy.Input:Energy.Power);
    FString Prefix=Thermal?TEXT("열 "):TEXT("전력 ");
    if (Id=="discharge")
    {
        if (Scoring) return TEXT("실제 소비량은 앞선 회로가 작동한 뒤 결정");
        Prefix=TEXT("방전 전력 ");
    }
    if (Id=="transmission") {Value=Drive.Linked; Prefix=TEXT("연동 "); }
    if (Id=="reverse_amp") {Value=Drive.Reversed; Prefix=TEXT("역회전 "); }
    if (Id=="inertia_motor") {Value=Drive.Streak; Prefix=TEXT("연속 보너스 "); }
    const double Effect=ResourceEffect(Id,A.Level,Value);
    const bool Product=Id=="heat_amp" || Id=="discharge";
    if (Product && Effect==TNumericLimits<double>::Max())
        return Prefix+LexToString(Value)+TEXT(" 기준 · 예상 ×1.79e308 이상");
    const FString Number=!FMath::IsFinite(Effect) || Effect>=1.e12?FString::Printf(TEXT("%.3g"),Effect):FString::SanitizeFloat(FMath::RoundToDouble(Effect*10000.)/10000.,0);
    return Prefix+LexToString(Value)+TEXT(" 기준 · 예상 ")+(Product?TEXT("×"):TEXT("+"))+Number+
        (Product?TEXT(""):(Id=="power_amp" || Id=="reverse_amp")?TEXT(" 배수"):TEXT(" 칩"));
}
