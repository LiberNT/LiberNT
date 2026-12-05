#include <apitest.h>
#include <string.h>

START_TEST(strtok_s)
{
    char First[] = ";one;;two:three;";
    char Second[] = "x,y,";
    char *FirstContext = NULL;
    char *SecondContext = NULL;

    const char *Token = strtok_s(First, ";", &FirstContext);
    ok(Token == First + 1 && strcmp(Token, "one") == 0, "Wrong first token in the first string\n");
    Token = strtok_s(Second, ",", &SecondContext);
    ok(Token == Second && strcmp(Token, "x") == 0, "Wrong first token in the second string\n");

    if (!FirstContext || !SecondContext)
        return;

    Token = strtok_s(NULL, ";:", &FirstContext);
    ok(Token == First + 6 && strcmp(Token, "two") == 0, "Wrong token after adjacent delimiters\n");
    Token = strtok_s(NULL, ",", &SecondContext);
    ok(Token == Second + 2 && strcmp(Token, "y") == 0, "Wrong continuation in the second string\n");
    Token = strtok_s(NULL, ";", &FirstContext);
    ok(Token == First + 10 && strcmp(Token, "three") == 0, "Wrong continuation after changing delimiters\n");

    Token = strtok_s(NULL, ";", &FirstContext);
    ok(Token == NULL, "First string was not exhausted\n");
    Token = strtok_s(NULL, ",", &SecondContext);
    ok(Token == NULL, "Second string was not exhausted\n");
}
