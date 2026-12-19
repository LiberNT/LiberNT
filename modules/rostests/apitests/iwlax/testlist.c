/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test list for the Intel AX201 (iwlax) driver unit tests
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_RxTrans(void);
extern void func_Scan(void);
extern void func_Mlme(void);
extern void func_Fw(void);
extern void func_Ctxt(void);
extern void func_Ht(void);
extern void func_RxBa(void);
extern void func_Tx(void);
extern void func_Mvm(void);
extern void func_Oid(void);

const struct test winetest_testlist[] =
{
    { "RxTrans", func_RxTrans },
    { "Scan", func_Scan },
    { "Mlme", func_Mlme },
    { "Fw", func_Fw },
    { "Ctxt", func_Ctxt },
    { "Ht", func_Ht },
    { "RxBa", func_RxBa },
    { "Tx", func_Tx },
    { "Mvm", func_Mvm },
    { "Oid", func_Oid },
    { 0, 0 }
};
