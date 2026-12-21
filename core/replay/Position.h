#pragma once
#include <cmath>

namespace ghost
{
struct Position { float x, y, z; };
inline Position operator+(Position a, Position b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Position operator*(Position a, float f) { return {a.x*f,a.y*f,a.z*f}; }
inline float dot(Position a, Position b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline bool bounded(Position p, float radius) { return dot(p,p) < radius*radius; }
}
