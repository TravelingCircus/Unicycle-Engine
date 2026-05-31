#include "Utils.h"
#include "Platform.h"

extern GameMemory g_GameMemory;

u64 Random_U64() // SplitMix64
{
    u64 z = (g_GameMemory.RandomState += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

glm::vec3 IntersectPlaneRay(Plane* plane, Ray* ray)
{
    const float EPSILON = 1e-6f;

    float denom = glm::dot(ray->Direction, plane->Normal);
    if (fabs(denom) < EPSILON) return glm::vec3(0.0f);

    float t = glm::dot(plane->Point - ray->Origin, plane->Normal) / denom;
    if (t < 0.0f) return glm::vec3(0.0f); // rejects instersections behind the ray's origin

    return ray->Origin + t * ray->Direction;
}

glm::vec3 ProjectPointOntoLine(glm::vec3 point, Line line)
{
	f32 magnitudeSquared = (line.Direction.x * line.Direction.x) + (line.Direction.y * line.Direction.y) + (line.Direction.z * line.Direction.z);
	glm::vec3 projected = line.Direction * (glm::dot(point - line.Point, line.Direction) / magnitudeSquared);
	return line.Point = projected;
}

f32 PointPlaneSignedDistance(glm::vec3 point, Plane* plane)
{
    glm::vec3 projected = ProjectPointOntoLine(point, { plane->Point, plane->Normal });
    return glm::length(projected) * glm::sign(glm::dot(projected, plane->Normal));
}
