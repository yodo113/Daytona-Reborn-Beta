#pragma once
namespace sakura_art {
struct Patch {int left,top,right,bottom;};
inline constexpr Patch tile0[] = {{1,1,2,6},{5,1,7,2},{2,2,3,3},{4,2,5,6},{3,3,4,5},{2,4,3,6},{5,5,6,6},{3,6,4,7}};
inline constexpr Patch tile1[] = {{1,1,2,2},{5,1,7,2},{2,2,4,3},{5,2,6,3},{1,3,2,6},{3,3,5,5},{2,5,3,6},{4,5,6,6},{3,6,4,7}};
inline constexpr Patch tile2[] = {{1,1,3,2},{6,1,7,3},{1,2,2,4},{5,2,6,3},{2,3,5,4},{3,4,4,5},{5,4,7,5},{1,5,2,6},{4,5,6,6},{3,6,4,7}};
inline constexpr Patch tile3[] = {{1,1,2,2},{6,1,7,2},{2,2,3,4},{5,2,6,4},{1,3,2,6},{3,3,4,5},{4,5,6,6}};
inline constexpr std::span<const Patch> shade[]={tile0,tile1,tile2,tile3};
}
