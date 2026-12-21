#pragma once
#include "Commandlets/Commandlet.h"
#include "SlatroCheckCommandlet.generated.h"

UCLASS()
class USlatroCheckCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    virtual int32 Main(const FString& Params) override;
};
