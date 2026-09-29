#pragma once

#include "autotest/dump_text.h"
#include "game/rw_types.h"

// The vertices and triangles of a geometry as sets, independent of vertex
// order and of repeated vertices, for comparing a DFF build with a glb build:
//
//   vertices distinct=N all=H pos=H nrm=H uv=H col=H night=H skin=H
//   triangles all=H shape=H
//   meshes strips=0|1 count=N draw=H drawshape=H all=H
//   normals length=MIN..MAX dir=H
//
// A vertex is the bytes of its position, normal, texture coordinates, day and
// night colours and its skin influences (per bone, summed, zero weights left
// out); "distinct" counts byte-identical vertices once. "all" hashes the
// sorted set of distinct vertices, the others the sorted sets of each
// attribute alone. A triangle is its three corner vertices, turned to start at
// the smallest and keeping the winding, and its material's texture name and
// colour; "all" hashes the sorted list of triangles (repeats count), "shape"
// the same list with corner positions only. The mesh line reads the triangles
// the pipelines draw from the mesh header (RpMeshHeader, per material):
// "draw" hashes them in draw order, "drawshape" too with corner positions
// only, "all" as a sorted list like above. The
// normals line gives the shortest and longest normal and hashes every vertex
// position with its normal at unit length rounded to 1e-5.
namespace autotest {

Lines GeometrySetLines(const game::RpGeometry* geometry);

}  // namespace autotest
