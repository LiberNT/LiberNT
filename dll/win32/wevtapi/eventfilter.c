/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     XPath subset that selects events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "eventdoc.h"
#include <sddl.h>

#define NDEBUG
#include <libernt/debug.h>

#define MAX_FILTER_NESTING 27
#define MAX_FILTER_DEPTH 26

typedef enum _TERM_KIND
{
    TermAnd,
    TermOr,
    TermPath,
    TermPosition,
    TermBand,
    TermTimeDiff
} TERM_KIND;

typedef enum _COMPARISON
{
    CompareNone,
    CompareEqual,
    CompareNotEqual,
    CompareLess,
    CompareLessOrEqual,
    CompareGreater,
    CompareGreaterOrEqual
} COMPARISON;

typedef struct _LITERAL
{
    PWSTR Text;
    ULONGLONG Number;
    BOOL IsNumber;
    BOOL Negative;
    BOOL Fraction;
} LITERAL, *PLITERAL;

typedef struct _TERM TERM, *PTERM;

typedef struct _STEP
{
    struct _STEP *Next;
    PWSTR Name;
    BOOL Attribute;
    PTERM Predicates;
} STEP, *PSTEP;

struct _TERM
{
    TERM_KIND Kind;
    COMPARISON Compare;
    ULONG Depth;
    LITERAL Literal;
    LITERAL Argument;
    PSTEP Steps;
    PTERM Left;
    PTERM Right;
    PTERM NextPredicate;
};

struct _EVENT_FILTER
{
    PTERM Term;
};

typedef struct _PARSER
{
    PCWSTR Start;
    PCWSTR Text;
    ULONG Nesting;
    BOOL TooDeep;
    DWORD Error;
} PARSER, *PPARSER;

static PTERM ParseOr(PPARSER Parser);
static BOOL IsNameChar(WCHAR Char, BOOL First);
static BOOL MatchTerm(const TERM *Term, const EVENT_NODE *Nodes, ULONG Position);

static PVOID
Allocate(PPARSER Parser, SIZE_T Size)
{
    PVOID Memory = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);

    if (Memory == NULL)
        Parser->Error = ERROR_OUTOFMEMORY;
    return Memory;
}

static VOID
FreeText(PWSTR Text)
{
    if (Text != NULL)
        HeapFree(GetProcessHeap(), 0, Text);
}

static VOID
FreeTerm(PTERM Term)
{
    PTERM Next;
    PSTEP Step;

    for (; Term != NULL; Term = Next)
    {
        Next = Term->NextPredicate;
        FreeTerm(Term->Left);
        FreeTerm(Term->Right);
        while ((Step = Term->Steps) != NULL)
        {
            Term->Steps = Step->Next;
            FreeTerm(Step->Predicates);
            FreeText(Step->Name);
            HeapFree(GetProcessHeap(), 0, Step);
        }
        FreeText(Term->Literal.Text);
        FreeText(Term->Argument.Text);
        HeapFree(GetProcessHeap(), 0, Term);
    }
}

static BOOL
FailWith(PPARSER Parser, DWORD Reason, LONG Position)
{
    if (Parser->Error == ERROR_SUCCESS)
    {
        Parser->Error = ERROR_EVT_INVALID_QUERY;
        SetQueryStatus(Reason, Position);
    }
    return FALSE;
}

static ULONG
AddDepth(PPARSER Parser, ULONG Depth)
{
    if (Depth >= MAX_FILTER_DEPTH)
        Parser->TooDeep = TRUE;
    return min(Depth, MAX_FILTER_DEPTH) + 1;
}

static BOOL
FollowsOperand(const PARSER *Parser)
{
    PCWSTR Text = Parser->Text;

    while (Text != Parser->Start && wcschr(L" \t\r\n", Text[-1]) != NULL)
        Text--;
    return Text != Parser->Start && (IsNameChar(Text[-1], FALSE) || wcschr(L"])*'\"", Text[-1]) != NULL);
}

