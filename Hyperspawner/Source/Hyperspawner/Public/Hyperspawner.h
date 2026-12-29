#pragma once
#include "CoreMinimal.h"
#include "Buildables/FGBuildableFactory.h"
#include "FGBuildCategory.h"
#include "FGBuildSubCategory.h"
#include "Configuration/ModConfiguration.h"
#include "FGRecipe.h"
#include "FGRemoteCallObject.h"
#include "FGSchematic.h"
#include "HAL/CriticalSection.h"
#include "Module/GameInstanceModule.h"
#include "Module/GameWorldModule.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Subsystem/ModSubsystem.h"
#include "UI/FGInteractWidget.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Hyperspawner.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogHyperspawner, Log, All);

/** Puts one chosen item on its belt at a typed rate, or as fast as the belt takes it. Server only moves items.
 * AHyperspawnerFluid is the same with a pipe; the two sinks take instead of give, at the same rates. */
UCLASS()
class HYPERSPAWNER_API AHyperspawnerBuilding : public AFGBuildableFactory
{
    GENERATED_BODY()
    friend struct FHyperspawnerSelfTest; // Private/SelfTest.inl, in test builds only
  public:
    AHyperspawnerBuilding(const FObjectInitializer &ObjectInitializer);
    virtual void BeginPlay() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    virtual void Factory_Tick(float Dt) override;
    virtual void UpdateUseState_Implementation(AFGCharacterPlayer *Player, const FVector &At, UPrimitiveComponent *Hit, FUseState &State) override;
    virtual bool IsUseable_Implementation() const override { return true; }
    // As Teleport Logistics: build 520140's default blocks interaction, which hides the E prompt.
    virtual bool ShouldBlockInteraction_Implementation(AFGCharacterPlayer *, const FHitResult &) const override { return false; }
    virtual FText GetLookAtDecription_Implementation(AFGCharacterPlayer *Player, const FUseState &State) const override;

    /** Fluids (m³ a minute, into a pipe) or solid items (a belt). */
    virtual bool IsFluid() const { return false; }
    /** Takes from its belt or pipe instead of giving; no item to choose. */
    virtual bool IsSink() const { return false; }
    /** Whether this spawner can make Class. */
    bool CanSpawn(const UClass *Class) const;

    /** For Hypermonitors, which finds it by this name and shape (its docs/design.md, "Other mods"): all it ever moved
     *  (items, or m³), its limit a minute, and what. */
    UFUNCTION()
    void GetFlowReading(double &Moved, float &Most, float &Content, float &MaxContent, bool &bFluid, bool &bOff, TSubclassOf<UFGItemDescriptor> &Kind) const;

    /** Server: what to spawn and how fast. PerMinute 0 means as fast as the belt takes. */
    void Configure(TSubclassOf<UFGItemDescriptor> Item, float PerMinute);

    UPROPERTY(SaveGame, Replicated)
    TSubclassOf<UFGItemDescriptor> Item;
    UPROPERTY(SaveGame, Replicated)
    float PerMinute = 0.f;
    /** Units moved since it was built (items, or litres of fluid), and the rate over the last few seconds, per minute
     * (m³ for fluids). Both update every Window seconds. */
    UPROPERTY(SaveGame, Replicated)
    int64 Total = 0;
    UPROPERTY(Replicated)
    float Measured = 0.f;

    static constexpr float MaxPerMinute = 240000.f; // a Hyperbelt Flux's top speed

