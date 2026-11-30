#pragma once
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace fs = std::filesystem;

// Owns the output folder for `rwcli record`: creates it, names frames, clears
// stale frames from a previous take, and writes the manifest. The render loop
// stays in RunWorker so this helper is cheap to unit test without a window.
class FrameRecorder
{
public:
    bool b_Open(const fs::path& dir, std::string& out_error)
    {
        std::error_code error;
        fs::create_directories(dir, error);
        if (error)
        {
            out_error = "Could not create record directory: " + error.message();
            return false;
        }

        // A take must never mix with a previous one. Only remove our own frame
        // pattern so a caller pointing at a shared folder keeps other files.
        for (const fs::directory_entry& entry : fs::directory_iterator(dir, error))
        {
            if (error)
            {
                out_error = "Could not scan record directory: " + error.message();
                return false;
            }
            if (!entry.is_regular_file())
            {
                continue;
            }
            const std::string name = entry.path().filename().string();
            if (name.rfind("frame_", 0) == 0 && entry.path().extension() == ".png")
            {
                fs::remove(entry.path(), error);
                if (error)
                {
                    out_error = "Could not clear stale frame: " + error.message();
                    return false;
                }
            }
        }

        m_Dir = dir;
        return true;
    }

    std::string FramePath(int frame) const
    {
        std::ostringstream name;
        name << "frame_" << std::setw(5) << std::setfill('0') << frame << ".png";
        return (m_Dir / name.str()).string();
    }

    bool b_WriteManifest(std::string_view json, std::string& out_error) const
    {
        const fs::path path = m_Dir / "record.json";
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
        {
            out_error = "Could not write " + path.string();
            return false;
        }
        file << json;
        if (!file.good())
        {
            out_error = "Could not write " + path.string();
            return false;
        }
        return true;
    }

    const fs::path& Dir() const { return m_Dir; }

private:
    fs::path m_Dir;
};