static BOOL
Fail(PPARSER Parser)
{
    static const WCHAR Known[] = L"()[]=<>!*/@,.|+-$:'\"";
    const WCHAR Char = *Parser->Text;
    LONG Position = Parser->Text - Parser->Start;

    if (Char != UNICODE_NULL && (IsNameChar(Char, FALSE) || wcschr(Known, Char) != NULL || FollowsOperand(Parser)))
        Position++;
    return FailWith(Parser, ERROR_EVT_FILTER_PARSEERR, Position);
}

static VOID
SkipSpace(PPARSER Parser)
{
    while (*Parser->Text == L' ' || *Parser->Text == L'\t' || *Parser->Text == L'\r' || *Parser->Text == L'\n')
        Parser->Text++;
}

static BOOL
Accept(PPARSER Parser, WCHAR Char)
{
    SkipSpace(Parser);
    if (*Parser->Text != Char)
        return FALSE;
    Parser->Text++;
    return TRUE;
}

static BOOL
IsNameChar(WCHAR Char, BOOL First)
{
    WORD Type;

    if (Char >= 0x80)
        return GetStringTypeW(CT_CTYPE1, &Char, 1, &Type) && (Type & (C1_ALPHA | C1_DIGIT));
    if ((Char >= L'a' && Char <= L'z') || (Char >= L'A' && Char <= L'Z') || Char == L'_')
        return TRUE;
    return !First && ((Char >= L'0' && Char <= L'9') || Char == L'-' || Char == L'.' || Char == L':');
}

static ULONG
MeasureName(PCWSTR Text)
{
    ULONG Length = 0;

    while (IsNameChar(Text[Length], Length == 0))
        Length++;
    return Length;
}

static BOOL
AcceptWord(PPARSER Parser, PCWSTR Word)
{
    const ULONG Length = wcslen(Word);

    SkipSpace(Parser);
    if (MeasureName(Parser->Text) != Length || wcsncmp(Parser->Text, Word, Length) != 0)
        return FALSE;
    Parser->Text += Length;
    return TRUE;
}

static PWSTR
CopyText(PPARSER Parser, PCWSTR Text, ULONG Length)
{
    PWSTR Copy = Allocate(Parser, (Length + 1) * sizeof(WCHAR));

    if (Copy != NULL)
        CopyMemory(Copy, Text, Length * sizeof(WCHAR));
    return Copy;
}

static BOOL
ReadDigits(PCWSTR *Text, ULONG Base, PULONGLONG Value)
{
    ULONG Digit;
    PCWSTR Start = *Text;

    for (*Value = 0; ; (*Text)++)
    {
        if (**Text >= L'0' && **Text <= L'9')
            Digit = **Text - L'0';
        else if (Base == 16 && **Text >= L'a' && **Text <= L'f')
            Digit = **Text - L'a' + 10;
        else if (Base == 16 && **Text >= L'A' && **Text <= L'F')
            Digit = **Text - L'A' + 10;
        else
            return *Text != Start;
        if (*Value > (MAXULONGLONG - Digit) / Base)
            return FALSE;
        *Value = *Value * Base + Digit;
    }
}

static BOOL
ReadNumber(PCWSTR *Text, PLITERAL Literal)
{
    Literal->Negative = **Text == L'-';
    if (Literal->Negative)
        (*Text)++;
    if (!ReadDigits(Text, 10, &Literal->Number))
        return FALSE;
    if (**Text == L'.')
    {
        for ((*Text)++; **Text >= L'0' && **Text <= L'9'; (*Text)++)
            Literal->Fraction = Literal->Fraction || **Text != L'0';
    }
    Literal->IsNumber = TRUE;
    return TRUE;
}

