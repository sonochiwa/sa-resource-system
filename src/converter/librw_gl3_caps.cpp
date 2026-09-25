// librw's null platform still compiles the GL3 native texture reader, which
// reads gl3Caps, but only the OpenGL device defines it. A zeroed definition
// links the headless build; the reader only runs for librw's own GL3 format.

#pragma warning(push, 3)
#include <rw.h>
#pragma warning(pop)

namespace rw {
namespace gl3 {

Gl3Caps gl3Caps;

}
}
