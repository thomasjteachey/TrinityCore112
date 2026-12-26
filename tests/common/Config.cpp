/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#define CATCH_CONFIG_ENABLE_CHRONO_STRINGMAKER
#include "tc_catch2.h"

#include "Config.h"
#include <boost/filesystem.hpp>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

std::string CreateConfigWithMap(std::map<std::string, std::string> const& map)
{
    auto mTempFileRel = boost::filesystem::unique_path("deleteme.ini");
    auto mTempFileAbs = boost::filesystem::temp_directory_path() / mTempFileRel;
    std::ofstream iniStream;
    iniStream.open(mTempFileAbs.c_str());

    iniStream << "[test]\n";
    for (auto const& itr : map)
        iniStream << itr.first << " = " << itr.second << "\n";

    iniStream.close();

    return mTempFileAbs.string();
}

TEST_CASE("Environment variables", "[Config]")
{
    std::map<std::string, std::string> config;
    config["Int.Nested"] = "4242";
    config["lower"] = "simpleString";
    config["UPPER"] = "simpleString";
    config["SomeLong.NestedNameWithNumber.Like1"] = "1";

    auto filePath = CreateConfigWithMap(config);

    std::string err;
    REQUIRE(sConfigMgr->LoadInitial(filePath, std::vector<std::string>(), err));
    REQUIRE(err.empty());

    SECTION("Nested int")
    {
        REQUIRE(sConfigMgr->GetIntDefault("Int.Nested", 10) == 4242);

        putenv(strdup("TC_INT_NESTED=8080"));
        REQUIRE(!sConfigMgr->OverrideWithEnvVariablesIfAny().empty());
        REQUIRE(sConfigMgr->GetIntDefault("Int.Nested", 10) == 8080);
    }

    SECTION("Simple lower string")
    {
        REQUIRE(sConfigMgr->GetStringDefault("lower", "") == "simpleString");

        putenv(strdup("TC_LOWER=envstring"));
        REQUIRE(!sConfigMgr->OverrideWithEnvVariablesIfAny().empty());
        REQUIRE(sConfigMgr->GetStringDefault("lower", "") == "envstring");
    }

    SECTION("Simple upper string")
    {
        REQUIRE(sConfigMgr->GetStringDefault("UPPER", "") == "simpleString");

        putenv(strdup("TC_UPPER=envupperstring"));
        REQUIRE(!sConfigMgr->OverrideWithEnvVariablesIfAny().empty());
        REQUIRE(sConfigMgr->GetStringDefault("UPPER", "") == "envupperstring");
    }

    SECTION("Long nested name with number")
    {
        REQUIRE(sConfigMgr->GetFloatDefault("SomeLong.NestedNameWithNumber.Like1", 0) == 1.0f);

        putenv(strdup("TC_SOME_LONG_NESTED_NAME_WITH_NUMBER_LIKE_1=42"));
        REQUIRE(!sConfigMgr->OverrideWithEnvVariablesIfAny().empty());
        REQUIRE(sConfigMgr->GetFloatDefault("SomeLong.NestedNameWithNumber.Like1", 0) == 42.0f);
    }

    SECTION("String that not exist in config")
    {
        putenv(strdup("TC_UNIQUE_STRING=somevalue"));
        REQUIRE(sConfigMgr->GetStringDefault("Unique.String", "") == "somevalue");
    }

    SECTION("Int that not exist in config")
    {
        putenv(strdup("TC_UNIQUE_INT=100"));
        REQUIRE(sConfigMgr->GetIntDefault("Unique.Int", 1) == 100);
    }

    SECTION("Not existing string")
    {
        REQUIRE(sConfigMgr->GetStringDefault("NotFound.String", "none") == "none");
    }

    SECTION("Not existing int")
    {
        REQUIRE(sConfigMgr->GetIntDefault("NotFound.Int", 1) == 1);
    }

    std::remove(filePath.c_str());
}

