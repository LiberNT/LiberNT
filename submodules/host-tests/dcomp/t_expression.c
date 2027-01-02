/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The operators, functions, names and errors of composition expressions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include "expression.c"

static unsigned Checks, Failures;

static BOOL Resolve(void *Context, const WCHAR *Name, UINT Length, struct value *Value, UINT *Used)
{
    static const struct { const char *Name; struct value Value; } Names[] =
    {
        { "ps.size", { VALUE_VECTOR2, { 200, 80 } } },
        { "ps.progress", { VALUE_SCALAR, { 0.25f } } },
        { "ps.step", { VALUE_SCALAR, { 40 } } },
        { "ps.corner", { VALUE_VECTOR2, { 150, 6 } } },
        { "v3", { VALUE_VECTOR3, { 1, 2, 3 } } },
        { "v4", { VALUE_VECTOR4, { 1, 2, 3, 4 } } },
        { "zero", { VALUE_SCALAR, { 0 } } },
        { "this.startingvalue", { VALUE_SCALAR, { 47 } } },
        { "red", { VALUE_COLOR, { 255, 255, 0, 0 } } },
        { "blue", { VALUE_COLOR, { 255, 0, 0, 255 } } },
    };
    UINT i;

    (void)Context;
    for (i = 0; i < ARRAYSIZE(Names); ++i)
    {
        const UINT Size = (UINT)strlen(Names[i].Name);

        if (Length < Size || (Length > Size && Name[Size] != '.' && Name[Size] != ' ') || !is_name(Name, Size, Names[i].Name))
            continue;
        *Value = Names[i].Value;
        *Used = Size;
        return TRUE;
    }
    return FALSE;
}

static UINT Length(const WCHAR *Text)
{
    UINT Count = 0;

    while (Text[Count])
        ++Count;
    return Count;
}

/* 0: evaluated, 1: did not parse, 2: did not evaluate */
static int Run(const WCHAR *Text, struct value *Value)
{
    struct expression *Expression;
    BOOL Done;

    if (expression_create(Text, Length(Text), &Expression) != S_OK)
        return 1;
    Done = expression_evaluate(Expression, Resolve, NULL, Value);
    expression_release(Expression);
    return Done ? 0 : 2;
}

static void Print(const WCHAR *Text)
{
    for (; *Text; ++Text)
        putchar(*Text);
}

static void Expect(int Line, const WCHAR *Text, enum value_type Type, const FLOAT *Cells)
{
    struct value Value = { 0 };
    int Result = Run(Text, &Value);
    BOOL Good = Result == 0 && Value.type == Type;
    UINT i;

    for (i = 0; Good && i < value_components[Type]; ++i)
        Good = fabsf(Value.v[i] - Cells[i]) <= 0.0005f * max(1.0f, fabsf(Cells[i]));
    ++Checks;
    if (Good)
        return;
    ++Failures;
    printf("%d: ", Line);
    Print(Text);
    printf(": result %d, type %d, {%g %g %g %g}\n", Result, Value.type, Value.v[0], Value.v[1], Value.v[2], Value.v[3]);
}

static void Reject(int Line, const WCHAR *Text, int Expected)
{
    struct value Value;
    int Result = Run(Text, &Value);

    ++Checks;
    if (Result == Expected)
        return;
    ++Failures;
    printf("%d: ", Line);
    Print(Text);
    printf(": result %d, not %d\n", Result, Expected);
}

static void Undefined(int Line, const WCHAR *Text)
{
    struct value Value = { 0 };
    int Result = Run(Text, &Value);

    ++Checks;
    if (!Result && isnan(Value.v[0]))
        return;
    ++Failures;
    printf("%d: ", Line);
    Print(Text);
    printf(": result %d, %g\n", Result, Value.v[0]);
}

#define IS(Text, Type, ...) Expect(__LINE__, L##Text, VALUE_##Type, (const FLOAT[]){ __VA_ARGS__ })
#define SCALAR(Text, Number) IS(Text, SCALAR, Number)
#define UNPARSED(Text) Reject(__LINE__, L##Text, 1)
#define UNDEFINED(Text) Undefined(__LINE__, L##Text)
#define UNTYPED(Text) Reject(__LINE__, L##Text, 2)

