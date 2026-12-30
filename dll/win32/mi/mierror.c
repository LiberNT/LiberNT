/*
 * PROJECT:     LiberNT Management Infrastructure
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Descriptions of failed operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <stdlib.h>
#include <wchar.h>

#include "mi_client.h"

typedef struct _MI_ERROR_ELEMENT
{
    const MI_Char *Name;
    MI_Type Type;
} MI_ERROR_ELEMENT;

typedef struct _MI_ERROR_VALUES
{
    HRESULT Status;
    MI_Result Result;
    const MI_Char *Message;
    const MI_Char *Text;
    const MI_Char *Owner;
    MI_Instance *Original;
} MI_ERROR_VALUES;

static const MI_ERROR_ELEMENT ClientElements[] =
{
    { L"ErrorType", MI_UINT16 },
    { L"OtherErrorType", MI_STRING },
    { L"OwningEntity", MI_STRING },
    { L"MessageID", MI_STRING },
    { L"Message", MI_STRING },
    { L"MessageArguments", MI_STRINGA },
    { L"PerceivedSeverity", MI_UINT16 },
    { L"ProbableCause", MI_UINT16 },
    { L"ProbableCauseDescription", MI_STRING },
    { L"RecommendedActions", MI_STRINGA },
    { L"ErrorSource", MI_STRING },
    { L"ErrorSourceFormat", MI_UINT16 },
    { L"OtherErrorSourceFormat", MI_STRING },
    { L"CIMStatusCode", MI_UINT32 },
    { L"CIMStatusCodeDescription", MI_STRING },
    { L"error_Code", MI_UINT32 },
    { L"error_Category", MI_UINT16 },
    { L"error_Type", MI_STRING },
    { L"error_WindowsErrorMessage", MI_STRING }
};

static const MI_ERROR_ELEMENT ServerElements[] =
{
    { L"CIMStatusCode", MI_UINT32 },
    { L"CIMStatusCodeDescription", MI_STRING },
    { L"ErrorSource", MI_STRING },
    { L"ErrorSourceFormat", MI_UINT16 },
    { L"ErrorType", MI_UINT16 },
    { L"Message", MI_STRING },
    { L"MessageArguments", MI_STRINGA },
    { L"MessageID", MI_STRING },
    { L"OtherErrorSourceFormat", MI_STRING },
    { L"OtherErrorType", MI_STRING },
    { L"OwningEntity", MI_STRING },
    { L"PerceivedSeverity", MI_UINT16 },
    { L"ProbableCause", MI_UINT16 },
    { L"ProbableCauseDescription", MI_STRING },
    { L"RecommendedActions", MI_STRINGA },
    { L"error_Category", MI_UINT16 },
    { L"error_Code", MI_UINT32 },
    { L"error_Type", MI_STRING },
    { L"error_WindowsErrorMessage", MI_STRING },
    { L"original_error", MI_INSTANCE }
};

static MI_Uint16
MiErrorCategory(HRESULT Status)
{
    switch (Status)
    {
        case WBEM_E_INVALID_CLASS:
        case WBEM_E_INVALID_NAMESPACE:
            return 10;
        case WBEM_E_NOT_FOUND:
            return 13;
        case WBEM_E_INVALID_PARAMETER:
        case WBEM_E_INVALID_QUERY:
            return 5;
        default:
            return 0;
    }
}

static BOOL
MiErrorValue(const MI_Char *Name, const MI_ERROR_VALUES *Values, MI_Char *Buffer, SIZE_T Length, MI_Value *Value)
{
    Value->string = NULL;
    if (!wcscmp(Name, L"Message"))
        Value->string = (MI_Char *)Values->Message;
    else if (!wcscmp(Name, L"error_WindowsErrorMessage"))
        Value->string = (MI_Char *)Values->Text;
    else if (!wcscmp(Name, L"OwningEntity"))
        Value->string = (MI_Char *)Values->Owner;
    else if (!wcscmp(Name, L"original_error"))
        Value->instance = Values->Original;
    else if (!wcscmp(Name, L"error_Type"))
        Value->string = (MI_Char *)L"HRESULT";
    else if (!wcscmp(Name, L"MessageID"))
    {
        _snwprintf(Buffer, Length, L"HRESULT 0x%08lx", Values->Status);
        Value->string = Buffer;
    }
    else if (!wcscmp(Name, L"CIMStatusCode"))
    {
        Value->uint32 = Values->Result;
        return TRUE;
    }
    else if (!wcscmp(Name, L"error_Code"))
    {
        Value->uint32 = (MI_Uint32)Values->Status;
        return TRUE;
    }
    else if (!wcscmp(Name, L"error_Category"))
    {
        Value->uint16 = MiErrorCategory(Values->Status);
        return TRUE;
    }
    return Value->string != NULL;
}

static MI_Instance *
MiCreateError(const MI_Char *ClassName, const MI_ERROR_ELEMENT *Elements, MI_Uint32 Count,
              const MI_ERROR_VALUES *Values)
{
    MI_Instance *Instance = MiCreateInstance(ClassName);
    MI_Char Buffer[32];
    MI_Uint32 i;

    for (i = 0; Instance && i < Count; i++)
    {
        MI_Value Value;
        BOOL Present;

        memset(&Value, 0, sizeof(Value));
        Present = MiErrorValue(Elements[i].Name, Values, Buffer, ARRAYSIZE(Buffer), &Value);
        if (Instance->ft->AddElement(Instance, Elements[i].Name, Present ? &Value : NULL, Elements[i].Type,
                                     Present ? 0 : MI_FLAG_NULL) != MI_RESULT_OK)
        {
            Instance->ft->Delete(Instance);
            return NULL;
        }
    }
    return Instance;
}

MI_Char *
MiStatusText(HRESULT Status)
{
    IWbemStatusCodeText *Codes;
    MI_Char *Copy = NULL;
    BSTR Text = NULL;

    if (FAILED(CoCreateInstance(&CLSID_WbemStatusCodeText, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemStatusCodeText,
                                (void **)&Codes)))
    {
        return NULL;
    }
    if (SUCCEEDED(IWbemStatusCodeText_GetErrorCodeText(Codes, Status, 0, WBEMSTATUS_FORMAT_NO_NEWLINE, &Text)) && Text)
        Copy = _wcsdup(Text);
    SysFreeString(Text);
    IWbemStatusCodeText_Release(Codes);
    return Copy;
}

MI_Instance *
MiCreateClientError(HRESULT Status, MI_Result Result, const MI_Char *Message)
{
    MI_Char *Text = MiStatusText(Status);
    MI_ERROR_VALUES Values = { Status, Result, Message ? Message : Text, Text, NULL, NULL };
    MI_Instance *Error;

    Error = MiCreateError(L"MSFT_WmiError", ClientElements, ARRAYSIZE(ClientElements), &Values);
    free(Text);
    return Error;
}

static MI_Instance *
MiCreateOriginalError(const MI_Char *NameSpace, const MI_Char *Call, const MI_Char *Parameter)
{
    static const MI_Char *const Names[] = { L"Description", L"Operation", L"ParameterInfo", L"ProviderName" };
    const MI_Char *Texts[] = { NULL, Call, Parameter, L"WinMgmt" };
    MI_Instance *Instance = MiCreateInstance(L"__ExtendedStatus");
    MI_Uint32 i;

    if (!Instance)
        return NULL;
    Instance->ft->SetNameSpace(Instance, NameSpace);
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        MI_Value Value;

        Value.string = (MI_Char *)Texts[i];
        Instance->ft->AddElement(Instance, Names[i], Texts[i] ? &Value : NULL, MI_STRING, Texts[i] ? 0 : MI_FLAG_NULL);
    }
    Instance->ft->AddElement(Instance, L"StatusCode", NULL, MI_UINT32, MI_FLAG_NULL);
    return Instance;
}

MI_Instance *
MiCreateServerError(HRESULT Status, MI_Result Result, const MI_Char *NameSpace, const MI_Char *Call,
                    const MI_Char *Parameter)
{
    MI_Char *Text = MiStatusText(Status);
    MI_ERROR_VALUES Values = { Status, Result, Text, Text, L"WinMgmt", NULL };
    MI_Instance *Error;

    Values.Original = MiCreateOriginalError(NameSpace, Call, Parameter);
    Error = MiCreateError(L"MSFT_ExtendedStatus", ServerElements, ARRAYSIZE(ServerElements), &Values);
    if (Error)
        Error->ft->SetNameSpace(Error, NameSpace);
    if (Values.Original)
        Values.Original->ft->Delete(Values.Original);
    free(Text);
    return Error;
}
