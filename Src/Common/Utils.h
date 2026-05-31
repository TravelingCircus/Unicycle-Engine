#pragma once
#include "Common.h"
#include <glm.hpp>

u64 Random_U64();

struct Plane
{
	glm::vec3 Point;
	glm::vec3 Normal;
};

struct Ray
{
	glm::vec3 Origin;
	glm::vec3 Direction;
};

struct Line
{
	glm::vec3 Point;
	glm::vec3 Direction;
};

struct Rect
{
	glm::vec2 Min;
	glm::vec2 Max;
};

glm::vec3 IntersectPlaneRay(Plane* plane, Ray* ray);
glm::vec3 ProjectPointOntoLine(glm::vec3 point, Line line);
f32 PointPlaneSignedDistance(glm::vec3 point, Plane* plane);