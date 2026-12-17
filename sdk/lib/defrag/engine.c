/*
 * PROJECT:     LiberNT Drive Optimization Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Analysis, defragmentation and free space consolidation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "defrag.h"

#define DEFRAG_MAX_PASSES 8
#define DEFRAG_MOVE_BYTES (16UL * 1024 * 1024)

typedef struct _DEFRAG_LAYOUT
{
    ULONGLONG Clusters;
    ULONGLONG LowestLcn;
    ULONGLONG HighestLcn;
    ULONGLONG SmallRunClusters;
    ULONG Runs;
    ULONG Fragments;
} DEFRAG_LAYOUT, *PDEFRAG_LAYOUT;

typedef struct _DEFRAG_ITEM
{
    PWSTR Path;
    DEFRAG_LAYOUT Layout;
    BOOL Touched;
} DEFRAG_ITEM, *PDEFRAG_ITEM;

typedef struct _DEFRAG_RUN
{
    DEFRAG_EXTENT Extent;
    size_t Item;
} DEFRAG_RUN, *PDEFRAG_RUN;

typedef struct _DEFRAG_RUN_LIST
{
    PDEFRAG_RUN Runs;
    size_t Count;
    size_t Capacity;
} DEFRAG_RUN_LIST, *PDEFRAG_RUN_LIST;

typedef struct _DEFRAG_SCAN
{
    const DEFRAG_BACKEND *Backend;
    ULONGLONG LargeRun;
    PDEFRAG_STATISTICS Statistics;
    BOOL OnlyFragmented;
    PDEFRAG_ITEM Items;
    size_t ItemCount;
    size_t ItemCapacity;
    PDEFRAG_RUN_LIST RunList;
    DWORD Error;
} DEFRAG_SCAN, *PDEFRAG_SCAN;

typedef struct _DEFRAG_GAP
{
    ULONGLONG Start;
    ULONGLONG Count;
} DEFRAG_GAP;

/* Largest is a binary tree over the gaps, so that the lowest gap of a given size is found without a linear search. */
typedef struct _DEFRAG_FREE_MAP
{
    DEFRAG_GAP *Gaps;
    size_t GapCount;
    ULONGLONG *Largest;
    size_t Leaves;
    ULONGLONG FreeClusters;
} DEFRAG_FREE_MAP, *PDEFRAG_FREE_MAP;

static VOID
DefragMeasure(_In_ const DEFRAG_EXTENT *Extents, _In_ ULONG Count, _In_ ULONGLONG LargeRun, _Out_ PDEFRAG_LAYOUT Layout)
{
    ULONGLONG Run = 0;
    ULONG Index, SmallRuns = 0;

    memset(Layout, 0, sizeof(*Layout));
    Layout->LowestLcn = DEFRAG_NO_CLUSTER;
    for (Index = 0; Index < Count; ++Index)
    {
        Layout->Clusters += Extents[Index].Count;
        if (Extents[Index].Lcn < Layout->LowestLcn)
            Layout->LowestLcn = Extents[Index].Lcn;
        if (Extents[Index].Lcn + Extents[Index].Count > Layout->HighestLcn)
            Layout->HighestLcn = Extents[Index].Lcn + Extents[Index].Count;
        Run += Extents[Index].Count;
        if (Index + 1 < Count && Extents[Index].Lcn + Extents[Index].Count == Extents[Index + 1].Lcn)
            continue;
        ++Layout->Runs;
        if (Run < LargeRun)
        {
            ++SmallRuns;
            Layout->SmallRunClusters += Run;
        }
        Run = 0;
    }
    if (Layout->Runs > 1)
        Layout->Fragments = SmallRuns < Layout->Runs ? SmallRuns : Layout->Runs - 1;
    if (!Layout->Fragments)
        Layout->SmallRunClusters = 0;
}