static BOOL
ParseLiteral(PPARSER Parser, PLITERAL Literal)
{
    WCHAR Quote;
    PCWSTR End;

    SkipSpace(Parser);
    Quote = *Parser->Text;
    if (Quote == L'\'' || Quote == L'"')
    {
        End = wcschr(Parser->Text + 1, Quote);
        if (End == NULL)
        {
            Parser->Text += wcslen(Parser->Text);
            return Fail(Parser);
        }
        Literal->Text = CopyText(Parser, Parser->Text + 1, End - Parser->Text - 1);
        Parser->Text = End + 1;
        return Literal->Text != NULL;
    }
    if (IsNameChar(Quote, TRUE))
        return FailWith(Parser, ERROR_EVT_FILTER_INVARG, 0);
    End = Parser->Text;
    if (!ReadNumber(&Parser->Text, Literal))
    {
        if (Literal->Number != 0 || *End == L'0')
            return FailWith(Parser, ERROR_EVT_FILTER_UNSUPPORTEDOP, 0);
        return Fail(Parser);
    }
    if (IsNameChar(*Parser->Text, FALSE))
        return Fail(Parser);
    return TRUE;
}

static BOOL
ParseComparison(PPARSER Parser, PTERM Term)
{
    SkipSpace(Parser);
    if (Accept(Parser, L'='))
        Term->Compare = CompareEqual;
    else if (Accept(Parser, L'!'))
    {
        if (*Parser->Text++ != L'=')
        {
            Parser->Text -= 2;
            return Fail(Parser);
        }
        Term->Compare = CompareNotEqual;
    }
    else if (Accept(Parser, L'<'))
    {
        Term->Compare = *Parser->Text == L'=' ? CompareLessOrEqual : CompareLess;
        Parser->Text += *Parser->Text == L'=';
    }
    else if (Accept(Parser, L'>'))
    {
        Term->Compare = *Parser->Text == L'=' ? CompareGreaterOrEqual : CompareGreater;
        Parser->Text += *Parser->Text == L'=';
    }
    else
        return TRUE;
    Term->Depth = AddDepth(Parser, Term->Depth);
    return ParseLiteral(Parser, &Term->Literal);
}

static BOOL
ParsePredicates(PPARSER Parser, PSTEP Step, PULONG Depth)
{
    PTERM *Tail = &Step->Predicates;

    while (Accept(Parser, L'['))
    {
        SkipSpace(Parser);
        if (*Parser->Text >= L'0' && *Parser->Text <= L'9')
        {
            *Tail = Allocate(Parser, sizeof(**Tail));
            if (*Tail == NULL)
                return FALSE;
            (*Tail)->Kind = TermPosition;
            (*Tail)->Compare = CompareEqual;
            (*Tail)->Depth = 1;
            if (!ParseLiteral(Parser, &(*Tail)->Literal))
                return FALSE;
        }
        else
        {
            *Tail = ParseOr(Parser);
            if (*Tail == NULL)
                return FALSE;
        }
        *Depth = AddDepth(Parser, max(*Depth, (*Tail)->Depth));
        Tail = &(*Tail)->NextPredicate;
        if (!Accept(Parser, L']'))
            return Fail(Parser);
    }
    return TRUE;
}

static BOOL
ParseSteps(PPARSER Parser, PSTEP *Steps, PULONG Depth)
{
    ULONG Length;
    PSTEP Step;

    *Depth = 0;
    do
    {
        SkipSpace(Parser);
        if (*Parser->Text == L'.' || (*Parser->Text == L'/' && Parser->Text[1] != UNICODE_NULL))
            return FailWith(Parser, ERROR_EVT_FILTER_UNSUPPORTEDOP, 0);
        Step = Allocate(Parser, sizeof(*Step));
        if (Step == NULL)
            return FALSE;
        *Steps = Step;
        Steps = &Step->Next;
        *Depth = AddDepth(Parser, *Depth);
        Step->Attribute = Accept(Parser, L'@');
        if (*Parser->Text == L'*')
            Parser->Text++;
        else
        {
            Length = MeasureName(Parser->Text);
            if (Length == 0)
                return Fail(Parser);
            Step->Name = CopyText(Parser, Parser->Text, Length);
            if (Step->Name == NULL)
                return FALSE;
            Parser->Text += Length;
        }
        if (!ParsePredicates(Parser, Step, Depth))
            return FALSE;
        SkipSpace(Parser);
        if (Step->Attribute && *Parser->Text == L'/')
            return Fail(Parser);
    } while (Accept(Parser, L'/'));
    return TRUE;
}