static void TestOperators(void)
{
    SCALAR("1 + 2 * 3", 7);
    SCALAR("(1 + 2) * 3", 9);
    SCALAR("10 - 4 - 3", 3);
    SCALAR("16 / 4 / 2", 2);
    SCALAR("-2 * -3", 6);
    SCALAR("150 + .5 - 1.f", 149.5f);
    SCALAR("7 % 4", 3);
    SCALAR("-7 % 4", -3);
    SCALAR("1 < 2 ? 5 : 6", 5);
    SCALAR("1 >= 2 ? 5 : 2 == 2 ? 7 : 8", 7);
    SCALAR("true || false && false ? 1 : 0", 0);
    SCALAR("!(1 != 1) && 2 <= 2 ? 1 : 0", 1);
    IS("1 > 2", BOOLEAN, 0);
    IS("Vector2(1, 2) == Vector2(1, 2)", BOOLEAN, 1);
    IS("Vector2(1, 2) + Vector2(3, 5)", VECTOR2, 4, 7);
    IS("Vector2(1, 2) * 3", VECTOR2, 3, 6);
    IS("3 * Vector2(1, 2)", VECTOR2, 3, 6);
    SCALAR("2.5 - -(-1)", 1.5f);
    SCALAR("false && true || true ? 1 : 0", 1);
    UNTYPED("Vector2(8, 6) / 2");
    UNTYPED("Vector2(8, 6) % Vector2(3, 4)");
    UNTYPED("red + blue");
    UNTYPED("-red");
    UNTYPED("Quaternion(0, 0, 0, 1) + Quaternion(0, 0, 0, 1)");
    UNTYPED("true ? 1 : Vector2(1, 2)");
    UNTYPED("true ? 1 : missing");
    UNTYPED("true || 1");
    UNTYPED("false && 1");
    UNPARSED("1e2");
    UNPARSED("+1");
    UNPARSED("1 + + 2");
    UNPARSED("!!true");
    UNTYPED("1 < 2 < 3");
    IS("Vector2(8, 6) / Vector2(2, 3)", VECTOR2, 4, 2);
    IS("-v3", VECTOR3, -1, -2, -3);
    IS("Matrix3x2.CreateTranslation(Vector2(3, 4)) * Matrix3x2.CreateScale(Vector2(2, 5))", MATRIX3X2, 2, 0, 0, 5, 6, 20);
    IS("Matrix4x4.CreateFromTranslation(Vector3(1, 2, 3)) * Matrix4x4.CreateFromScale(Vector3(2, 2, 2))", MATRIX4X4,
       2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 2, 4, 6, 1);
}

static void TestNames(void)
{
    SCALAR("PS.size.x / 2", 100);
    SCALAR("ps.SIZE.Y", 80);
    IS("v4.wzyx", VECTOR4, 4, 3, 2, 1);
    IS("v3.xxy", VECTOR3, 1, 1, 2);
    SCALAR("(v3 * 2).z", 6);
    SCALAR("Vector3(4, 5, 6).y", 5);
    SCALAR("Matrix3x2.CreateTranslation(Vector2(3, 4))._32", 4);
    SCALAR("Pi", 3.14159265f);
    IS("Matrix3x2(1, 2, 3, 4, 5, 6)._11_32", VECTOR2, 1, 6);
    IS("Matrix3x2(1, 2, 3, 4, 5, 6)._11_12_", VECTOR2, 1, 2);
    UNTYPED("Matrix3x2(1, 2, 3, 4, 5, 6)._11_12_21_22_31");
    UNTYPED("v3.xy.yx");
    UNTYPED("Quaternion(0, 0, 0, 1).x");
    UNPARSED("v3. x");
    SCALAR("v3 .x", 1);
    SCALAR("Pi.a.b", 3.14159265f);
    UNPARSED("this .Target.size");
    UNPARSED("this.Target .size");
    UNPARSED("Matrix3x2 .CreateScale(1)");
    UNTYPED("v3.w");
    UNTYPED("ps.missing");
    UNTYPED("missing");
    UNTYPED("Matrix3x2.CreateRotation(1)._33");
}