static BOOL
DefragIsFatal(_In_ DWORD Error)
{
    switch (Error)
    {
        case ERROR_CANCELLED:
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_WRITE_PROTECT:
        case ERROR_NOT_READY:
        case ERROR_INVALID_FUNCTION:
        case ERROR_NOT_SUPPORTED:
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL
DefragAddRuns(_Inout_ PDEFRAG_RUN_LIST List, _In_ const DEFRAG_EXTENT *Extents, _In_ ULONG Count, _In_ size_t Item)
{
    size_t Capacity = List->Capacity;
    PDEFRAG_RUN Runs;
    ULONG Index;

    while (Capacity - List->Count < Count)
        Capacity = Capacity ? 2 * Capacity : 1024;
    if (Capacity != List->Capacity)
    {
        Runs = realloc(List->Runs, Capacity * sizeof(*Runs));
        if (!Runs)
            return FALSE;
        List->Runs = Runs;
        List->Capacity = Capacity;
    }
    for (Index = 0; Index < Count; ++Index)
    {
        List->Runs[List->Count].Extent = Extents[Index];
        List->Runs[List->Count++].Item = Item;
    }
    return TRUE;
}

static BOOL
DefragCollect(_Inout_ PDEFRAG_SCAN Scan, _In_ PCWSTR Path, _In_ const DEFRAG_LAYOUT *Layout)
{
    size_t Length = 0, Capacity;
    PDEFRAG_ITEM Items;
    PWSTR Copy;

    if (Scan->ItemCount == Scan->ItemCapacity)
    {
        Capacity = Scan->ItemCapacity ? 2 * Scan->ItemCapacity : 256;
        Items = realloc(Scan->Items, Capacity * sizeof(*Items));
        if (!Items)
            return FALSE;
        Scan->Items = Items;
        Scan->ItemCapacity = Capacity;
    }
    while (Path[Length])
        ++Length;
    Copy = malloc((Length + 1) * sizeof(WCHAR));
    if (!Copy)
        return FALSE;
    memcpy(Copy, Path, (Length + 1) * sizeof(WCHAR));
    Scan->Items[Scan->ItemCount].Path = Copy;
    Scan->Items[Scan->ItemCount].Layout = *Layout;
    Scan->Items[Scan->ItemCount].Touched = FALSE;
    ++Scan->ItemCount;
    return TRUE;
}

static VOID
DefragCount(_Inout_ PDEFRAG_STATISTICS Statistics, _In_ ULONG Flags, _In_ const DEFRAG_LAYOUT *Layout)
{
    ++Statistics->Streams;
    Statistics->Extents += Layout->Runs;
    if (Flags & DEFRAG_STREAM_UNMOVABLE)
        ++Statistics->Unmovable;
    else
        ++Statistics->Movable;
    if (Flags & DEFRAG_STREAM_DIRECTORY)
    {
        ++Statistics->Directories;
        Statistics->FragmentedDirectories += Layout->Fragments != 0;
        Statistics->DirectoryFragments += Layout->Fragments;
    }
    else
    {
        Statistics->FragmentedFiles += Layout->Fragments != 0;
        Statistics->FileFragments += Layout->Fragments;
    }
    Statistics->FragmentedClusters += Layout->SmallRunClusters;
}

static BOOL
DefragScanStream(_In_ PVOID Context, _In_ PCWSTR Path, _In_ ULONG Flags)
{
    PDEFRAG_SCAN Scan = Context;
    const DEFRAG_BACKEND *Backend = Scan->Backend;
    PDEFRAG_EXTENT Extents = NULL;
    DEFRAG_LAYOUT Layout;
    PVOID Stream = NULL;
    ULONG Count = 0;
    DWORD Error;

    if (!Backend->Progress(Backend->Context, DefragPhaseAnalysis, 0))
    {
        Scan->Error = ERROR_CANCELLED;
        return FALSE;
    }
    if (!Scan->Statistics && (Flags & DEFRAG_STREAM_UNMOVABLE))
        return TRUE;
    Error = Backend->Open(Backend->Context, Path, &Stream);
    if (Error == ERROR_SUCCESS)
    {
        Error = Backend->GetExtents(Backend->Context, Stream, &Extents, &Count);
        Backend->Close(Backend->Context, Stream);
    }
    if (Error != ERROR_SUCCESS)
    {
        if (DefragIsFatal(Error))
        {
            Scan->Error = Error;
            return FALSE;
        }
        Flags |= DEFRAG_STREAM_UNMOVABLE;
        Count = 0;
    }
    DefragMeasure(Extents, Count, Scan->LargeRun, &Layout);
    if (Scan->Statistics)
        DefragCount(Scan->Statistics, Flags, &Layout);
    else if (Layout.Clusters && !(Flags & DEFRAG_STREAM_UNMOVABLE) && (!Scan->OnlyFragmented || Layout.Fragments))
    {
        if (!DefragCollect(Scan, Path, &Layout) ||
            (Scan->RunList && !DefragAddRuns(Scan->RunList, Extents, Count, Scan->ItemCount - 1)))
            Scan->Error = ERROR_NOT_ENOUGH_MEMORY;
    }
    free(Extents);
    return Scan->Error == ERROR_SUCCESS;
}

static DWORD
DefragScan(_Inout_ PDEFRAG_SCAN Scan)
{
    const DEFRAG_BACKEND *Backend = Scan->Backend;
    DWORD Error = Backend->Enumerate(Backend->Context, DefragScanStream, Scan);

    return Scan->Error != ERROR_SUCCESS ? Scan->Error : Error;
}

static VOID
DefragFreeItems(_Inout_ PDEFRAG_SCAN Scan)
{
    size_t Index;

    for (Index = 0; Index < Scan->ItemCount; ++Index)
        free(Scan->Items[Index].Path);
    free(Scan->Items);
    Scan->Items = NULL;
    Scan->ItemCount = Scan->ItemCapacity = 0;
}

static DWORD
DefragLoadFreeMap(_In_ const DEFRAG_BACKEND *Backend, _Out_ PDEFRAG_FREE_MAP Map)
{
    PUCHAR Bitmap = NULL;
    ULONGLONG Clusters = 0, Cluster, Start;
    size_t Capacity = 0, Node;
    DEFRAG_GAP *Gaps;
    DWORD Error;

    memset(Map, 0, sizeof(*Map));
    Error = Backend->ReadBitmap(Backend->Context, &Bitmap, &Clusters);
    for (Cluster = 0; Error == ERROR_SUCCESS && Cluster < Clusters;)
    {
        if (!(Cluster % 8) && Bitmap[Cluster / 8] == 0xFF)
        {
            Cluster += 8;
            continue;
        }
        if (Bitmap[Cluster / 8] & (1 << (Cluster % 8)))
        {
            ++Cluster;
            continue;
        }
        Start = Cluster;
        while (Cluster < Clusters && !(Bitmap[Cluster / 8] & (1 << (Cluster % 8))))
            Cluster += !(Cluster % 8) && Cluster + 8 <= Clusters && !Bitmap[Cluster / 8] ? 8 : 1;
        if (Map->GapCount == Capacity)
        {
            Capacity = Capacity ? 2 * Capacity : 1024;
            Gaps = realloc(Map->Gaps, Capacity * sizeof(*Gaps));
            if (!Gaps)
            {
                Error = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }
            Map->Gaps = Gaps;
        }
        Map->Gaps[Map->GapCount].Start = Start;
        Map->Gaps[Map->GapCount].Count = Cluster - Start;
        Map->FreeClusters += Cluster - Start;
        ++Map->GapCount;
    }
    free(Bitmap);
    for (Map->Leaves = 1; Map->Leaves < Map->GapCount;)
        Map->Leaves *= 2;
    if (Error == ERROR_SUCCESS)
    {
        Map->Largest = calloc(2 * Map->Leaves, sizeof(*Map->Largest));
        if (!Map->Largest)
            Error = ERROR_NOT_ENOUGH_MEMORY;
    }
    if (Error != ERROR_SUCCESS)
    {
        free(Map->Gaps);
        memset(Map, 0, sizeof(*Map));
        return Error;
    }
    for (Node = 0; Node < Map->GapCount; ++Node)
        Map->Largest[Map->Leaves + Node] = Map->Gaps[Node].Count;
    for (Node = Map->Leaves; --Node;)
        Map->Largest[Node] = max(Map->Largest[2 * Node], Map->Largest[2 * Node + 1]);
    return ERROR_SUCCESS;
}

static VOID
DefragFreeMap(_Inout_ PDEFRAG_FREE_MAP Map)
{
    free(Map->Gaps);
    free(Map->Largest);
    memset(Map, 0, sizeof(*Map));
}

static size_t
DefragFindGap(_In_ const DEFRAG_FREE_MAP *Map, _In_ ULONGLONG Count)
{
    size_t Node = 1;

    assert(Count && Map->Largest[1] >= Count);
    while (Node < Map->Leaves)
        Node = Map->Largest[2 * Node] >= Count ? 2 * Node : 2 * Node + 1;
    return Node - Map->Leaves;
}

static ULONGLONG
DefragTakeGap(_Inout_ PDEFRAG_FREE_MAP Map, _In_ size_t Gap, _In_ ULONGLONG Count)
{
    ULONGLONG Start = Map->Gaps[Gap].Start;
    size_t Node = Map->Leaves + Gap;

    assert(Gap < Map->GapCount && Map->Gaps[Gap].Count >= Count);
    Map->Gaps[Gap].Start += Count;
    Map->Gaps[Gap].Count -= Count;
    Map->Largest[Node] = Map->Gaps[Gap].Count;
    while (Node /= 2)
        Map->Largest[Node] = max(Map->Largest[2 * Node], Map->Largest[2 * Node + 1]);
    return Start;
}

/* Picks the consecutive extents that merge the most runs into a gap too small for the whole stream. */
static ULONG
DefragPickWindow(_In_ const DEFRAG_EXTENT *Extents, _In_ ULONG Count, _In_ ULONGLONG Room, _Out_ PULONG First)
{
    ULONGLONG Clusters = 0;
    ULONG Begin = 0, End, Runs = 0, BestRuns = 1, Best = 0;

    *First = 0;
    for (End = 0; End < Count; ++End)
    {
        Clusters += Extents[End].Count;
        Runs += End == Begin || Extents[End - 1].Lcn + Extents[End - 1].Count != Extents[End].Lcn;
        while (Clusters > Room && Begin <= End)
        {
            Clusters -= Extents[Begin].Count;
            if (Begin == End)
                Runs = 0;
            else
                Runs -= Extents[Begin].Lcn + Extents[Begin].Count != Extents[Begin + 1].Lcn;
            ++Begin;
        }
        if (Runs > BestRuns)
        {
            BestRuns = Runs;
            Best = End - Begin + 1;
            *First = Begin;
        }
    }
    return Best;
}

static DWORD
DefragMoveExtents(_In_ const DEFRAG_BACKEND *Backend, _In_ PVOID Stream, _In_ const DEFRAG_EXTENT *Extents,
                  _In_ ULONG Count, _In_ ULONGLONG Target, _In_ ULONG Step, _In_ DEFRAG_PHASE Phase, _In_ ULONG Percent)
{
    ULONGLONG Done;
    ULONG Index, Part;
    DWORD Error;

    for (Index = 0; Index < Count; ++Index)
    {
        for (Done = 0; Done < Extents[Index].Count; Done += Part)
        {
            if (!Backend->Progress(Backend->Context, Phase, Percent))
                return ERROR_CANCELLED;
            Part = (ULONG)min(Extents[Index].Count - Done, Step);
            Error = Backend->Move(Backend->Context, Stream, Extents[Index].Vcn + Done, Target, Part);
            if (Error != ERROR_SUCCESS)
                return Error;
            Target += Part;
        }
    }
    return ERROR_SUCCESS;
}

static DWORD
DefragPlaceItem(_In_ const DEFRAG_BACKEND *Backend, _Inout_ PDEFRAG_FREE_MAP Map, _In_ const DEFRAG_ITEM *Item,
                _In_ DEFRAG_PHASE Phase, _In_ ULONG Step, _In_ ULONGLONG LargeRun, _In_ ULONG Percent, _Out_ PBOOL Moved)
{
    PDEFRAG_EXTENT Extents = NULL;
    DEFRAG_LAYOUT Layout;
    ULONGLONG Clusters = 0;
    PVOID Stream;
    ULONG Count = 0, First = 0, Window, Index;
    size_t Gap;
    DWORD Error;

    *Moved = FALSE;
    Error = Backend->Open(Backend->Context, Item->Path, &Stream);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = Backend->GetExtents(Backend->Context, Stream, &Extents, &Count);
    if (Error == ERROR_SUCCESS)
    {
        DefragMeasure(Extents, Count, LargeRun, &Layout);
        Window = 0;
        if (Layout.Clusters && Map->Largest[1] >= Layout.Clusters)
            Window = Count;
        else if (Layout.Fragments && Phase == DefragPhaseDefragment && Map->Largest[1])
            Window = DefragPickWindow(Extents, Count, Map->Largest[1], &First);
        for (Index = 0; Index < Window; ++Index)
            Clusters += Extents[First + Index].Count;
        if (Window && Phase == DefragPhaseDefragment && !Layout.Fragments)
            Window = 0;
        if (Window)
        {
            Gap = DefragFindGap(Map, Clusters);
            if (Phase != DefragPhaseConsolidate || Map->Gaps[Gap].Start + Clusters <= Layout.LowestLcn)
            {
                Error = DefragMoveExtents(Backend, Stream, Extents + First, Window, DefragTakeGap(Map, Gap, Clusters), Step,
                                          Phase, Percent);
                *Moved = Error == ERROR_SUCCESS;
            }
        }
    }
    free(Extents);
    Backend->Close(Backend->Context, Stream);
    return Error;
}

static int
DefragCompareSize(const void *First, const void *Second)
{
    ULONGLONG A = ((const DEFRAG_ITEM *)First)->Layout.Clusters, B = ((const DEFRAG_ITEM *)Second)->Layout.Clusters;

    return (A < B) - (A > B);
}

static int
DefragComparePosition(const void *First, const void *Second)
{
    ULONGLONG A = ((const DEFRAG_ITEM *)First)->Layout.HighestLcn, B = ((const DEFRAG_ITEM *)Second)->Layout.HighestLcn;

    return (A < B) - (A > B);
}

static DWORD
DefragPass(_In_ const DEFRAG_BACKEND *Backend, _In_ DEFRAG_PHASE Phase, _In_ const DEFRAG_GEOMETRY *Geometry,
           _Out_ PULONGLONG Moves, _Out_ PBOOL Remaining)
{
    ULONG Step = max(DEFRAG_MOVE_BYTES / Geometry->BytesPerCluster, 1);
    ULONGLONG LargeRun = DEFRAG_LARGE_FRAGMENT_BYTES / Geometry->BytesPerCluster;
    DEFRAG_SCAN Scan = { Backend, LargeRun, NULL, Phase == DefragPhaseDefragment };
    DEFRAG_FREE_MAP Map;
    size_t Index;
    DWORD Error;
    BOOL Moved;

    *Moves = 0;
    *Remaining = FALSE;
    Error = DefragScan(&Scan);
    if (Error == ERROR_SUCCESS && Scan.ItemCount)
    {
        Error = DefragLoadFreeMap(Backend, &Map);
        if (Error == ERROR_SUCCESS)
        {
            qsort(Scan.Items, Scan.ItemCount, sizeof(*Scan.Items),
                  Phase == DefragPhaseDefragment ? DefragCompareSize : DefragComparePosition);
            for (Index = 0; Index < Scan.ItemCount; ++Index)
            {
                Error = DefragPlaceItem(Backend, &Map, &Scan.Items[Index], Phase, Step, LargeRun,
                                        (ULONG)(Index * 100 / Scan.ItemCount), &Moved);
                if (Error != ERROR_SUCCESS && DefragIsFatal(Error))
                    break;
                Error = ERROR_SUCCESS;
                *Moves += Moved;
                *Remaining |= !Moved;
            }
            DefragFreeMap(&Map);
        }
    }
    DefragFreeItems(&Scan);
    return Error;
}

static DWORD
DefragRepeat(_In_ const DEFRAG_BACKEND *Backend, _In_ DEFRAG_PHASE Phase, _In_ const DEFRAG_GEOMETRY *Geometry,
             _Out_ PBOOL Remaining)
{
    ULONGLONG Moves = 1;
    DWORD Error = ERROR_SUCCESS;
    ULONG Pass;

    *Remaining = FALSE;
    for (Pass = 0; Pass < DEFRAG_MAX_PASSES && Moves && Error == ERROR_SUCCESS; ++Pass)
        Error = DefragPass(Backend, Phase, Geometry, &Moves, Remaining);
    return Error;
}

typedef struct _DEFRAG_SWEEP
{
    DEFRAG_SCAN Scan;
    DEFRAG_RUN_LIST RunList;
    DEFRAG_FREE_MAP Map;
    ULONGLONG TotalClusters;
    ULONG Step;
    BOOL Pack;
    size_t *Order;
    size_t *Placed;
    size_t PlacedCount;
    ULONGLONG Start;
    ULONGLONG End;
    ULONGLONG Kept;
} DEFRAG_SWEEP, *PDEFRAG_SWEEP;

static int
DefragCompareRun(const void *First, const void *Second)
{
    ULONGLONG A = ((const DEFRAG_RUN *)First)->Extent.Lcn, B = ((const DEFRAG_RUN *)Second)->Extent.Lcn;

    return (A > B) - (A < B);
}

static size_t
DefragFirstRun(_In_ const DEFRAG_RUN_LIST *List, _In_ ULONGLONG Lcn)
{
    size_t Low = 0, High = List->Count, Middle;

    while (Low < High)
    {
        Middle = Low + (High - Low) / 2;
        if (List->Runs[Middle].Extent.Lcn < Lcn)
            Low = Middle + 1;
        else
            High = Middle;
    }
    return Low;
}

static size_t
DefragFirstGap(_In_ const DEFRAG_FREE_MAP *Map, _In_ ULONGLONG Lcn)
{
    size_t Low = 0, High = Map->GapCount, Middle;

    while (Low < High)
    {
        Middle = Low + (High - Low) / 2;
        if (Map->Gaps[Middle].Start + Map->Gaps[Middle].Count <= Lcn)
            Low = Middle + 1;
        else
            High = Middle;
    }
    return Low;
}

/* Finds the next region that can be emptied into the rest of the free space without splitting a whole stream. */
static BOOL
DefragFindRegion(_Inout_ PDEFRAG_SWEEP Sweep, _In_ ULONGLONG Position)
{
    const DEFRAG_RUN_LIST *List = &Sweep->RunList;
    const DEFRAG_FREE_MAP *Map = &Sweep->Map;
    size_t Run = DefragFirstRun(List, Position), Gap = DefragFirstGap(Map, Position);
    const DEFRAG_LAYOUT *Layout;
    ULONGLONG Limit, Next, End;
    BOOL Open = FALSE;

    Sweep->Kept = 0;
    Limit = 0;
    while (Position < Sweep->TotalClusters)
    {
        if (Open && Position == Limit)
            break;
        while (Run < List->Count && List->Runs[Run].Extent.Lcn < Position)
            ++Run;
        while (Gap < Map->GapCount && Map->Gaps[Gap].Start + Map->Gaps[Gap].Count <= Position)
            ++Gap;
        if (Gap < Map->GapCount && Map->Gaps[Gap].Start <= Position)
        {
            End = Map->Gaps[Gap].Start + Map->Gaps[Gap].Count;
        }
        else if (Run < List->Count && List->Runs[Run].Extent.Lcn == Position)
        {
            Layout = &Sweep->Scan.Items[List->Runs[Run].Item].Layout;
            if (Layout->Runs == 1)
            {
                if (!Open)
                {
                    Position = Layout->HighestLcn;
                    continue;
                }
                if (Layout->HighestLcn > Limit)
                    break;
                Sweep->Kept += Layout->Clusters;
                Position = Layout->HighestLcn;
                continue;
            }
            End = Position + List->Runs[Run].Extent.Count;
            if (!Layout->Fragments)
            {
                if (Open)
                    break;
                Position = End;
                continue;
            }
        }
        else
        {
            if (Open)
                break;
            Next = Sweep->TotalClusters;
            if (Run < List->Count)
                Next = min(Next, List->Runs[Run].Extent.Lcn);
            if (Gap < Map->GapCount)
                Next = min(Next, Map->Gaps[Gap].Start);
            assert(Next > Position);
            Position = Next;
            continue;
        }
        if (!Open)
        {
            Open = TRUE;
            Sweep->Start = Position;
            Limit = min(Position + Map->FreeClusters, Sweep->TotalClusters);
        }
        Position = min(End, Limit);
    }
    Sweep->End = Position;
    return Open;
}

static BOOL
DefragIsInside(_In_ const DEFRAG_SWEEP *Sweep, _In_ const DEFRAG_LAYOUT *Layout)
{
    return Layout->Runs == 1 && Layout->LowestLcn >= Sweep->Start && Layout->HighestLcn <= Sweep->End;
}

/* Order lists the streams by falling size. Streams that were whole in the region always get their room back. */
static BOOL
DefragSelectItems(_Inout_ PDEFRAG_SWEEP Sweep)
{
    ULONGLONG Room = Sweep->End - Sweep->Start - Sweep->Kept;
    const DEFRAG_LAYOUT *Layout;
    BOOL Gain = FALSE;
    size_t Index;

    Sweep->PlacedCount = 0;
    for (Index = 0; Index < Sweep->Scan.ItemCount; ++Index)
    {
        Layout = &Sweep->Scan.Items[Sweep->Order[Index]].Layout;
        if (!Layout->Fragments || Layout->Clusters > Room)
            continue;
        Sweep->Placed[Sweep->PlacedCount++] = Sweep->Order[Index];
        Room -= Layout->Clusters;
        Gain = TRUE;
    }
    for (Index = 0; Index < Sweep->Scan.ItemCount; ++Index)
    {
        Layout = &Sweep->Scan.Items[Sweep->Order[Index]].Layout;
        if (DefragIsInside(Sweep, Layout))
        {
            Sweep->Placed[Sweep->PlacedCount++] = Sweep->Order[Index];
            Gain |= Sweep->Pack;
        }
    }
    for (Index = 0; Sweep->Pack && Index < Sweep->Scan.ItemCount; ++Index)
    {
        Layout = &Sweep->Scan.Items[Sweep->Order[Index]].Layout;
        if (Layout->Runs != 1 || Layout->LowestLcn < Sweep->End || Layout->Clusters > Room)
            continue;
        Sweep->Placed[Sweep->PlacedCount++] = Sweep->Order[Index];
        Room -= Layout->Clusters;
        Gain = TRUE;
    }
    return Gain;
}

static DWORD
DefragEvacuateRun(_Inout_ PDEFRAG_SWEEP Sweep, _In_ PVOID Stream, _In_ DEFRAG_EXTENT Extent, _Inout_ size_t *Gap)
{
    const DEFRAG_BACKEND *Backend = Sweep->Scan.Backend;
    ULONG Percent = (ULONG)(Sweep->Start * 100 / Sweep->TotalClusters), Part;
    DEFRAG_GAP *Target;
    ULONGLONG Room;
    DWORD Error;

    while (Extent.Count)
    {
        for (Room = 0; *Gap; --*Gap)
        {
            Target = &Sweep->Map.Gaps[*Gap - 1];
            Room = Target->Count;
            if (Target->Start < Sweep->End && Target->Start + Target->Count > Sweep->Start)
                Room = Target->Start < Sweep->Start ? Sweep->Start - Target->Start
                                                    : 0;
            if (Target->Start >= Sweep->Start && Target->Start < Sweep->End && Target->Start + Target->Count > Sweep->End)
            {
                Target->Count -= Sweep->End - Target->Start;
                Target->Start = Sweep->End;
                Room = Target->Count;
            }
            if (Room)
                break;
        }
        if (!Room)
            return ERROR_SUCCESS;
        if (!Backend->Progress(Backend->Context, DefragPhaseConsolidate, Percent))
            return ERROR_CANCELLED;
        Part = (ULONG)min(min(Extent.Count, Room), Sweep->Step);
        Error = Backend->Move(Backend->Context, Stream, Extent.Vcn, Target->Start, Part);
        if (Error != ERROR_SUCCESS)
            return Error;
        Target->Start += Part;
        Target->Count -= Part;
        Extent.Vcn += Part;
        Extent.Count -= Part;
    }
    return ERROR_SUCCESS;
}

static DWORD
DefragEvacuate(_Inout_ PDEFRAG_SWEEP Sweep)
{
    const DEFRAG_BACKEND *Backend = Sweep->Scan.Backend;
    size_t Index, Gap = Sweep->Map.GapCount;
    DWORD Error = ERROR_SUCCESS;
    DEFRAG_EXTENT Extent;
    PDEFRAG_ITEM Item;
    PVOID Stream;

    for (Index = DefragFirstRun(&Sweep->RunList, Sweep->Start);
         Index < Sweep->RunList.Count && Sweep->RunList.Runs[Index].Extent.Lcn < Sweep->End; ++Index)
    {
        Extent = Sweep->RunList.Runs[Index].Extent;
        Extent.Count = min(Extent.Count, Sweep->End - Extent.Lcn);
        Item = &Sweep->Scan.Items[Sweep->RunList.Runs[Index].Item];
        Item->Touched = TRUE;
        Error = Backend->Open(Backend->Context, Item->Path, &Stream);
        if (Error == ERROR_SUCCESS)
        {
            Error = DefragEvacuateRun(Sweep, Stream, Extent, &Gap);
            Backend->Close(Backend->Context, Stream);
        }
        if (Error != ERROR_SUCCESS && DefragIsFatal(Error))
            return Error;
    }
    return ERROR_SUCCESS;
}

static DWORD
DefragFillRegion(_Inout_ PDEFRAG_SWEEP Sweep, _Out_ PULONGLONG Next)
{
    const DEFRAG_BACKEND *Backend = Sweep->Scan.Backend;
    ULONG Percent = (ULONG)(Sweep->Start * 100 / Sweep->TotalClusters), Count;
    PDEFRAG_EXTENT Extents;
    DEFRAG_LAYOUT Layout;
    PDEFRAG_ITEM Item;
    size_t Index, Gap;
    ULONGLONG Target;
    DWORD Error;
    PVOID Stream;

    *Next = Sweep->Start;
    for (Index = 0; Index < Sweep->PlacedCount; ++Index)
    {
        Item = &Sweep->Scan.Items[Sweep->Placed[Index]];
        Error = Backend->Open(Backend->Context, Item->Path, &Stream);
        if (Error == ERROR_SUCCESS)
        {
            Item->Touched = TRUE;
            Extents = NULL;
            Error = Backend->GetExtents(Backend->Context, Stream, &Extents, &Count);
            if (Error == ERROR_SUCCESS)
            {
                DefragMeasure(Extents, Count, Sweep->Scan.LargeRun, &Layout);
                for (Gap = DefragFirstGap(&Sweep->Map, Sweep->Start); Layout.Clusters && Gap < Sweep->Map.GapCount; ++Gap)
                {
                    Target = max(Sweep->Map.Gaps[Gap].Start, Sweep->Start);
                    if (Target >= Sweep->End)
                        break;
                    if (min(Sweep->Map.Gaps[Gap].Start + Sweep->Map.Gaps[Gap].Count, Sweep->End) < Target + Layout.Clusters)
                        continue;
                    Sweep->Map.Gaps[Gap].Count -= Target + Layout.Clusters - Sweep->Map.Gaps[Gap].Start;
                    Sweep->Map.Gaps[Gap].Start = Target + Layout.Clusters;
                    *Next = max(*Next, Target + Layout.Clusters);
                    Error = DefragMoveExtents(Backend, Stream, Extents, Count, Target, Sweep->Step,
                                              DefragPhaseConsolidate, Percent);
                    break;
                }
            }
            free(Extents);
            Backend->Close(Backend->Context, Stream);
        }
        if (Error != ERROR_SUCCESS && DefragIsFatal(Error))
            return Error;
    }
    if (*Next == Sweep->Start)
        *Next = Sweep->End;
    return ERROR_SUCCESS;
}

static DWORD
DefragRefreshItems(_Inout_ PDEFRAG_SWEEP Sweep)
{
    const DEFRAG_BACKEND *Backend = Sweep->Scan.Backend;
    PDEFRAG_RUN_LIST List = &Sweep->RunList;
    size_t Index, Kept = 0;
    PDEFRAG_EXTENT Extents;
    PDEFRAG_ITEM Item;
    PVOID Stream;
    ULONG Count;
    DWORD Error;

    for (Index = 0; Index < List->Count; ++Index)
    {
        if (!Sweep->Scan.Items[List->Runs[Index].Item].Touched)
            List->Runs[Kept++] = List->Runs[Index];
    }
    List->Count = Kept;
    for (Index = 0; Index < Sweep->Scan.ItemCount; ++Index)
    {
        Item = &Sweep->Scan.Items[Index];
        if (!Item->Touched)
            continue;
        Item->Touched = FALSE;
        Extents = NULL;
        Count = 0;
        Error = Backend->Open(Backend->Context, Item->Path, &Stream);
        if (Error == ERROR_SUCCESS)
        {
            Error = Backend->GetExtents(Backend->Context, Stream, &Extents, &Count);
            Backend->Close(Backend->Context, Stream);
        }
        if (Error != ERROR_SUCCESS)
            Count = 0;
        DefragMeasure(Extents, Count, Sweep->Scan.LargeRun, &Item->Layout);
        if (!DefragAddRuns(List, Extents, Count, Index))
            Error = ERROR_NOT_ENOUGH_MEMORY;
        free(Extents);
        if (Error != ERROR_SUCCESS && DefragIsFatal(Error))
            return Error;
    }
    qsort(List->Runs, List->Count, sizeof(*List->Runs), DefragCompareRun);
    return ERROR_SUCCESS;
}

static BOOL
DefragHasRepairable(_In_ const DEFRAG_SWEEP *Sweep)
{
    size_t Index;

    for (Index = 0; Index < Sweep->Scan.ItemCount; ++Index)
    {
        if (Sweep->Scan.Items[Index].Layout.Fragments &&
            Sweep->Scan.Items[Index].Layout.Clusters <= Sweep->Map.FreeClusters)
            return TRUE;
    }
    return FALSE;
}

static DWORD
DefragSweep(_In_ const DEFRAG_BACKEND *Backend, _In_ const DEFRAG_GEOMETRY *Geometry, _In_ BOOL Pack, _Out_ PBOOL Remaining)
{
    DEFRAG_SWEEP Sweep = { { Backend } };
    ULONGLONG Position = 0;
    size_t Index;
    DWORD Error;

    *Remaining = FALSE;
    Sweep.Scan.LargeRun = DEFRAG_LARGE_FRAGMENT_BYTES / Geometry->BytesPerCluster;
    Sweep.Scan.RunList = &Sweep.RunList;
    Sweep.Step = max(DEFRAG_MOVE_BYTES / Geometry->BytesPerCluster, 1);
    Sweep.TotalClusters = Geometry->TotalClusters;
    Sweep.Pack = Pack;
    Error = DefragScan(&Sweep.Scan);
    if (Error == ERROR_SUCCESS && Sweep.Scan.ItemCount)
    {
        qsort(Sweep.Scan.Items, Sweep.Scan.ItemCount, sizeof(*Sweep.Scan.Items), DefragCompareSize);
        for (Index = 0; Index < Sweep.Scan.ItemCount; ++Index)
            Sweep.Scan.Items[Index].Touched = TRUE;
        Sweep.Order = malloc(Sweep.Scan.ItemCount * sizeof(*Sweep.Order));
        Sweep.Placed = malloc(Sweep.Scan.ItemCount * sizeof(*Sweep.Placed));
        if (!Sweep.Order || !Sweep.Placed)
            Error = ERROR_NOT_ENOUGH_MEMORY;
    }
    for (Index = 0; Error == ERROR_SUCCESS && Index < Sweep.Scan.ItemCount; ++Index)
        Sweep.Order[Index] = Index;
    if (Error == ERROR_SUCCESS && Sweep.Scan.ItemCount)
        Error = DefragRefreshItems(&Sweep);
    while (Error == ERROR_SUCCESS && Sweep.Scan.ItemCount)
    {
        Error = DefragLoadFreeMap(Backend, &Sweep.Map);
        if (Error != ERROR_SUCCESS)
            break;
        *Remaining = DefragHasRepairable(&Sweep);
        if ((!Pack && !*Remaining) || !DefragFindRegion(&Sweep, Position))
            break;
        assert(Sweep.Start >= Position && Sweep.End > Sweep.Start && Sweep.End <= Sweep.TotalClusters);
        Position = Sweep.End;
        if (DefragSelectItems(&Sweep))
        {
            Error = DefragEvacuate(&Sweep);
            DefragFreeMap(&Sweep.Map);
            if (Error == ERROR_SUCCESS)
                Error = DefragLoadFreeMap(Backend, &Sweep.Map);
            if (Error == ERROR_SUCCESS)
                Error = DefragFillRegion(&Sweep, &Position);
            if (Error == ERROR_SUCCESS)
                Error = DefragRefreshItems(&Sweep);
        }
        DefragFreeMap(&Sweep.Map);
    }
    DefragFreeMap(&Sweep.Map);
    free(Sweep.Order);
    free(Sweep.Placed);
    free(Sweep.RunList.Runs);
    DefragFreeItems(&Sweep.Scan);
    return Error;
}

DWORD
DefragAnalyze(_In_ const DEFRAG_BACKEND *Backend, _Out_ PDEFRAG_STATISTICS Statistics)
{
    DEFRAG_SCAN Scan = { Backend };
    DEFRAG_FREE_MAP Map;
    DWORD Error;

    memset(Statistics, 0, sizeof(*Statistics));
    Error = Backend->QueryGeometry(Backend->Context, &Statistics->Geometry);
    if (Error != ERROR_SUCCESS)
        return Error;
    assert(Statistics->Geometry.BytesPerCluster);
    Error = DefragLoadFreeMap(Backend, &Map);
    if (Error != ERROR_SUCCESS)
        return Error;
    Statistics->FreeClusters = Map.FreeClusters;
    Statistics->FreeExtents = Map.GapCount;
    Statistics->LargestFree = Map.Largest[1];
    DefragFreeMap(&Map);
    assert(Statistics->FreeClusters <= Statistics->Geometry.TotalClusters);
    Statistics->UsedClusters = Statistics->Geometry.TotalClusters - Statistics->FreeClusters;

    Scan.LargeRun = DEFRAG_LARGE_FRAGMENT_BYTES / Statistics->Geometry.BytesPerCluster;
    Scan.Statistics = Statistics;
    Error = DefragScan(&Scan);
    if (Error == ERROR_SUCCESS && Statistics->UsedClusters)
        Statistics->FragmentedPercent =
            (ULONG)min(Statistics->FragmentedClusters * 100 / Statistics->UsedClusters, 100);
    return Error;
}

DWORD
DefragDefragment(_In_ const DEFRAG_BACKEND *Backend)
{
    DEFRAG_GEOMETRY Geometry;
    BOOL Remaining = FALSE;
    DWORD Error = Backend->QueryGeometry(Backend->Context, &Geometry);

    if (Error == ERROR_SUCCESS)
        Error = DefragRepeat(Backend, DefragPhaseDefragment, &Geometry, &Remaining);
    if (Error == ERROR_SUCCESS && Remaining)
        Error = DefragSweep(Backend, &Geometry, FALSE, &Remaining);
    if (Error == ERROR_SUCCESS && Remaining)
    {
        Error = DefragSweep(Backend, &Geometry, TRUE, &Remaining);
        if (Error == ERROR_SUCCESS)
            Error = DefragRepeat(Backend, DefragPhaseDefragment, &Geometry, &Remaining);
    }
    return Error;
}

DWORD
DefragConsolidate(_In_ const DEFRAG_BACKEND *Backend)
{
    DEFRAG_GEOMETRY Geometry;
    DEFRAG_FREE_MAP Map;
    BOOL Remaining, Scattered = FALSE;
    DWORD Error = Backend->QueryGeometry(Backend->Context, &Geometry);

    if (Error == ERROR_SUCCESS)
        Error = DefragRepeat(Backend, DefragPhaseConsolidate, &Geometry, &Remaining);
    if (Error == ERROR_SUCCESS)
        Error = DefragLoadFreeMap(Backend, &Map);
    if (Error == ERROR_SUCCESS)
    {
        Scattered = Map.Largest[1] < Map.FreeClusters - Map.FreeClusters / 4;
        DefragFreeMap(&Map);
    }
    if (Error == ERROR_SUCCESS && Scattered)
        Error = DefragSweep(Backend, &Geometry, TRUE, &Remaining);
    return Error;
}