static BOOL
IsUnsupportedFunction(PPARSER Parser)
{
    static const PCWSTR Names[] =
    {
        L"boolean", L"ceiling", L"comment", L"concat", L"contains", L"count", L"floor", L"id", L"lang", L"last",
        L"local-name", L"name", L"namespace-uri", L"node", L"normalize-space", L"not", L"number",
        L"processing-instruction", L"round", L"starts-with", L"string", L"string-length", L"substring",
        L"substring-after", L"substring-before", L"sum", L"text", L"translate"
    };
    const ULONG Length = MeasureName(Parser->Text);
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        if (wcslen(Names[i]) == Length && wcsncmp(Names[i], Parser->Text, Length) == 0)
            return TRUE;
    }
    return FALSE;
}

static BOOL
ParseFunction(PPARSER Parser, PTERM Term)
{
    if (AcceptWord(Parser, L"position"))
        Term->Kind = TermPosition;
    else if (AcceptWord(Parser, L"band") || AcceptWord(Parser, L"Band"))
        Term->Kind = TermBand;
    else if (AcceptWord(Parser, L"timediff"))
        Term->Kind = TermTimeDiff;
    else if (IsUnsupportedFunction(Parser))
        return FailWith(Parser, ERROR_EVT_FILTER_UNSUPPORTEDOP, 0);
    else
        return Fail(Parser);

    if (!Accept(Parser, L'('))
        return Fail(Parser);
    if (Term->Kind != TermPosition && !ParseSteps(Parser, &Term->Steps, &Term->Depth))
        return FALSE;
    Term->Depth = AddDepth(Parser, Term->Depth);
    if (Accept(Parser, L','))
    {
        if (Term->Kind == TermPosition || !ParseLiteral(Parser, &Term->Argument))
            return Fail(Parser);
    }
    else if (Term->Kind == TermBand)
        return *Parser->Text == L')' ? FailWith(Parser, ERROR_EVT_FILTER_INVARG, 0) : Fail(Parser);
    if (!Accept(Parser, L')') || !ParseComparison(Parser, Term))
        return Fail(Parser);
    if (Term->Kind != TermBand && Term->Compare == CompareNone)
        return Fail(Parser);
    return TRUE;
}

static BOOL
IsFunction(PPARSER Parser)
{
    PCWSTR Text;
    ULONG Length;

    SkipSpace(Parser);
    Length = MeasureName(Parser->Text);
    if (Length == 0)
        return FALSE;
    for (Text = Parser->Text + Length; *Text == L' '; Text++)
        ;
    return *Text == L'(';
}

static PTERM
ParsePrimary(PPARSER Parser)
{
    BOOL Parsed;
    PTERM Term;

    if (Accept(Parser, L'('))
    {
        Term = ParseOr(Parser);
        if (Term != NULL && !Accept(Parser, L')'))
        {
            Fail(Parser);
            FreeTerm(Term);
            return NULL;
        }
        return Term;
    }

    Term = Allocate(Parser, sizeof(*Term));
    if (Term == NULL)
        return NULL;
    if (IsFunction(Parser))
        Parsed = ParseFunction(Parser, Term);
    else
    {
        Term->Kind = TermPath;
        Parsed = ParseSteps(Parser, &Term->Steps, &Term->Depth) && ParseComparison(Parser, Term);
    }
    if (!Parsed)
    {
        ASSERT(Parser->Error != ERROR_SUCCESS);
        FreeTerm(Term);
        return NULL;
    }
    return Term;
}

