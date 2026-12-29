// In-game checks, compiled only into scripts/self-test.sh builds (HYPERSPAWNER_SELFTEST=1). On a fresh dedicated server, about 5 s
// after the world starts: checks what Configure accepts, joins spawners to sinks with the game's own belts and pipes, and counts what
// each moves in 45 s. Logs "SELFTEST pass/FAIL" lines, ending with "SELFTEST done". On a save made after that and loaded again, checks
// every setting came back and counts once more, ending with "SELFTEST loaded". Never ship it.
#include "Buildables/FGBuildableConveyorBelt.h"
#include "Buildables/FGBuildablePipeline.h"
#include "EngineUtils.h"
#include "FGBuildableSubsystem.h"
#include "FGPipeConnectionComponent.h"
#include "FGPipeSubsystem.h"

struct FHyperspawnerSelfTest : TSharedFromThis<FHyperspawnerSelfTest>
{
    /** A spawner and a sink with a belt or pipe between them, rates a minute (0 is no limit). */
    struct FRig
    {
        const TCHAR *What;
        bool bFluid;
        float Give, Take; // their settings
        float Want;       // what both should move
        bool bNothing = false, bBlocked = false; // no item chosen; the sink all but shut until the count starts
        AHyperspawnerBuilding *Source = nullptr, *Sink = nullptr;
        double Gave = 0, Took = 0, Held = 0;
    };
    // Mk.3 belts carry 270 a minute, Mk.1 pipes 300 m³.
    TArray<FRig> Rigs = {{TEXT("items at a set rate"), false, 120, 0, 120},
                         {TEXT("items without a limit, up to the belt's speed"), false, 0, 0, 270},
                         {TEXT("items held back by the sink's limit"), false, 0, 90, 90},
                         {TEXT("items once a blocked belt clears"), false, 120, 0, 120, false, true},
                         {TEXT("no item chosen"), false, 120, 0, 0, true},
                         {TEXT("fluid at a set rate"), true, 90, 0, 90},
                         {TEXT("fluid without a limit, up to the pipe's flow"), true, 0, 0, 300},
                         {TEXT("fluid held back by the sink's limit"), true, 0, 60, 60},
                         {TEXT("no fluid chosen"), true, 90, 0, 0, true}};
    AActor *Mod;
    UWorld *World;
    bool bLoaded = false;
    double Began = 0;
    int32 Passes = 0, Failures = 0;
    UClass *Plate = Load<UFGItemDescriptor>(TEXT("Resource/Parts/IronPlate/Desc_IronPlate"));
    UClass *Water = Load<UFGItemDescriptor>(TEXT("Resource/RawResources/Water/Desc_Water"));

    explicit FHyperspawnerSelfTest(AActor *InMod) : Mod(InMod), World(InMod->GetWorld()) {}

    template <class T> static UClass *Load(const TCHAR *Path)
    {
        return LoadClass<T>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/%s.%s_C"), Path, *FPaths::GetBaseFilename(Path)));
    }
    void Check(bool bPass, const FString &What)
    {
        ++(bPass ? Passes : Failures);
        UE_LOG(LogHyperspawner, Display, TEXT("SELFTEST %s %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What);
    }
    void Later(float Seconds, void (FHyperspawnerSelfTest::*Then)())
    {
        FTimerHandle Timer;
        Mod->GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Mod, [Keep = AsShared(), Then] { (*Keep.*Then)(); }), Seconds, false);
    }
    static FVector At(int32 Rig, bool bSink) { return FVector(bSink ? 3000. : 0., Rig * 2000., 60000.); }
    /** All it ever moved: items, or m³. Total alone lags by up to its 3 s window. */
    static double Count(const AHyperspawnerBuilding *Of)
    {
        FScopeLock Guard(&Of->Lock);
        return double(Of->Total + Of->Counted) / (Of->IsFluid() ? 1000. : 1.);
    }
    /** m³ in the pipe and in both ports, which hold 210 each (OpenPort) and take a while to fill. */
    static double Held(const FRig &Rig)
    {
        double Sum = 0;
        for (const AHyperspawnerBuilding *End : {Rig.Source, Rig.Sink})
            if (auto *Port = End->FindComponentByClass<UFGPipeConnectionFactory>())
            {
                Sum += Port->GetFluidBox()->Content;
                if (auto *Line = End == Rig.Source && Port->GetConnection() ? Cast<AFGBuildablePipeline>(Port->GetConnection()->GetOwner()) : nullptr)
                    Sum += Line->GetFluidBox()->Content;
            }
        return Sum;
    }

