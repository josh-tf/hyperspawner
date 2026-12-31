#include "Hyperspawner.h"
#include "Brushes/SlateImageBrush.h"
#include "Configuration/ConfigManager.h"
#include "Configuration/Properties/ConfigPropertyBool.h"
#include "Configuration/Properties/ConfigPropertySection.h"
#include "Configuration/Properties/WidgetExtension/CP_Section.h"
#include "Engine/GameInstance.h"
#include "UObject/ConstructorHelpers.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateImageBrush.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Font.h"
#include "FGCategory.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "FGCharacterPlayer.h"
#include "FGFactoryColoringTypes.h"
#include "FGFactoryConnectionComponent.h"
#include "FGInputLibrary.h"
#include "FGPipeConnectionFactory.h"
#include "FGPlayerCustomizationDesc.h"
#include "FGHUD.h"
#include "FGPlayerController.h"
#include "FGSchematicManager.h"
#include "FGUseableInterface.h"
#include "Framework/Application/SlateApplication.h"
#include "Hologram/FGFactoryHologram.h"
#include "InputCoreTypes.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "Net/UnrealNetwork.h"
#include "Resources/FGBuildDescriptor.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "UI/FGGameUI.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY(LogHyperspawner);
IMPLEMENT_MODULE(FDefaultGameModuleImpl, Hyperspawner);

