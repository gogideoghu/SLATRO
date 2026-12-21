#pragma once
#include "Commandlets/Commandlet.h"
#include "SlatroAuthorCommandlet.generated.h"

UCLASS()
class USlatroAuthorCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    virtual int32 Main(const FString& Params) override;
};