    // --- Building ---
    template <class T> T *Build(UClass *Class, const FVector &Where, TFunctionRef<void(T *)> Before = [](T *) {})
    {
        const FTransform Place(FRotator::ZeroRotator, Where);
        auto *Out = Class ? Cast<T>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Class, Place)) : nullptr;
        if (Out)
        {
            Before(Out);
            Out->FinishSpawning(Place);
        }
        return Out;
    }
    bool Belt(AActor *From, AActor *To)
    {
        auto *Out = From->FindComponentByClass<UFGFactoryConnectionComponent>(), *In = To->FindComponentByClass<UFGFactoryConnectionComponent>();
        if (!Out || !In)
            return false;
        const FVector Along = In->GetComponentLocation() - Out->GetComponentLocation();
        return Build<AFGBuildableConveyorBelt>(Load<AFGBuildable>(TEXT("Buildable/Factory/ConveyorBeltMk3/Build_ConveyorBeltMk3")), Out->GetComponentLocation(), [&](AFGBuildableConveyorBelt *New) {
                   *New->GetMutableSplinePointData() = {FSplinePointData(FVector::ZeroVector, Along), FSplinePointData(Along, Along)};
                   New->GetConnection0()->SetDirection(EFactoryConnectionDirection::FCD_INPUT);
                   New->GetConnection1()->SetDirection(EFactoryConnectionDirection::FCD_OUTPUT);
                   New->GetConnection0()->SetConnection(Out);
                   New->GetConnection1()->SetConnection(In);
               }) != nullptr;
    }
    bool Pipe(AActor *From, AActor *To)
    {
        auto *Out = From->FindComponentByClass<UFGPipeConnectionComponent>(), *In = To->FindComponentByClass<UFGPipeConnectionComponent>();
        if (!Out || !In)
            return false;
        const FVector Along = In->GetComponentLocation() - Out->GetComponentLocation();
        auto *New = Build<AFGBuildablePipeline>(Load<AFGBuildable>(TEXT("Buildable/Factory/Pipeline/Build_Pipeline")), Out->GetComponentLocation(), [&](AFGBuildablePipeline *Of) {
            *Of->GetMutableSplinePointData() = {FSplinePointData(FVector::ZeroVector, Along), FSplinePointData(Along, Along)};
        });
        if (!New)
            return false;
        Out->SetConnection(New->GetPipeConnection0());
        New->GetPipeConnection1()->SetConnection(In);
        // Joined after they were spawned: one network again.
        AFGPipeSubsystem *Pipes = AFGPipeSubsystem::Get(World);
        Pipes->UnregisterFluidIntegrant(New);
        Pipes->RegisterFluidIntegrant(New);
        return true;
    }

    // --- Checks ---
    void Settings()
    {
        AFGSchematicManager *Schematics = AFGSchematicManager::Get(World);
        Check(Schematics && Schematics->IsSchematicPurchased(UHyperspawnerSchematic::StaticClass()), TEXT("the buildings are unlocked"));
        auto *Items = Build<AHyperspawnerBuilding>(AHyperspawnerBuilding::StaticClass(), At(-2, false));
        auto *Fluids = Build<AHyperspawnerBuilding>(AHyperspawnerFluid::StaticClass(), At(-3, false));
        auto *Sink = Build<AHyperspawnerBuilding>(AHyperspawnerItemSink::StaticClass(), At(-4, false));
        if (!Items || !Fluids || !Sink)
            return Check(false, TEXT("a building to set"));
        const auto Is = [this](AHyperspawnerBuilding *Of, UClass *Item, float Rate, const TCHAR *What) {
            Check(Of->Item == Item && Of->PerMinute == Rate, FString::Printf(TEXT("%s: %s at %.0f (want %s at %.0f)"), What, *GetNameSafe(Of->Item), Of->PerMinute, *GetNameSafe(Item), Rate));
        };
        Items->Configure(Plate, 45);
        Is(Items, Plate, 45, TEXT("an item and a rate"));
        Items->Configure(Water, 60);
        Is(Items, Plate, 45, TEXT("an item spawner refuses a fluid"));
        Items->Configure(Plate, -1);
        Is(Items, Plate, 45, TEXT("a negative rate is refused"));
        Items->Configure(Plate, NAN);
        Is(Items, Plate, 45, TEXT("a rate that is no number is refused"));
        Items->Configure(Plate, 1e9f);
        Is(Items, Plate, AHyperspawnerBuilding::MaxPerMinute, TEXT("a rate over the limit becomes the limit"));
        Items->Configure(nullptr, 0);
        Is(Items, nullptr, 0, TEXT("back to nothing"));
        Fluids->Configure(Plate, 60);
        Is(Fluids, nullptr, 0, TEXT("a fluid spawner refuses an item"));
        Fluids->Configure(Water, 60);
        Is(Fluids, Water, 60, TEXT("a fluid and a rate"));
        Sink->Configure(Plate, 30);
        Is(Sink, nullptr, 30, TEXT("a sink keeps the rate, not the item"));
    }
    void Start()
    {
        // Buildings of an earlier run mean this is its save, loaded.
        for (TActorIterator<AHyperspawnerBuilding> It(World); It; ++It)
            for (int32 Index = 0; Index < Rigs.Num(); ++Index)
                for (const bool bSink : {false, true})
                    if (It->GetActorLocation().Equals(At(Index, bSink), 10.))
                    {
                        (bSink ? Rigs[Index].Sink : Rigs[Index].Source) = *It;
                        bLoaded = true;
                    }
        UE_LOG(LogHyperspawner, Display, TEXT("SELFTEST start, %s"), bLoaded ? TEXT("a loaded save") : TEXT("a new game"));
        if (!bLoaded)
            Settings();
        for (int32 Index = 0; Index < Rigs.Num(); ++Index)
        {
            FRig &Rig = Rigs[Index];
            UClass *Item = Rig.bNothing ? nullptr : Rig.bFluid ? Water : Plate;
            if (bLoaded)
            {
                Check(Rig.Source && Rig.Sink && Rig.Source->Item == Item && Rig.Source->PerMinute == Rig.Give && Rig.Sink->PerMinute == Rig.Take &&
                          (Rig.Want > 0) == (Rig.Source->Total > 0) && (Rig.Want > 0) == (Rig.Sink->Total > 0),
                      FString::Printf(TEXT("loaded, %s: %s at %.0f, sink at %.0f, moved %lld and %lld"), Rig.What, *GetNameSafe(Rig.Source ? Rig.Source->Item.Get() : nullptr),
                                      Rig.Source ? Rig.Source->PerMinute : -1.f, Rig.Sink ? Rig.Sink->PerMinute : -1.f, Rig.Source ? Rig.Source->Total : -1, Rig.Sink ? Rig.Sink->Total : -1));
                continue;
            }
            Rig.Source = Build<AHyperspawnerBuilding>(Rig.bFluid ? AHyperspawnerFluid::StaticClass() : AHyperspawnerBuilding::StaticClass(), At(Index, false));
            Rig.Sink = Build<AHyperspawnerBuilding>(Rig.bFluid ? AHyperspawnerFluidSink::StaticClass() : AHyperspawnerItemSink::StaticClass(), At(Index, true));
            if (!Rig.Source || !Rig.Sink || !(Rig.bFluid ? Pipe(Rig.Source, Rig.Sink) : Belt(Rig.Source, Rig.Sink)))
            {
                Check(false, FString::Printf(TEXT("%s: could not build it"), Rig.What));
                continue;
            }
            Rig.Source->Configure(Item, Rig.Give);
            Rig.Sink->Configure(nullptr, Rig.bBlocked ? 1.f : Rig.Take);
        }
        // By then belts and pipes are full and run steadily; a loaded save's already are.
        bLoaded ? Later(10.f, &FHyperspawnerSelfTest::Clear) : Later(40.f, &FHyperspawnerSelfTest::Blocked);
    }
    void Mark()
    {
        Began = World->GetTimeSeconds();
        for (FRig &Rig : Rigs)
            if (Rig.Source && Rig.Sink)
            {
                Rig.Gave = Count(Rig.Source);
                Rig.Took = Count(Rig.Sink);
                Rig.Held = Held(Rig);
            }
    }
    void Blocked()
    {
        Mark();
        Later(10.f, &FHyperspawnerSelfTest::Clear);
    }
    void Clear()
    {
        if (!bLoaded)
            for (FRig &Rig : Rigs)
                if (Rig.bBlocked && Rig.Source && Rig.Sink)
                {
                    const double Gave = Count(Rig.Source) - Rig.Gave;
                    Check(Gave <= 2., FString::Printf(TEXT("a blocked belt stops its spawner: %.0f in 10 s"), Gave));
                    Rig.Sink->Configure(nullptr, Rig.Take);
                }
        Mark();
        Later(45.f, &FHyperspawnerSelfTest::Finish);
    }
    void Finish()
    {
        const double Minutes = (World->GetTimeSeconds() - Began) / 60.;
        for (const FRig &Rig : Rigs)
        {
            if (!Rig.Source || !Rig.Sink)
                continue; // failed already
            const double Gave = Count(Rig.Source) - Rig.Gave, Took = Count(Rig.Sink) - Rig.Took, Want = Rig.Want * Minutes;
            // Within 3%, or 3 units. A belt that was blocked brings its backlog to the sink too, so there only the least counts.
            const double Within = Want > 0 ? FMath::Max(3., Want * .03) : 0.;
            // The spawner may send its debt and lead (4 units) on top once the belt clears.
            bool bGave = FMath::Abs(Gave - Want) <= (Rig.bBlocked ? FMath::Max(5., Within) : Within);
            bool bTook = Rig.bBlocked && !bLoaded ? Took >= Want - Within : FMath::Abs(Took - Want) <= Within;
            const double Kept = Rig.bFluid ? Held(Rig) - Rig.Held : 0.;
            if (Rig.bFluid)
            {
                // Pipes store: the end with the limit keeps its rate, and what the other end differs by is in the pipe or the ports.
                const bool bAdds = FMath::Abs(Gave - Took - Kept) <= 1.;
                bGave = bAdds && (bGave || Rig.Take > 0);
                bTook = bAdds && (bTook || Rig.Give > 0);
            }
            Check(bGave && bTook, FString::Printf(TEXT("%s: %.1f given and %.1f taken a minute (want %.0f), %.1f m³ stored, shown as %.1f and %.1f"), Rig.What, Gave / Minutes, Took / Minutes, Rig.Want, Kept, Rig.Source->Measured, Rig.Sink->Measured));
        }
        UE_LOG(LogHyperspawner, Display, TEXT("SELFTEST %s: %d passed, %d failed"), bLoaded ? TEXT("loaded") : TEXT("done"), Passes, Failures);
    }
};