namespace
{
// The game's port calls (Factory_PushPipeOutput / Factory_PullPipeInput) move at most FFluidBox::DEFAULT_FLOW_LIMIT × dt
// (600 m³/min) whatever the port's own limit, so open the port box up and stretch dt to match, as Teleport Logistics does.
// 2,000 m³/s is 120,000 m³/min, twice the fastest Hyperpipe, so the pipe sets the pace.
constexpr float PortFlowLimit = 2000.f;
constexpr float PipeDtScale = PortFlowLimit / FFluidBox::DEFAULT_FLOW_LIMIT;
// Litres a tick a port may move: PortFlowLimit at 20 Hz.
constexpr int64 PortTickLitres = int64(PortFlowLimit * 1000 / 20);

// One call moves at most the port box's free space, so the box has to hold a tick at full rate (the stock one is a few
// m³). Call after Super::BeginPlay, which sets the box up; a loaded save restores the old size. Measured 2026-12-10 on
// the dedicated server: 59,999 m³/min through a Hyperpipes Mk.6 run, and 300 when set to 300.
void OpenPort(UFGPipeConnectionFactory *Pipe)
{
    if (FFluidBox *Box = Pipe ? Pipe->GetFluidBox() : nullptr)
    {
        Box->FlowLimit = PortFlowLimit;
        Box->MaxContent = FMath::Max(Box->MaxContent, 150.f);
    }
}

// The build-menu icon rendered from our model, or the stock container / tank icon if it isn't there.
UTexture2D *HyperIcon(const TCHAR *Name, int32 Size, bool bFluid)
{
    if (UTexture2D *Ours = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Hyperspawner/Icons/T_Hyperspawner%s_%d.T_Hyperspawner%s_%d"), Name, Size, Name, Size)))
        return Ours;
    const TCHAR *Stock = bFluid ? (Size == 256 ? TEXT("/Game/FactoryGame/Buildable/Factory/StorageTank/UI/FluidStorage_256.FluidStorage_256")
                                               : TEXT("/Game/FactoryGame/Buildable/Factory/StorageTank/UI/IconDesc_FluidStorage_512.IconDesc_FluidStorage_512"))
                                : (Size == 256 ? TEXT("/Game/FactoryGame/Buildable/Factory/StorageContainerMk1/UI/IconDesc_StorageContainer_256.IconDesc_StorageContainer_256")
                                               : TEXT("/Game/FactoryGame/Buildable/Factory/StorageContainerMk1/UI/IconDesc_StorageContainer_512.IconDesc_StorageContainer_512"));
    return LoadObject<UTexture2D>(nullptr, Stock);
}

const TCHAR *ProductionPath = TEXT("/Game/FactoryGame/Interface/UI/InGame/BuildMenu/BuildCategories/BC_Production.BC_Production_C");

// The shared Hyper build menu tab. Hyperbelt, Hyperpipes and Hyperspawner each define one and each takes the first of
// these that is loaded, so every installed mod lands in the same tab. Keep this list the same in all three mods.
constexpr float HyperTabPriority = 3.5f;  // between Logistics (3) and Organization (4)
const TCHAR *const HyperTabKey = TEXT("HyperTab");
UClass *HyperTab()
{
    for (const TCHAR *Path : {TEXT("/Script/Hyperbelt.HyperbeltHyperCategory"), TEXT("/Script/Hyperpipes.HyperpipesHyperCategory"),
                              TEXT("/Script/Hyperspawner.HyperspawnerHyperCategory")})
        if (UClass *Tab = FindObject<UClass>(nullptr, Path))
            return Tab;
    return UHyperspawnerHyperCategory::StaticClass();
}
UConfigPropertyBool *HyperTabSetting(const UGameInstance *Instance)
{
    auto *Manager = Instance ? Instance->GetSubsystem<UConfigManager>() : nullptr;
    auto *Root = Manager ? Manager->GetConfigurationRootSection(FConfigId{TEXT("Hyperspawner"), FString()}) : nullptr;
    auto *Found = Root ? Root->SectionProperties.Find(HyperTabKey) : nullptr;
    return Found ? Cast<UConfigPropertyBool>(*Found) : nullptr;
}

// Items a spawner may make: solids for a belt, or liquids and gases for a pipe, with a name and an icon (which leaves
// out internal classes). Build gun and player customizations have both, so they're left out by class.
bool Spawnable(const UClass *Class, bool bFluid)
{
    if (!Class || !Class->IsChildOf(UFGItemDescriptor::StaticClass()) || Class->IsChildOf(UFGBuildDescriptor::StaticClass()) ||
        Class->IsChildOf(UFGFactoryCustomizationDescriptor::StaticClass()) || Class->IsChildOf(UFGPlayerCustomizationDesc::StaticClass()) ||
        Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
        return false;
    const FString Name = Class->GetName();
    if (Name.StartsWith(TEXT("SKEL_")) || Name.StartsWith(TEXT("REINST_")))
        return false;
    const TSubclassOf<UFGItemDescriptor> Item(const_cast<UClass *>(Class));
    const EResourceForm Form = UFGItemDescriptor::GetForm(Item);
    return (bFluid ? Form == EResourceForm::RF_LIQUID || Form == EResourceForm::RF_GAS : Form == EResourceForm::RF_SOLID) &&
           !UFGItemDescriptor::GetItemName(Item).IsEmpty() &&
           UFGItemDescriptor::GetSmallIcon(Item);
}

// ponytail: lists the item classes already loaded. The game loads every recipe's items at startup, so this is all of
// them in practice; an item only a mod loads on demand would be missing until something else loads it.
TArray<TSubclassOf<UFGItemDescriptor>> SpawnableItems(bool bFluid)
{
    TArray<TSubclassOf<UFGItemDescriptor>> Items;
    for (TObjectIterator<UClass> It; It; ++It)
        if (Spawnable(*It, bFluid))
            Items.Add(*It);
    Items.Sort([](const TSubclassOf<UFGItemDescriptor> &A, const TSubclassOf<UFGItemDescriptor> &B) {
        return UFGItemDescriptor::GetItemName(A).CompareTo(UFGItemDescriptor::GetItemName(B)) < 0;
    });
    return Items;
}

FText RateText(float PerMinute, bool bFluid)
{
    if (PerMinute <= 0)
        return bFluid ? NSLOCTEXT("Hyperspawner", "RateMaxFluid", "as fast as the pipe takes") : NSLOCTEXT("Hyperspawner", "RateMax", "as fast as the belt takes");
    return FText::Format(bFluid ? NSLOCTEXT("Hyperspawner", "RateFluid", "{0} m³/min") : NSLOCTEXT("Hyperspawner", "Rate", "{0} / min"),
                         FText::AsNumber(FMath::RoundToInt(PerMinute)));
}

// A measured rate; zero is zero, not "no limit".
FText MeasuredText(float PerMinute, bool bFluid)
{
    return FText::Format(bFluid ? NSLOCTEXT("Hyperspawner", "MeasuredFluid", "{0} m³/min") : NSLOCTEXT("Hyperspawner", "Measured", "{0} / min"),
                         FText::AsNumber(FMath::RoundToInt(PerMinute)));
}

// Limits on a sink read as what it takes, not what it gives.
FText LimitText(float PerMinute, bool bFluid)
{
    if (PerMinute > 0)
        return RateText(PerMinute, bFluid);
    return bFluid ? NSLOCTEXT("Hyperspawner", "NoLimitFluid", "none (all the pipe brings)") : NSLOCTEXT("Hyperspawner", "NoLimit", "none (all the belt brings)");
}

// The typed rate as a whole number; empty is 0 (no limit), false if it isn't a number. Thousands separators differ by
// language, so '.' or ',' before exactly three digits is one, and any other is the decimal point.
bool ParseRate(const FString &Text, float &Out)
{
    FString Kept;
    for (const TCHAR Char : Text)
        if (!FChar::IsWhitespace(Char) && Char != 0x00A0 && Char != 0x2007 && Char != 0x202F && Char != '\'' && Char != 0x2019)
            Kept.AppendChar(Char);
    const auto Digit = [&Kept](int32 At) { return At < Kept.Len() && Kept[At] >= '0' && Kept[At] <= '9'; };
    FString Number;
    bool bPoint = false, bDigit = false;
    for (int32 At = 0; At < Kept.Len(); ++At)
    {
        if (Digit(At))
        {
            Number.AppendChar(Kept[At]);
            bDigit = true;
        }
        else if (Kept[At] != '.' && Kept[At] != ',')
            return false;
        else if (!(Digit(At + 1) && Digit(At + 2) && Digit(At + 3) &&
                   (At + 4 == Kept.Len() || Kept[At + 4] == '.' || Kept[At + 4] == ',')))
        {
            if (bPoint)
                return false;
            bPoint = true;
            Number.AppendChar('.');
        }
    }
    if (!bDigit && !Kept.IsEmpty())
        return false;
    const double Value = FCString::Atod(*Number);
    // Never round a small rate down to 0, which means no limit.
    Out = Value > 0 ? float(FMath::Max(1.0, FMath::RoundToDouble(Value))) : 0.f;
    return true;
}

// The player's Use key as the game's own prompts name it ("E" unless rebound).
FText UseKey(APlayerController *Player)
{
    const FText Key = Player ? UFGInputLibrary::GetInputActionNameAsText(Player, FName(TEXT("PlayerActions_Use"))) : FText();
    return Key.IsEmpty() ? FText::FromString(TEXT("E")) : Key;
}

// The game's black fade in the belt opening (200 by 196 cm), where items appear and vanish. The plane is 198 by 199 cm and faces +Y.
void Fade(UStaticMeshComponent *Part, USceneComponent *Root)
{
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Plane(TEXT("/Game/FactoryGame/Buildable/-Shared/Material/InputFogPlane.InputFogPlane"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Black(TEXT("/Game/FactoryGame/Buildable/-Shared/Material/InputFog.InputFog"));
    Part->SetupAttachment(Root);
    Part->SetStaticMesh(Plane.Get());
    Part->SetMaterial(0, Black.Get());
    Part->SetRelativeLocationAndRotation(FVector(190, 0, 182), FRotator(0, -90, 0));
    Part->SetRelativeScale3D(FVector(.99, 1, .965));
    Part->SetCollisionProfileName(TEXT("NoCollision"));
    Part->SetGenerateOverlapEvents(false);
    Part->SetCastShadow(false);
    Part->ComponentTags = {TEXT("HologramIgnore"), TEXT("BuildEffectIgnore")};
    Part->LDMaxDrawDistance = Part->CachedMaxDrawDistance = 25000.f;
}
} // namespace

AHyperspawnerBuilding::AHyperspawnerBuilding(const FObjectInitializer &ObjectInitializer)
{
    bReplicates = true;
    mIsUseable = true;
    mInteractWidgetSoftClass = UHyperspawnerWidget::StaticClass();
    mHologramClass = AFGFactoryHologram::StaticClass();
    mPowerConsumption = 0;
    mDisplayName = NSLOCTEXT("Hyperspawner", "Name", "Hyper Item Spawner");
    mDescription = NSLOCTEXT("Hyperspawner", "Description", "Puts the item you choose on its belt at the rate you type in, up to 240,000 a minute. For testing.");
    // Belts must find an item every tick, whatever the game's idle heuristic thinks of a machine that never produces.
    mIsTickRateManaged = false;
    mFactoryTickFunction.TickInterval = 0;
    mFactoryTickFunction.bCanEverTick = true;
    mHasFactory_GrabOutput = true;
    mHasFactory_PeekOutput = true;
    if (!RootComponent)
        SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("HyperspawnerRoot")));
    // Room for the model and what joins it (every spawner and sink is the same size).
    FFGClearanceData Clearance;
    Clearance.ClearanceBox = FBox(FVector(-200, -150, 0), FVector(300, 150, 400));
    mClearanceData = {Clearance};
    // Our model (assets/PROVENANCE.md), port on its +X face. The editor
    // loads this class before the build imports the model, so the game's storage container stands in until then.
    Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MainMesh"));
    Mesh->SetupAttachment(RootComponent);
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Model(TEXT("/Hyperspawner/Models/SM_HyperspawnerItem.SM_HyperspawnerItem"));
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Container(
        TEXT("/Game/FactoryGame/Buildable/Factory/StorageContainerMk1/Mesh/StorageContainerMk1_static.StorageContainerMk1_static"));
    Mesh->SetStaticMesh(Model.Get() ? Model.Get() : Container.Get());
    Mesh->SetCollisionProfileName(TEXT("BlockAll"));
    Mesh->SetMobility(EComponentMobility::Static);
    Output = CreateOptionalDefaultSubobject<UFGFactoryConnectionComponent>(TEXT("Output0"));
    if (!Output)
        return; // the fluid spawner, which has a pipe instead
    Output->SetupAttachment(RootComponent);
    Output->SetDirection(EFactoryConnectionDirection::FCD_OUTPUT);
    Output->SetRelativeLocation(FVector(160, 0, 100));
    Output->SetRelativeRotation(FRotator::ZeroRotator);
    Output->SetConnectorClearance(20);
    Output->SetForwardPeekAndGrabToBuildable(true);
    Fade(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Fade")), RootComponent);
}

void AHyperspawnerBuilding::BeginPlay()
{
    Super::BeginPlay();
    // Native events need forwarding even when no Blueprint graph overrides them (as Teleport Logistics found).
    mHasFactory_GrabOutput = mHasFactory_PeekOutput = true;
    FScopeLock Guard(&Lock);
    Restart();
}

void AHyperspawnerBuilding::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AHyperspawnerBuilding, Item);
    DOREPLIFETIME(AHyperspawnerBuilding, PerMinute);
    DOREPLIFETIME(AHyperspawnerBuilding, Total);
    DOREPLIFETIME(AHyperspawnerBuilding, Measured);
}

bool AHyperspawnerBuilding::CanSpawn(const UClass *Class) const { return Spawnable(Class, IsFluid()); }

void AHyperspawnerBuilding::Configure(TSubclassOf<UFGItemDescriptor> NewItem, float NewPerMinute)
{
    if (IsSink())
        NewItem = nullptr; // a sink takes whatever comes
    if (!HasAuthority() || (NewItem && !CanSpawn(NewItem)) || !FMath::IsFinite(NewPerMinute) || NewPerMinute < 0)
        return;
    FScopeLock Guard(&Lock);
    Item = NewItem;
    PerMinute = FMath::Clamp(NewPerMinute, 0.f, MaxPerMinute);
    Restart();
    FlushNetDormancy();
    ForceNetUpdate();
    UE_LOG(LogHyperspawner, Display, TEXT("%s: %s at %.0f/min"), *GetName(), *GetNameSafe(Item), PerMinute);
}

int64 AHyperspawnerBuilding::Allowed() const
{
    const double Rate = PerSecond();
    return FMath::FloorToInt64(Rate * (GetWorld()->GetTimeSeconds() - Origin) + FMath::Max(2.0, Rate / 15)) - Sent;
}

void AHyperspawnerBuilding::Restart()
{
    Origin = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
    Sent = 0;
}

void AHyperspawnerBuilding::GetFlowReading(double &Moved, float &Most, float &Content, float &MaxContent, bool &bFluid, bool &bOff, TSubclassOf<UFGItemDescriptor> &Kind) const
{
    FScopeLock Guard(&Lock);
    bFluid = IsFluid();
    Moved = double(Total + Counted) / (bFluid ? 1000.0 : 1.0); // it counts litres
    Most = PerMinute;
    Content = MaxContent = 0.f; // it holds nothing
    bOff = false;
    Kind = IsSink() ? LastTaken : Item;
}

void AHyperspawnerBuilding::Moved(int64 Units, TSubclassOf<UFGItemDescriptor> What)
{
    FScopeLock Guard(&Lock);
    if (What)
        LastTaken = What;
    if (PerMinute > 0)
        Sent += Units;
    Counted += Units;
}

int64 AHyperspawnerBuilding::Budget(int64 Ceiling) const
{
    if (PerMinute <= 0)
        return Ceiling;
    FScopeLock Guard(&Lock);
    return FMath::Clamp<int64>(Allowed(), 0, Ceiling);
}

void AHyperspawnerBuilding::Factory_Tick(float Dt)
{
    if (!HasAuthority())
        return;
    const double Now = GetWorld()->GetTimeSeconds();
    {
        FScopeLock Guard(&Lock);
        // What it actually moved, over a few seconds of game time.
        if (WindowStart < 0)
            WindowStart = Now;
        else if (Now - WindowStart >= Window)
        {
            Measured = float(Counted / (Now - WindowStart) * 60.0 / (IsFluid() ? 1000.0 : 1.0));
            Total += Counted;
            Counted = 0;
            WindowStart = Now;
        }
        if (PerMinute > 0)
        {
            // A backed-up belt or pipe builds a debt; keep at most two frames' worth (never under 2 units), so one that
            // clears gets a short catch-up, not a burst. Moving Origin keeps the count exact while it flows.
            const double Rate = PerSecond();
            const double Lead = FMath::Max(2.0, Rate / 15);
            const double Cap = FMath::Max(2.0, 2 * Rate * Dt) + Lead; // the debt plus the lead
            if (Allowed() > Cap)
                Origin = Now - (Sent + Cap - Lead) / Rate;
        }
    }
    // This replaces the base factory tick (production, power), so call the pipe and input hooks it would have.
    if (mHasPipeOutput)
        Factory_PushPipeOutput_Implementation(Dt);
    if (mHasPipeInput)
        Factory_PullPipeInput_Implementation(Dt);
    if (mHasFactory_CollectInput)
        Factory_CollectInput_Implementation();
}

bool AHyperspawnerBuilding::Factory_PeekOutput_Implementation(const UFGFactoryConnectionComponent *, TArray<FInventoryItem> &Items,
                                                         TSubclassOf<UFGItemDescriptor> Type) const
{
    if (!HasAuthority() || !Item || (Type && Type != Item))
        return false;
    if (PerMinute > 0)
    {
        FScopeLock Guard(&Lock);
        if (Allowed() < 1)
            return false;
    }
    Items.Add(FInventoryItem(Item));
    return true;
}

bool AHyperspawnerBuilding::Factory_GrabOutput_Implementation(UFGFactoryConnectionComponent *, FInventoryItem &OutItem, float &Offset,
                                                         TSubclassOf<UFGItemDescriptor> Type)
{
    if (!HasAuthority() || !Item || (Type && Type != Item))
        return false;
    {
        FScopeLock Guard(&Lock);
        if (PerMinute > 0)
        {
            if (Allowed() < 1)
                return false;
            ++Sent;
        }
        ++Counted;
    }
    OutItem = FInventoryItem(Item);
    Offset = 0;
    return true;
}

void AHyperspawnerBuilding::UpdateUseState_Implementation(AFGCharacterPlayer *, const FVector &, UPrimitiveComponent *, FUseState &State)
{
    State.SetUseState(UFGUseState_Valid::StaticClass());
}

FText AHyperspawnerBuilding::GetLookAtDecription_Implementation(AFGCharacterPlayer *Player, const FUseState &State) const
{
    // The stock prompt ("Press [E] to configure Item Spawner", key drawn in) first, as it only lays out at the start of
    // the block (Teleport Logistics), then what it spawns.
    const FText Prompt = Super::GetLookAtDecription_Implementation(Player, State);
    if (IsSink())
        return FText::FromString(Prompt.ToString() + TEXT("\n") +
                                 FText::Format(NSLOCTEXT("Hyperspawner", "LookAtSink", "Taking {0}, limit {1}"), MeasuredText(Measured, IsFluid()),
                                               LimitText(PerMinute, IsFluid()))
                                     .ToString());
    const FText Detail = Item ? FText::Format(NSLOCTEXT("Hyperspawner", "LookAt", "{0}, {1}"), UFGItemDescriptor::GetItemName(Item), RateText(PerMinute, IsFluid()))
                              : NSLOCTEXT("Hyperspawner", "LookAtNone", "Nothing chosen");
    return FText::FromString(Prompt.ToString() + TEXT("\n") + Detail.ToString());
}

AHyperspawnerFluid::AHyperspawnerFluid(const FObjectInitializer &ObjectInitializer)
    : Super(ObjectInitializer.DoNotCreateDefaultSubobject(TEXT("Output0")))
{
    mDisplayName = NSLOCTEXT("Hyperspawner", "FluidName", "Hyper Fluid Spawner");
    mDescription = NSLOCTEXT("Hyperspawner", "FluidDescription", "Fills its pipe with the fluid you choose at the rate you type in. For testing.");
    mHasFactory_GrabOutput = mHasFactory_PeekOutput = false;
    mHasFactory_PushPipeOutput = true;
    mHasPipeOutput = true;
    // Our model, pipe port on its +X face; the game's Fluid Buffer
    // tank stands in before the build imports it.
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Model(TEXT("/Hyperspawner/Models/SM_HyperspawnerFluid.SM_HyperspawnerFluid"));
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Tank(
        TEXT("/Game/FactoryGame/Buildable/Factory/FluidContainer/Mesh/SM_FluidContainer_01.SM_FluidContainer_01"));
    Mesh->SetStaticMesh(Model.Get() ? Model.Get() : Tank.Get());
    Pipe = CreateDefaultSubobject<UFGPipeConnectionFactory>(TEXT("PipeOutput0"));
    Pipe->SetupAttachment(RootComponent);
    Pipe->SetPipeConnectionType(EPipeConnectionType::PCT_PRODUCER);
    Pipe->SetRelativeLocation(FVector(160, 0, 175));
    Pipe->SetRelativeRotation(FRotator::ZeroRotator);
    Pipe->SetConnectorClearance(20);
}

void AHyperspawnerFluid::BeginPlay()
{
    Super::BeginPlay();
    mHasFactory_GrabOutput = mHasFactory_PeekOutput = false;
    mHasFactory_PushPipeOutput = true;
    mHasPipeOutput = true;
    OpenPort(Pipe);
}

void AHyperspawnerFluid::Factory_PushPipeOutput_Implementation(float Dt)
{
    if (!HasAuthority() || !Item || !Pipe)
        return;
    // Litres. Unlimited offers a full tick at the port's limit; the pipe takes what fits and says how much.
    const int64 Want = Budget(PortTickLitres);
    if (Want <= 0)
        return;
    const int32 Pushed = Pipe->Factory_PushPipeOutput(Dt * PipeDtScale, FInventoryStack(int32(Want), Item));
    if (Pushed > 0)
        Moved(Pushed);
}

AHyperspawnerItemSink::AHyperspawnerItemSink(const FObjectInitializer &ObjectInitializer)
    : Super(ObjectInitializer.DoNotCreateDefaultSubobject(TEXT("Output0")))
{
    mDisplayName = NSLOCTEXT("Hyperspawner", "ItemSinkName", "Hyper Item Sink");
    mDescription = NSLOCTEXT("Hyperspawner", "ItemSinkDescription", "Takes everything its belt brings, up to 240,000 a minute or a limit you type in, and shows the rate. For testing.");
    mHasFactory_GrabOutput = mHasFactory_PeekOutput = false;
    mHasFactory_CollectInput = true;
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Model(TEXT("/Hyperspawner/Models/SM_HyperspawnerItemSink.SM_HyperspawnerItemSink"));
    if (Model.Get())
        Mesh->SetStaticMesh(Model.Get());
    Input = CreateDefaultSubobject<UFGFactoryConnectionComponent>(TEXT("Input0"));
    Input->SetupAttachment(RootComponent);
    Input->SetDirection(EFactoryConnectionDirection::FCD_INPUT);
    Input->SetRelativeLocation(FVector(160, 0, 100));
    Input->SetRelativeRotation(FRotator::ZeroRotator);
    Input->SetConnectorClearance(20);
    Fade(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Fade")), RootComponent);
}

void AHyperspawnerItemSink::BeginPlay()
{
    Super::BeginPlay();
    mHasFactory_GrabOutput = mHasFactory_PeekOutput = false;
    mHasFactory_CollectInput = true;
}

void AHyperspawnerItemSink::Factory_CollectInput_Implementation()
{
    if (!HasAuthority() || !Input)
        return;
    // Hyperbelt calls this many times a frame for a fast belt; each call takes what the belt has at its end.
    const int64 Want = Budget(4096);
    int64 Taken = 0;
    FInventoryItem Grabbed;
    float Offset = 0;
    while (Taken < Want && Input->Factory_GrabOutput(Grabbed, Offset))
        ++Taken;
    if (Taken)
        Moved(Taken, Grabbed.GetItemClass());
}

AHyperspawnerFluidSink::AHyperspawnerFluidSink(const FObjectInitializer &ObjectInitializer)
    : Super(ObjectInitializer.DoNotCreateDefaultSubobject(TEXT("Output0")))
{
    mDisplayName = NSLOCTEXT("Hyperspawner", "FluidSinkName", "Hyper Fluid Sink");
    mDescription = NSLOCTEXT("Hyperspawner", "FluidSinkDescription", "Drains its pipe, as fast as it flows or up to a limit you type in, and shows the rate. For testing.");
    mHasFactory_GrabOutput = mHasFactory_PeekOutput = false;
    mHasFactory_PullPipeInput = true;
    mHasPipeInput = true;
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Model(TEXT("/Hyperspawner/Models/SM_HyperspawnerFluidSink.SM_HyperspawnerFluidSink"));
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Tank(
        TEXT("/Game/FactoryGame/Buildable/Factory/FluidContainer/Mesh/SM_FluidContainer_01.SM_FluidContainer_01"));
    Mesh->SetStaticMesh(Model.Get() ? Model.Get() : Tank.Get());
    Pipe = CreateDefaultSubobject<UFGPipeConnectionFactory>(TEXT("PipeInput0"));
    Pipe->SetupAttachment(RootComponent);
    Pipe->SetPipeConnectionType(EPipeConnectionType::PCT_CONSUMER);
    Pipe->SetRelativeLocation(FVector(160, 0, 175));
    Pipe->SetRelativeRotation(FRotator::ZeroRotator);
    Pipe->SetConnectorClearance(20);
}

void AHyperspawnerFluidSink::BeginPlay()
{
    Super::BeginPlay();
    mHasFactory_GrabOutput = mHasFactory_PeekOutput = false;
    mHasFactory_PullPipeInput = true;
    mHasPipeInput = true;
    OpenPort(Pipe);
}

void AHyperspawnerFluidSink::Factory_PullPipeInput_Implementation(float Dt)
{
    if (!HasAuthority() || !Pipe)
        return;
    const int64 Want = Budget(PortTickLitres); // litres
    FInventoryStack Pulled;
    if (Want > 0 && Pipe->Factory_PullPipeInput(Dt * PipeDtScale, Pulled, nullptr, int32(Want)) && Pulled.NumItems > 0)
        Moved(Pulled.NumItems, Pulled.Item.GetItemClass());
}

UHyperspawnerSubCategory::UHyperspawnerSubCategory()
{
    mDisplayName = NSLOCTEXT("Hyperspawner", "SubCategory", "Spawners");
    mMenuPriority = 100; // after the game's own Production rows
}

UHyperspawnerDescriptor::UHyperspawnerDescriptor()
{
    mBuildableClass = AHyperspawnerBuilding::StaticClass();
    mDisplayName = NSLOCTEXT("Hyperspawner", "Name", "Hyper Item Spawner");
    mDescription = NSLOCTEXT("Hyperspawner", "Description", "Puts the item you choose on its belt at the rate you type in, up to 240,000 a minute. For testing.");
    mMenuPriority = 100;
    mCategory = LoadClass<UFGCategory>(nullptr, ProductionPath);
    mSubCategories.Add(UHyperspawnerSubCategory::StaticClass());
    mSmallIcon = HyperIcon(TEXT("Item"), 256, false);
    mPersistentBigIcon = HyperIcon(TEXT("Item"), 512, false);
}

UHyperspawnerFluidDescriptor::UHyperspawnerFluidDescriptor()
{
    mBuildableClass = AHyperspawnerFluid::StaticClass();
    mDisplayName = NSLOCTEXT("Hyperspawner", "FluidName", "Hyper Fluid Spawner");
    mDescription = NSLOCTEXT("Hyperspawner", "FluidDescription", "Fills its pipe with the fluid you choose at the rate you type in. For testing.");
    mMenuPriority = 101;
    mCategory = LoadClass<UFGCategory>(nullptr, ProductionPath);
    mSubCategories.Add(UHyperspawnerSubCategory::StaticClass());
    mSmallIcon = HyperIcon(TEXT("Fluid"), 256, true);
    mPersistentBigIcon = HyperIcon(TEXT("Fluid"), 512, true);
}

UHyperspawnerFluidRecipe::UHyperspawnerFluidRecipe()
{
    mManufactoringDuration = 1;
    mProducedIn.Add(TSoftClassPtr<UObject>(FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
    mProduct.Add(FItemAmount(UHyperspawnerFluidDescriptor::StaticClass(), 1));
}

// Inside a descriptor's or recipe's constructor, where their protected fields are reachable.
#define HYPERSPAWNER_DESCRIBE(Buildable, Name, Description, Priority, Small, Big)                                                     \
    mBuildableClass = Buildable;                                                                                                      \
    mDisplayName = Name;                                                                                                              \
    mDescription = Description;                                                                                                       \
    mMenuPriority = Priority;                                                                                                         \
    mCategory = LoadClass<UFGCategory>(nullptr, ProductionPath);                                                                      \
    mSubCategories.Add(UHyperspawnerSubCategory::StaticClass());                                                                      \
    mSmallIcon = Small;                                                                                                               \
    mPersistentBigIcon = Big
#define HYPERSPAWNER_FREE_RECIPE(Descriptor)                                                                                          \
    mManufactoringDuration = 1;                                                                                                       \
    mProducedIn.Add(TSoftClassPtr<UObject>(FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C")))); \
    mProduct.Add(FItemAmount(Descriptor::StaticClass(), 1))

UHyperspawnerItemSinkDescriptor::UHyperspawnerItemSinkDescriptor()
{
    HYPERSPAWNER_DESCRIBE(AHyperspawnerItemSink::StaticClass(), NSLOCTEXT("Hyperspawner", "ItemSinkName", "Hyper Item Sink"),
             NSLOCTEXT("Hyperspawner", "ItemSinkDescription", "Takes everything its belt brings, up to 240,000 a minute or a limit you type in, and shows the rate. For testing."),
             102, HyperIcon(TEXT("ItemSink"), 256, false), HyperIcon(TEXT("ItemSink"), 512, false));
}

UHyperspawnerFluidSinkDescriptor::UHyperspawnerFluidSinkDescriptor()
{
    HYPERSPAWNER_DESCRIBE(AHyperspawnerFluidSink::StaticClass(), NSLOCTEXT("Hyperspawner", "FluidSinkName", "Hyper Fluid Sink"),
             NSLOCTEXT("Hyperspawner", "FluidSinkDescription", "Drains its pipe, as fast as it flows or up to a limit you type in, and shows the rate. For testing."),
             103, HyperIcon(TEXT("FluidSink"), 256, true), HyperIcon(TEXT("FluidSink"), 512, true));
}

UHyperspawnerItemSinkRecipe::UHyperspawnerItemSinkRecipe() { HYPERSPAWNER_FREE_RECIPE(UHyperspawnerItemSinkDescriptor); }
UHyperspawnerFluidSinkRecipe::UHyperspawnerFluidSinkRecipe() { HYPERSPAWNER_FREE_RECIPE(UHyperspawnerFluidSinkDescriptor); }

UHyperspawnerRecipe::UHyperspawnerRecipe()
{
    // Free: a testing tool.
    mManufactoringDuration = 1;
    mProducedIn.Add(TSoftClassPtr<UObject>(FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
    mProduct.Add(FItemAmount(UHyperspawnerDescriptor::StaticClass(), 1));
}

UHyperspawnerUnlock::UHyperspawnerUnlock() { mRecipes = {UHyperspawnerRecipe::StaticClass(), UHyperspawnerFluidRecipe::StaticClass(), UHyperspawnerItemSinkRecipe::StaticClass(),
                UHyperspawnerFluidSinkRecipe::StaticClass()}; }

UHyperspawnerSchematic::UHyperspawnerSchematic()
{
    mType = ESchematicType::EST_Custom;
    mDisplayName = NSLOCTEXT("Hyperspawner", "Schematic", "Hyperspawner");
    mTechTier = 0;
    mUnlocks.Add(CreateDefaultSubobject<UHyperspawnerUnlock>(TEXT("HyperspawnerRecipe")));
}

#if HYPERSPAWNER_SELFTEST
#include "SelfTest.inl"
#endif

AHyperspawnerSubsystem::AHyperspawnerSubsystem() { ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer; }

void AHyperspawnerSubsystem::BeginPlay()
{
    Super::BeginPlay();
    Unlock();
#if HYPERSPAWNER_SELFTEST
    FTimerHandle Test;
    GetWorldTimerManager().SetTimer(Test, FTimerDelegate::CreateWeakLambda(this, [this] { MakeShared<FHyperspawnerSelfTest>(this)->Start(); }), 5.f, false);
#endif
}

void AHyperspawnerSubsystem::Unlock()
{
    AFGSchematicManager *Manager = AFGSchematicManager::Get(GetWorld());
    if (!Manager)
    {
        // The schematic manager can spawn after mod subsystems; try again shortly.
        GetWorldTimerManager().SetTimer(Retry, this, &AHyperspawnerSubsystem::Unlock, 1.f, false);
        return;
    }
    if (!Manager->IsSchematicPurchased(UHyperspawnerSchematic::StaticClass()))
        Manager->GiveAccessToSchematic(UHyperspawnerSchematic::StaticClass(), nullptr,
                                       ESchematicUnlockFlags::Force | ESchematicUnlockFlags::SuppressNarrativeMessages | ESchematicUnlockFlags::BlockTelemetry);
}

UHyperspawnerHyperCategory::UHyperspawnerHyperCategory()
{
    mDisplayName = NSLOCTEXT("Hyperspawner", "HyperTab", "Hyper");
    mMenuPriority = HyperTabPriority;
    if (auto *Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Hyperspawner/Icons/T_HyperCategory_128.T_HyperCategory_128"), nullptr, LOAD_NoWarn))
        mCategoryIcon = FSlateImageBrush(Texture, FVector2D(128, 128));
}

UHyperspawnerConfig::UHyperspawnerConfig()
{
    ConfigId = FConfigId{TEXT("Hyperspawner"), FString()};
    DisplayName = NSLOCTEXT("Hyperspawner", "ConfigName", "Hyperspawner");
    Description = NSLOCTEXT("Hyperspawner", "ConfigDescription", "Your own game's preferences; they change nothing for other players.");
    // SML only draws its Blueprint property classes (the native ones draw an empty panel), as Teleport Logistics found.
    static ConstructorHelpers::FClassFinder<UConfigPropertySection> SectionClass(TEXT("/SML/Interface/UI/Menu/Mods/ConfigProperties/BP_ConfigPropertySection"));
    static ConstructorHelpers::FClassFinder<UConfigPropertyBool> BoolClass(TEXT("/SML/Interface/UI/Menu/Mods/ConfigProperties/BP_ConfigPropertyBool"));
    auto *Section = Cast<UConfigPropertySection>(CreateDefaultSubobject(TEXT("RootSection"), UConfigPropertySection::StaticClass(),
                                                                         SectionClass.Succeeded() ? SectionClass.Class.Get() : UConfigPropertySection::StaticClass(), true, false));
    if (auto *Layout = Cast<UCP_Section>(Section))
        Layout->WidgetType = ECP_SectionWidgetType::CPS_Vertical;
    // Owned by the section, not by this: SML copies only what the section owns, and a setting finds its way to SML's save
    // through its owners. As this config's own subobject it changed for the session but was never saved.
    auto *Tab = NewObject<UConfigPropertyBool>(Section, BoolClass.Succeeded() ? BoolClass.Class.Get() : UConfigPropertyBool::StaticClass(),
                                               TEXT("HyperTab"), Section->GetMaskedFlags(RF_PropagateToSubObjects));
    Tab->DisplayName = NSLOCTEXT("Hyperspawner", "HyperTabName", "Show in the Hyper build menu tab");
    Tab->Tooltip = NSLOCTEXT("Hyperspawner", "HyperTabTip",
                             "Off: the spawners and sinks sit in the Production tab, in their own Spawners row.\n\nOn: they move to their own "
                             "Hyper tab, which the other Hyper mods share when installed.");
    Tab->DefaultValue = Tab->Value = false;
    Section->SectionProperties.Add(HyperTabKey, Tab);
    RootSection = Section;
}

UHyperspawnerGameInstanceModule::UHyperspawnerGameInstanceModule()
{
    bRootModule = true;
    RemoteCallObjects.Add(UHyperspawnerRemoteCallObject::StaticClass());
    ModConfigurations.Add(UHyperspawnerConfig::StaticClass());
}

void UHyperspawnerGameInstanceModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    Super::DispatchLifecycleEvent(Phase);
    if (Phase != ELifecyclePhase::POST_INITIALIZATION)
        return;
    // Every mod's tab class exists by now, so HyperTab() picks the same one in all three.
    if (auto *Tab = HyperTabSetting(GetGameInstance()))
        Tab->OnPropertyValueChanged.AddUniqueDynamic(this, &UHyperspawnerGameInstanceModule::PlaceInMenu);
    PlaceInMenu();
}

void UHyperspawnerGameInstanceModule::PlaceInMenu()
{
    const UConfigPropertyBool *Setting = HyperTabSetting(GetGameInstance());
    const bool InTab = Setting && Setting->Value;
    // The descriptors' and the row's fields are protected, so set them by reflection, as Hyperbelt copies the vanilla ones.
    static FClassProperty *Category = CastField<FClassProperty>(UFGItemDescriptor::StaticClass()->FindPropertyByName(TEXT("mCategory")));
    static FFloatProperty *Priority = CastField<FFloatProperty>(UFGCategory::StaticClass()->FindPropertyByName(TEXT("mMenuPriority")));
    UClass *Where = InTab ? HyperTab() : LoadClass<UFGCategory>(nullptr, ProductionPath);
    for (UClass *Descriptor : {UHyperspawnerDescriptor::StaticClass(), UHyperspawnerFluidDescriptor::StaticClass(),
                               UHyperspawnerItemSinkDescriptor::StaticClass(), UHyperspawnerFluidSinkDescriptor::StaticClass()})
        if (Category && Where)
            Category->SetObjectPropertyValue_InContainer(Descriptor->GetDefaultObject(), Where);
    // Inline: after Production's own rows. In the Hyper tab: last, after every other mod's sections (1 to 71).
    if (Priority)
        Priority->SetPropertyValue_InContainer(GetMutableDefault<UHyperspawnerSubCategory>(), InTab ? 80.f : 100.f);
    UE_LOG(LogHyperspawner, Display, TEXT("Build menu: %s (tab %s)"), InTab ? TEXT("Hyper tab") : TEXT("inline"), *GetNameSafe(HyperTab()));
}

UHyperspawnerWorldModule::UHyperspawnerWorldModule()
{
    bRootModule = true;
    ModSubsystems.Add(AHyperspawnerSubsystem::StaticClass());
    mSchematics.Add(UHyperspawnerSchematic::StaticClass());
}

void UHyperspawnerRemoteCallObject::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UHyperspawnerRemoteCallObject, mForceNetField_UHyperspawnerRemoteCallObject);
}

void UHyperspawnerRemoteCallObject::Server_Configure_Implementation(AHyperspawnerBuilding *Spawner, TSubclassOf<UFGItemDescriptor> Item, float PerMinute)
{
    if (IsValid(Spawner))
        Spawner->Configure(Item, PerMinute);
}

// The window follows Hyperbelt's Flux window (Hyperbelt.cpp), which follows Teleport Logistics': same colours, font,
// buttons and close path.
namespace
{
FLinearColor Hex(const TCHAR *Value) { return FLinearColor(FColor::FromHex(Value)); }
const FLinearColor TextPrimary = Hex(TEXT("E8E8E8")), TextMuted = Hex(TEXT("ADADAD")), FicsitOrange = Hex(TEXT("E8963C"));
const FLinearColor Panel = Hex(TEXT("202021")), PanelRaised = Hex(TEXT("333333"));
// Lighter than the panels, and a darker orange that white text reads on.
const FLinearColor ButtonGrey = Hex(TEXT("414141")), ButtonOrange = Hex(TEXT("8F5015"));
FSlateFontInfo Font(float Size, bool bBold = false)
{
    Size *= .9f;
    static TStrongObjectPtr<UFont> Family(LoadObject<UFont>(nullptr, TEXT("/Game/FactoryGame/Interface/Font/DescriptionText.DescriptionText")));
    return Family.IsValid() ? FSlateFontInfo(Family.Get(), Size, bBold ? TEXT("Bold") : TEXT("Regular"))
                            : FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size);
}
TSharedRef<STextBlock> Text(const FText &Value, float Size = 15, FLinearColor Color = TextPrimary, bool bBold = false)
{
    return SNew(STextBlock).Text(Value).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}
/** A button for the keyboard too: the game never draws the focus, and leaves Enter and Space out of its menus. */
class SHyperspawnerButton : public SButton
{
  public:
    virtual FReply OnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override
    {
        if (Key.GetKey() != EKeys::Enter && Key.GetKey() != EKeys::SpaceBar)
            return SButton::OnKeyDown(Geometry, Key);
        return Key.IsRepeat() ? FReply::Handled() : ExecuteOnClick();
    }
    virtual int32 OnPaint(const FPaintArgs &Args, const FGeometry &Geometry, const FSlateRect &Culling, FSlateWindowElementList &Out, int32 Layer, const FWidgetStyle &Parent, bool bParentEnabled) const override
    {
        Layer = SButton::OnPaint(Args, Geometry, Culling, Out, Layer, Parent, bParentEnabled);
        // Not after a click.
        if (HasAnyUserFocus().Get(EFocusCause::Cleared) != EFocusCause::Navigation)
            return Layer;
        static const FSlateRoundedBoxBrush Ring(FLinearColor::Transparent, 0.f, FLinearColor::White, 2.f);
        FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(), &Ring, ESlateDrawEffect::None, FLinearColor::Transparent);
        return Layer;
    }
};
// Shades of the button's own colour, its ButtonColorAndOpacity.
const FButtonStyle &ButtonStyle()
{
    static FButtonStyle Style = [] {
        FButtonStyle V;
        V.SetNormal(FSlateColorBrush(FLinearColor::White));
        V.SetHovered(FSlateColorBrush(FLinearColor(1.5f, 1.5f, 1.5f)));
        V.SetPressed(FSlateColorBrush(FLinearColor(2.2f, 2.2f, 2.2f)));
        V.SetDisabled(FSlateColorBrush(FLinearColor(.4f, .4f, .4f)));
        V.SetNormalPadding(FMargin(10, 5));
        V.SetPressedPadding(FMargin(10, 5));
        return V;
    }();
    return Style;
}
const FEditableTextBoxStyle &InputStyle()
{
    static FEditableTextBoxStyle Style = [] {
        auto V = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>(TEXT("NormalEditableTextBox"));
        V.SetFont(Font(20)).SetForegroundColor(TextPrimary).SetFocusedForegroundColor(TextPrimary).SetBackgroundColor(FLinearColor::White).SetPadding(FMargin(12, 8));
        V.SetBackgroundImageNormal(FSlateColorBrush(Hex(TEXT("141414"))));
        V.SetBackgroundImageHovered(FSlateColorBrush(Hex(TEXT("202020"))));
        V.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Hex(TEXT("3A2F22")), 0.f, FicsitOrange, 2.f));
        V.SetBackgroundImageReadOnly(FSlateColorBrush(Hex(TEXT("242424"))));
        return V;
    }();
    return Style;
}
TSharedRef<SWidget> Surface(const TSharedRef<SWidget> &Body, FLinearColor Color = Panel, FMargin Padding = FMargin(12))
{
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"))).BorderBackgroundColor(Color).Padding(Padding)[Body];
}
TSharedRef<SWidget> Action(const FText &Label, TFunction<FReply()> Callback, bool bPrimary = false)
{
    return SNew(SHyperspawnerButton)
        .ButtonStyle(&ButtonStyle())
        .ContentPadding(FMargin(10, 5))
        .ButtonColorAndOpacity(bPrimary ? ButtonOrange : ButtonGrey)
        .HAlign(HAlign_Center)
        .OnClicked_Lambda([Callback] { return Callback(); })
            [SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
                 [SNew(STextBlock).Text(Label).Font(Font(14)).ColorAndOpacity(FLinearColor::White)]];
}
} // namespace

UHyperspawnerWidget::UHyperspawnerWidget(const FObjectInitializer &ObjectInitializer) : Super(ObjectInitializer)
{
    mSupportsCaching = false;
    mSupportsStacking = false;
    SetIsFocusable(true);
    mUseKeyboard = true;
    mUseMouse = true;
    mCaptureInput = true;
    mDisablePlayerActions = true;
    mDisableBuildGunActions = true;
    mDisablePlayerEquipmentManagement = true;
    mFlushMouseKeysOnOpen = true;
    mDesiredHorizontalAlignment = HAlign_Fill;
    mDesiredVerticalAlignment = VAlign_Fill;
    mDesiredAlignmentSize = FSlateChildSize(ESlateSizeRule::Fill);
}

TSharedRef<SWidget> UHyperspawnerWidget::RebuildWidget()
{
    // Weak: the text below is read every frame, and someone else can dismantle the spawner while the window is open.
    const TWeakObjectPtr<AHyperspawnerBuilding> Spawner = Cast<AHyperspawnerBuilding>(mInteractObject);
    Chosen = Spawner.IsValid() ? Spawner->Item : nullptr;
    const float Current = Spawner.IsValid() ? Spawner->PerMinute : 0.f;
    bFluid = Spawner.IsValid() && Spawner->IsFluid();
    bSink = Spawner.IsValid() && Spawner->IsSink();
    const FText Use = UseKey(GetOwningPlayer());
    const FText Title = bSink ? (bFluid ? NSLOCTEXT("Hyperspawner", "FluidSinkName", "Hyper Fluid Sink") : NSLOCTEXT("Hyperspawner", "ItemSinkName", "Hyper Item Sink"))
                              : (bFluid ? NSLOCTEXT("Hyperspawner", "FluidName", "Hyper Fluid Spawner") : NSLOCTEXT("Hyperspawner", "Name", "Hyper Item Spawner"));
    const EVisibility PickerShown = bSink ? EVisibility::Collapsed : EVisibility::Visible;

    const auto TitleBar = Surface(
        SNew(SHorizontalBox) +
            SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(16, 0)[Text(Title, 18)] +
            SHorizontalBox::Slot().AutoWidth()[SNew(SBox).ToolTipText(NSLOCTEXT("Hyperspawner", "Close", "Close")).WidthOverride(54).HeightOverride(42)[Action(FText::FromString(TEXT("×")), [this] { return Close(); })]],
        Hex(TEXT("3E3E3E")), FMargin(0));
    // What it does now and what's picked; both update live.
    const auto Status = Surface(
        SNew(SVerticalBox) +
            SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(14, true)).ColorAndOpacity(FicsitOrange).Text_Lambda([Spawner] {
                if (Spawner.IsValid() && Spawner->IsSink())
                    return FText::Format(NSLOCTEXT("Hyperspawner", "NowSink", "TAKING: {0} · LIMIT: {1}"), MeasuredText(Spawner->Measured, Spawner->IsFluid()),
                                         LimitText(Spawner->PerMinute, Spawner->IsFluid()));
                if (!Spawner.IsValid() || !Spawner->Item)
                    return NSLOCTEXT("Hyperspawner", "Idle", "NOW: NOTHING");
                return FText::Format(NSLOCTEXT("Hyperspawner", "Now", "NOW: {0}, {1}"), UFGItemDescriptor::GetItemName(Spawner->Item),
                                     RateText(Spawner->PerMinute, Spawner->IsFluid()));
            })] +
            SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[SNew(STextBlock).Font(Font(14)).ColorAndOpacity(TextPrimary).Text_Lambda([this, Spawner] {
                if (bSink)
                {
                    // Total in whole items, or m³ for fluids (it counts litres).
                    const int64 Total = Spawner.IsValid() ? Spawner->Total : 0;
                    return FText::Format(bFluid ? NSLOCTEXT("Hyperspawner", "SinkTotalFluid", "Taken since built: {0} m³")
                                                : NSLOCTEXT("Hyperspawner", "SinkTotal", "Taken since built: {0}"),
                                         FText::AsNumber(bFluid ? Total / 1000 : Total));
                }
                return Chosen ? FText::Format(NSLOCTEXT("Hyperspawner", "Picked", "Picked: {0}"), UFGItemDescriptor::GetItemName(Chosen))
                              : NSLOCTEXT("Hyperspawner", "PickedNone", "Picked: nothing (the spawner stops)");
            })],
        PanelRaised, FMargin(16, 10));
    auto Presets = SNew(SHorizontalBox);
    // Fluids: a Mk.1 pipe carries 300 m³ a minute and a Mk.2 600.
    const TArray<int32> Choices = bFluid ? TArray<int32>{0, 60, 120, 300, 600} : TArray<int32>{0, 1200, 10000, 60000, 120000, 240000};
    for (const int32 Preset : Choices)
        Presets->AddSlot().FillWidth(1).Padding(0, 0, Preset == Choices.Last() ? 0 : 6, 0)[Action(
            Preset ? FText::AsNumber(Preset) : bSink ? NSLOCTEXT("Hyperspawner", "NoLimitShort", "No limit") : NSLOCTEXT("Hyperspawner", "Max", "Max"), [this, Preset] {
                if (Rate)
                    Rate->SetText(FText::FromString(FString::FromInt(Preset)));
                return FReply::Handled();
            })];
    const auto Body = SNew(SVerticalBox) +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[SNew(SBox).Visibility(PickerShown)[Text(bFluid ? NSLOCTEXT("Hyperspawner", "FluidLabel", "FLUID") : NSLOCTEXT("Hyperspawner", "ItemLabel", "ITEM"), 12, TextMuted, true)]] +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[SNew(SBox).Visibility(PickerShown)[SAssignNew(Search, SEditableTextBox)
                                                                                .Style(&InputStyle())
                                                                                .HintText(bFluid ? NSLOCTEXT("Hyperspawner", "SearchHintFluid", "Search fluids") : NSLOCTEXT("Hyperspawner", "SearchHint", "Search items"))
                                                                                .OnTextChanged_Lambda([this](const FText &Value) { Fill(Value.ToString()); })]] +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[SNew(SBox).Visibility(PickerShown).HeightOverride(300)[Surface(
                          SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll) + SScrollBox::Slot()[SAssignNew(List, SVerticalBox)], Hex(TEXT("141414")), FMargin(4))]] +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[Text(bSink ? (bFluid ? NSLOCTEXT("Hyperspawner", "LimitLabelFluid", "LIMIT (M³ PER MINUTE, 0 = NO LIMIT)")
                                                                                                    : NSLOCTEXT("Hyperspawner", "LimitLabel", "LIMIT (ITEMS PER MINUTE, 0 = NO LIMIT)"))
                                                                                             : bFluid ? NSLOCTEXT("Hyperspawner", "RateLabelFluid", "RATE (M³ PER MINUTE, 0 = AS FAST AS THE PIPE TAKES)")
                                                                                             : NSLOCTEXT("Hyperspawner", "RateLabel", "RATE (ITEMS PER MINUTE, 0 = AS FAST AS THE BELT TAKES)"),
                                                                                       12, TextMuted, true)] +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)[SAssignNew(Rate, SEditableTextBox)
                                                                                 .Style(&InputStyle())
                                                                                 .Text(FText::FromString(FString::FromInt(FMath::RoundToInt(Current))))
                                                                                 .SelectAllTextWhenFocused(true)
                                                                                 .OnTextCommitted_Lambda([this](const FText &, ETextCommit::Type Type) {
                                                                                     if (Type == ETextCommit::OnEnter)
                                                                                         Apply();
                                                                                 })] +
                      SVerticalBox::Slot().AutoHeight()[Presets];
    const auto Footer = Surface(
        SNew(SHorizontalBox) +
            SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0)[SNew(SBox).MinDesiredWidth(140)[Action(NSLOCTEXT("Hyperspawner", "Set", "Set"), [this] { return Apply(); }, true)]] +
            SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(FText::Format(NSLOCTEXT("Hyperspawner", "Keys", "Enter in the rate box to set · {0} or Esc to close"), Use), 12, TextMuted)] +
            SHorizontalBox::Slot().AutoWidth()[Action(NSLOCTEXT("Hyperspawner", "Cancel", "Cancel"), [this] { return Close(); })],
        PanelRaised, FMargin(14, 10));
    const auto Window = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[TitleBar] +
                        SVerticalBox::Slot().AutoHeight()[Surface(SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Status] +
                                                                      SVerticalBox::Slot().AutoHeight().Padding(0, 8)[Surface(Body, Panel, FMargin(20))] +
                                                                      SVerticalBox::Slot().AutoHeight()[Footer],
                                                                  Panel, FMargin(8))];
    SAssignNew(ContentRoot, SBox)[SNew(SOverlay) + SOverlay::Slot()[Surface(SNullWidget::NullWidget, FLinearColor(0, 0, 0, .38f), FMargin(0))] +
                                  SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(48)[SNew(SBox).WidthOverride(620)[Window]]];
    Fill(FString());
    return ContentRoot.ToSharedRef();
}

