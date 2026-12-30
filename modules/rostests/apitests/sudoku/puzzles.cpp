/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the puzzles and the moves of Sudoku
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "board.h"
#include <apitest.h>
#include <string.h>

using namespace Sudoku;

static void
TestPuzzles(void)
{
    Puzzle First, Again;
    uint8_t Found[Cells];

    for (int Kind = 0; Kind < (int)Level::Count; Kind++)
    {
        for (int Seed = 1; Seed <= 12; Seed++)
        {
            int Clues = 0;
            MakePuzzle((Level)Kind, Seed, &First);
            MakePuzzle((Level)Kind, Seed, &Again);
            ok(!memcmp(&First, &Again, sizeof(First)), "Level %d, seed %d gives two puzzles\n", Kind, Seed);
            ok_int(CountSolutions(First.Clues, 2, Found), 1);
            ok(!memcmp(Found, First.Answer, Cells), "Level %d, seed %d has a wrong answer\n", Kind, Seed);
            ok_int((int)GradeOf(First.Clues), Kind);
            for (int i = 0; i < Cells; i++)
            {
                Clues += First.Clues[i] != 0;
                ok((First.Clues[i] != 0) == (First.Clues[Cells - 1 - i] != 0), "Level %d, seed %d: no symmetry at %d\n",
                   Kind, Seed, i);
            }
            ok(Clues >= 17 && Clues <= 45, "Level %d, seed %d has %d clues\n", Kind, Seed, Clues);
            for (int Unit = 0; Unit < 27; Unit++)
            {
                int Seen = 0;
                for (int i = 0; i < 9; i++)
                    Seen |= 1 << First.Answer[UnitCell(Unit, i)];
                ok_int(Seen, AllNumbers);
            }
        }
        MakePuzzle((Level)Kind, 13, &Again);
        ok(memcmp(&First, &Again, sizeof(First)) != 0, "Level %d gives one puzzle for two seeds\n", Kind);
    }
}

static void
TestSteps(void)
{
    Puzzle Item;
    uint8_t Now[Cells];

    for (int Kind = 0; Kind < (int)Level::Expert; Kind++)
    {
        int Steps = 0;
        MakePuzzle((Level)Kind, 5, &Item);
        memcpy(Now, Item.Clues, Cells);
        for (Step Next = NextStep(Now); Next.Why != Reason::None; Next = NextStep(Now), Steps++)
        {
            if (Now[Next.Cell] || Next.Number != Item.Answer[Next.Cell])
            {
                ok(0, "Level %d: step %d puts %d into cell %d\n", Kind, Steps, Next.Number, Next.Cell);
                break;
            }
            Now[Next.Cell] = (uint8_t)Next.Number;
        }
        ok(!memcmp(Now, Item.Answer, Cells), "Level %d is not solved after %d steps\n", Kind, Steps);
    }
}

static int
EmptyCell(const Board &Game, int From)
{
    while (Game.Value(From))
        From = (From + 1) % Cells;
    return From;
}

