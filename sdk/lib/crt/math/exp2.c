
#include <float.h>
#include <math.h>
#include <errno.h>

_Check_return_
double
__cdecl
exp2(
    _In_ double x)
{
    /* Prevent compilers from folding pow(2.0, x) back into exp2(x). */
    static const volatile double TWO = 2.0;
    static const volatile double LARGE = DBL_MAX;
    static const volatile double TINY = 1e-300;

    if (_finite(x))
    {
        if (x >= 1024.0)
        {
            errno = ERANGE;
            return LARGE * TWO;
        }
        if (x <= -1075.0)
        {
            errno = ERANGE;
            return TINY * TINY;
        }
        if (x < -1022.0)
            return pow(TWO, x) + TINY * TINY;
    }
    return pow(TWO, x);
}
