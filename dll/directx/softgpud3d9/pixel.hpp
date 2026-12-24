/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decoder and interpreter of ps_1_x shaders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct SgPixelProgram
{
    struct Instruction
    {
        UINT Op;
        UINT Count;
        DWORD Dest;
        DWORD Sources[3];
        BOOLEAN Paired;
        BOOLEAN TextureOp;
    };

    Instruction Steps[2 * (6 + 2 * 8)];
    UINT Count;
    UINT Defined;
    DWORD Version;
    FLOAT Constants[8][4];

    static UINT Type(DWORD Token)
    {
        return (Token & D3DSP_REGTYPE_MASK) >> D3DSP_REGTYPE_SHIFT;
    }

    static BOOLEAN IsTextureOp(UINT Op)
    {
        return (Op >= D3DSIO_TEXCOORD && Op <= D3DSIO_TEXM3x3VSPEC) ||
               (Op >= D3DSIO_TEXREG2RGB && Op <= D3DSIO_TEXDEPTH);
    }

    static BOOLEAN IsArithmeticOp(UINT Op, DWORD Version)
    {
        switch (Op)
        {
            case D3DSIO_MOV: case D3DSIO_ADD: case D3DSIO_SUB: case D3DSIO_MUL: case D3DSIO_DP3:
            case D3DSIO_MAD: case D3DSIO_LRP: case D3DSIO_CND:
                return TRUE;
            case D3DSIO_DP4: case D3DSIO_CMP:
                return Version >= D3DPS_VERSION(1, 2);
            case D3DSIO_BEM:
                return Version >= D3DPS_VERSION(1, 4);
            default:
                return FALSE;
        }
    }

    static UINT SourceCount(UINT Op)
    {
        switch (Op)
        {
            case D3DSIO_MOV: return 1;
            case D3DSIO_MAD: case D3DSIO_LRP: case D3DSIO_CND: case D3DSIO_CMP: return 3;
            default: return 2;
        }
    }

    BOOLEAN Compile(const DWORD* Code, UINT Length)
    {
        Count = Defined = 0;
        if (Length < 2 || Code[0] < D3DPS_VERSION(1, 0) || Code[0] > D3DPS_VERSION(1, 4))
            return FALSE;
        Version = Code[0];
        if (Version == D3DPS_VERSION(1, 4))
            return Compile14(Code, Length);

        UINT Cursor = 1;
        UINT Rows = 0;
        UINT Available = 0;
        UINT Retired = 0;
        UINT TextureSlots = 0;
        UINT ArithmeticSlots = 0;
        while (Cursor < Length)
        {
            DWORD Token = Code[Cursor++];
            UINT Op = Token & D3DSI_OPCODE_MASK;
            if (Op == D3DSIO_END)
                return Token == D3DSIO_END && Cursor == Length && !Rows;
            if (Op == D3DSIO_NOP)
                continue;
            if (Op == D3DSIO_COMMENT)
            {
                UINT Size = (Token & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT;
                if (Size > Length - Cursor)
                    return FALSE;
                Cursor += Size;
                continue;
            }
            if (Cursor == Length)
                return FALSE;
            DWORD Dest = Code[Cursor++];
            UINT Index = Dest & D3DSP_REGNUM_MASK;
            if (Op == D3DSIO_DEF)
            {
                if (Type(Dest) != D3DSPR_CONST || Index >= 8 || Length - Cursor < 4)
                    return FALSE;
                CopyMemory(Constants[Index], Code + Cursor, sizeof(Constants[Index]));
                Defined |= 1u << Index;
                Cursor += 4;
                continue;
            }
            if (Count >= sizeof(Steps) / sizeof(Steps[0]))
                return FALSE;
            Instruction& Step = Steps[Count];
            Step.Op = Op;
            Step.Dest = Dest;
            Step.Paired = (Token & D3DSI_COISSUE) != 0;
            Step.TextureOp = IsTextureOp(Op);
            if (Op == D3DSIO_TEXDEPTH)
                return FALSE;
            switch (Op)
            {
                case D3DSIO_TEX:
                case D3DSIO_TEXCOORD:
                case D3DSIO_TEXKILL:
                    if (!Step.TextureOp)
                        return FALSE;
                    Step.Count = 0;
                    break;
                case D3DSIO_TEXREG2AR:
                case D3DSIO_TEXREG2GB:
                case D3DSIO_TEXBEM:
                case D3DSIO_TEXBEML:
                case D3DSIO_TEXM3x2PAD:
                case D3DSIO_TEXM3x2TEX:
                case D3DSIO_TEXM3x3PAD:
                case D3DSIO_TEXM3x3TEX:
                case D3DSIO_TEXM3x3SPEC:
                case D3DSIO_TEXM3x3VSPEC:
                case D3DSIO_TEXREG2RGB:
                case D3DSIO_TEXDP3:
                case D3DSIO_TEXDP3TEX:
                case D3DSIO_TEXM3x3:
                case D3DSIO_TEXM3x2DEPTH:
                    if (!Step.TextureOp)
                        return FALSE;
                    if (Op >= D3DSIO_TEXREG2RGB && Version < D3DPS_VERSION(1, 2))
                        return FALSE;
                    if (Op == D3DSIO_TEXM3x2DEPTH && Version < D3DPS_VERSION(1, 3))
                        return FALSE;
                    Step.Count = Op == D3DSIO_TEXM3x3SPEC ? 2 : 1;
                    break;
                case D3DSIO_MOV: Step.Count = 1; break;
                case D3DSIO_SUB:
                case D3DSIO_ADD:
                case D3DSIO_MUL:
                case D3DSIO_DP3: Step.Count = 2; break;
                case D3DSIO_DP4:
                    if (Version < D3DPS_VERSION(1, 2))
                        return FALSE;
                    Step.Count = 2;
                    break;
                case D3DSIO_MAD:
                case D3DSIO_LRP:
                case D3DSIO_CND: Step.Count = 3; break;
                case D3DSIO_CMP:
                    if (Version < D3DPS_VERSION(1, 2))
                        return FALSE;
                    Step.Count = 3;
                    break;
                default: return FALSE;
            }
            if (Step.TextureOp)
            {
                if (Index >= 4 || Step.Paired || ++TextureSlots > 4)
                    return FALSE;
                if (Op == D3DSIO_TEXBEML && ++ArithmeticSlots > 8)
                    return FALSE;
            }
            else if (!((Type(Dest) == D3DSPR_TEMP && Index < 2) || (Type(Dest) == D3DSPR_TEXTURE && Index < 4)) ||
                     (Step.Paired && (!Count || Steps[Count - 1].TextureOp || Steps[Count - 1].Paired)) ||
                     (!Step.Paired && ++ArithmeticSlots > 8))
                return FALSE;
            if (Length - Cursor < Step.Count)
                return FALSE;
            for (UINT I = 0; I < Step.Count; ++I)
            {
                DWORD Source = Step.Sources[I] = Code[Cursor++];
                UINT Reg = Source & D3DSP_REGNUM_MASK;
                UINT Kind = Type(Source);
                if (Kind > D3DSPR_TEXTURE || Reg >= (Kind == D3DSPR_CONST ? 8u : Kind == D3DSPR_TEXTURE ? 4u : 2u) ||
                    (Kind == D3DSPR_TEXTURE && (Retired & (1u << Reg))) ||
                    (Source & D3DSP_SRCMOD_MASK) > D3DSPSM_X2NEG)
                    return FALSE;
            }
            if (Rows)
            {
                const Instruction& Last = Steps[Count - 1];
                if (!Step.TextureOp || !Step.Count || Index != (Last.Dest & D3DSP_REGNUM_MASK) + 1 ||
                    Step.Sources[0] != Last.Sources[0])
                    return FALSE;
                if (Last.Op == D3DSIO_TEXM3x2PAD)
                {
                    if (Op != D3DSIO_TEXM3x2TEX && Op != D3DSIO_TEXM3x2DEPTH)
                        return FALSE;
                }
                else if (Rows == 1 ? Op != D3DSIO_TEXM3x3PAD :
                         (Op != D3DSIO_TEXM3x3TEX && Op != D3DSIO_TEXM3x3SPEC && Op != D3DSIO_TEXM3x3VSPEC &&
                          Op != D3DSIO_TEXM3x3))
                    return FALSE;
            }
            else if (Op == D3DSIO_TEXM3x2TEX || Op == D3DSIO_TEXM3x3TEX || Op == D3DSIO_TEXM3x3SPEC ||
                     Op == D3DSIO_TEXM3x3VSPEC || Op == D3DSIO_TEXM3x3 || Op == D3DSIO_TEXM3x2DEPTH)
                return FALSE;

            if (Step.TextureOp && Step.Count)
            {
                DWORD Source = Step.Sources[0];
                UINT Reg = Source & D3DSP_REGNUM_MASK;
                if (Type(Source) != D3DSPR_TEXTURE || Reg >= Index || !(Available & (1u << Reg)) ||
                    (Source & D3DSP_SWIZZLE_MASK) != D3DSP_NOSWIZZLE)
                    return FALSE;
                DWORD Modifier = Source & D3DSP_SRCMOD_MASK;
                if (Modifier && (Op < D3DSIO_TEXM3x2PAD || Op == D3DSIO_TEXREG2RGB || Modifier != D3DSPSM_SIGN))
                    return FALSE;
                if (Step.Count == 2 && Type(Step.Sources[1]) != D3DSPR_CONST)
                    return FALSE;
            }
            if (Op == D3DSIO_TEXM3x2PAD || Op == D3DSIO_TEXM3x3PAD)
                ++Rows;
            else
            {
                Rows = 0;
                if (Op == D3DSIO_TEXM3x2DEPTH)
                    Retired |= 1u << Index;
                else if (Step.TextureOp && Op != D3DSIO_TEXKILL)
                    Available |= 1u << Index;
            }
            ++Count;
        }
        return FALSE;
    }

    static FLOAT Saturate(FLOAT Value)
    {
        return Value < 0 ? 0 : Value > 1 ? 1 : Value;
    }

    static FLOAT Modify(DWORD Token, FLOAT Value)
    {
        switch (Token & D3DSP_SRCMOD_MASK)
        {
            case D3DSPSM_NEG: return -Value;
            case D3DSPSM_BIAS: return Value - 0.5f;
            case D3DSPSM_BIASNEG: return 0.5f - Value;
            case D3DSPSM_SIGN: return 2 * Value - 1;
            case D3DSPSM_SIGNNEG: return 1 - 2 * Value;
            case D3DSPSM_COMP: return 1 - Value;
            case D3DSPSM_X2: return 2 * Value;
            case D3DSPSM_X2NEG: return -2 * Value;
            default: return Value;
        }
    }

    static FLOAT StateFloat(DWORD Bits)
    {
        FLOAT Value;
        CopyMemory(&Value, &Bits, sizeof(Value));
        return Value;
    }

    static FLOAT Dot(const FLOAT* A, const FLOAT* B)
    {
        return A[0] * B[0] + A[1] * B[1] + A[2] * B[2];
    }

    // ps_1_x reads its constants clamped to [-1, 1].
    const FLOAT* Constant(const SgDevice* Device, UINT Index, FLOAT* Clamped) const
    {
        const FLOAT* Value = Defined & (1u << Index) ? Constants[Index] : Device->PixelConstants[Index];
        for (UINT K = 0; K < 4; ++K)
            Clamped[K] = Value[K] < -1 ? -1 : Value[K] > 1 ? 1 : Value[K];
        return Clamped;
    }

    BOOLEAN Run(const SgDevice* Device, const SgFragment* Fragment, FLOAT* Color, FLOAT* Depth) const
    {
        if (Version == D3DPS_VERSION(1, 4))
            return Run14(Device, Fragment, Color, Depth);
        FLOAT Temps[2][4] = {};
        FLOAT Previous[2][4] = {};
        FLOAT Texture[4][4] = {};
        FLOAT PreviousTexture[4][4] = {};
        FLOAT Matrix[3] = {};
        UINT Row = 0;

        for (UINT I = 0; I < Count; ++I)
        {
            const Instruction& Step = Steps[I];
            UINT Dest = Step.Dest & D3DSP_REGNUM_MASK;
            if (Step.TextureOp)
            {
                const FLOAT* Tex = Fragment->Tex[Dest];
                if (Step.Op == D3DSIO_TEXKILL)
                {
                    if (Tex[0] < 0 || Tex[1] < 0 || Tex[2] < 0)
                        return FALSE;
                }
                else if (Step.Op == D3DSIO_TEX)
                {
                    // A projected lookup divides by w whatever count the flags give.
                    DWORD Flags = Device->StageStates[Dest][D3DDDITSS_TEXTURETRANSFORMFLAGS];
                    if ((Flags & D3DTTFF_PROJECTED) && Tex[3] != 0)
                    {
                        FLOAT Coords[4];
                        CopyMemory(Coords, Tex, sizeof(Coords));
                        for (UINT J = 0; J < 3; ++J)
                            Coords[J] /= Tex[3];
                        SgSampleStage(Device, Fragment, Dest, Coords, Texture[Dest]);
                    }
                    else
                        SgSampleStage(Device, Fragment, Dest, Tex, Texture[Dest]);
                }
                else if (Step.Op == D3DSIO_TEXCOORD)
                {
                    for (UINT J = 0; J < 3; ++J)
                        Texture[Dest][J] = Saturate(Tex[J]);
                    Texture[Dest][3] = 1;
                }
                else
                {
                    DWORD Source = Step.Sources[0];
                    const FLOAT* Input = Texture[Source & D3DSP_REGNUM_MASK];
                    FLOAT Coords[3] = {};
                    if (Step.Op == D3DSIO_TEXREG2RGB)
                    {
                        CopyMemory(Coords, Input, sizeof(Coords));
                    }
                    else if (Step.Op == D3DSIO_TEXDP3 || Step.Op == D3DSIO_TEXDP3TEX)
                    {
                        FLOAT Vector[3];
                        for (UINT J = 0; J < 3; ++J)
                            Vector[J] = Modify(Source, Input[J]);
                        Coords[0] = Dot(Tex, Vector);
                        if (Step.Op == D3DSIO_TEXDP3)
                        {
                            for (FLOAT& Channel : Texture[Dest])
                                Channel = Coords[0];
                            continue;
                        }
                    }
                    else if (Step.Op == D3DSIO_TEXREG2AR || Step.Op == D3DSIO_TEXREG2GB)
                    {
                        Coords[0] = Input[Step.Op == D3DSIO_TEXREG2AR ? 3 : 1];
                        Coords[1] = Input[Step.Op == D3DSIO_TEXREG2AR ? 0 : 2];
                    }
                    else if (Step.Op == D3DSIO_TEXBEM || Step.Op == D3DSIO_TEXBEML)
                    {
                        const DWORD* State = Device->StageStates[Dest];
                        DWORD Flags = State[D3DDDITSS_TEXTURETRANSFORMFLAGS];
                        FLOAT Divisor = 1;
                        if ((Flags & D3DTTFF_PROJECTED) && Tex[3] != 0)
                            Divisor = Tex[3];
                        Coords[0] = Tex[0] / Divisor + StateFloat(State[D3DDDITSS_BUMPENVMAT00]) * Input[0] +
                                    StateFloat(State[D3DDDITSS_BUMPENVMAT10]) * Input[1];
                        Coords[1] = Tex[1] / Divisor + StateFloat(State[D3DDDITSS_BUMPENVMAT01]) * Input[0] +
                                    StateFloat(State[D3DDDITSS_BUMPENVMAT11]) * Input[1];
                    }
                    else
                    {
                        FLOAT Vector[3];
                        for (UINT J = 0; J < 3; ++J)
                            Vector[J] = Modify(Source, Input[J]);
                        Matrix[Row++] = Dot(Tex, Vector);
                        if (Step.Op == D3DSIO_TEXM3x2PAD || Step.Op == D3DSIO_TEXM3x3PAD)
                            continue;
                        CopyMemory(Coords, Matrix, Row * sizeof(FLOAT));
                        Row = 0;
                        if (Step.Op == D3DSIO_TEXM3x3)
                        {
                            CopyMemory(Texture[Dest], Matrix, sizeof(Matrix));
                            Texture[Dest][3] = 1;
                            continue;
                        }
                        if (Step.Op == D3DSIO_TEXM3x2DEPTH)
                        {
                            *Depth = Matrix[1] == 0 ? 1.0f : Matrix[0] / Matrix[1];
                            continue;
                        }
                        if (Step.Op == D3DSIO_TEXM3x3SPEC || Step.Op == D3DSIO_TEXM3x3VSPEC)
                        {
                            FLOAT Varying[3] = {Fragment->Tex[Dest - 2][3], Fragment->Tex[Dest - 1][3], Tex[3]};
                            FLOAT EyeConstant[4];
                            const FLOAT* Eye = Step.Op == D3DSIO_TEXM3x3SPEC ?
                                Constant(Device, Step.Sources[1] & D3DSP_REGNUM_MASK, EyeConstant) : Varying;
                            FLOAT Length2 = Dot(Matrix, Matrix);
                            FLOAT Scale = Length2 > 0 ? 2 * Dot(Matrix, Eye) / Length2 : 0;
                            for (UINT J = 0; J < 3; ++J)
                                Coords[J] = Scale * Matrix[J] - Eye[J];
                        }
                    }
                    SgSampleStage(Device, Fragment, Dest, Coords, Texture[Dest]);
                    if (Step.Op == D3DSIO_TEXBEML)
                    {
                        const DWORD* State = Device->StageStates[Dest];
                        FLOAT Intensity = Input[2] * StateFloat(State[D3DDDITSS_BUMPENVLSCALE]) +
                                          StateFloat(State[D3DDDITSS_BUMPENVLOFFSET]);
                        for (FLOAT& Channel : Texture[Dest])
                            Channel *= Intensity;
                    }
                }
                continue;
            }

            // Both instructions in a pair read the values before either write.
            if (I + 1 < Count && Steps[I + 1].Paired)
            {
                CopyMemory(Previous, Temps, sizeof(Temps));
                CopyMemory(PreviousTexture, Texture, sizeof(Texture));
            }
            FLOAT A[3][4] = {};
            for (UINT J = 0; J < Step.Count; ++J)
            {
                DWORD Token = Step.Sources[J];
                UINT Index = Token & D3DSP_REGNUM_MASK;
                const FLOAT* Input;
                FLOAT Clamped[4];
                switch (Type(Token))
                {
                    case D3DSPR_INPUT: Input = Index ? Fragment->Specular : Fragment->Diffuse; break;
                    case D3DSPR_CONST: Input = Constant(Device, Index, Clamped); break;
                    case D3DSPR_TEXTURE: Input = Step.Paired ? PreviousTexture[Index] : Texture[Index]; break;
                    default: Input = Step.Paired ? Previous[Index] : Temps[Index]; break;
                }
                for (UINT K = 0; K < 4; ++K)
                    A[J][K] = Modify(Token, Input[(Token >> (D3DSP_SWIZZLE_SHIFT + 2 * K)) & 3]);
            }
            UINT Shift = (Step.Dest & D3DSP_DSTSHIFT_MASK) >> D3DSP_DSTSHIFT_SHIFT;
            for (UINT K = 0; K < 4; ++K)
            {
                if (!(Step.Dest & (D3DSP_WRITEMASK_0 << K)))
                    continue;
                FLOAT X = A[0][K], Y = A[1][K], Z = A[2][K], Result;
                switch (Step.Op)
                {
                    case D3DSIO_ADD: Result = X + Y; break;
                    case D3DSIO_SUB: Result = X - Y; break;
                    case D3DSIO_MUL: Result = X * Y; break;
                    case D3DSIO_MAD: Result = X * Y + Z; break;
                    case D3DSIO_LRP: Result = X * Y + (1 - X) * Z; break;
                    case D3DSIO_CND: Result = A[0][3] > 0.5f ? Y : Z; break;
                    case D3DSIO_CMP: Result = X >= 0 ? Y : Z; break;
                    case D3DSIO_DP4:
                        Result = A[0][0]*A[1][0] + A[0][1]*A[1][1] + A[0][2]*A[1][2] + A[0][3]*A[1][3];
                        break;
                    case D3DSIO_DP3:
                        Result = A[0][0]*A[1][0] + A[0][1]*A[1][1] + A[0][2]*A[1][2];
                        break;
                    default: Result = X; break;
                }
                Result *= Shift < 8 ? FLOAT(1u << Shift) : 1.0f / (1u << (16 - Shift));
                FLOAT* Out = Type(Step.Dest) == D3DSPR_TEXTURE ? Texture[Dest] : Temps[Dest];
                Out[K] = Step.Dest & D3DSPDM_SATURATE ? Saturate(Result) : Result;
            }
        }
        CopyMemory(Color, Temps[0], sizeof(Temps[0]));
        return TRUE;
    }

    // ps_1_4: texld, texcrd, texkill and texdepth come before the arithmetic of each phase.
    BOOLEAN Compile14(const DWORD* Code, UINT Length)
    {
        UINT Cursor = 1;
        UINT Phase = 1;
        UINT TextureSlots = 0;
        UINT ArithmeticSlots = 0;
        BOOLEAN Arithmetic = FALSE;
        for (UINT I = 1; I < Length; ++I)
        {
            if (Code[I] == D3DSIO_PHASE)
                Phase = 0;
        }
        while (Cursor < Length)
        {
            DWORD Token = Code[Cursor++];
            UINT Op = Token & D3DSI_OPCODE_MASK;
            if (Op == D3DSIO_END)
                return Token == D3DSIO_END && Cursor == Length;
            if (Op == D3DSIO_NOP)
                continue;
            if (Op == D3DSIO_COMMENT)
            {
                UINT Size = (Token & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT;
                if (Size > Length - Cursor)
                    return FALSE;
                Cursor += Size;
                continue;
            }
            if (Op == D3DSIO_PHASE)
            {
                if (Phase++ || !Count)
                    return FALSE;
                TextureSlots = ArithmeticSlots = 0;
                Arithmetic = FALSE;
                continue;
            }
            if (Cursor == Length)
                return FALSE;
            DWORD Dest = Code[Cursor++];
            UINT Index = Dest & D3DSP_REGNUM_MASK;
            if (Op == D3DSIO_DEF)
            {
                if (Type(Dest) != D3DSPR_CONST || Index >= 8 || Length - Cursor < 4)
                    return FALSE;
                CopyMemory(Constants[Index], Code + Cursor, sizeof(Constants[Index]));
                Defined |= 1u << Index;
                Cursor += 4;
                continue;
            }
            if (Count >= sizeof(Steps) / sizeof(Steps[0]))
                return FALSE;
            Instruction& Step = Steps[Count];
            Step.Op = Op;
            Step.Dest = Dest;
            Step.Paired = (Token & D3DSI_COISSUE) != 0;
            Step.TextureOp = Op == D3DSIO_TEX || Op == D3DSIO_TEXCOORD || Op == D3DSIO_TEXKILL || Op == D3DSIO_TEXDEPTH;
            if (Step.TextureOp)
            {
                if (Arithmetic || Step.Paired || ++TextureSlots > 6)
                    return FALSE;
                if (Op == D3DSIO_TEXKILL)
                {
                    if (!((Type(Dest) == D3DSPR_TEXTURE || (Phase && Type(Dest) == D3DSPR_TEMP)) && Index < 6))
                        return FALSE;
                    Step.Count = 0;
                }
                else if (Op == D3DSIO_TEXDEPTH)
                {
                    if (!Phase || Type(Dest) != D3DSPR_TEMP || Index != 5)
                        return FALSE;
                    Step.Count = 0;
                }
                else
                {
                    if (Type(Dest) != D3DSPR_TEMP || Index >= 6 || Length - Cursor < 1)
                        return FALSE;
                    DWORD Source = Step.Sources[0] = Code[Cursor++];
                    UINT Kind = Type(Source);
                    DWORD Modifier = Source & D3DSP_SRCMOD_MASK;
                    if ((Source & D3DSP_REGNUM_MASK) >= 6 ||
                        !(Kind == D3DSPR_TEXTURE || (Op == D3DSIO_TEX && Phase && Kind == D3DSPR_TEMP)) ||
                        (Modifier && Modifier != D3DSPSM_DZ && Modifier != D3DSPSM_DW))
                        return FALSE;
                    Step.Count = 1;
                }
            }
            else
            {
                if (!IsArithmeticOp(Op, Version) || (Op == D3DSIO_BEM && Phase))
                    return FALSE;
                Arithmetic = TRUE;
                if (Type(Dest) != D3DSPR_TEMP || Index >= 6 ||
                    (Step.Paired && (!Count || Steps[Count - 1].TextureOp || Steps[Count - 1].Paired)) ||
                    (!Step.Paired && ++ArithmeticSlots > 8))
                    return FALSE;
                Step.Count = SourceCount(Op);
                if (Length - Cursor < Step.Count)
                    return FALSE;
                for (UINT I = 0; I < Step.Count; ++I)
                {
                    DWORD Source = Step.Sources[I] = Code[Cursor++];
                    UINT Reg = Source & D3DSP_REGNUM_MASK;
                    UINT Kind = Type(Source);
                    if (!((Kind == D3DSPR_TEMP && Reg < 6) || (Kind == D3DSPR_CONST && Reg < 8) ||
                          (Kind == D3DSPR_INPUT && Reg < 2 && Phase)) ||
                        (Source & D3DSP_SRCMOD_MASK) > D3DSPSM_X2NEG)
                        return FALSE;
                }
            }
            ++Count;
        }
        return FALSE;
    }

    static void Project(DWORD Source, const FLOAT* Input, FLOAT* Coords)
    {
        CopyMemory(Coords, Input, 4 * sizeof(FLOAT));
        DWORD Modifier = Source & D3DSP_SRCMOD_MASK;
        if (Modifier == D3DSPSM_DZ && Input[2] != 0)
        {
            Coords[0] = Input[0] / Input[2];
            Coords[1] = Input[1] / Input[2];
            Coords[2] = Coords[3] = 1;
        }
        else if (Modifier == D3DSPSM_DW && Input[3] != 0)
        {
            for (UINT J = 0; J < 3; ++J)
                Coords[J] = Input[J] / Input[3];
            Coords[3] = 1;
        }
    }

    BOOLEAN Run14(const SgDevice* Device, const SgFragment* Fragment, FLOAT* Color, FLOAT* Depth) const
    {
        FLOAT Temps[6][4] = {};
        FLOAT Previous[6][4] = {};

        for (UINT I = 0; I < Count; ++I)
        {
            const Instruction& Step = Steps[I];
            UINT Dest = Step.Dest & D3DSP_REGNUM_MASK;
            if (Step.Op == D3DSIO_TEXKILL)
            {
                const FLOAT* Value = Type(Step.Dest) == D3DSPR_TEXTURE ? Fragment->Tex[Dest] : Temps[Dest];
                if (Value[0] < 0 || Value[1] < 0 || Value[2] < 0)
                    return FALSE;
                continue;
            }
            if (Step.Op == D3DSIO_TEXDEPTH)
            {
                *Depth = Temps[5][1] == 0 ? 1.0f : Temps[5][0] / Temps[5][1];
                continue;
            }
            if (Step.Op == D3DSIO_TEX || Step.Op == D3DSIO_TEXCOORD)
            {
                DWORD Source = Step.Sources[0];
                UINT Reg = Source & D3DSP_REGNUM_MASK;
                FLOAT Coords[4];
                Project(Source, Type(Source) == D3DSPR_TEXTURE ? Fragment->Tex[Reg] : Temps[Reg], Coords);
                if (Step.Op == D3DSIO_TEX)
                {
                    SgSampleStage(Device, Fragment, Dest, Coords, Temps[Dest]);
                    continue;
                }
                for (UINT K = 0; K < 4; ++K)
                {
                    if (Step.Dest & (D3DSP_WRITEMASK_0 << K))
                        Temps[Dest][K] = Coords[K];
                }
                continue;
            }

            if (I + 1 < Count && Steps[I + 1].Paired)
                CopyMemory(Previous, Temps, sizeof(Temps));
            FLOAT A[3][4] = {};
            for (UINT J = 0; J < Step.Count; ++J)
            {
                DWORD Token = Step.Sources[J];
                UINT Index = Token & D3DSP_REGNUM_MASK;
                const FLOAT* Input;
                FLOAT Clamped[4];
                switch (Type(Token))
                {
                    case D3DSPR_INPUT: Input = Index ? Fragment->Specular : Fragment->Diffuse; break;
                    case D3DSPR_CONST: Input = Constant(Device, Index, Clamped); break;
                    default: Input = Step.Paired ? Previous[Index] : Temps[Index]; break;
                }
                for (UINT K = 0; K < 4; ++K)
                    A[J][K] = Modify(Token, Input[(Token >> (D3DSP_SWIZZLE_SHIFT + 2 * K)) & 3]);
            }
            UINT Shift = (Step.Dest & D3DSP_DSTSHIFT_MASK) >> D3DSP_DSTSHIFT_SHIFT;
            FLOAT Bump[2] = {};
            if (Step.Op == D3DSIO_BEM)
            {
                const DWORD* State = Device->StageStates[Dest];
                Bump[0] = A[0][0] + StateFloat(State[D3DDDITSS_BUMPENVMAT00]) * A[1][0] +
                          StateFloat(State[D3DDDITSS_BUMPENVMAT10]) * A[1][1];
                Bump[1] = A[0][1] + StateFloat(State[D3DDDITSS_BUMPENVMAT01]) * A[1][0] +
                          StateFloat(State[D3DDDITSS_BUMPENVMAT11]) * A[1][1];
            }
            for (UINT K = 0; K < 4; ++K)
            {
                if (!(Step.Dest & (D3DSP_WRITEMASK_0 << K)))
                    continue;
                FLOAT X = A[0][K], Y = A[1][K], Z = A[2][K], Result;
                switch (Step.Op)
                {
                    case D3DSIO_ADD: Result = X + Y; break;
                    case D3DSIO_SUB: Result = X - Y; break;
                    case D3DSIO_MUL: Result = X * Y; break;
                    case D3DSIO_MAD: Result = X * Y + Z; break;
                    case D3DSIO_LRP: Result = X * Y + (1 - X) * Z; break;
                    case D3DSIO_CND: Result = X > 0.5f ? Y : Z; break;
                    case D3DSIO_CMP: Result = X >= 0 ? Y : Z; break;
                    case D3DSIO_BEM: Result = K < 2 ? Bump[K] : X; break;
                    case D3DSIO_DP4:
                        Result = A[0][0]*A[1][0] + A[0][1]*A[1][1] + A[0][2]*A[1][2] + A[0][3]*A[1][3];
                        break;
                    case D3DSIO_DP3:
                        Result = A[0][0]*A[1][0] + A[0][1]*A[1][1] + A[0][2]*A[1][2];
                        break;
                    default: Result = X; break;
                }
                Result *= Shift < 8 ? FLOAT(1u << Shift) : 1.0f / (1u << (16 - Shift));
                Temps[Dest][K] = Step.Dest & D3DSPDM_SATURATE ? Saturate(Result) : Result;
            }
        }
        CopyMemory(Color, Temps[0], sizeof(Temps[0]));
        return TRUE;
    }
};
