#include <math.h>

/*
 * @implemented
 */
double _cabs( struct _complex z )
{
	return _hypot(z.x, z.y);
}




