#pragma once

#include <eacp/Core/Utils/FilePath.h>

namespace ShaderVST
{

// Any thread. A file that is already there is replaced once the copy is complete, and
// left as it was when this returns false; nothing incomplete stays behind.
bool copyMovie(const eacp::FilePath& from, const eacp::FilePath& to);

} // namespace ShaderVST
