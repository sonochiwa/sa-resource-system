#pragma once

#include "autotest/dump_text.h"
#include "game/rw_types.h"

// The vertices and triangles of a geometry as sets, independent of vertex
// order and of repeated vertices, for comparing a DFF build with a glb build:
//
//   vertices distinct=N unitdistinct=N all=H allunit=H pos=H nrm=H nrmunit=H
//            uv=H col=H night=H skin=H
//   triangles all=H allunit=H shape=H
//   meshes strips=0|1 count=N order=H draw=H drawshape=H blended=N
//          blendedshape=H all=H
//   normals length=MIN..MAX
//
// A vertex is the bytes of its position, normal, texture coordinates, day and
// night colours and its skin influences (per bone, summed, zero weights left
// out); "distinct" counts byte-identical vertices once. "all" hashes the
// sorted set of distinct vertices, "pos", "uv", "col", "night" and "skin"
// the sorted sets of each attribute, "nrm" the set of positions with their
// normals. The "unit" variants use each normal as the glb loader normalizes
// it (model::TransformNormal), so a glb build of the same normals matches
// them. A triangle is its three corner vertices, turned to start at the
// smallest and keeping the winding, and its material's texture name and
// colour; "all" hashes the sorted list of triangles (repeats count), "shape"
// the same list with corner positions only. The mesh line reads the triangles
// the pipelines draw from the mesh header (RpMeshHeader, per material):
// "order" hashes the material sequence, "draw" the triangles in draw order,
// "drawshape" the same with corner positions only, "blendedshape" that for
// the meshes whose material RW draws with alpha blending ("blended" of
// them), "all" the sorted list like above.
namespace autotest {

Lines GeometrySetLines(const game::RpGeometry* geometry);

}  // namespace autotest