static void
TestMoves(void)
{
    static Board Game;
    Puzzle Item;
    int Cell, Other = -1, Clue = 0, Number, Spare, Wrong;

    MakePuzzle(Level::Medium, 3, &Item);
    Game.Start(Item, Level::Medium, 0);
    ok(!Game.Touched() && !Game.CanUndo() && !Game.CanRedo() && !Game.Solved(), "A new game has moves\n");
    while (!Item.Clues[Clue])
        Clue++;
    Number = Item.Clues[Clue];
    ok(!Game.Place(Clue, 1) && !Game.Erase(Clue) && !Game.ToggleNote(Clue, 1), "A clue changes\n");
    ok(!Game.Place(-1, 1) && !Game.Place(Cells, 1) && !Game.Place(0, 0) && !Game.Place(0, 10), "A bad move counts\n");
    ok_int(Game.Value(Clue), Number);

    Cell = EmptyCell(Game, 0);
    for (int i = Cell + 1; i < Cells && Other < 0; i++)
    {
        if (!Game.Value(i) && SeesEachOther(i, Cell))
            Other = i;
    }
    Number = Item.Answer[Cell];
    Spare = Number % 9 + 1;
    ok(Game.ToggleNote(Other, Number) && Game.ToggleNote(Other, Spare), "No notes\n");
    ok_int(Game.Notes(Other), 1 << Number | 1 << Spare);
    int Left = Game.Left(Number);
    ok(Game.Place(Cell, Number), "No move\n");
    ok_int(Game.Left(Number), Left - 1);
    ok_int(Game.Notes(Other), 1 << Spare);
    ok(!Game.ToggleNote(Cell, 1), "A filled cell takes a note\n");
    ok(Game.Undo(), "No undo\n");
    ok_int(Game.Value(Cell), 0);
    ok_int(Game.Notes(Other), 1 << Number | 1 << Spare);
    ok(Game.Redo(), "No redo\n");
    ok_int(Game.Value(Cell), Number);
    ok_int(Game.Notes(Other), 1 << Spare);
    ok(!Game.Redo(), "Redo goes past the end\n");
    ok(Game.Place(Cell, Number), "No move\n");
    ok_int(Game.Value(Cell), 0);
    ok(Game.Undo() && Game.Undo(), "No undo\n");
    ok(Game.Erase(Other), "No erase\n");
    ok_int(Game.Notes(Other), 0);
    ok(!Game.CanRedo(), "A new move keeps the old ones\n");
    ok(!Game.Erase(Other), "An empty cell is erased\n");

    Wrong = 0;
    for (int i = 0; i < Cells && !Wrong; i++)
    {
        if (Item.Clues[i] && SeesEachOther(i, Cell))
            Wrong = Item.Clues[i];
    }
    Game.Place(Cell, Wrong);
    ok(Game.Clashes(Cell) && Game.Wrong(Cell), "The clash does not show\n");
    Game.Place(Cell, Item.Answer[Cell]);
    ok(!Game.Clashes(Cell) && !Game.Wrong(Cell), "The right number clashes\n");

    ok(Game.FillNotes(), "No notes to fill in\n");
    for (int i = 0; i < Cells; i++)
    {
        int Free = Game.Value(i) ? 0 : AllNumbers;
        for (int k = 0; Free && k < Cells; k++)
        {
            if (Game.Value(k) && SeesEachOther(i, k))
                Free &= ~(1 << Game.Value(k));
        }
        ok_int(Game.Notes(i), Free);
    }
    ok(!Game.FillNotes(), "The same notes are filled in twice\n");

    Game.Restart();
    ok(!Game.Touched() && Game.CanUndo(), "The restart is not clean\n");
    for (int i = 0; i < 1000; i++)
        Game.Place(Cell, i % 2 + 1);
    ok_int(Game.Value(Cell), 2);
    for (int i = 0; i < 399; i++)
        ok(Game.Undo(), "Step %d back is lost\n", i);
    ok_int(Game.Value(Cell), 1);
    ok(Game.Undo() && !Game.Undo(), "The list of steps has a wrong end\n");
    for (int i = 0; i < 400; i++)
        ok(Game.Redo(), "Step %d forward is lost\n", i);
    ok(!Game.Redo(), "Redo goes past the end\n");
    ok_int(Game.Value(Cell), 2);

    for (int i = 0; i < Cells; i++)
    {
        if (Game.Value(i) == Item.Answer[i])
            continue;
        ok(!Game.Solved(), "Solved with cell %d open\n", i);
        Game.Place(i, Item.Answer[i]);
    }
    ok_int(Game.Filled(), Cells);
    ok(Game.Solved(), "The full board is not solved\n");
}

static void
TestSaving(void)
{
    static Board Game, Copy;
    char Text[Board::TextSize], Bad[Board::TextSize], Same[Board::TextSize];
    uint32_t Time = 0;
    bool Helped = false;
    Puzzle Item;
    int Cell, Length;

    MakePuzzle(Level::Expert, 9, &Item);
    Game.Start(Item, Level::Expert, 20815);
    Cell = EmptyCell(Game, 0);
    Game.Place(Cell, Item.Answer[Cell]);
    Cell = EmptyCell(Game, Cell);
    Game.ToggleNote(Cell, 1);
    Game.ToggleNote(Cell, 9);
    Game.Save(Text, 4294967295u, true);
    Length = (int)strlen(Text);
    ok(Length < Board::TextSize, "The text has %d letters\n", Length);
    ok(Copy.Load(Text, &Time, &Helped), "Cannot load %s\n", Text);
    ok(Time == 4294967295u && Helped, "Time %u, help %d\n", (unsigned)Time, Helped);
    ok_int(Copy.Day(), 20815);
    ok_int((int)Copy.Difficulty(), (int)Level::Expert);
    ok_int(Copy.Notes(Cell), 1 << 1 | 1 << 9);
    for (int i = 0; i < Cells; i++)
    {
        ok(Copy.Value(i) == Game.Value(i) && Copy.Given(i) == Game.Given(i) && Copy.Answer(i) == Item.Answer[i],
           "Cell %d changes\n", i);
    }
    Copy.Save(Same, Time, Helped);
    ok(!strcmp(Text, Same), "The text changes\n");

    for (int i = 0; i < Length; i++)
    {
        memcpy(Bad, Text, (size_t)i);
        Bad[i] = 0;
        ok(!Copy.Load(Bad, &Time, &Helped), "%d of %d letters load\n", i, Length);
        strcpy(Bad, Text);
        Bad[i] = 'x';
        ok(!Copy.Load(Bad, &Time, &Helped), "A wrong letter %d loads\n", i);
    }
    strcpy(Bad, Text);
    memset(Bad + Length - Cells * 5, '0', Cells * 5);
    ok(!Copy.Load(Bad, &Time, &Helped), "A board without clues loads\n");
    strcpy(Bad, Text);
    Bad[0] = '2';
    ok(!Copy.Load(Bad, &Time, &Helped), "Another version loads\n");
    Copy.Save(Same, 4294967295u, true);
    ok(!strcmp(Text, Same), "A text that does not load changes the game\n");
}

START_TEST(puzzles)
{
    TestPuzzles();
    TestSteps();
    TestMoves();
    TestSaving();
}
