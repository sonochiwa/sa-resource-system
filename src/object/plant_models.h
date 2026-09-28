#pragma once

// CPlantMgr builds the grass it scatters over the ground from DFF files it
// reads by path from models\grass while RenderWare starts. The content holds
// them as plants/<name>.glb loose files. The loader's two stream calls are
// redirected: a grass file the content has opens a stand-in stream holding
// only a clump chunk header, and the clump read from it is built from the
// glb, so the loader's own post-processing (prelight, flags, grass texture)
// runs unchanged. A glb that fails hands over to the next lower layer's;
// without any, the grass model is an invisible triangle (logged).
namespace object {

// Redirects the calls at once; runs before RenderWare starts.
bool RedirectPlantModels();

}  // namespace object