  protected:
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<class UStaticMeshComponent> Mesh;
    // Rate limit, counted against game time so tick lengths can't add error: by time T the spawner may have sent
    // floor(PerMinute / 60 * Scale * (T - Origin)) units (items, or litres of fluid), and Sent counts what it sent.
    // Belts grab on parallel workers, so both are behind a lock.
    mutable FCriticalSection Lock;
    double Origin = 0;
    int64 Sent = 0;
    double PerSecond() const { return PerMinute / 60.0 * (IsFluid() ? 1000.0 : 1.0); } // fluids move in litres
    // Under Lock: units it may send now. Up to two 30 Hz frames ahead of the clock (never under 2): a belt running at
    // exactly the spawner's rate can't make up a slot it found empty, and without the lead 240,000 delivered 238,950.
    int64 Allowed() const;
    void Restart(); // under Lock: count from now
    /** Records Units moved: the limiter's count and the running total; a sink also says what. Takes the lock. */
    void Moved(int64 Units, TSubclassOf<UFGItemDescriptor> What = nullptr);
    /** Units the limiter lets through now, at most Ceiling (the whole Ceiling when there's no limit). Takes the lock. */
    int64 Budget(int64 Ceiling) const;

  private:
    UPROPERTY(Transient)
    TSubclassOf<UFGItemDescriptor> LastTaken; // under Lock, sinks: the last item or fluid
    int64 Counted = 0;      // under Lock: units moved, before the next window folds them into Total
    double WindowStart = -1; // game time the current measuring window began
    static constexpr double Window = 3.0;

  protected:
    virtual bool Factory_PeekOutput_Implementation(const UFGFactoryConnectionComponent *Connection, TArray<FInventoryItem> &Items,
                                                   TSubclassOf<UFGItemDescriptor> Type) const override;
    virtual bool Factory_GrabOutput_Implementation(UFGFactoryConnectionComponent *Connection, FInventoryItem &OutItem, float &Offset,
                                                   TSubclassOf<UFGItemDescriptor> Type) override;

  private:
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<class UFGFactoryConnectionComponent> Output;
};

/** Takes everything its belt brings, up to a typed rate (items a minute), and shows what it measured. */
UCLASS()
class HYPERSPAWNER_API AHyperspawnerItemSink : public AHyperspawnerBuilding
{
    GENERATED_BODY()
  public:
    AHyperspawnerItemSink(const FObjectInitializer &ObjectInitializer);
    virtual void BeginPlay() override;
    virtual bool IsSink() const override { return true; }

  protected:
    virtual void Factory_CollectInput_Implementation() override;

  private:
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<class UFGFactoryConnectionComponent> Input;
};

/** Drains its pipe, up to a typed rate (m³ a minute), and shows what it measured. */
UCLASS()
class HYPERSPAWNER_API AHyperspawnerFluidSink : public AHyperspawnerBuilding
{
    GENERATED_BODY()
  public:
    AHyperspawnerFluidSink(const FObjectInitializer &ObjectInitializer);
    virtual void BeginPlay() override;
    virtual bool IsFluid() const override { return true; }
    virtual bool IsSink() const override { return true; }

  protected:
    virtual void Factory_PullPipeInput_Implementation(float Dt) override;

  private:
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<class UFGPipeConnectionFactory> Pipe;
};

/** Fills a pipe with one chosen liquid or gas at a typed rate (m³ a minute), or as fast as the pipe takes it. */
UCLASS()
class HYPERSPAWNER_API AHyperspawnerFluid : public AHyperspawnerBuilding
{
    GENERATED_BODY()
  public:
    AHyperspawnerFluid(const FObjectInitializer &ObjectInitializer);
    virtual void BeginPlay() override;
    virtual bool IsFluid() const override { return true; }

  protected:
    virtual void Factory_PushPipeOutput_Implementation(float Dt) override;

  private:
    UPROPERTY(VisibleAnywhere)
    TObjectPtr<class UFGPipeConnectionFactory> Pipe;
};

/** The shared "Hyper" build menu tab (pause menu > Mods > Hyperspawner). Hyperbelt and Hyperpipes define the same tab;
 *  all three use the first one loaded (see HyperTab in Hyperspawner.cpp), so one tab holds whichever are installed. */
UCLASS()
class HYPERSPAWNER_API UHyperspawnerHyperCategory : public UFGBuildCategory
{
    GENERATED_BODY()
  public:
    UHyperspawnerHyperCategory();
};