// The item list, narrowed to names containing Filter.
void UHyperspawnerWidget::Fill(const FString &Filter)
{
    if (!List)
        return;
    List->ClearChildren();
    Icons.Reset();
    for (const TSubclassOf<UFGItemDescriptor> &Item : SpawnableItems(bFluid))
    {
        const FText Name = UFGItemDescriptor::GetItemName(Item);
        if (!Filter.IsEmpty() && !Name.ToString().Contains(Filter))
            continue;
        UTexture2D *Texture = UFGItemDescriptor::GetSmallIcon(Item);
        const auto &Brush = Icons.Add_GetRef(MakeShared<FSlateImageBrush>(Texture, FVector2D(32, 32)));
        List->AddSlot().AutoHeight().Padding(0, 0, 0, 2)
            [SNew(SHyperspawnerButton)
                 .ButtonStyle(&ButtonStyle())
                 .ButtonColorAndOpacity_Lambda([this, Item] { return Chosen == Item ? ButtonOrange : ButtonGrey; })
                 .OnClicked_Lambda([this, Item] {
                     Chosen = Item;
                     return FReply::Handled();
                 })[SNew(SHorizontalBox) + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)[SNew(SImage).Image(Brush.Get())] +
                    SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(Name).Font(Font(15)).ColorAndOpacity(TextPrimary)]]];
    }
}