static PTERM
ParseList(PPARSER Parser, TERM_KIND Kind)
{
    PTERM Left, Term;

    Left = Kind == TermOr ? ParseList(Parser, TermAnd) : ParsePrimary(Parser);
    while (Left != NULL && AcceptWord(Parser, Kind == TermOr ? L"or" : L"and"))
    {
        Term = Allocate(Parser, sizeof(*Term));
        if (Term == NULL)
        {
            FreeTerm(Left);
            return NULL;
        }
        Term->Kind = Kind;
        Term->Left = Left;
        Term->Right = Kind == TermOr ? ParseList(Parser, TermAnd) : ParsePrimary(Parser);
        if (Term->Right == NULL)
        {
            FreeTerm(Term);
            return NULL;
        }
        Term->Depth = AddDepth(Parser, max(Left->Depth, Term->Right->Depth));
        if (Term->Depth <= MAX_FILTER_DEPTH)
        {
            Left = Term;
            continue;
        }
        ASSERT(Parser->TooDeep);
        Left = Term->Right;
        Term->Right = NULL;
        FreeTerm(Term);
    }
    return Left;
}

static PTERM
ParseOr(PPARSER Parser)
{
    PTERM Term;

    if (Parser->Nesting == MAX_FILTER_NESTING)
    {
        FailWith(Parser, ERROR_EVT_FILTER_PARSEERR, -1);
        return NULL;
    }
    Parser->Nesting++;
    Term = ParseList(Parser, TermOr);
    Parser->Nesting--;
    ASSERT((Term != NULL) == (Parser->Error == ERROR_SUCCESS));
    return Term;
}

DWORD
CompileEventFilter(
    _In_ PCWSTR Text,
    _Outptr_ PEVENT_FILTER *Filter)
{
    PARSER Parser = { Text, Text, 0, FALSE, ERROR_SUCCESS };
    PEVENT_FILTER New;

    ASSERT(Text != NULL);

    *Filter = NULL;
    SkipSpace(&Parser);
    if (*Parser.Text == UNICODE_NULL)
        return ERROR_EVT_INVALID_QUERY;
    New = Allocate(&Parser, sizeof(*New));
    if (New == NULL)
        return ERROR_OUTOFMEMORY;
    New->Term = ParseOr(&Parser);
    SkipSpace(&Parser);
    if (New->Term != NULL && *Parser.Text != UNICODE_NULL)
    {
        if (wcschr(L"]),", *Parser.Text) != NULL)
            FailWith(&Parser, ERROR_EVT_FILTER_PARSEERR, -1);
        else
            Fail(&Parser);
    }
    if (Parser.TooDeep)
        FailWith(&Parser, ERROR_EVT_FILTER_UNSUPPORTEDOP, 0);
    if (Parser.Error != ERROR_SUCCESS)
    {
        FreeEventFilter(New);
        return Parser.Error;
    }
    ASSERT(Parser.Nesting == 0);
    ASSERT(New->Term->Depth <= MAX_FILTER_DEPTH);
    *Filter = New;
    return ERROR_SUCCESS;
}

VOID
FreeEventFilter(
    _In_opt_ PEVENT_FILTER Filter)
{
    if (Filter == NULL)
        return;
    FreeTerm(Filter->Term);
    HeapFree(GetProcessHeap(), 0, Filter);
}

static BOOL
CompareOrder(COMPARISON Compare, INT Order)
{
    switch (Compare)
    {
        case CompareEqual:
            return Order == 0;
        case CompareNotEqual:
            return Order != 0;
        case CompareLess:
            return Order < 0;
        case CompareLessOrEqual:
            return Order <= 0;
        case CompareGreater:
            return Order > 0;
        case CompareGreaterOrEqual:
            return Order >= 0;
        default:
            ASSERT(FALSE);
            return FALSE;
    }
}

static BOOL
TextToNumber(PCWSTR Text, PLITERAL Number)
{
    ZeroMemory(Number, sizeof(*Number));
    if (Text[0] == L'0' && (Text[1] == L'x' || Text[1] == L'X'))
    {
        Text += 2;
        if (!ReadDigits(&Text, 16, &Number->Number))
            return FALSE;
        Number->IsNumber = TRUE;
    }
    else if (!ReadNumber(&Text, Number))
        return FALSE;
    return *Text == UNICODE_NULL;
}