/** Client-side preferences (pause menu > Mods): where the build menu shows the spawners and sinks. */
UCLASS()
class HYPERSPAWNER_API UHyperspawnerConfig : public UModConfiguration
{
    GENERATED_BODY()
  public:
    UHyperspawnerConfig();
};

/** "Spawners", the build menu row under Production that holds both. */
UCLASS()
class HYPERSPAWNER_API UHyperspawnerSubCategory : public UFGBuildSubCategory
{
    GENERATED_BODY()
  public:
    UHyperspawnerSubCategory();
};

UCLASS()
class HYPERSPAWNER_API UHyperspawnerDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    UHyperspawnerDescriptor();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerFluidDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    UHyperspawnerFluidDescriptor();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerItemSinkDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    UHyperspawnerItemSinkDescriptor();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerItemSinkRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperspawnerItemSinkRecipe();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerFluidSinkDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    UHyperspawnerFluidSinkDescriptor();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerFluidSinkRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperspawnerFluidSinkRecipe();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperspawnerRecipe();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerFluidRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperspawnerFluidRecipe();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerUnlock : public UFGUnlockRecipe
{
    GENERATED_BODY()
  public:
    UHyperspawnerUnlock();
};
/** Hidden schematic the subsystem grants on every save, so the spawners are in the build menu from the start. */
UCLASS()
class HYPERSPAWNER_API UHyperspawnerSchematic : public UFGSchematic
{
    GENERATED_BODY()
  public:
    UHyperspawnerSchematic();
};

UCLASS()
class HYPERSPAWNER_API AHyperspawnerSubsystem : public AModSubsystem
{
    GENERATED_BODY()
  public:
    AHyperspawnerSubsystem();
    virtual void BeginPlay() override;

  private:
    void Unlock();
    FTimerHandle Retry;
};

UCLASS()
class HYPERSPAWNER_API UHyperspawnerGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
  public:
    UHyperspawnerGameInstanceModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;

  private:
    /** Applies the "Show in the Hyper tab" setting; bound to its change so the build menu follows at once. */
    UFUNCTION()
    void PlaceInMenu();
};
UCLASS()
class HYPERSPAWNER_API UHyperspawnerWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UHyperspawnerWorldModule();
};

/** Carries a client's choice to the server. */
UCLASS(NotBlueprintable)
class HYPERSPAWNER_API UHyperspawnerRemoteCallObject : public UFGRemoteCallObject
{
    GENERATED_BODY()
  public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    UFUNCTION(Server, Reliable)
    void Server_Configure(AHyperspawnerBuilding *Spawner, TSubclassOf<UFGItemDescriptor> Item, float PerMinute);

  private:
    UPROPERTY(Replicated)
    bool mForceNetField_UHyperspawnerRemoteCallObject = false;
};

/** The window: search and pick an item (or fluid), type a rate. Slate, styled as Hyperbelt's Flux window. */
UCLASS()
class HYPERSPAWNER_API UHyperspawnerWidget : public UFGInteractWidget
{
    GENERATED_BODY()
  public:
    UHyperspawnerWidget(const FObjectInitializer &ObjectInitializer);
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override;
    virtual FReply NativeOnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override;
    virtual void OnEscapePressed_Implementation() override;
    virtual void ReleaseSlateResources(bool ReleaseChildren) override;

  private:
    void Fill(const FString &Filter);
    FReply Apply();
    FReply Close();
    TSharedPtr<class SBox> ContentRoot;
    TSharedPtr<class SEditableTextBox> Search;
    TSharedPtr<class SEditableTextBox> Rate;
    TSharedPtr<class SVerticalBox> List;
    TSubclassOf<UFGItemDescriptor> Chosen;
    TArray<TSharedPtr<struct FSlateBrush>> Icons; // the list's icon brushes, alive while it shows
    bool bClosing = false;
    bool bFluid = false; // listing fluids for a fluid spawner
    bool bSink = false;  // a sink: no item list, a measured rate instead
};
