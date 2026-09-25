#pragma once

#include "converter/librw_session.h"

// Describes every atomic geometry of a clump librw loaded, for comparing two
// loads without keeping their data.
LibrwClumpShape DescribeClump(rw::Clump* clump);