static void TestFunctions(void)
{
    SCALAR("Abs(-3)", 3);
    IS("Abs(Vector2(-1, 2))", VECTOR2, 1, 2);
    SCALAR("Clamp(5, 1, 3)", 3);
    SCALAR("Ceil(1.2) + Floor(-1.2) + Round(1.6)", 2);
    SCALAR("Mod(7, 4)", 3);
    SCALAR("Pow(2, 5) + Sqrt(9) + Square(3)", 44);
    SCALAR("Log10(1000) + Ln(1)", 3);
    SCALAR("Sin(ToRadians(30)) + Cos(0) + Tan(0)", 1.5f);
    SCALAR("ToDegrees(ASin(1)) + ToDegrees(ACos(1)) + ToDegrees(ATan(1))", 135);
    SCALAR("Length(Vector2(3, 4)) + LengthSquared(Vector2(3, 4))", 30);
    SCALAR("Distance(Vector2(1, 1), Vector2(4, 5)) + DistanceSquared(Vector2(1, 1), Vector2(4, 5))", 30);
    SCALAR("Round(0.5) + Round(2.5) * 10 + Round(-1.5) * 100", -180);
    SCALAR("Length(-30) + LengthSquared(-5) + Distance(10, 40) + DistanceSquared(10, 5)", 110);
    SCALAR("Lerp(10, 20, 1.5) + Lerp(10, 20, -1)", 30);
    SCALAR("Vector2.Dot(Vector2(1, 2), Vector2(3, 4))", 11);
    SCALAR("Abs(-1,)", 1);
    IS("Vector3.Cross(Vector3(1, 0, 0), Vector3(0, 1, 0))", VECTOR3, 0, 0, 1);
    IS("Normalize(Vector2(0, 0))", VECTOR2, 0, 0);
    IS("Matrix3x2.CreateScale(2, Vector2(10, 20))", MATRIX3X2, 2, 0, 0, 2, -10, -20);
    IS("Transform(Vector4(0, 1, 0, 1), Matrix4x4.CreateRotationX(Pi / 2))", VECTOR4, 0, 0, 1, 1);
    IS("Transform(Vector4(1, 0, 0, 1), Matrix4x4.CreateFromQuaternion(Quaternion.CreateFromAxisAngle(Vector3(0, 0, 1), Pi / 2)))",
       VECTOR4, 0, 1, 0, 1);
    IS("Quaternion.CreateFromRotationMatrix(Matrix4x4.CreateFromAxisAngle(Vector3(0, 0, 1), Pi / 2))", QUATERNION,
       0, 0, 0.70711f, 0.70711f);
    IS("Quaternion.CreateFromYawPitchRoll(0, 0, Pi / 2)", QUATERNION, 0, 0, 0.70711f, 0.70711f);
    UNDEFINED("1 / 0");
    UNDEFINED("Quaternion(0, 0, 1, 1) / Quaternion(0, 0, 1, 1)");
    UNDEFINED("Quaternion(0, 0, 1, 1) * 2");
    UNDEFINED("2 * Quaternion(0, 0, 1, 1)");
    UNDEFINED("true || 1 / 0 > 1");
    IS("ColorRgb(255, 300, -5, 20)", COLOR, 255, 255, 0, 20);
    IS("ColorLerp(red, blue, 2)", COLOR, 255, 0, 0, 255);
    IS("Quaternion.CreateFromAxisAngle(Vector3(0, 0, 5), Pi / 2)", QUATERNION, 0, 0, 0.70711f, 0.70711f);
    SCALAR("Matrix4x4.CreateFromAxisAngle(Vector3(0, 0, 2), Pi / 2)._12", 1);
    UNDEFINED("Min(1 / 0, 30)");
    UNDEFINED("1 / (1 / 0) + 30");
    UNDEFINED("Mod(7, -4)");
    SCALAR("true ? 30 : 1 / 0", 30);
    IS("Normalize(Vector2(3, 4))", VECTOR2, 0.6f, 0.8f);
    IS("Scale(v3, 2)", VECTOR3, 2, 4, 6);
    IS("Min(Vector2(1, 5), Vector2(3, 2))", VECTOR2, 1, 2);
    IS("Transform(Vector2(1, 1), Matrix3x2(1, 2, 3, 4, 5, 6))", VECTOR2, 9, 12);
    IS("Transform(Vector4(1, 0, 0, 1), Matrix4x4.CreateTranslation(Vector3(5, 6, 7)))", VECTOR4, 6, 6, 7, 1);
    IS("Matrix3x2.CreateSkew(0, ToRadians(45), Vector2(10, 0))", MATRIX3X2, 1, 1, 0, 1, 0, -10);
    IS("Matrix3x2.CreateRotation(ToRadians(90))", MATRIX3X2, 0, 1, -1, 0, 0, 0);
    IS("Inverse(Matrix3x2(2, 0, 0, 4, 6, 8))", MATRIX3X2, 0.5f, 0, 0, 0.25f, -3, -2);
    IS("Inverse(Matrix4x4.CreateFromTranslation(v3)) * Matrix4x4.CreateFromTranslation(v3)", MATRIX4X4,
       1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
    IS("Matrix4x4(Matrix3x2(1, 2, 3, 4, 5, 6))", MATRIX4X4, 1, 2, 0, 0, 3, 4, 0, 0, 0, 0, 1, 0, 5, 6, 0, 1);
    IS("Transform(Vector4(1, 0, 0, 1), Matrix4x4.CreateFromAxisAngle(Vector3(0, 0, 1), Pi / 2))", VECTOR4, 0, 1, 0, 1);
    IS("Slerp(Quaternion(0, 0, 0, 1), Quaternion.CreateFromAxisAngle(Vector3(0, 0, 1), Pi / 2), 0.5)", QUATERNION,
       0, 0, 0.38268f, 0.92388f);
    IS("Concatenate(Quaternion(0, 0, 0, 1), Quaternion(1, 0, 0, 0))", QUATERNION, 1, 0, 0, 0);
    IS("ColorRgb(255, 10, 20, 30)", COLOR, 255, 10, 20, 30);
    IS("ColorLerp(red, blue, 0.5)", COLOR, 255, 127.5f, 0, 127.5f);
    IS("ColorLerpHSL(red, blue, 0.5)", COLOR, 255, 255, 0, 255);
    IS("ColorHsl(2 * Pi / 3, 1, 0.5)", COLOR, 255, 0, 255, 0);
    UNTYPED("Vector2(1)");
    UNTYPED("Lerp(1, Vector2(1, 2), 0)");
    UNTYPED("Vector2(1, 2) + 1");
    UNTYPED("Vector2(1, 2) < Vector2(3, 4)");
    UNTYPED("1 ? 2 : 3");
    UNTYPED("!1");
    UNTYPED("red * blue");
}

static void TestNested(void)
{
    SCALAR("Lerp(-PS.step, PS.step, PS.progress)", -20);
    IS("PS.size + Vector2(PS.step * 2, PS.step * 2)", VECTOR2, 280, 160);
    IS("Vector3(PS.size.x / 2, PS.size.y / 2, 0)", VECTOR3, 100, 40, 0);
    IS("Vector2(Min(Min(PS.corner.x, PS.size.x / 2), PS.size.y / 2), Min(Min(PS.corner.y, PS.size.y / 2), PS.size.x / 2))",
       VECTOR2, 40, 6);
    SCALAR("this.StartingValue - ((this.StartingValue - 2) % 10) + 10", 52);
    SCALAR("(PS.size.X >= (100 * 3)) ? Ceil(2.5 * 3) : 100 * 3 - PS.size.X", 100);
}

static void TestErrors(void)
{
    static WCHAR Deep[4096];
    UINT i;

    UNPARSED("");
    UNPARSED(" ");
    UNPARSED("1 +");
    UNPARSED("(1");
    UNPARSED("1)");
    UNPARSED("1 2");
    UNPARSED("1x");
    UNPARSED("a.");
    UNTYPED("Vector2(1,)");
    UNPARSED("Nothing(1)");
    UNPARSED("Vector2()");
    UNPARSED("1 ? 2");
    UNPARSED("a & b");
    for (i = 0; i < ARRAYSIZE(Deep) - 1; ++i)
        Deep[i] = '(';
    Reject(__LINE__, Deep, 1);
    for (i = 0; i < ARRAYSIZE(Deep) - 1; ++i)
        Deep[i] = i % 2 ? '+' : '1';
    Reject(__LINE__, Deep, 1);
    for (i = 0; i < ARRAYSIZE(Deep) - 1; ++i)
        Deep[i] = '-';
    Reject(__LINE__, Deep, 1);
}

static void TestInfinity(void)
{
    struct value Value;

    ++Checks;
    if (Run(L"0 / zero", &Value) != 0 || isfinite(Value.v[0]))
        ++Failures, printf("0 / 0 gave %g\n", Value.v[0]);
    ++Checks;
    if (Run(L"Inverse(Matrix3x2(0, 0, 0, 0, 0, 0))", &Value) != 0 || isfinite(Value.v[0]))
        ++Failures, printf("the inverse of zero is %g\n", Value.v[0]);
}

int main(void)
{
    TestOperators();
    TestNames();
    TestFunctions();
    TestNested();
    TestErrors();
    TestInfinity();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