void UHyperspawnerWidget::NativeConstruct()
{
    Super::NativeConstruct();
    SetAllNavigationRules(EUINavigationRule::Wrap, NAME_None); // Tab stays in the window
    // Focus on the window, not the search box, so the Use key closes it straight away; click the box to type.
    SetKeyboardFocus();
}

FReply UHyperspawnerWidget::Apply()
{
    // Not a number: leave the window open and the building as it is, so the text can be fixed.
    float PerMinute = 0.f;
    if (Rate && !ParseRate(Rate->GetText().ToString(), PerMinute))
    {
        Rate->SetError(NSLOCTEXT("Hyperspawner", "NotANumber", "Type a number."));
        FSlateApplication::Get().SetKeyboardFocus(Rate);
        return FReply::Handled();
    }
    auto *Player = Cast<AFGPlayerController>(GetOwningPlayer());
    auto *Spawner = Cast<AHyperspawnerBuilding>(mInteractObject);
    if (auto *Remote = Player && Spawner ? Player->GetRemoteCallObjectOfClass<UHyperspawnerRemoteCallObject>() : nullptr)
        Remote->Server_Configure(Spawner, Chosen, PerMinute);
    return Close();
}

// As Hyperbelt and Teleport Logistics close their windows: PopWidget is the teardown the game itself uses.
FReply UHyperspawnerWidget::Close()
{
    if (bClosing)
        return FReply::Handled();
    bClosing = true;
    if (auto *Player = GetOwningPlayer())
        if (auto *HUD = Cast<AFGHUD>(Player->GetHUD()))
            if (auto *GameUI = HUD->GetGameUI())
                GameUI->PopWidget(this);
    SetVisibility(ESlateVisibility::Collapsed);
    if (ContentRoot)
        ContentRoot->SetContent(SNullWidget::NullWidget);
    RemoveFromParent();
    return FReply::Handled();
}

