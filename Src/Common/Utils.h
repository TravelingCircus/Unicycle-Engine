#pragma once
#include "CommonCore.h"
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

inline f32 Cross2D(glm::vec2 a, glm::vec2 b)
{
	return a.x * b.y - a.y * b.x;
}

bool PointInTriangle(glm::vec2 point, glm::vec2 a, glm::vec2 b, glm::vec2 c);

bool PointInPolygon(glm::vec2 point, glm::vec2* vertices, u32 vertexCount, glm::uvec3* triangles);

// Only works for counter-clockwise simple polygons
bool Triangulate(glm::vec2* vertices, u32 vertexCount, glm::uvec3* triangles);