static BOOL
LiteralToNumber(const LITERAL *Literal, PLITERAL Number)
{
    if (Literal->IsNumber)
    {
        *Number = *Literal;
        return TRUE;
    }
    return TextToNumber(Literal->Text, Number);
}

static BOOL
CompareNumber(COMPARISON Compare, BOOL Negative, ULONGLONG Magnitude, const LITERAL *Literal)
{
    LITERAL Number;
    INT Order;

    if (!LiteralToNumber(Literal, &Number))
        return FALSE;
    Negative = Negative && Magnitude != 0;
    Number.Negative = Number.Negative && (Number.Number != 0 || Number.Fraction);
    if (Negative != Number.Negative)
        Order = Negative ? -1 : 1;
    else
    {
        Order = Magnitude < Number.Number ? -1 : Magnitude > Number.Number ? 1 : Number.Fraction ? -1 : 0;
        if (Negative)
            Order = -Order;
    }
    return CompareOrder(Compare, Order);
}

static BOOL
ReadField(PCWSTR *Text, ULONG Length, WCHAR End, PWORD Value)
{
    ULONG i;

    for (*Value = 0, i = 0; i < Length; i++, (*Text)++)
    {
        if (**Text < L'0' || **Text > L'9')
            return FALSE;
        *Value = *Value * 10 + (**Text - L'0');
    }
    if (End == UNICODE_NULL)
        return TRUE;
    if (**Text != End)
        return FALSE;
    (*Text)++;
    return TRUE;
}

static BOOL
TextToTime(PCWSTR Text, PULONGLONG Time)
{
    ULONG Unit = 1000000, Fraction = 0;
    SYSTEMTIME Fields = { 0 };
    FILETIME FileTime;

    if (!ReadField(&Text, 4, L'-', &Fields.wYear) || !ReadField(&Text, 2, L'-', &Fields.wMonth) ||
        !ReadField(&Text, 2, L'T', &Fields.wDay) || !ReadField(&Text, 2, L':', &Fields.wHour) ||
        !ReadField(&Text, 2, L':', &Fields.wMinute) || !ReadField(&Text, 2, UNICODE_NULL, &Fields.wSecond))
        return FALSE;
    if (*Text == L'.')
    {
        for (Text++; *Text >= L'0' && *Text <= L'9'; Text++, Unit /= 10)
            Fraction += (*Text - L'0') * Unit;
    }
    if (*Text == L'Z')
        Text++;
    if (*Text != UNICODE_NULL || !SystemTimeToFileTime(&Fields, &FileTime))
        return FALSE;
    *Time = (((ULONGLONG)FileTime.dwHighDateTime << 32) | FileTime.dwLowDateTime) + Fraction;
    return TRUE;
}

static BOOL
CompareSid(COMPARISON Compare, PSID Sid, PCWSTR Text)
{
    BOOL Result;
    PWSTR String;

    if (!ConvertSidToStringSidW(Sid, &String))
        return FALSE;
    Result = CompareOrder(Compare, _wcsicmp(String, Text));
    LocalFree(String);
    return Result;
}

static BOOL
CompareBinary(COMPARISON Compare, const EVT_VARIANT *Value, PCWSTR Text)
{
    static const WCHAR Digits[] = L"0123456789ABCDEF";
    BOOL Equal = wcslen(Text) == (SIZE_T)Value->Count * 2;
    DWORD i;

    for (i = 0; Equal && i < Value->Count; i++)
    {
        Equal = towupper(Text[i * 2]) == Digits[Value->BinaryVal[i] >> 4] &&
                towupper(Text[i * 2 + 1]) == Digits[Value->BinaryVal[i] & 15];
    }
    return CompareOrder(Compare, Equal ? 0 : 1);
}

