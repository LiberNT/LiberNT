/*
 * PROJECT:     LiberNT header
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Holder of one reference to a COM object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

template <class Type>
class Reference
{
public:
    Reference() : m_Object(NULL) {}
    Reference(const Reference &Other) : m_Object(Other.m_Object)
    {
        if (m_Object != NULL)
            m_Object->AddRef();
    }
    ~Reference() { Release(); }
    Reference &operator=(const Reference &Other)
    {
        Type *Object = Other.m_Object;

        if (Object != NULL)
            Object->AddRef();
        Release();
        m_Object = Object;
        return *this;
    }
    void Release()
    {
        Type *Object = m_Object;

        m_Object = NULL;
        if (Object != NULL)
            Object->Release();
    }
    Type **Receive()
    {
        Release();
        return &m_Object;
    }
    void **ReceiveVoid() { return reinterpret_cast<void **>(Receive()); }
    Type *operator->() const { return m_Object; }
    operator Type *() const { return m_Object; }

private:
    Type *m_Object;
};
