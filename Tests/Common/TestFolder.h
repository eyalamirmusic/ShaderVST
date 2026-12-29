#pragma once

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/TemporaryFile.h>

#include <string_view>

namespace ShaderVST
{

// Of one test alone, as others may run at the same time. Deleted with this object.
struct TestFolder
{
    TestFolder() { eacp::Files::createDirectories(folder.path()); }

    eacp::FilePath operator/(std::string_view name) const
    {
        return folder.path() / name;
    }

    int count() const { return eacp::Files::listDirectory(folder.path()).size(); }

    eacp::TemporaryFile folder;
};

} // namespace ShaderVST
