#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <direct.h>
#include <new>
#include <windows.h>
#elif __cplusplus >= 201703L
#include <filesystem>
#else // Assume POSIX
#include <sys/stat.h>
#endif

#include "FileSystem.hpp"
#include "pbg3/Pbg3Archive.hpp"
#include "utils.hpp"

u32 g_LastFileSize;

namespace
{
u8 *ReadFileBytes(const char *filepath, bool logMissingFile)
{
    FILE *file = FileSystem::FopenUTF8(filepath, "rb");
    if (file == NULL)
    {
        if (logMissingFile)
        {
            utils::DebugPrint2("error : %s is not found.\n", filepath);
        }
        return NULL;
    }

    std::fseek(file, 0, SEEK_END);
    size_t fsize = std::ftell(file);
    g_LastFileSize = fsize;
    std::fseek(file, 0, SEEK_SET);

    u8 *data = (u8 *)std::malloc(fsize);
    std::fread(data, 1, fsize, file);
    std::fclose(file);
    return data;
}

std::string NormalizePathSeparators(const char *path)
{
    std::string normalized(path);
    for (char &c : normalized)
    {
        if (c == '\\')
        {
            c = '/';
        }
    }
    return normalized;
}

std::string JoinPath(const char *baseDir, const std::string &suffix)
{
    std::string joined(baseDir);
    if (!joined.empty() && joined.back() != '/' && joined.back() != '\\')
    {
        joined.push_back('/');
    }
    joined += suffix;
    return joined;
}

u8 *TryReadOverrideFile(const char *overrideDir, const char *filepath)
{
    if (overrideDir == NULL || overrideDir[0] == '\0')
    {
        return NULL;
    }

    std::string normalizedPath = NormalizePathSeparators(filepath);
    size_t separator = normalizedPath.find_last_of('/');
    std::string basename = separator == std::string::npos ? normalizedPath : normalizedPath.substr(separator + 1);

    std::string overridePath = JoinPath(overrideDir, normalizedPath);
    if (u8 *data = ReadFileBytes(overridePath.c_str(), false))
    {
        return data;
    }

    if (basename == normalizedPath)
    {
        return NULL;
    }

    overridePath = JoinPath(overrideDir, basename);
    return ReadFileBytes(overridePath.c_str(), false);
}
} // namespace

FILE *FileSystem::FopenUTF8(const char *filepath, const char *mode)
{
#ifndef _WIN32
    return std::fopen(filepath, mode);
#else
    u32 filepathWLen = MultiByteToWideChar(CP_UTF8, 0, filepath, -1, NULL, 0) * 2;
    u32 modeWLen = MultiByteToWideChar(CP_UTF8, 0, mode, -1, NULL, 0) * 2;

    if (filepathWLen == 0 || modeWLen == 0)
    {
        return NULL;
    }

    wchar_t *filepathW = new wchar_t[filepathWLen];
    wchar_t *modeW = new wchar_t[modeWLen];

    MultiByteToWideChar(CP_UTF8, 0, filepath, -1, filepathW, filepathWLen / 2);
    MultiByteToWideChar(CP_UTF8, 0, mode, -1, modeW, modeWLen / 2);

    FILE *f = _wfopen(filepathW, modeW);

    delete[] filepathW;
    delete[] modeW;

    return f;
#endif
}

void FileSystem::CreateDir(const char *path)
{
#ifdef _WIN32
    _mkdir(path);
#elif __cplusplus >= 201703L
    auto p = std::filesystem::path(path);
    std::filesystem::create_directory(p);
#else
    mkdir(path, 0755);
#endif
}

u8 *FileSystem::OpenPath(const char *filepath, int isExternalResource)
{
    u8 *data;
    i32 entryIdx;
    const char *entryname;
    i32 pbg3Idx;
    const char *overrideDir;

    entryIdx = -1;
    if (isExternalResource == 0)
    {
        overrideDir = std::getenv("DANMAKUFUZZ_OVERRIDE_DIR");
        data = TryReadOverrideFile(overrideDir, filepath);
        if (data != NULL)
        {
            return data;
        }

        entryname = std::strrchr(filepath, '\\');
        if (entryname == (char *)0x0)
        {
            entryname = filepath;
        }
        else
        {
            entryname = entryname + 1;
        }
        entryname = std::strrchr(entryname, '/');
        if (entryname == (char *)0x0)
        {
            entryname = filepath;
        }
        else
        {
            entryname = entryname + 1;
        }
        if (g_Pbg3Archives != NULL)
        {
            for (pbg3Idx = 0; pbg3Idx < 0x10; pbg3Idx += 1)
            {
                if (g_Pbg3Archives[pbg3Idx] != NULL)
                {
                    entryIdx = g_Pbg3Archives[pbg3Idx]->FindEntry(entryname);
                    if (entryIdx >= 0)
                    {
                        break;
                    }
                }
            }
        }
        if (entryIdx < 0)
        {
            return NULL;
        }
    }
    if (entryIdx >= 0)
    {
        utils::DebugPrint2("%s Decode ... \n", entryname);
        data = g_Pbg3Archives[pbg3Idx]->ReadDecompressEntry(entryIdx, entryname);
        g_LastFileSize = g_Pbg3Archives[pbg3Idx]->GetEntrySize(entryIdx);
    }
    else
    {
        utils::DebugPrint2("%s Load ... \n", filepath);
        data = ReadFileBytes(filepath, true);
        if (data == NULL)
        {
            return NULL;
        }
    }
    return data;
}

int FileSystem::WriteDataToFile(const char *path, const void *data, size_t size)
{
    FILE *f;

    f = FopenUTF8(path, "wb");
    if (f == NULL)
    {
        return -1;
    }
    else
    {
        if (std::fwrite(data, 1, size, f) != size)
        {
            std::fclose(f);
            return -2;
        }
        else
        {
            std::fclose(f);
            return 0;
        }
    }
}