namespace
{
    std::string ReadAll(std::string const& file)
    {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    void WriteAll(std::string const& file, std::string const& text)
    {
        std::ofstream(file, std::ios::binary) << text;
    }
}

TEST_CASE("Saving a value", "[Config]")
{
    auto const directory = boost::filesystem::temp_directory_path() / boost::filesystem::unique_path();
    boost::filesystem::create_directory(directory);
    std::string const file = (directory / "main.conf").string();
    std::string err;
    std::vector<std::string> errors;

    SECTION("Only the value's own line changes, and the change outlives a reload")
    {
        WriteAll(file, "# Save.Far = 1\n[test]\n#\n#    Save.Far\n#Save.Far = 2\n  Save.Far=20\nSave.Farther = 5\n\nSave.Text = \"a = b\"\n");
        REQUIRE(sConfigMgr->LoadInitial(file, {}, err));
        REQUIRE(sConfigMgr->SetAndSave("Save.Far", "32.5", err));
        REQUIRE(sConfigMgr->GetFloatDefault("Save.Far", 0.0f) == 32.5f);
        REQUIRE(ReadAll(file) == "# Save.Far = 1\n[test]\n#\n#    Save.Far\n#Save.Far = 2\nSave.Far = 32.5\nSave.Farther = 5\n\nSave.Text = \"a = b\"\n");
        REQUIRE(sConfigMgr->Reload(errors));
        REQUIRE(sConfigMgr->GetFloatDefault("Save.Far", 0.0f) == 32.5f);
        REQUIRE(!boost::filesystem::exists(file + ".part"));
    }

    SECTION("Windows line endings stay")
    {
        WriteAll(file, "[test]\r\nSave.Far = 20\r\nSave.Other = 1\r\n");
        REQUIRE(sConfigMgr->LoadInitial(file, {}, err));
        REQUIRE(sConfigMgr->SetAndSave("Save.Far", "30", err));
        REQUIRE(ReadAll(file) == "[test]\r\nSave.Far = 30\r\nSave.Other = 1\r\n");
    }

    SECTION("A key the file lacks goes to the end of the first section")
    {
        WriteAll(file, "[test]\nSave.Other = 1");
        REQUIRE(sConfigMgr->LoadInitial(file, {}, err));
        REQUIRE(sConfigMgr->SetAndSave("Save.New", "1", err));
        REQUIRE(ReadAll(file) == "[test]\nSave.Other = 1\nSave.New = 1\n");

        WriteAll(file, "[test]\nSave.Other = 1\n[second]\nSave.New = 7\n");
        REQUIRE(sConfigMgr->LoadInitial(file, {}, err));
        REQUIRE(sConfigMgr->SetAndSave("Save.New", "2", err));
        REQUIRE(ReadAll(file) == "[test]\nSave.Other = 1\nSave.New = 2\n[second]\nSave.New = 7\n");
        REQUIRE(sConfigMgr->Reload(errors));
        REQUIRE(sConfigMgr->GetIntDefault("Save.New", 0) == 2);
    }

    SECTION("Nothing changes when the file is gone")
    {
        WriteAll(file, "[test]\nSave.Far = 20\n");
        REQUIRE(sConfigMgr->LoadInitial(file, {}, err));
        boost::filesystem::remove(file);
        REQUIRE(!sConfigMgr->SetAndSave("Save.Far", "30", err));
        REQUIRE(!err.empty());
        REQUIRE(sConfigMgr->GetIntDefault("Save.Far", 0) == 20);
    }

    SECTION("Nothing changes when the environment sets the value")
    {
        WriteAll(file, "[test]\nSave.Env = 20\n");
        REQUIRE(sConfigMgr->LoadInitial(file, {}, err));
        putenv(strdup("TC_SAVE_ENV=40"));
        REQUIRE(!sConfigMgr->SetAndSave("Save.Env", "30", err));
        REQUIRE(ReadAll(file) == "[test]\nSave.Env = 20\n");
    }

#ifndef _WIN32
    SECTION("Permissions and links stay")
    {
        WriteAll(file, "[test]\nSave.Far = 20\n");
        boost::filesystem::permissions(file, boost::filesystem::owner_read | boost::filesystem::owner_write);
        std::string const link = (directory / "link.conf").string();
        boost::filesystem::create_symlink(file, link);
        REQUIRE(sConfigMgr->LoadInitial(link, {}, err));
        REQUIRE(sConfigMgr->SetAndSave("Save.Far", "30", err));
        REQUIRE(boost::filesystem::is_symlink(link));
        REQUIRE(ReadAll(file) == "[test]\nSave.Far = 30\n");
        REQUIRE(boost::filesystem::status(file).permissions() == (boost::filesystem::owner_read | boost::filesystem::owner_write));
    }
#endif

    SECTION("A value from an additional file is saved there")
    {
        std::string const extra = (directory / "extra.conf").string();
        WriteAll(file, "[test]\nSave.Far = 20\n");
        WriteAll(extra, "[test]\nSave.Far = 25\n");
        REQUIRE(sConfigMgr->LoadInitial(file, {}, err));
        REQUIRE(sConfigMgr->LoadAdditionalFile(extra, true, err));
        REQUIRE(sConfigMgr->SetAndSave("Save.Far", "30", err));
        REQUIRE(ReadAll(file) == "[test]\nSave.Far = 20\n");
        REQUIRE(ReadAll(extra) == "[test]\nSave.Far = 30\n");
        REQUIRE(sConfigMgr->Reload(errors));
        REQUIRE(sConfigMgr->GetIntDefault("Save.Far", 0) == 30);
    }

    boost::filesystem::remove_all(directory);
}
