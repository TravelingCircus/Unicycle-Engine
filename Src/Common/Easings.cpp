#include "Easings.h"
#include <glm.hpp>

f32 Easings_InSine(f32 x)
{
	return 1 - glm::cos((x * PI32) / 2);
}

f32 Easings_OutSine(f32 x)
{
	return glm::sin((x * PI32) / 2);
}

f32 Easings_InOutSine(f32 x)
{
	return -(glm::cos(x * PI32) - 1) / 2;
}


f32 Easings_InQuad(f32 x)
{
	return x * x;
}

f32 Easings_OutQuad(f32 x)
{
	f32 xx = 1 - x;
	return 1 - xx * xx;
}

f32 Easings_InOutQuad(f32 x)
{
	f32 xx = -2 * x + 2;
	return x < 0.5f
		? 2 * x * x
		: 1 - (xx * xx) / 2;
}


f32 Easings_InCubic(f32 x)
{
	return x * x * x;
}

f32 Easings_OutCubic(f32 x)
{
	f32 xx = 1 - x;
	return 1 - (xx * xx * xx);
}

f32 Easings_InOutCubic(f32 x)
{
	f32 xx = -2 * x + 2;
	return x < 0.5f
		? 4 * x * x * x
		: 1 - (xx * xx * xx) / 2;
}


f32 Easings_InQuart(f32 x)
{
	return x * x * x * x;
}

f32 Easings_OutQuart(f32 x)
{
	f32 xx = 1 - x;
	return 1 - (xx * xx * xx * xx);
}

f32 Easings_InOutQuart(f32 x)
{
	f32 xx = -2 * x + 2;
	return x < 0.5f
		? 8 * x * x * x * x
		: 1 - (xx * xx * xx * xx) / 2;
}


f32 Easings_InQuint(f32 x)
{
	return x * x * x * x * x;
}

f32 Easings_OutQuint(f32 x)
{
	f32 xx = 1 - x;
	return 1 - (xx * xx * xx * xx * xx);
}

f32 Easings_InOutQuint(f32 x)
{
	f32 xx = -2 * x + 2;
	return x < 0.5f
		? 16 * x * x * x * x * x
		: 1 - (xx * xx * xx * xx * xx) / 2;
}


f32 Easings_InExpo(f32 x)
{
	return x == 0.0f
		? 0
		: glm::pow(2, 10 * x - 10);
}

f32 Easings_OutExpo(f32 x)
{
	return x == 1.0f
		? 1.0f
		: 1 - glm::pow(2, -10 * x);
}

f32 Easings_InOutExpo(f32 x)
{
	return x == 0.0f
		? 0.0f
		: x == 1.0f
			? 1.0f
			: x < 0.5f
				? glm::pow(2, 20 * x - 10) / 2
				: (2 - glm::pow(2, -20 * x + 10)) / 2;
}


f32 Easings_InCirc(f32 x)
{
	return 1 - glm::sqrt(1 - (x * x));
}

f32 Easings_OutCirc(f32 x)
{
	f32 xx = x - 1;
	return glm::sqrt(1 - (xx * xx));
}

f32 Easings_InOutCirc(f32 x)
{
	f32 xx = -2 * x + 2;
	return x < 0.5f
		? (1 - glm::sqrt(1 - (4 * x * x))) / 2
		: (glm::sqrt(1 - (xx * xx)) + 1) / 2;
}