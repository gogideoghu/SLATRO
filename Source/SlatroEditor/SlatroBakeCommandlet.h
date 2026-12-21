#pragma once
#include "Commandlets/Commandlet.h"
#include "SlatroBakeCommandlet.generated.h"

UCLASS()
class USlatroBakeCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    USlatroBakeCommandlet();
    virtual int32 Main(const FString& Params) override;
};