FReply UHyperspawnerWidget::NativeOnPreviewKeyDown(const FGeometry &Geometry, const FKeyEvent &Key)
{
    // Preview runs before a text field can swallow Escape.
    const FKey Pressed = Key.GetKey();
    if (Pressed == EKeys::Escape)
        return Close();
    // The Use key closes too (as Hyperbelt's Flux window), matched by name as the game's prompts show it. Not while typing
    // in a box, where it's a letter, and not on repeat, so holding the press that opened the window doesn't shut it.
    const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
    const bool bTyping = Focus && Focus->GetType() == FName(TEXT("SEditableText"));
    if (!Key.IsRepeat() && !bTyping && UFGInputLibrary::GetAbbreviatedKeyName(Pressed).EqualTo(UseKey(GetOwningPlayer())))
        return Close();
    if (Pressed == EKeys::Tab) // the game leaves it out of its menus too
        return FReply::Handled().SetNavigation(Key.IsShiftDown() ? EUINavigation::Previous : EUINavigation::Next, ENavigationGenesis::Keyboard);
    return Super::NativeOnPreviewKeyDown(Geometry, Key);
}

FReply UHyperspawnerWidget::NativeOnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key)
{
    return Key.GetKey() == EKeys::Escape ? Close() : Super::NativeOnKeyDown(Geometry, Key);
}

void UHyperspawnerWidget::OnEscapePressed_Implementation() { Close(); }

void UHyperspawnerWidget::ReleaseSlateResources(bool bReleaseChildren)
{
    Super::ReleaseSlateResources(bReleaseChildren);
    ContentRoot.Reset();
    Search.Reset();
    Rate.Reset();
    List.Reset();
    Icons.Reset();
}
