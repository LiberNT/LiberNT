/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The XPath function id() leaves a node set as its result, whatever its argument is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/msxml3/xpath.c"
#include <hostcheck.h>

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

static void
CheckResult(struct xpath_parser_context *Parser, const char *Message)
{
    HOST_CHECK_MSG(Parser->stack.count == 1, "%s", Message);
    HOST_CHECK_MSG(Parser->value && Parser->value->type == _XPATH_NODESET, "%s", Message);
    HOST_CHECK_MSG(Parser->error == XPATH_EXPRESSION_OK, "%s", Message);
    xpath_free_object(xpath_pop_value(Parser));
    Parser->error = XPATH_EXPRESSION_OK;
}

int main(void)
{
    struct domdoc_properties Properties = { .version = MSXML3 };
    struct xpath_context Context = { .properties = &Properties };
    struct xpath_parser_context Parser = { 0 };

    Parser.context = &Context;
    xpath_push_value(&Parser, xpath_wrap_nodeset(&Parser, NULL));
    xpath_builtin_id(&Parser, 1);
    CheckResult(&Parser, "id() of an empty node set left no node set");
    xpath_push_value(&Parser, xpath_new_string(&Parser, L"none"));
    xpath_builtin_id(&Parser, 1);
    CheckResult(&Parser, "id() of a string left no node set");
    xpath_push_value(&Parser, xpath_new_number(&Parser, 1.0));
    xpath_builtin_id(&Parser, 1);
    CheckResult(&Parser, "id() of a number left no node set");
    Properties.version = MSXML6;
    xpath_push_value(&Parser, xpath_new_number(&Parser, 1.0));
    xpath_builtin_id(&Parser, 1);
    HOST_CHECK_MSG(Parser.stack.count == 0, "the refused number stayed on the stack");
    HOST_CHECK_MSG(Parser.error != XPATH_EXPRESSION_OK, "id() of a number was taken in version 6");
    return HOST_CHECK_DONE();
}