static BOOL
VariantToNumber(const EVT_VARIANT *Value, PULONGLONG Number)
{
    switch (Value->Type)
    {
        case EvtVarTypeByte:
            *Number = Value->ByteVal;
            return TRUE;
        case EvtVarTypeUInt16:
            *Number = Value->UInt16Val;
            return TRUE;
        case EvtVarTypeUInt32:
            *Number = Value->UInt32Val;
            return TRUE;
        case EvtVarTypeUInt64:
        case EvtVarTypeHexInt64:
            *Number = Value->UInt64Val;
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL
CompareValue(COMPARISON Compare, const EVT_VARIANT *Value, const LITERAL *Literal)
{
    const BOOL Equality = Compare == CompareEqual || Compare == CompareNotEqual;
    ULONGLONG Number;
    LITERAL Text;

    if (VariantToNumber(Value, &Number))
        return CompareNumber(Compare, FALSE, Number, Literal);
    if (Value->Type == EvtVarTypeString && Literal->IsNumber)
    {
        return TextToNumber(Value->StringVal, &Text) && !Text.Fraction &&
               CompareNumber(Compare, Text.Negative, Text.Number, Literal);
    }
    if (Literal->IsNumber)
        return FALSE;
    if (Value->Type == EvtVarTypeFileTime)
    {
        if (!TextToTime(Literal->Text, &Number))
            return FALSE;
        return CompareOrder(Compare, Value->FileTimeVal < Number ? -1 : Value->FileTimeVal > Number);
    }
    /* FIXME: Windows 11 also orders text, by a rule that is not known */
    if (!Equality)
        return FALSE;
    if (Value->Type == EvtVarTypeString)
        return CompareOrder(Compare, _wcsicmp(Value->StringVal, Literal->Text));
    if (Value->Type == EvtVarTypeSid)
        return CompareSid(Compare, Value->SidVal, Literal->Text);
    if (Value->Type == EvtVarTypeBinary)
        return CompareBinary(Compare, Value, Literal->Text);
    ASSERT(Value->Type == EvtVarTypeNull);
    return FALSE;
}

static BOOL
CompareMask(const TERM *Term, const EVT_VARIANT *Value)
{
    ULONGLONG Number;
    LITERAL Mask;

    if (!VariantToNumber(Value, &Number) || !LiteralToNumber(&Term->Argument, &Mask) || Mask.Negative || Mask.Fraction)
        return FALSE;
    Number &= Mask.Number;
    if (Term->Compare == CompareNone)
        return Number != 0;
    return CompareNumber(Term->Compare, FALSE, Number, &Term->Literal);
}

static BOOL
CompareAge(const TERM *Term, const EVT_VARIANT *Value)
{
    ULONGLONG Until;
    FILETIME Now;
    BOOL Negative;

    if (Value->Type != EvtVarTypeFileTime)
        return FALSE;
    if (Term->Argument.Text != NULL)
    {
        if (!TextToTime(Term->Argument.Text, &Until))
            return FALSE;
    }
    else
    {
        GetSystemTimeAsFileTime(&Now);
        Until = ((ULONGLONG)Now.dwHighDateTime << 32) | Now.dwLowDateTime;
    }
    Negative = Until < Value->FileTimeVal;
    return CompareNumber(Term->Compare, Negative,
                         (Negative ? Value->FileTimeVal - Until : Until - Value->FileTimeVal) / 10000, &Term->Literal);
}

static BOOL
MatchValue(const TERM *Term, const EVENT_NODE *Node)
{
    switch (Term->Kind)
    {
        case TermPath:
            return Term->Compare == CompareNone || CompareValue(Term->Compare, &Node->Value, &Term->Literal);
        case TermBand:
            return CompareMask(Term, &Node->Value);
        case TermTimeDiff:
            return CompareAge(Term, &Node->Value);
        default:
            ASSERT(FALSE);
            return FALSE;
    }
}

static BOOL
MatchStep(const STEP *Step, const EVENT_NODE *Node, PULONG Position)
{
    const TERM *Predicate;

    if (Node->Attribute != Step->Attribute || (Step->Name != NULL && wcscmp(Node->Name, Step->Name) != 0))
        return FALSE;
    ++*Position;
    for (Predicate = Step->Predicates; Predicate != NULL; Predicate = Predicate->NextPredicate)
    {
        if (!MatchTerm(Predicate, Node->Child, *Position))
            return FALSE;
    }
    return TRUE;
}

static BOOL
MatchSteps(const TERM *Term, const STEP *Step, const EVENT_NODE *Nodes)
{
    ULONG Position = 0;

    ASSERT(Step != NULL);

    for (; Nodes != NULL; Nodes = Nodes->Next)
    {
        if (!MatchStep(Step, Nodes, &Position))
            continue;
        if (Step->Next != NULL ? MatchSteps(Term, Step->Next, Nodes->Child) : MatchValue(Term, Nodes))
            return TRUE;
    }
    return FALSE;
}

static BOOL
MatchTerm(const TERM *Term, const EVENT_NODE *Nodes, ULONG Position)
{
    switch (Term->Kind)
    {
        case TermAnd:
            return MatchTerm(Term->Left, Nodes, Position) && MatchTerm(Term->Right, Nodes, Position);
        case TermOr:
            return MatchTerm(Term->Left, Nodes, Position) || MatchTerm(Term->Right, Nodes, Position);
        case TermPosition:
            return CompareNumber(Term->Compare, FALSE, Position, &Term->Literal);
        default:
            return MatchSteps(Term, Term->Steps, Nodes);
    }
}

BOOL
MatchEventFilter(
    _In_ const EVENT_FILTER *Filter,
    _In_ const EVENT_DOCUMENT *Document)
{
    ASSERT(Filter->Term != NULL);

    return MatchTerm(Filter->Term, Document->Root, 0);
}

DWORD
CompileEventPath(
    _In_ PCWSTR Text,
    _Outptr_ PEVENT_FILTER *Path)
{
    const TERM *Predicate;
    const STEP *Step;
    BOOL Valid;
    DWORD Error;

    if (*Text == UNICODE_NULL)
        return ERROR_INVALID_PARAMETER;
    Error = CompileEventFilter(*Text == L'/' ? Text + 1 : Text, Path);
    if (Error != ERROR_SUCCESS)
        return Error;
    Valid = (*Path)->Term->Kind == TermPath && (*Path)->Term->Compare == CompareNone;
    for (Step = Valid ? (*Path)->Term->Steps : NULL; Step != NULL; Step = Step->Next)
    {
        for (Predicate = Step->Predicates; Predicate != NULL; Predicate = Predicate->NextPredicate)
        {
            Valid = Valid && Predicate->Kind == TermPath && Predicate->Compare == CompareEqual &&
                    Predicate->Steps->Attribute && Predicate->Literal.Text != NULL;
        }
    }
    if (Valid)
        return ERROR_SUCCESS;
    FreeEventFilter(*Path);
    *Path = NULL;
    return ERROR_EVT_INVALID_QUERY;
}

static DWORD
SelectSteps(const STEP *Step, const EVENT_NODE *Node, const EVENT_NODE **Nodes)
{
    ULONG Position = 0;
    DWORD Count = 0;

    for (; Node != NULL; Node = Node->Next)
    {
        if (!MatchStep(Step, Node, &Position))
            continue;
        if (Step->Next != NULL)
            Count += SelectSteps(Step->Next, Node->Child, Nodes + Count);
        else
            Nodes[Count++] = Node;
    }
    return Count;
}

DWORD
SelectEventNodes(
    _In_ const EVENT_FILTER *Path,
    _In_ const EVENT_DOCUMENT *Document,
    _Out_writes_to_(Document->Count, return) const EVENT_NODE **Nodes)
{
    DWORD Count = SelectSteps(Path->Term->Steps, Document->Root, Nodes);

    ASSERT(Count <= Document->Count);
    return Count;
}
