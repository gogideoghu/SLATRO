#pragma once
#include "CoreMinimal.h"

// Pure lookups shared by all painted surfaces. No search text becomes an FName.
class USlatroGameSubsystem;
namespace SlatroKeywords
{
    inline constexpr int32 Categories=6;
    inline constexpr int32 PageSize=9;
    inline TArray<FName> Ids(const FString& S)
    {
        TArray<FString> Parts;
        S.ParseIntoArrayWS(Parts);
        TArray<FName> Out;
        for (const auto& Part:Parts) Out.Add(*Part);
        return Out;
    }
    inline FName Key(const TCHAR* Scope,FName Name)
    {
        return FName(*(FString(Scope)+TEXT("_")+Name.ToString()));
    }
    inline FName Gear(int32 Index) { return FName(*FString::Printf(TEXT("gear_%d"),Index)); }
    inline const TCHAR* Category(int32 Id)
    {
        static const TCHAR* Names[]={TEXT("전체"),TEXT("기계 · 릴"),TEXT("전력 · 과열"),TEXT("정산 · 점수"),
            TEXT("슬롯 · 심볼"),TEXT("카트리지 · 성장"),TEXT("진행 · 경제")};
        return Names[FMath::Clamp(Id,0,Categories)];
    }
    struct FSpan
    {
        FName Id;
        int32 Start, Length;
    };
    SLATRO_API TArray<FSpan> Spans(const USlatroGameSubsystem& Game,FName Context,const FString& Line);
}
