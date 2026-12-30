/*
 * PROJECT:     LiberNT Sudoku
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Puzzles and the state of a game
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "board.h"

#include <stdlib.h>
#include <string.h>

namespace Sudoku
{

static const int Attempts = 300;

static inline int CountOf(uint32_t bits)
{
    int count = 0;

    for (; bits; bits &= bits - 1)
        count++;
    return count;
}

static inline int LowestOf(uint32_t bits)
{
    int number = 0;

    while (!(bits & 1))
    {
        bits >>= 1;
        number++;
    }
    return number;
}

uint32_t Random::Next()
{
    uint64_t z = (m_State += 0x9E3779B97F4A7C15ULL);

    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return (uint32_t)((z ^ (z >> 31)) >> 32);
}

int UnitCell(int unit, int index)
{
    if (unit < 9)
        return unit * 9 + index;
    if (unit < 18)
        return index * 9 + unit - 9;
    unit -= 18;
    return (unit / 3 * 3 + index / 3) * 9 + unit % 3 * 3 + index % 3;
}

struct Search
{
    uint8_t Values[Cells];
    uint16_t Used[27];
    Random *Shuffle;
    int Limit, Found;
    uint8_t *First;

    bool Load(const uint8_t *cells)
    {
        memset(this, 0, sizeof(*this));
        for (int i = 0; i < Cells; i++)
        {
            if (!cells[i])
                continue;
            if (!(Free(i) & (1 << cells[i])))
                return false;
            Set(i, cells[i]);
        }
        return true;
    }

    uint16_t Free(int cell) const
    {
        return AllNumbers & ~(Used[RowOf(cell)] | Used[9 + ColumnOf(cell)] | Used[18 + BlockOf(cell)]);
    }

    void Set(int cell, int number)
    {
        uint16_t bit = (uint16_t)(1 << (number ? number : Values[cell]));

        Values[cell] = (uint8_t)number;
        Used[RowOf(cell)] ^= bit;
        Used[9 + ColumnOf(cell)] ^= bit;
        Used[18 + BlockOf(cell)] ^= bit;
    }

    void Run()
    {
        int best = -1, fewest = 10;

        for (int i = 0; i < Cells && fewest > 1; i++)
        {
            int count = Values[i] ? 10 : CountOf(Free(i));
            if (count < fewest)
            {
                fewest = count;
                best = i;
            }
        }
        if (best < 0)
        {
            if (!Found++ && First)
                memcpy(First, Values, Cells);
            return;
        }
        for (uint16_t free = Free(best); free && Found < Limit;)
        {
            int skip = Shuffle ? Shuffle->Below(CountOf(free)) : 0;
            uint16_t bits = free;
            while (skip--)
                bits &= bits - 1;
            int number = LowestOf(bits);
            free &= (uint16_t)~(1 << number);
            Set(best, number);
            Run();
            Set(best, 0);
        }
    }
};

int CountSolutions(const uint8_t *cells, int limit, uint8_t *first)
{
    Search search;

    if (!search.Load(cells))
        return 0;
    search.Limit = limit;
    search.First = first;
    search.Run();
    return search.Found;
}

class Logic
{
public:
    explicit Logic(const uint8_t *cells)
    {
        memset(m_Values, 0, sizeof(m_Values));
        for (int i = 0; i < Cells; i++)
            m_Free[i] = AllNumbers;
        for (int i = 0; i < Cells; i++)
        {
            if (cells[i])
                Set(i, cells[i]);
        }
    }

    void Set(int cell, int number)
    {
        m_Values[cell] = (uint8_t)number;
        m_Free[cell] = 0;
        for (int i = 0; i < Cells; i++)
        {
            if (SeesEachOther(i, cell))
                m_Free[i] &= (uint16_t)~(1 << number);
        }
    }

    bool Done() const { return !memchr(m_Values, 0, Cells); }

    Step Single(bool blocksOnly) const
    {
        static const Reason Why[] = { Reason::Row, Reason::Column, Reason::Block };
        Step step = { Reason::None, -1, 0 };

        for (int k = 0; k < 27; k++)
        {
            int unit = (k + 18) % 27;
            uint16_t once = 0, twice = 0;
            if (blocksOnly && unit < 18)
                break;
            for (int i = 0; i < 9; i++)
            {
                uint16_t free = m_Free[UnitCell(unit, i)];
                twice |= once & free;
                once |= free;
            }
            once &= (uint16_t)~twice;
            for (int i = 0; once && i < 9; i++)
            {
                int cell = UnitCell(unit, i);
                if (!(m_Free[cell] & once))
                    continue;
                step.Why = Why[unit / 9];
                step.Cell = cell;
                step.Number = LowestOf(m_Free[cell] & once);
                return step;
            }
        }
        for (int i = 0; !blocksOnly && i < Cells; i++)
        {
            if (m_Values[i] || CountOf(m_Free[i]) != 1)
                continue;
            step.Why = Reason::Cell;
            step.Cell = i;
            step.Number = LowestOf(m_Free[i]);
            return step;
        }
        return step;
    }

    bool Narrow()
    {
        for (int unit = 0; unit < 27; unit++)
        {
            for (int number = 1; number <= 9; number++)
            {
                int shared[3] = { -1, -1, -1 };
                bool one[3] = { true, true, true };
                for (int i = 0; i < 9; i++)
                {
                    int cell = UnitCell(unit, i);
                    int units[3] = { RowOf(cell), 9 + ColumnOf(cell), 18 + BlockOf(cell) };
                    if (!(m_Free[cell] & (1 << number)))
                        continue;
                    for (int k = 0; k < 3; k++)
                    {
                        one[k] = one[k] && (shared[k] < 0 || shared[k] == units[k]);
                        shared[k] = units[k];
                    }
                }
                for (int k = 0; k < 3; k++)
                {
                    if (one[k] && shared[k] >= 0 && shared[k] != unit &&
                        Clear(shared[k], unit, (uint16_t)(1 << number)))
                        return true;
                }
            }
        }
        for (int unit = 0; unit < 27; unit++)
        {
            for (int group = 1; group < 511; group++)
            {
                uint16_t numbers = 0;
                bool open = true;
                for (int i = 0; open && i < 9; i++)
                {
                    if (!(group & (1 << i)))
                        continue;
                    open = m_Free[UnitCell(unit, i)] != 0;
                    numbers |= m_Free[UnitCell(unit, i)];
                }
                if (!open || CountOf(numbers) != CountOf((uint32_t)group))
                    continue;
                bool changed = false;
                for (int i = 0; i < 9; i++)
                {
                    uint16_t &free = m_Free[UnitCell(unit, i)];
                    if ((group & (1 << i)) || !(free & numbers))
                        continue;
                    free &= (uint16_t)~numbers;
                    changed = true;
                }
                if (changed)
                    return true;
            }
        }
        return false;
    }

private:
    bool Clear(int unit, int except, uint16_t bits)
    {
        bool changed = false;

        for (int i = 0; i < 9; i++)
        {
            int cell = UnitCell(unit, i);
            if (RowOf(cell) == except || 9 + ColumnOf(cell) == except || 18 + BlockOf(cell) == except ||
                !(m_Free[cell] & bits))
                continue;
            m_Free[cell] &= (uint16_t)~bits;
            changed = true;
        }
        return changed;
    }

    uint8_t m_Values[Cells];
    uint16_t m_Free[Cells];
};

Level GradeOf(const uint8_t *clues)
{
    Logic logic(clues);
    Level level = Level::Easy;

    while (!logic.Done())
    {
        Step step = logic.Single(true);
        if (step.Why == Reason::None)
        {
            step = logic.Single(false);
            if (step.Why != Reason::None && level < Level::Medium)
                level = Level::Medium;
        }
        if (step.Why != Reason::None)
            logic.Set(step.Cell, step.Number);
        else if (logic.Narrow())
            level = Level::Hard;
        else
            return Level::Expert;
    }
    return level;
}

Step NextStep(const uint8_t *cells)
{
    Logic logic(cells);
    Step step = logic.Single(false);

    if (step.Why != Reason::None)
        return step;
    while (logic.Narrow())
    {
        step = logic.Single(false);
        if (step.Why != Reason::None)
        {
            step.Why = Reason::Deduced;
            return step;
        }
    }
    return step;
}

void MakePuzzle(Level level, uint64_t seed, Puzzle *puzzle)
{
    static const int Fewest[] = { 38, 31, 26, 24 };
    static const uint8_t Empty[Cells] = {};
    Random random(seed * 4 + (uint64_t)level);

    for (int attempt = 0; attempt < Attempts; attempt++)
    {
        int order[Cells / 2 + 1], clues = Cells;
        Search search;

        search.Load(Empty);
        search.Limit = 1;
        search.Shuffle = &random;
        search.First = puzzle->Answer;
        search.Run();
        memcpy(puzzle->Clues, puzzle->Answer, Cells);
        for (int i = 0; i <= Cells / 2; i++)
            order[i] = i;
        for (int i = Cells / 2; i > 0; i--)
        {
            int other = random.Below(i + 1), kept = order[i];
            order[i] = order[other];
            order[other] = kept;
        }
        for (int i = 0; i <= Cells / 2 && clues > Fewest[(int)level]; i++)
        {
            int a = order[i], b = Cells - 1 - a;
            puzzle->Clues[a] = puzzle->Clues[b] = 0;
            if (level == Level::Expert ? CountSolutions(puzzle->Clues, 2, NULL) == 1 : GradeOf(puzzle->Clues) <= level)
                clues -= a == b ? 1 : 2;
            else
            {
                puzzle->Clues[a] = puzzle->Answer[a];
                puzzle->Clues[b] = puzzle->Answer[b];
            }
        }
        if (GradeOf(puzzle->Clues) == level)
            return;
    }
}

Board::Board() : m_Level(Level::Easy), m_Day(0), m_Position(0), m_Count(0)
{
    memset(&m_Puzzle, 0, sizeof(m_Puzzle));
    memset(&m_Now, 0, sizeof(m_Now));
}

void Board::Start(const Puzzle &puzzle, Level level, int day)
{
    m_Puzzle = puzzle;
    m_Level = level;
    m_Day = day;
    m_Position = m_Count = 0;
    memset(&m_Now, 0, sizeof(m_Now));
    memcpy(m_Now.Values, puzzle.Clues, Cells);
}

void Board::Restart()
{
    if (!Touched())
        return;
    Remember();
    memset(&m_Now, 0, sizeof(m_Now));
    memcpy(m_Now.Values, m_Puzzle.Clues, Cells);
}

void Board::Remember()
{
    if (m_Position == Steps)
    {
        memmove(&m_Past[0], &m_Past[1], (Steps - 1) * sizeof(State));
        m_Position--;
    }
    m_Past[m_Position++] = m_Now;
    m_Count = m_Position;
}

bool Board::Place(int cell, int number)
{
    if (cell < 0 || cell >= Cells || number < 1 || number > 9 || Given(cell))
        return false;
    Remember();
    if (m_Now.Values[cell] == number)
    {
        m_Now.Values[cell] = 0;
        return true;
    }
    m_Now.Values[cell] = (uint8_t)number;
    m_Now.Notes[cell] = 0;
    for (int i = 0; i < Cells; i++)
    {
        if (SeesEachOther(i, cell))
            m_Now.Notes[i] &= (uint16_t)~(1 << number);
    }
    return true;
}

bool Board::ToggleNote(int cell, int number)
{
    if (cell < 0 || cell >= Cells || number < 1 || number > 9 || m_Now.Values[cell])
        return false;
    Remember();
    m_Now.Notes[cell] ^= (uint16_t)(1 << number);
    return true;
}

bool Board::Erase(int cell)
{
    if (cell < 0 || cell >= Cells || Given(cell) || (!m_Now.Values[cell] && !m_Now.Notes[cell]))
        return false;
    Remember();
    m_Now.Values[cell] = 0;
    m_Now.Notes[cell] = 0;
    return true;
}

bool Board::FillNotes()
{
    State next = m_Now;

    for (int i = 0; i < Cells; i++)
    {
        next.Notes[i] = m_Now.Values[i] ? 0 : AllNumbers;
        for (int k = 0; next.Notes[i] && k < Cells; k++)
        {
            if (m_Now.Values[k] && SeesEachOther(i, k))
                next.Notes[i] &= (uint16_t)~(1 << m_Now.Values[k]);
        }
    }
    if (!memcmp(next.Notes, m_Now.Notes, sizeof(next.Notes)))
        return false;
    Remember();
    m_Now = next;
    return true;
}

bool Board::Undo()
{
    if (!CanUndo())
        return false;
    if (m_Position == m_Count)
        m_Past[m_Count] = m_Now;
    m_Now = m_Past[--m_Position];
    return true;
}

bool Board::Redo()
{
    if (!CanRedo())
        return false;
    m_Now = m_Past[++m_Position];
    return true;
}

bool Board::Clashes(int cell) const
{
    for (int i = 0; m_Now.Values[cell] && i < Cells; i++)
    {
        if (i != cell && m_Now.Values[i] == m_Now.Values[cell] && SeesEachOther(i, cell))
            return true;
    }
    return false;
}

int Board::Left(int number) const
{
    int left = 9;

    for (int i = 0; i < Cells; i++)
        left -= m_Now.Values[i] == number;
    return left > 0 ? left : 0;
}

int Board::Filled() const
{
    int filled = 0;

    for (int i = 0; i < Cells; i++)
        filled += m_Now.Values[i] != 0;
    return filled;
}

bool Board::Solved() const
{
    return m_Puzzle.Answer[0] && !memcmp(m_Now.Values, m_Puzzle.Answer, Cells);
}

bool Board::Touched() const
{
    for (int i = 0; i < Cells; i++)
    {
        if (m_Now.Values[i] != m_Puzzle.Clues[i] || m_Now.Notes[i])
            return true;
    }
    return false;
}

static char *PutNumber(char *at, uint32_t number)
{
    char digits[12];
    int count = 0;

    do
    {
        digits[count++] = (char)('0' + number % 10);
        number /= 10;
    } while (number);
    while (count)
        *at++ = digits[--count];
    *at++ = ' ';
    return at;
}

void Board::Save(char *text, uint32_t milliseconds, bool helped) const
{
    static const char Digits[] = "0123456789ABCDEF";

    text = PutNumber(text, 1);
    text = PutNumber(text, (uint32_t)m_Level);
    text = PutNumber(text, (uint32_t)m_Day);
    text = PutNumber(text, milliseconds);
    text = PutNumber(text, helped);
    for (int i = 0; i < Cells; i++)
        *text++ = (char)('0' + m_Puzzle.Clues[i]);
    for (int i = 0; i < Cells; i++)
        *text++ = (char)('0' + m_Now.Values[i]);
    for (int i = 0; i < Cells; i++)
    {
        *text++ = Digits[m_Now.Notes[i] >> 8 & 15];
        *text++ = Digits[m_Now.Notes[i] >> 4 & 15];
        *text++ = Digits[m_Now.Notes[i] & 15];
    }
    *text = 0;
}

bool Board::Load(const char *text, uint32_t *milliseconds, bool *helped)
{
    uint32_t head[5];
    uint8_t values[Cells];
    uint16_t notes[Cells];
    Puzzle puzzle;

    for (int i = 0; i < 5; i++)
    {
        char *end;
        if (*text < '0' || *text > '9')
            return false;
        head[i] = (uint32_t)strtoul(text, &end, 10);
        if (*end != ' ')
            return false;
        text = end + 1;
    }
    if (head[0] != 1 || head[1] >= (uint32_t)Level::Count || head[2] > 0x7FFFFFFF || head[4] > 1 ||
        strlen(text) != Cells * 5)
        return false;
    for (int i = 0; i < Cells; i++)
    {
        if (text[i] < '0' || text[i] > '9' || text[Cells + i] < '0' || text[Cells + i] > '9')
            return false;
        puzzle.Clues[i] = (uint8_t)(text[i] - '0');
        values[i] = (uint8_t)(text[Cells + i] - '0');
        notes[i] = 0;
        for (int k = 0; k < 3; k++)
        {
            char digit = text[Cells * 2 + i * 3 + k];
            if ((digit < '0' || digit > '9') && (digit < 'A' || digit > 'F'))
                return false;
            notes[i] = (uint16_t)(notes[i] << 4 | (digit <= '9' ? digit - '0' : digit - 'A' + 10));
        }
        if ((puzzle.Clues[i] && values[i] != puzzle.Clues[i]) || (notes[i] & ~AllNumbers) || (values[i] && notes[i]))
            return false;
    }
    if (CountSolutions(puzzle.Clues, 2, puzzle.Answer) != 1)
        return false;
    Start(puzzle, (Level)head[1], (int)head[2]);
    memcpy(m_Now.Values, values, sizeof(values));
    memcpy(m_Now.Notes, notes, sizeof(notes));
    *milliseconds = head[3];
    *helped = head[4] != 0;
    return true;
}

}
