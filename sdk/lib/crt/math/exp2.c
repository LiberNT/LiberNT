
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
            return 0.0;
        if (x < -1022.0)
        {
            /* The underflow is rounded to double here: in x87 extended range TINY * TINY does not underflow */
            double Tiny = TINY;
            volatile double Underflow = Tiny * Tiny;

            return pow(TWO, x) + Underflow;
        }
    }
    return pow(TWO, x);
}
