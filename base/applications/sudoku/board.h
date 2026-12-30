/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Puzzles and the state of a game
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace Sudoku
{

static const int Cells = 81;
static const uint16_t AllNumbers = 0x3FE;

enum class Level
{
    Easy,
    Medium,
    Hard,
    Expert,
    Count
};

struct Puzzle
{
    uint8_t Clues[Cells];
    uint8_t Answer[Cells];
};

enum class Reason
{
    None,
    Wrong,
    Block,
    Row,
    Column,
    Cell,
    Deduced
};

struct Step
{
    Reason Why;
    int Cell;
    int Number;
};

class Random
{
public:
    explicit Random(uint64_t seed) : m_State(seed) {}
    uint32_t Next();
    int Below(int limit) { return (int)(Next() % (uint32_t)limit); }

private:
    uint64_t m_State;
};

static inline int RowOf(int cell) { return cell / 9; }
static inline int ColumnOf(int cell) { return cell % 9; }
static inline int BlockOf(int cell) { return cell / 27 * 3 + cell % 9 / 3; }
static inline bool SeesEachOther(int a, int b)
{
    return RowOf(a) == RowOf(b) || ColumnOf(a) == ColumnOf(b) || BlockOf(a) == BlockOf(b);
}
int UnitCell(int unit, int index);

int CountSolutions(const uint8_t *cells, int limit, uint8_t *first);
Level GradeOf(const uint8_t *clues);
Step NextStep(const uint8_t *cells);
void MakePuzzle(Level level, uint64_t seed, Puzzle *puzzle);

class Board
{
public:
    static const int TextSize = 512;

    Board();

    void Start(const Puzzle &puzzle, Level level, int day);
    void Restart();
    bool Place(int cell, int number);
    bool ToggleNote(int cell, int number);
    bool Erase(int cell);
    bool FillNotes();
    bool Undo();
    bool Redo();

    int Value(int cell) const { return m_Now.Values[cell]; }
    int Answer(int cell) const { return m_Puzzle.Answer[cell]; }
    uint16_t Notes(int cell) const { return m_Now.Notes[cell]; }
    bool Given(int cell) const { return m_Puzzle.Clues[cell] != 0; }
    const uint8_t *Values() const { return m_Now.Values; }
    bool Clashes(int cell) const;
    bool Wrong(int cell) const { return m_Now.Values[cell] && m_Now.Values[cell] != m_Puzzle.Answer[cell]; }
    int Left(int number) const;
    int Filled() const;
    bool Solved() const;
    bool Touched() const;
    bool CanUndo() const { return m_Position > 0; }
    bool CanRedo() const { return m_Position < m_Count; }
    Level Difficulty() const { return m_Level; }
    int Day() const { return m_Day; }

    void Save(char *text, uint32_t milliseconds, bool helped) const;
    bool Load(const char *text, uint32_t *milliseconds, bool *helped);

private:
    struct State
    {
        uint8_t Values[Cells];
        uint16_t Notes[Cells];
    };

    static const int Steps = 400;

    void Remember();

    Puzzle m_Puzzle;
    Level m_Level;
    int m_Day;
    State m_Now;
    State m_Past[Steps + 1];
    int m_Position, m_Count;
};

}
